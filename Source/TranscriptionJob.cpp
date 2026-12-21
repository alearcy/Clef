#include "TranscriptionJob.h"
#include "AudioQuantise.h"
#include <juce_audio_formats/juce_audio_formats.h>

namespace composer::transcription
{
std::vector<float> resample(const std::vector<float>& input, double fromRate, double toRate)
{
    if (input.empty() || fromRate <= 0 || toRate <= 0) return {};
    if (std::abs(fromRate - toRate) < 1.0e-9) return input;
    const auto step = fromRate / toRate;
    const auto cutoff = std::min(1.0, toRate / fromRate);
    const auto half = 16.0 / cutoff; // input samples each side
    std::vector<float> output(static_cast<size_t>(std::llround(static_cast<double>(input.size()) / step)));
    for (size_t n = 0; n < output.size(); ++n)
    {
        const auto at = static_cast<double>(n) * step;
        const auto first = std::max<juce::int64>(0, static_cast<juce::int64>(std::ceil(at - half)));
        const auto last = std::min<juce::int64>(static_cast<juce::int64>(input.size()) - 1, static_cast<juce::int64>(std::floor(at + half)));
        double sum = 0;
        for (auto i = first; i <= last; ++i)
        {
            const auto x = static_cast<double>(i) - at;
            const auto angle = juce::MathConstants<double>::pi * x * cutoff;
            const auto sinc = std::abs(angle) < 1.0e-9 ? 1.0 : std::sin(angle) / angle;
            const auto window = 0.5 + 0.5 * std::cos(juce::MathConstants<double>::pi * x / half);
            sum += input[static_cast<size_t>(i)] * cutoff * sinc * window;
        }
        output[n] = static_cast<float>(sum);
    }
    return output;
}

juce::Result readRegion(const audioAnalysis::Region& region, const std::atomic<bool>& cancel, std::vector<float>& samples,
                        std::vector<float>* drumSamples)
{
    samples.clear();
    if (drumSamples) drumSamples->clear();
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(region.file));
    if (reader == nullptr || reader->sampleRate <= 0 || reader->numChannels == 0)
        return juce::Result::fail("Could not read " + region.file.getFileName() + ".");
    const auto first = static_cast<juce::int64>(std::llround(region.fileFrom * reader->sampleRate));
    const auto end = std::min(reader->lengthInSamples, static_cast<juce::int64>(std::llround(region.fileTo * reader->sampleRate)));
    // An hour is past anything a part holds here, and keeps the memory bounded.
    if (end <= first || static_cast<double>(end - first) / reader->sampleRate > 3600.0)
        return juce::Result::fail("The part has no audio to transcribe, or more than an hour of it.");
    std::vector<float> mono;
    mono.reserve(static_cast<size_t>(end - first));
    juce::AudioBuffer<float> buffer(static_cast<int>(reader->numChannels), 1 << 16);
    for (auto at = first; at < end;)
    {
        if (cancel.load()) return juce::Result::fail("Cancelled.");
        const auto count = static_cast<int>(std::min<juce::int64>(buffer.getNumSamples(), end - at));
        if (!reader->read(buffer.getArrayOfWritePointers(), buffer.getNumChannels(), at, count))
            return juce::Result::fail("Could not read " + region.file.getFileName() + ".");
        for (int i = 0; i < count; ++i)
        {
            float sum = 0;
            for (int channel = 0; channel < buffer.getNumChannels(); ++channel) sum += buffer.getSample(channel, i);
            mono.push_back(sum / static_cast<float>(buffer.getNumChannels()));
        }
        at += count;
    }
    if (region.reversed) std::reverse(mono.begin(), mono.end());
    samples = resample(mono, reader->sampleRate, modelSampleRate);
    if (drumSamples && reader->sampleRate >= drumSourceRate) *drumSamples = resample(mono, reader->sampleRate, drumSampleRate);
    return juce::Result::ok();
}

// D139: the beats of a part (its time), from its attacks (D73's detector) and its transcribed notes.
tempoAnalysis::Beats beatsOf(const std::vector<float>& samples, const std::vector<Note>& notes, double stretch, int beatsPerBar)
{
    juce::AudioBuffer<float> buffer(1, static_cast<int>(samples.size()));
    buffer.copyFrom(0, 0, samples.data(), static_cast<int>(samples.size()));
    tempoAnalysis::Events attacks, onsets, low;
    for (const auto& onset : audioQuantise::detectOnsets(buffer, modelSampleRate)) attacks.push_back({ onset.seconds * stretch, onset.peak });
    for (const auto& note : notes)
    {
        onsets.push_back({ note.onset, 1.0f });
        if (note.instrument != drumKit && note.pitch < 52) low.push_back({ note.onset, 1.0f });
    }
    return tempoAnalysis::analyse(attacks, onsets, low, static_cast<double>(samples.size()) / modelSampleRate * stretch, beatsPerBar);
}

Job::Job(std::unique_ptr<TranscriptionBackend> engine, std::vector<audioAnalysis::Region> regions, Settings settings, juce::File folder)
    : juce::Thread("Audio to MIDI"), backend(std::move(engine)), inputs(std::move(regions)), wanted(std::move(settings)),
      cache(std::move(folder))
{
    startThread(juce::Thread::Priority::low);
}

Job::~Job()
{
    cancel.store(true);
    stopThread(-1); // loading the engine cannot be interrupted everywhere: never kill the thread
}

void Job::run()
{
    status = work();
    if (cancel.load()) status = juce::Result::fail("Cancelled.");
    if (status.failed()) { transcribed.clear(); kept.clear(); heard.clear(); }
    finished.store(true, std::memory_order_release);
}

juce::Result Job::work()
{
    if (const auto result = backend->load(cancel); result.failed()) return result;
    loaded.store(true, std::memory_order_release);
    constexpr float analysing = 0.9f; // of a region's share; the decode takes the rest
    for (size_t i = 0; i < inputs.size() && !cancel.load(); ++i)
    {
        index.store(static_cast<int>(i));
        const auto report = [this, i](float part)
        { fraction.store((static_cast<float>(i) + juce::jlimit(0.0f, 1.0f, part)) / static_cast<float>(inputs.size())); };
        Audio audio;
        step.store(static_cast<int>(Stage::reading));
        if (const auto result = readRegion(inputs[i], cancel, audio.samples, wanted.drums ? &audio.drumSamples : nullptr); result.failed())
            return result;
        std::shared_ptr<Analysis> analysis;
        step.store(static_cast<int>(Stage::finding));
        const auto folder = cache.getChildFile(juce::Uuid().toString());
        if (const auto result = backend->analyse(audio, folder, cancel, [&](float part) { report(part * analysing); }, analysis);
            result.failed())
            return result;
        std::vector<Note> notes;
        step.store(static_cast<int>(wanted.detectInstruments ? Stage::detecting : Stage::cleaning));
        if (const auto result = backend->decode(*analysis, wanted, cancel, notes); result.failed()) return result;
        report(1.0f);
        auto result = analyse(std::move(notes), audio.samples, modelSampleRate, inputs[i].stretch);
        if (wanted.tempo.set) step.store(static_cast<int>(Stage::tempo));
        if (wanted.tempo.set) result.beats = beatsOf(audio.samples, result.notes, inputs[i].stretch, wanted.tempo.numerator);
        transcribed.push_back(std::move(result));
        kept.push_back(std::move(analysis));
        heard.push_back(std::move(audio.samples));
    }
    return juce::Result::ok();
}
}
