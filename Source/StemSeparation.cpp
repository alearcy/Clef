#include "StemSeparation.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <cmath>
#include <stdexcept>

namespace composer::stems
{
namespace
{
constexpr int blockSamples = 1 << 15;
// Where each stem is among the network's.
constexpr std::array<size_t, stemCount> networkSource { demucs::vocals, demucs::drums, demucs::bass, demucs::guitar, demucs::piano, demucs::other };

[[noreturn]] void fail(const juce::String& message) { throw std::runtime_error(message.toStdString()); }
struct Cancelled {};
}

juce::String nameOf(Stem stem)
{
    static const char* const names[] { "Vocals", "Drums", "Bass", "Guitar", "Piano", "Other" };
    return names[static_cast<size_t>(stem)];
}

juce::StringArray tracksOf(const Choice& choice)
{
    juce::StringArray names;
    for (int i = 0; i < stemCount; ++i)
        if (choice[static_cast<size_t>(i)]) names.add(nameOf(static_cast<Stem>(i)));
    if (names.size() < stemCount) names.add("Rest");
    return names;
}

juce::String toText(const Choice& choice)
{
    juce::String text;
    for (const auto on : choice) text << (on ? "1" : "0");
    return text;
}

Choice choiceFromText(const juce::String& text)
{
    Choice choice;
    choice.fill(true);
    if (text.length() != stemCount || !text.containsOnly("01") || !text.containsChar('1')) return choice;
    for (int i = 0; i < stemCount; ++i) choice[static_cast<size_t>(i)] = text[i] == '1';
    return choice;
}

struct Job::Input
{
    juce::String name;
    std::unique_ptr<juce::AudioFormatReader> reader;
    int rate = 0, channels = 0;
    juce::int64 first = 0, count = 0;
};

Job::Job(std::unique_ptr<Backend> engine, std::vector<audioAnalysis::Region> inputs, Choice choice, juce::File work, juce::int64 bytes)
    : juce::Thread("Stem separation"), backend(std::move(engine)), regions(std::move(inputs)), chosen(choice), folder(std::move(work)), freeBytes(bytes)
{
    startThread(juce::Thread::Priority::low);
}

Job::~Job()
{
    cancel.store(true);
    stopThread(-1); // a window of the network cannot be interrupted: never kill the thread
    folder.deleteRecursively();
}

void Job::run()
{
    try { work(); }
    catch (const Cancelled&) {}
    catch (const std::exception& e) { status = juce::Result::fail(juce::String::fromUTF8(e.what())); }
    if (cancel.load()) status = juce::Result::fail("Cancelled.");
    if (status.failed())
    {
        separated.clear();
        folder.deleteRecursively();
    }
    backend.reset(); // the network's memory goes now, not when the owner looks
    finished.store(true, std::memory_order_release);
}

void Job::work()
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    // Every file is opened first: a save that moves the project's media does not disturb an open one.
    std::vector<Input> inputs;
    juce::int64 bytes = 0;
    double seconds = 0;
    for (const auto& region : regions)
    {
        Input input;
        input.name = region.file.getFileName();
        input.reader.reset(formats.createReaderFor(region.file));
        if (input.reader == nullptr || input.reader->sampleRate < 1 || input.reader->numChannels < 1 || input.reader->numChannels > demucs::sides)
            fail("Could not read " + input.name + ".");
        input.rate = juce::roundToInt(input.reader->sampleRate);
        input.channels = static_cast<int>(input.reader->numChannels);
        // Whole samples around what the part plays; the new part's offset keeps the fraction.
        input.first = juce::jmax<juce::int64>(0, static_cast<juce::int64>(std::floor(region.fileFrom * input.reader->sampleRate + 1.0e-3)));
        const auto end = juce::jmin(input.reader->lengthInSamples, static_cast<juce::int64>(std::ceil(region.fileTo * input.reader->sampleRate - 1.0e-3)));
        input.count = end - input.first;
        if (input.count <= 0) fail(input.name + " has no audio to separate.");
        seconds += static_cast<double>(input.count) / input.rate;
        bytes += input.count * input.channels * static_cast<juce::int64>(sizeof(float)) * tracksOf(chosen).size();
        inputs.push_back(std::move(input));
    }
    constexpr juce::int64 spare = 64 << 20;
    if (bytes + spare > freeBytes)
        fail("There is not enough disk space for the stems (" + juce::File::descriptionOfSizeInBytes(bytes) + " needed, "
             + juce::File::descriptionOfSizeInBytes(juce::jmax<juce::int64>(0, freeBytes)) + " free).");
    if (cancel.load()) throw Cancelled();
    if (!folder.createDirectory()) fail("Could not create " + folder.getFullPathName() + ".");
    backend->load();
    if (cancel.load()) throw Cancelled();
    step.store(Stage::separating);
    double before = 0;
    for (size_t i = 0; i < inputs.size(); ++i)
    {
        index.store(static_cast<int>(i));
        const auto length = static_cast<double>(inputs[i].count) / inputs[i].rate;
        separateOne(inputs[i], static_cast<float>(before / seconds), static_cast<float>(length / seconds));
        before += length;
    }
}

void Job::separateOne(Input& input, float before, float share)
{
    using demucs::sides;
    const auto tracks = tracksOf(chosen);
    const auto channels = static_cast<size_t>(input.channels);
    // The stems of each track; `rest`, the track that takes what is left of the original: Other, or Rest without it.
    std::vector<std::vector<size_t>> members;
    std::vector<size_t> unchosen;
    size_t rest = static_cast<size_t>(tracks.size()) - 1;
    for (size_t i = 0; i < static_cast<size_t>(stemCount); ++i)
    {
        if (!chosen[i]) { unchosen.push_back(networkSource[i]); continue; }
        if (static_cast<Stem>(i) == Stem::other) rest = members.size();
        members.push_back({ networkSource[i] });
    }
    if (!unchosen.empty()) members.push_back(unchosen);

    Separated result;
    result.rate = input.reader->sampleRate;
    result.first = input.first;
    result.count = input.count;
    std::vector<std::unique_ptr<juce::AudioFormatWriter>> writers;
    juce::WavAudioFormat wav;
    for (const auto& track : tracks)
    {
        const auto file = folder.getChildFile(juce::String(separated.size() + 1) + " " + track + ".wav");
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream>(file);
        auto writer = wav.createWriterFor(stream, juce::AudioFormatWriterOptions().withSampleRate(input.reader->sampleRate)
            .withNumChannels(input.channels).withBitsPerSample(32).withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
        if (writer == nullptr) fail("Could not write the stems.");
        writers.push_back(std::move(writer));
        result.files.push_back(file);
    }

    const demucs::Resampler down(input.rate, demucs::sampleRate), up(demucs::sampleRate, input.rate);
    const auto length = down.outputs(input.count); // at the network's rate
    juce::AudioBuffer<float> source;
    // Samples [from, from + count) of the region, silence outside it.
    const auto load = [&](juce::int64 from, int count)
    {
        source.setSize(input.channels, count, false, false, true);
        source.clear();
        const auto skip = static_cast<int>(juce::jlimit<juce::int64>(0, count, -from));
        const auto inside = static_cast<int>(juce::jlimit<juce::int64>(0, count - skip, input.count - from - skip));
        if (inside <= 0) return;
        float* into[sides] {};
        for (int c = 0; c < input.channels; ++c) into[c] = source.getWritePointer(c, skip);
        if (!input.reader->read(into, input.channels, input.first + from + skip, inside)) fail("Could not read " + input.name + ".");
    };
    const auto read = [&](int64_t from, int count, float* left, float* right)
    {
        const auto range = down.needed(from, count);
        load(range.begin, static_cast<int>(range.end - range.begin));
        down.process(source.getReadPointer(0), from, count, left);
        if (channels == 2) down.process(source.getReadPointer(1), from, count, right);
        else std::copy_n(left, count, right);
    };

    // Stems still needed at 44.1 kHz: sample `base` onwards, with room for what the resampler reads outside the audio.
    constexpr size_t lanes = static_cast<size_t>(demucs::sourceCount) * sides;
    std::vector<std::vector<float>> waiting(lanes);
    int64_t base = up.needed(0, 1).begin, written = 0;
    for (auto& lane : waiting) lane.assign(static_cast<size_t>(-base), 0.0f);
    juce::AudioBuffer<float> made(input.channels, blockSamples), left(input.channels, blockSamples);
    std::vector<float> one(blockSamples);
    const auto write = [&](int64_t available)
    {
        while (written < input.count)
        {
            const auto count = static_cast<int>(juce::jmin<juce::int64>(blockSamples, input.count - written));
            if (available < length && up.needed(written, count).end > available) break;
            load(written, count);
            for (int c = 0; c < input.channels; ++c) left.copyFrom(c, 0, source, c, 0, count);
            const auto put = [&](size_t track, const juce::AudioBuffer<float>& audio)
            {
                for (int c = 0; c < input.channels; ++c)
                    if (!std::isfinite(audio.getMagnitude(c, 0, count))) fail("The separation engine gave no usable audio.");
                if (!writers[track]->writeFromAudioSampleBuffer(audio, 0, count)) fail("Could not write the stems.");
            };
            for (size_t track = 0; track < members.size(); ++track)
            {
                if (track == rest) continue;
                made.clear();
                for (const auto member : members[track])
                    for (size_t side = 0; side < static_cast<size_t>(sides); ++side)
                    {
                        const auto& lane = waiting[member * sides + side];
                        up.process(lane.data() + (up.needed(written, count).begin - base), written, count, one.data());
                        // A mono part went in on both sides: its stem is their mean.
                        made.addFrom(channels == 2 ? static_cast<int>(side) : 0, 0, one.data(), count, channels == 2 ? 1.0f : 0.5f);
                    }
                for (int c = 0; c < input.channels; ++c) left.addFrom(c, 0, made, c, 0, count, -1.0f);
                put(track, made);
            }
            put(rest, left);
            written += count;
        }
        if (written >= input.count) return;
        const auto keep = up.needed(written, 1).begin;
        for (auto& lane : waiting) lane.erase(lane.begin(), lane.begin() + (keep - base));
        base = keep;
    };
    const auto emit = [&](int64_t from, int count, const float* const* stems)
    {
        const bool last = from + count >= length;
        for (size_t lane = 0; lane < lanes; ++lane)
        {
            waiting[lane].insert(waiting[lane].end(), stems[lane], stems[lane] + count);
            if (last) waiting[lane].resize(waiting[lane].size() + static_cast<size_t>(up.needed(input.count, blockSamples).end - length + 1), 0.0f);
        }
        write(from + count);
    };
    const auto finishedAll = demucs::separate([this](const auto& mix, auto& out) { backend->separate(mix, out); }, length, read, emit,
        [&](float part) { fraction.store(before + share * part); return !cancel.load(); });
    if (!finishedAll) throw Cancelled();
    for (auto& writer : writers)
        if (!writer->flush()) fail("Could not write the stems.");
    separated.push_back(std::move(result));
}
}
