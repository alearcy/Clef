#pragma once
// D80: render, mixdown and stems. Three tone tracks (one through a bus) are rendered as the mix and as stems; the
// stems are pre-master, so with a neutral master the top-level stems sum to the mix. Mute is respected, solo is
// ignored, a muted source chosen explicitly still renders. Ranges, the tail, formats, normalisation, dither,
// presets, names and cancelling are checked on the files. Included after GluePlaybackChecks.h (residualDb) and the
// tone, import and part helpers it reuses.
#include "RenderExport.h"
#include "AudioRecordQueue.h"
#include "MonitorGainEffect.h"
#include "PcmQuantizationChecks.h"

namespace
{
namespace rx = composer::renderExport;

// F19: drives Tracktion's hosted software audio device synchronously from the render progress callback,
// so audible real-time renders run deterministically on both macOS and headless CI without hardware audio.
struct HostedRenderDriver
{
    composer::ProjectSession& session;
    te::HostedAudioDeviceInterface& io;
    juce::AudioBuffer<float> buffer;
    juce::MidiBuffer noMidi;
    float liveOutputPeak = 0.0f;
    int blocksPumped = 0;

    HostedRenderDriver(composer::ProjectSession& s, double sampleRate = 48000.0, int blockSize = 128, int outputChannels = 2)
        : session(s), io(te::Engine::getEngines()[0]->getDeviceManager().getHostedAudioDeviceInterface()), buffer(outputChannels, blockSize)
    {
        te::HostedAudioDeviceInterface::Parameters params;
        params.inputChannels = 0;
        params.outputChannels = outputChannels;
        params.sampleRate = sampleRate;
        params.blockSize = blockSize;
        io.initialise(params);
        io.prepareToPlay(params.sampleRate, params.blockSize);
        check(session.initialisePlayback().wasOk(), "F19 hosted audio device ready");
        juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    }

    void resetPeaks() { liveOutputPeak = 0.0f; blocksPumped = 0; }

    std::function<bool(const composer::ProjectSession::RenderProgress&)> progress(
        std::function<bool(const composer::ProjectSession::RenderProgress&)> extra = {}, int blocksPerTick = 64)
    {
        return [this, extra = std::move(extra), blocksPerTick](const composer::ProjectSession::RenderProgress& p) -> bool
        {
            if (extra && !extra(p)) return false;
            if (!p.preparing && !p.finishing && session.isPlaying())
            {
                for (int b = 0; b < blocksPerTick && session.isPlaying(); ++b)
                {
                    buffer.clear();
                    io.processBlock(buffer, noMidi);
                    liveOutputPeak = std::max(liveOutputPeak, buffer.getMagnitude(0, 0, buffer.getNumSamples()));
                    ++blocksPumped;
                }
            }
            return true;
        };
    }
};

juce::AudioBuffer<float> readAudio(const juce::File& file, double* rate = nullptr, int* bits = nullptr)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    check(reader != nullptr, ("D80 a readable file: " + file.getFileName()).toRawUTF8());
    juce::AudioBuffer<float> audio(static_cast<int>(reader->numChannels), static_cast<int>(reader->lengthInSamples));
    reader->read(&audio, 0, audio.getNumSamples(), 0, true, true);
    if (rate) *rate = reader->sampleRate;
    if (bits) *bits = static_cast<int>(reader->bitsPerSample);
    return audio;
}

juce::AudioBuffer<float> sumOf(const std::vector<juce::AudioBuffer<float>>& parts)
{
    juce::AudioBuffer<float> sum(2, parts.front().getNumSamples());
    sum.clear();
    for (const auto& p : parts)
        for (int c = 0; c < 2; ++c) sum.addFrom(c, 0, p, c, 0, std::min(p.getNumSamples(), sum.getNumSamples()));
    return sum;
}

const composer::ProjectSession::RenderFile* fileFor(const std::vector<composer::ProjectSession::RenderFile>& files, const juce::String& source,
                                                    const juce::String& range = {})
{
    for (const auto& f : files) if (f.source == source && (range.isEmpty() || f.range == range)) return &f;
    return nullptr;
}

void checkRenderModel()
{
    rx::Tokens tokens { "Night/Crossing", "1M1: Opening", "Violins I", 3, juce::Time(2026, 10, 19, 9, 5) };
    check(rx::expand("$project - $range - $source #$index $date $time", tokens) == "Night_Crossing - 1M1_ Opening - Violins I _3 2026-11-19 09-05",
          ("D80 pattern tokens and illegal characters: " + rx::expand("$project - $range - $source #$index $date $time", tokens)).toRawUTF8());
    check(rx::expand("   ", tokens) == "Render", "D80 an empty name falls back");
    rx::Settings s;
    s.sources = { "1001", "folder:abc" };
    s.range = rx::RangeKind::markers;
    s.format = rx::Format::flac;
    s.bitDepth = 16;
    s.normalise = rx::Normalise::lufs;
    s.lufsTarget = -16;
    s.pattern = "$source";
    check(rx::Settings::fromTree(s.toTree("P")) == s, "D80 settings round-trip");
    s.mp3Kbps = 192;
    check(rx::Settings::fromTree(s.toTree("P")).mp3Kbps == 192, "D80 an MP3 rate round-trips");
    auto odd = s.toTree("P");
    odd.setProperty("kbps", 200, nullptr);
    check(rx::Settings::fromTree(odd).mp3Kbps == 256, "D80 a stored rate between the choices takes the next one up");
    check(!rx::bitDepthAllowed(rx::Format::flac, 32) && rx::bitDepthAllowed(rx::Format::wav, 32), "D80 FLAC has no float");
    check(rx::ditherApplies(rx::Format::wav, 16) && !rx::ditherApplies(rx::Format::wav, 32) && !rx::ditherApplies(rx::Format::mp3, 16), "D80 dither rules");

    // Gains: per file each reaches the target; common keeps the balance, the mix the reference, under the ceiling.
    rx::Settings peak;
    peak.normalise = rx::Normalise::peak;
    peak.peakTarget = -1;
    peak.commonGain = false;
    const std::vector<rx::Measure> set { { -6, -5.5f, -20 }, { -12, -11.5f, -26 } };
    auto gains = rx::gainsFor(peak, set, -1);
    check(std::abs(gains[0] - 5) < 1.0e-6 && std::abs(gains[1] - 11) < 1.0e-6, "D80 peak per file");
    peak.commonGain = true;
    gains = rx::gainsFor(peak, set, -1);
    check(std::abs(gains[0] - 5) < 1.0e-6 && gains[1] == gains[0], "D80 peak common: the loudest reaches the target");
    rx::Settings lufs;
    lufs.normalise = rx::Normalise::lufs;
    lufs.lufsTarget = -23;
    lufs.ceiling = -1;
    gains = rx::gainsFor(lufs, set, 1);
    check(std::abs(gains[0] - 3) < 1.0e-6 && gains[1] == gains[0], "D80 LUFS common: the reference reaches the target");
    lufs.lufsTarget = -10;
    gains = rx::gainsFor(lufs, set, 1);
    check(std::abs(gains[0] - 4.5) < 1.0e-6, "D80 LUFS common: the true-peak ceiling holds the gain back");
    std::cout << "D80 render model PASS\n";
}

void checkDither(const juce::File& folder)
{
    // A silent float file: dither adds noise at 16 and 24 bits only, and only when asked.
    const auto silent = folder.getChildFile("silent.wav");
    {
        juce::AudioBuffer<float> audio(2, 4800);
        audio.clear();
        juce::WavAudioFormat format;
        std::unique_ptr<juce::OutputStream> stream(silent.createOutputStream().release());
        auto writer = format.createWriterFor(stream, juce::AudioFormatWriterOptions().withSampleRate(48000).withNumChannels(2)
            .withBitsPerSample(32).withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
        check(writer != nullptr && writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples()), "D80 silent file");
    }
    const auto loudest = [](const juce::AudioBuffer<float>& a) { return a.getMagnitude(0, a.getNumSamples()); };
    rx::Settings s;
    s.bitDepth = 16;
    s.dither = true;
    const auto out = folder.getChildFile("dither.wav");
    check(rx::finish(silent, out, s, 0, {}, 1).wasOk(), "D80 finish 16-bit with dither");
    int bits = 0;
    auto audio = readAudio(out, nullptr, &bits);
    check(bits == 16 && loudest(audio) > 0 && loudest(audio) <= 2.0f / 32768.0f + 1.0e-6f, "D80 TPDF dither of at most one step either way");
    s.dither = false;
    check(rx::finish(silent, out, s, 0, {}, 1).wasOk() && loudest(readAudio(out)) == 0, "D80 no dither when off");
    s.dither = true;
    s.bitDepth = 32;
    check(rx::finish(silent, out, s, 0, {}, 1).wasOk() && loudest(readAudio(out)) == 0, "D80 never dither float");
    std::cout << "D80 dither PASS\n";
}

void checkSafeReplacement(const juce::File& folder)
{
    const auto source = writeToneWave(folder.getChildFile("replacement.wav"), 48000, 0.25, 440, 0.25f);
    const auto target = folder.getChildFile("original.aif");
    rx::Settings s;
    s.format = rx::Format::aiff;
    check(rx::finish(source, target, s, 0, {}, 1).wasOk(), "F09 create AIFF 24");
    juce::MemoryBlock original;
    check(target.loadFileAsData(original) && original.getSize() > 0, "F09 existing audio");
    const auto unchanged = [&] {
        juce::MemoryBlock bytes;
        return target.loadFileAsData(bytes) && bytes == original;
    };
    const auto count = [&] { return folder.getNumberOfChildFiles(juce::File::findFilesAndDirectories); };
    const auto before = count();
    s.bitDepth = 32;
    check(!rx::bitDepthAllowed(s.format, 32) && rx::Settings::fromTree(s.toTree("LASTRENDER")).bitDepth == 24,
          "F09 legacy AIFF float settings select 24 bits");
    check(rx::finish(source, target, s, 0, {}, 1).failed() && unchanged() && count() == before,
          "F09 rejected AIFF float leaves the original intact");
    s.bitDepth = 16;
    const auto truncated = folder.getChildFile("truncated.wav");
    check(!rx::measure(truncated) && rx::finish(truncated, target, s, 0, {}, 1).failed() && unchanged(),
          "F09 missing intermediate fails safely");
    juce::MemoryBlock data;
    check(source.loadFileAsData(data) && data.getSize() > 8 && truncated.replaceWithData(data.getData(), data.getSize() - 8),
          "F09 truncate the last stereo float frame");
    check(!rx::measure(truncated) && rx::finish(truncated, target, s, 0, {}, 1).failed() && unchanged()
          && count() == before + 1, "F09 reject a short source read instead of padding it with silence");
    check(truncated.deleteFile(), "F09 remove the disposable truncated input");
    const std::atomic<bool> cancel { true };
    check(rx::finish(source, target, s, 0, {}, 1, &cancel).failed() && unchanged() && count() == before,
          "F09 cancelled encode preserves the original and removes the sibling");
    check(rx::finish(source, folder.getChildFile("absent.aif"), s, 0, {}, 1, &cancel).failed() && count() == before,
          "F09 cancelled first encode creates no output");
    int bits = 0;
    check(rx::finish(source, target, s, -6, {}, 1).wasOk() && !unchanged()
          && readAudio(target, nullptr, &bits).getNumSamples() == 12000 && bits == 16 && count() == before,
          "F09 a successful replacement publishes the finished audio");
    const auto blocked = folder.getChildFile("occupied.aif");
    check(blocked.createDirectory().wasOk() && blocked.getChildFile("keep").replaceWithText("original"), "F09 occupied destination");
    check(rx::finish(source, blocked, s, 0, {}, 1).failed() && blocked.getChildFile("keep").loadFileAsString() == "original"
          && count() == before + 1, "F09 a failed rename preserves the destination and cleans the temporary");
   #if JUCE_MAC
    const auto mp3 = folder.getChildFile("existing.mp3");
    s.format = rx::Format::mp3;
    const juce::File failingEncoder("/usr/bin/false");
    check(failingEncoder.existsAsFile() && mp3.replaceWithText("keep"), "F09 encoder failure fixture");
    check(rx::finish(source, mp3, s, 0, failingEncoder, 1).failed() && mp3.loadFileAsString() == "keep"
          && count() == before + 2, "F09 a failed LAME finalization preserves the old file");
   #endif
    std::cout << "F09 safe render replacement PASS\n";
}

// F11: MONO is an audition switch. A hard-left, a decorrelated and an opposite-polarity second each.
void checkMonoStaysOutOfDeliveries(const juce::File& folder)
{
    constexpr int rate = 48000;
    juce::AudioBuffer<float> source(2, rate * 3);
    for (int i = 0; i < source.getNumSamples(); ++i)
    {
        const auto tone = [i](double hertz) { return 0.4f * static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * hertz * i / rate)); };
        const int second = i / rate;
        source.setSample(0, i, tone(440));
        source.setSample(1, i, second == 0 ? 0.0f : second == 1 ? tone(660) : -tone(440));
    }
    const auto file = folder.getChildFile("stereo.wav");
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
    auto writer = juce::WavAudioFormat().createWriterFor(stream, juce::AudioFormatWriterOptions().withSampleRate(rate)
        .withNumChannels(2).withBitsPerSample(32).withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
    check(writer != nullptr && writer->writeFromAudioSampleBuffer(source, 0, source.getNumSamples()), "F11 write the stereo source");
    writer.reset();

    composer::ProjectSession session(folder.getChildFile("MonoSettings"));
    HostedRenderDriver driver(session, rate);
    check(session.addAudioTrack().wasOk(), "F11 an audio track");
    check(session.importAudio({ file }, session.selectedTrackIdentity(), 0).wasOk(), "F11 import");
    finishImport(session);
    rx::Settings s;
    s.mix = true;
    s.tailSeconds = 0;
    s.sampleRate = rate;
    s.bitDepth = 32;
    s.folder = folder.getChildFile("Mono").getFullPathName();
    const auto mix = [&](const juce::String& name, bool mono, bool realTime) {
        check(session.setMasterMono(mono).wasOk(), "F11 switch MONO");
        s.pattern = name;
        s.realTime = realTime;
        composer::ProjectSession::RenderOutcome outcome;
        const auto result = session.render(s, session.renderPlan(s), {}, realTime ? driver.progress() : std::function<bool(const composer::ProjectSession::RenderProgress&)>{}, outcome);
        check(result.wasOk() && outcome.files.size() == 1 && session.masterMono() == mono,
              ("F11 render, leaving MONO as it was (rt=" + juce::String(realTime ? 1 : 0) + " files=" + juce::String(static_cast<int>(outcome.files.size()))
               + " mono=" + juce::String(session.masterMono() ? 1 : 0) + "): " + result.getErrorMessage()).toRawUTF8());
        return readAudio(outcome.files[0].file);
    };
    const auto stereo = mix("stereo", false, false);
    const auto length = stereo.getNumSamples();
    check(stereo.getNumChannels() == 2 && residualDb(stereo, source, 0, std::min(length, source.getNumSamples())) < -90,
          "F11 the delivery is the stereo source");
    for (const bool realTime : { false, true })
    {
        const auto folded = mix(realTime ? "mono rt" : "mono", true, realTime);
        check(folded.getNumChannels() == 2 && folded.getNumSamples() == length && residualDb(folded, stereo, 0, length) < -90,
              "F11 MONO leaves the delivery stereo");
    }
    std::cout << "F11 MONO monitoring PASS\n";
}
}

// F12: a voice is 0.1 while held or pedalled and dies away after release, so a later attack or a lost release shows.
struct TailInstrument : composer::HeldNoteInstrument
{
    void prepareToPlay(double rate, int) override { decay = static_cast<float>(std::exp(-1.0 / (0.1 * rate))); }
    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
    {
        auto next = midi.begin();
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            for (; next != midi.end() && (*next).samplePosition <= i; ++next)
            {
                const auto m = (*next).getMessage();
                const auto note = static_cast<size_t>(juce::jmax(0, m.getNoteNumber()));
                if (m.isNoteOn()) { held[note] = true; sounding[note] = true; }
                else if (m.isNoteOff()) held[note] = false;
                else if (m.isController() && m.getControllerNumber() == 64) pedal = m.getControllerValue() >= 64;
                for (size_t n = 0; n < 128; ++n)
                    if (sounding[n] && !held[n] && !pedal) { sounding[n] = false; released += 0.1f; }
            }
            const auto value = 0.1f * static_cast<float>(sounding.count()) + released;
            released *= decay;
            for (int c = 0; c < audio.getNumChannels(); ++c) audio.setSample(c, i, value);
        }
    }
    std::bitset<128> held, sounding;
    bool pedal = false;
    float released = 0, decay = 0;
};

void checkIsolatedTail(const juce::File& folder, double rate, bool compensated)
{
    static constexpr int busDelay = 2000; // reported (compensated) or not (an echo the tail keeps)
    const auto label = juce::String(static_cast<int>(rate)) + (compensated ? " PDC " : " delay ");
    composer::ProjectSession session(folder.getChildFile("Tail" + label.removeCharacters(" ")));
    auto& engine = *te::Engine::getEngines()[0];
    auto& edit = *engine.getActiveEdits().getEdits()[0];
    engine.getPluginManager().createPluginInstance = [compensated](const juce::PluginDescription& d, double, int, juce::String&)
        -> std::unique_ptr<juce::AudioPluginInstance>
    {
        if (d.isInstrument) return std::make_unique<TailInstrument>();
        auto effect = std::make_unique<LatencyTestEffect>(busDelay);
        if (!compensated) effect->setLatencySamples(0);
        return effect;
    };
    juce::PluginDescription synth, effect;
    TailInstrument().fillInPluginDescription(synth);
    LatencyTestEffect(busDelay).fillInPluginDescription(effect);

    const auto midiTrack = session.trackIdentity(0);
    check(session.loadInstrument(synth).wasOk(), "F12 instrument");
    edit.tempoSequence.insertTempo(te::BeatPosition::fromBeats(1.0), 97.0, 0.0f);
    const double endBeat = 2.4691; // off every block and beat boundary
    auto* track = te::getAudioTracks(edit)[0];
    auto* clip = dynamic_cast<te::MidiClip*>(track->getClips()[0]);
    check(clip != nullptr, "F12 the first part");
    const auto beat = [](double b) { return te::BeatPosition::fromBeats(b); };
    const auto length = [](double b) { return te::BeatDuration::fromBeats(b); };
    auto& notes = clip->getSequence();
    notes.addNote(60, beat(0), length(8), 100, 0, nullptr);
    notes.addControllerEvent(beat(0.5), 64, 127 << 7, nullptr);
    notes.addNote(62, beat(1), length(0.5), 100, 0, nullptr); // released, held by the pedal
    notes.addNote(64, beat(endBeat), length(1), 100, 0, nullptr); // at the boundary
    notes.addNote(65, beat(endBeat + 0.25), length(1), 100, 0, nullptr);

    check(session.addAudioTrack().wasOk(), "F12 audio track");
    const auto audioTrack = session.selectedTrackIdentity();
    const auto tone = writeToneWave(folder.getChildFile("tail-tone.wav"), rate, 3.0, 440, 0.25f);
    check(session.importAudio({ tone }, audioTrack, 0).wasOk(), "F12 a crossing clip");
    finishImport(session);
    check(session.routeToNewBus({ midiTrack }).wasOk(), "F12 the instrument feeds a bus");
    juce::String bus, audioId;
    for (const auto& s : session.renderSources())
    {
        if (s.kind == composer::ProjectSession::RenderSource::Kind::bus) bus = s.id;
        if (s.name == session.trackName(audioTrack)) audioId = s.id;
    }
    for (auto* t : te::getAudioTracks(edit))
        if (t->itemID.toString() == bus) check(session.loadEffect(effect, t->state).wasOk(), "F12 delay on the bus");
    check(bus.isNotEmpty() && audioId.isNotEmpty(), "F12 sources");
    check(session.setLocators(composer::locator::Kind::loop, composer::locator::Range { 0.0, endBeat }).wasOk(), "F12 the range");

    rx::Settings s;
    s.mix = true;
    s.sources = { audioId, bus };
    s.range = rx::RangeKind::loop;
    s.tailSeconds = 1.0;
    s.sampleRate = rate;
    s.realTime = !compensated && rate == 48000; // one live pass; the others are offline
    s.bitDepth = 32;
    s.folder = folder.getChildFile("TailRenders " + label).getFullPathName();
    std::optional<HostedRenderDriver> driver;
    if (s.realTime) driver.emplace(session, rate);
    // F19: a MIDI device change found during the live pass waits for its end; applying it stops the playhead.
    auto& storage = engine.getPropertyStorage();
    const auto midiDefault = storage.getProperty(te::SettingID::defaultMidiInDevice);
    if (s.realTime)
    {
        storage.setProperty(te::SettingID::defaultMidiInDevice, "F19 changed");
        engine.getDeviceManager().rescanMidiDeviceList();
    }
    composer::ProjectSession::RenderOutcome outcome;
    const auto result = session.render(s, session.renderPlan(s), {}, s.realTime ? driver->progress() : std::function<bool(const composer::ProjectSession::RenderProgress&)>{}, outcome);
    if (s.realTime)
    {
        // The scan replaces an unknown default with a device that exists.
        const auto stored = [&] { return storage.getProperty(te::SettingID::defaultMidiInDevice).toString(); };
        const auto afterRender = stored();
        juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
        const auto afterScan = stored();
        storage.setProperty(te::SettingID::defaultMidiInDevice, midiDefault);
        check(result.failed() || afterRender == "F19 changed", "F19 no MIDI device scan during the live pass");
        check(result.failed() || afterScan != "F19 changed", "F19 the MIDI device scan runs after the render");
    }
    check(result.wasOk() && outcome.files.size() == 3, ("F12 render: " + result.getErrorMessage()).toRawUTF8());
    const auto range = session.renderRanges(rx::RangeKind::loop)[0];
    const auto boundary = static_cast<int>(std::llround(range.end * rate));
    const auto total = static_cast<int>(std::llround((range.end + 1.0) * rate));
    const auto audio = readAudio(fileFor(outcome.files, session.trackName(audioTrack))->file);
    juce::String busName;
    for (const auto& source : session.renderSources()) if (source.id == bus) busName = source.name;
    const auto wet = readAudio(fileFor(outcome.files, busName)->file);
    const auto mix = readAudio(fileFor(outcome.files, "Mix")->file);
    check(std::abs(mix.getNumSamples() - total) <= 1 && audio.getNumSamples() == mix.getNumSamples() && wet.getNumSamples() == mix.getNumSamples(),
          ("F12 aligned lengths " + label).toRawUTF8());
    check(audio.getMagnitude(boundary - 200, 200) > 0.2f && audio.getMagnitude(boundary + 1, audio.getNumSamples() - boundary - 1) < 1.0e-5f,
          ("F12 the crossing clip stops at the boundary " + label + juce::String(audio.getMagnitude(boundary + 1, audio.getNumSamples() - boundary - 1))).toRawUTF8());
    const int release = boundary + (compensated ? 0 : busDelay);
    const auto* x = wet.getReadPointer(0);
    check(std::abs(x[release - 100] - 0.2f) < 0.005f, ("F12 held and pedalled notes reach the boundary " + label + juce::String(x[release - 100])).toRawUTF8());
    int rise = -1;
    for (int i = release + 2; i < wet.getNumSamples() && rise < 0; ++i) if (x[i] > x[i - 1] + 1.0e-5f) rise = i;
    check(rise < 0, ("F12 nothing new is struck after the boundary " + label + "rise at " + juce::String(rise - release)).toRawUTF8());
    check(x[release + static_cast<int>(rate * 0.1)] > 0.05f && x[release + static_cast<int>(rate * 0.1)] < 0.1f,
          ("F12 the release decays into the tail " + label + juce::String(x[release + static_cast<int>(rate * 0.1)])
           + " at release=" + juce::String(release) + " boundary=" + juce::String(boundary)
           + " x[release]=" + juce::String(x[release]) + " x[release+10]=" + juce::String(x[release + 10])).toRawUTF8());
    // Past the render's first samples, where a mix and a stem ramp in differently.
    check(residualDb(mix, sumOf({ audio, wet }), 64, mix.getNumSamples()) < -90, ("F12 the mix has the same boundary " + label).toRawUTF8());
    std::cout << "F12 isolated tail PASS " << label << "\n";
}

// F19: audible real-time render through the live playback graph.
void checkAudibleRealTimeRender(const juce::File& folder)
{
    const double rate = 48000.0;
    composer::ProjectSession session(folder.getChildFile("F19Settings"));
    auto& engine = *te::Engine::getEngines()[0];
    engine.getPluginManager().createPluginInstance = [](const juce::PluginDescription&, double, int, juce::String&)
        -> std::unique_ptr<juce::AudioPluginInstance>
    {
        return std::make_unique<composer::MonitorGainEffect>();
    };
    HostedRenderDriver driver(session, rate, 128, 2);

    const auto addTone = [&](const juce::String& name, double hertz, float level) {
        check(session.addAudioTrack().wasOk(), "F19 add track");
        const auto track = session.selectedTrackIdentity();
        check(session.importAudio({ writeToneWave(folder.getChildFile("f19-" + name + ".wav"), rate, 1.0, hertz, level) }, track, 0).wasOk(), "F19 import tone");
        finishImport(session);
        return track;
    };
    const auto a = addTone("A", 440, 0.15f), b = addTone("B", 660, 0.10f), c = addTone("C", 880, 0.08f);
    check(session.routeToNewBus({ c }).wasOk(), "F19 route C to bus");
    check(session.createFolder("Strings", { a, b }).wasOk(), "F19 create visual folder");

    juce::String idA, idB, idC, idBus, idFolder, nameBus;
    for (const auto& s : session.renderSources())
    {
        if (s.name == session.trackName(a)) idA = s.id;
        else if (s.name == session.trackName(b)) idB = s.id;
        else if (s.name == session.trackName(c)) idC = s.id;
        else if (s.kind == composer::ProjectSession::RenderSource::Kind::bus) { idBus = s.id; nameBus = s.name; }
        else if (s.kind == composer::ProjectSession::RenderSource::Kind::folder) idFolder = s.id;
    }
    check(idA.isNotEmpty() && idB.isNotEmpty() && idC.isNotEmpty() && idBus.isNotEmpty() && idFolder.isNotEmpty(), "F19 all sources found");

    const auto outDir = folder.getChildFile("F19Renders");
    rx::Settings offline;
    offline.mix = true;
    offline.sources = { idA, idB, idC, idBus, idFolder };
    offline.range = rx::RangeKind::project;
    offline.tailSeconds = 0.25;
    offline.sampleRate = rate;
    offline.bitDepth = 32;
    offline.folder = outDir.getFullPathName();
    offline.pattern = "off-$source";

    composer::ProjectSession::RenderOutcome offOut, rtOut;
    check(session.render(offline, session.renderPlan(offline), {}, {}, offOut).wasOk() && offOut.files.size() == 6, "F19 offline baseline");

    // 1. Single-pass live capture of Mix + track stems + bus + visual folder matches offline within -90 dBFS.
    auto rt = offline;
    rt.realTime = true;
    rt.pattern = "rt-$source";
    driver.resetPeaks();
    const auto rtRes = session.render(rt, session.renderPlan(rt), {}, driver.progress(), rtOut);
    check(rtRes.wasOk() && rtOut.files.size() == 6, ("F19 live single-pass render: " + rtRes.getErrorMessage()).toRawUTF8());
    const float dryLivePeak = driver.liveOutputPeak;
    check(dryLivePeak > 0.1f, "F19 live output is audible during real-time render");
    for (const auto& offFile : offOut.files)
    {
        const auto* rtFile = fileFor(rtOut.files, offFile.source);
        check(rtFile != nullptr, ("F19 missing rt file for " + offFile.source).toRawUTF8());
        const auto aOff = readAudio(offFile.file), aRt = readAudio(rtFile->file);
        check(aOff.getNumSamples() == aRt.getNumSamples(), ("F19 aligned length for " + offFile.source).toRawUTF8());
        check(residualDb(aRt, aOff, 0, aOff.getNumSamples()) < -90.0, ("F19 parity within -90 dBFS for " + offFile.source).toRawUTF8());
    }

    // 2. Monitor FX stays active on live audible output but is excluded from exported files.
    auto& fx = session.monitorFx();
    fx.refreshDevice();
    const auto pairs = fx.pairs();
    check(!pairs.empty() && pairs[0].available, "F19 Monitor FX pair available");
    juce::PluginDescription monitorDesc;
    composer::MonitorGainEffect().fillInPluginDescription(monitorDesc);
    check(fx.addPlugin(pairs[0], monitorDesc).wasOk(), "F19 add x4 Monitor FX");
    fx.setEnabled(true);
    auto rtMon = rt;
    rtMon.sources = { idA };
    rtMon.pattern = "mon-$source";
    driver.resetPeaks();
    composer::ProjectSession::RenderOutcome monOut;
    check(session.render(rtMon, session.renderPlan(rtMon), {}, driver.progress(), monOut).wasOk() && monOut.files.size() == 2, "F19 render with Monitor FX");
    check(driver.liveOutputPeak > dryLivePeak * 3.0f, "F19 Monitor FX is active on live monitoring output");
    const auto offMix = readAudio(fileFor(offOut.files, "Mix")->file);
    const auto monMix = readAudio(fileFor(monOut.files, "Mix")->file);
    check(residualDb(monMix, offMix, 0, offMix.getNumSamples()) < -90.0, "F19 Monitor FX is absent from exported mix");
    fx.setEnabled(false);

    // 3. Explicitly chosen muted stem is captured in isolation without leaking into the mix.
    check(session.setTrackState({ b }, false, true).wasOk() && session.trackMuted(b), "F19 mute B");
    auto mutedOff = offline;
    mutedOff.sources = { idA, idB };
    mutedOff.pattern = "moff-$source";
    composer::ProjectSession::RenderOutcome mOffOut, mRtOut;
    check(session.render(mutedOff, session.renderPlan(mutedOff), {}, {}, mOffOut).wasOk(), "F19 offline muted baseline");
    auto mutedRt = mutedOff;
    mutedRt.realTime = true;
    mutedRt.pattern = "mrt-$source";
    driver.resetPeaks();
    check(session.render(mutedRt, session.renderPlan(mutedRt), {}, driver.progress(), mRtOut).wasOk() && mRtOut.files.size() == 3, "F19 live muted render");
    check(session.trackMuted(b), "F19 B stays muted after render");
    for (const auto& f : mOffOut.files)
    {
        const auto aOff = readAudio(f.file), aRt = readAudio(fileFor(mRtOut.files, f.source)->file);
        check(residualDb(aRt, aOff, 0, aOff.getNumSamples()) < -90.0, ("F19 muted parity for " + f.source).toRawUTF8());
    }
    check(session.setTrackState({ b }, false, false).wasOk(), "F19 unmute B");

    // 4. Different output sample rate (44100 Hz and 96000 Hz from 48000 Hz live capture).
    const auto projRange = session.renderRanges(rx::RangeKind::project)[0];
    const double projSeconds = projRange.end - projRange.start;
    for (const double targetRate : { 44100.0, 96000.0 })
    {
        auto rs = rt;
        rs.sources = {};
        rs.tailSeconds = 0.0;
        rs.sampleRate = targetRate;
        rs.pattern = "rs-" + juce::String(juce::roundToInt(targetRate));
        driver.resetPeaks();
        composer::ProjectSession::RenderOutcome rsOut;
        const auto res = session.render(rs, session.renderPlan(rs), {}, driver.progress(), rsOut);
        check(res.wasOk() && rsOut.files.size() == 1, ("F19 resampled live render: " + res.getErrorMessage()).toRawUTF8());
        double gotRate = 0;
        const auto got = readAudio(rsOut.files[0].file, &gotRate);
        check(std::abs(gotRate - targetRate) < 1.0 && std::abs(got.getNumSamples() - std::llround(projSeconds * targetRate)) <= 2
              && got.getMagnitude(0, got.getNumSamples()) > 0.1f, "F19 resampled header, length and signal");
    }

    // 5. Simulated capture queue overflow aborts with explicit error and leaves existing target intact (F09).
    auto ov = rt;
    ov.sources = {};
    ov.tailSeconds = 8.0; // exceeds the 6 s default capture pool when the writer is stalled
    ov.pattern = "overflow-target";
    const auto ovPlan = session.renderPlan(ov);
    check(ovPlan.size() == 1, "F19 overflow plan");
    ovPlan[0].file.getParentDirectory().createDirectory();
    const juce::String sentinel = "F09-ORIGINAL-SENTINEL";
    check(ovPlan[0].file.replaceWithText(sentinel), "F19 write sentinel");
    composer::ProjectSession::RenderOutcome ovOut;
    bool stalled = false;
    const auto ovRes = session.render(ov, ovPlan, {}, driver.progress([&](const auto& p) {
        if (!p.preparing && !p.finishing && session.isPlaying() && !stalled)
        {
            stalled = true;
            composer::recording::Queue::instance().stallWriter.store(true, std::memory_order_release);
        }
        return true;
    }, 512), ovOut);
    composer::recording::Queue::instance().stallWriter.store(false, std::memory_order_release);
    check(ovRes.failed() && ovRes.getErrorMessage().containsIgnoreCase("overflow"),
          ("F19 overflow error reported: " + ovRes.getErrorMessage()).toRawUTF8());
    check(ovPlan[0].file.loadFileAsString() == sentinel, "F19 overflow leaves existing target file untouched");

    // 5b. Simulated audio device change mid-pass aborts with explicit error and leaves existing target intact (F09).
    auto dc = rt;
    dc.sources = {};
    dc.pattern = "device-change-target";
    const auto dcPlan = session.renderPlan(dc);
    check(dcPlan.size() == 1 && dcPlan[0].file.replaceWithText(sentinel), "F19 device change sentinel");
    composer::ProjectSession::RenderOutcome dcOut;
    bool changedDevice = false;
    const auto dcRes = session.render(dc, dcPlan, {}, driver.progress([&](const auto& p) {
        if (!p.preparing && !p.finishing && session.isPlaying() && !changedDevice)
        {
            changedDevice = true;
            composer::recording::Queue::instance().raise(composer::recording::Stop::deviceChanged);
        }
        return true;
    }, 8), dcOut);
    check(dcRes.failed() && dcRes.getErrorMessage().containsIgnoreCase("device"),
          ("F19 device change error reported: " + dcRes.getErrorMessage()).toRawUTF8());
    check(dcPlan[0].file.loadFileAsString() == sentinel, "F19 device change leaves existing target file untouched");

    // 6. Cancel stops playback, cleans up partial files and preserves clean flag + playhead.
    const auto savedDoc = folder.getChildFile("F19Clean.composer");
    check(session.save(savedDoc).wasOk() && !session.isModified(), "F19 save clean doc");
    check(session.seek(1.5).wasOk(), "F19 move playhead");
    auto cancelSettings = rt;
    cancelSettings.sources = {};
    cancelSettings.pattern = "cancelled-rt";
    int ticks = 0;
    composer::ProjectSession::RenderOutcome cancelOut;
    const auto cancelPlan = session.renderPlan(cancelSettings);
    const auto cancelRes = session.render(cancelSettings, cancelPlan, {}, driver.progress([&](const auto& p) {
        return p.preparing || ++ticks < 2;
    }, 8), cancelOut);
    check(cancelRes.failed() && cancelRes.getErrorMessage().containsIgnoreCase("cancel"), "F19 cancel fails cleanly");
    check(!session.isPlaying() && !cancelPlan[0].file.exists() && !session.isModified()
          && std::abs(session.positionInBeats() - 1.5) < 1.0e-3, "F19 cancel stops transport, removes partials and restores state");

    std::cout << "F19 audible real-time render PASS\n";
}

void checkRenderPlayback()
{
    checkRenderModel();
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("D80Render-" + juce::Uuid().toString());
    folder.createDirectory();
    checkDither(folder);
    f16::checkPcmQuantization(folder);
    checkSafeReplacement(folder);
    checkMonoStaysOutOfDeliveries(folder);
    for (const double r : { 44100.0, 48000.0, 96000.0 })
        for (const bool compensated : { true, false })
            checkIsolatedTail(folder, r, compensated);
    checkAudibleRealTimeRender(folder);
    const double rate = 48000;
    composer::ProjectSession session(folder.getChildFile("Settings"));
    const auto addTone = [&](const juce::String& name, double hertz, float level) {
        check(session.addAudioTrack().wasOk(), "D80 an audio track");
        const auto track = session.selectedTrackIdentity();
        check(session.importAudio({ writeToneWave(folder.getChildFile(name + ".wav"), rate, 3.0, hertz, level) }, track, 0).wasOk(), "D80 import a tone");
        finishImport(session);
        return track;
    };
    const auto a = addTone("A", 440, 0.2f), b = addTone("B", 660, 0.15f), c = addTone("C", 880, 0.1f);
    check(session.routeToNewBus({ c }).wasOk(), "D80 C feeds a bus");
    juce::String bus;
    for (const auto& s : session.renderSources()) if (s.kind == composer::ProjectSession::RenderSource::Kind::bus) bus = s.id;
    check(bus.isNotEmpty(), "D80 the bus is a source");
    const auto idOf = [&](const juce::ValueTree& t) { for (const auto& s : session.renderSources()) if (s.name == session.trackName(t)) return s.id; return juce::String(); };
    const auto idA = idOf(a), idB = idOf(b), idC = idOf(c);
    check(idA.isNotEmpty() && idB.isNotEmpty() && idC.isNotEmpty(), "D80 every track is a source");
    for (const auto& s : session.renderSources()) check(s.name != composer::ProjectSession::masterTrackName, "D80 the master is the mix, not a source");

    const auto out = folder.getChildFile("Renders");
    rx::Settings settings;
    settings.mix = true;
    settings.sources = { idA, idB, idC, bus };
    settings.range = rx::RangeKind::project;
    settings.tailSeconds = 0.5;
    settings.sampleRate = rate;
    settings.bitDepth = 32;
    settings.folder = out.getFullPathName();
    settings.pattern = "$range - $source";
    const auto run = [&](const rx::Settings& s, composer::ProjectSession::RenderOutcome& outcome) {
        return session.render(s, session.renderPlan(s), rx::lameExecutable({}), {}, outcome);
    };
    // Tracktion's own master volume stage (not a composer control) is held at 0 dB: the stems sum to the mix as it plays.
    check(std::abs(te::Engine::getEngines()[0]->getActiveEdits().getEdits()[0]->getMasterVolumePlugin()->getVolumeDb()) < 1.0e-4f,
          "D80 Tracktion's master volume stage is at 0 dB");
    // The routes are stored by position: channels inserted before the render (the bus) must not move them.
    const auto routes = [] {
        juce::StringArray list;
        for (auto* t : te::getAudioTracks(*te::Engine::getEngines()[0]->getActiveEdits().getEdits()[0]))
            list.add(t->getName() + ">" + (t->getOutput().getDestinationTrack() ? t->getOutput().getDestinationTrack()->getName() : t->getOutput().getOutputName()));
        return list;
    };
    const auto routesBefore = routes();
    const bool cleanBefore = !session.isModified();
    const auto undoBefore = session.undoDescription();
    check(session.canUndo() && undoBefore.isNotEmpty(), "D80 the fixture has an undo step");
    composer::ProjectSession::RenderOutcome outcome;
    auto result = run(settings, outcome);
    check(session.canUndo() && session.undoDescription() == undoBefore && !session.canRedo(),
          ("D80 a render keeps the undo history: " + session.undoDescription()).toRawUTF8());
    check(result.wasOk(), ("D80 render the mix and four stems: " + result.getErrorMessage()).toRawUTF8());
    check(routes() == routesBefore, ("D80 every route is as before the render: " + routes().joinIntoString(", ")).toRawUTF8());
    check(outcome.files.size() == 5, "D80 five files");
    check(session.isModified() == !cleanBefore, "D80 a render leaves the document's modified state");
    const auto project = session.renderRanges(rx::RangeKind::project);
    check(project.size() == 1, "D80 the project range");
    const auto expected = static_cast<int>(std::llround((project[0].end - project[0].start + 0.5) * rate));
    std::map<juce::String, juce::AudioBuffer<float>> audio;
    for (const auto& f : outcome.files)
    {
        double fileRate = 0;
        audio[f.source] = readAudio(f.file, &fileRate);
        check(fileRate == rate && audio[f.source].getNumChannels() == 2, "D80 stereo at the chosen rate");
        check(std::abs(audio[f.source].getNumSamples() - expected) <= 1,
              ("D80 every file is the range plus the tail: " + juce::String(audio[f.source].getNumSamples()) + " vs " + juce::String(expected)).toRawUTF8());
    }
    const auto& mix = audio["Mix"];
    const auto nameA = session.trackName(a), nameB = session.trackName(b), nameC = session.trackName(c);
    const auto busName = fileFor(outcome.files, "Mix") ? [&] { for (const auto& s : session.renderSources()) if (s.id == bus) return s.name; return juce::String(); }() : juce::String();
    const auto total = mix.getNumSamples();
    const auto tone = [&](const juce::AudioBuffer<float>& x, double hz) {
        double re = 0, im = 0; const int n = std::min(x.getNumSamples(), static_cast<int>(rate * 2));
        for (int i = 0; i < n; ++i) { const auto ph = juce::MathConstants<double>::twoPi * hz * i / rate; re += x.getSample(0, i) * std::cos(ph); im += x.getSample(0, i) * std::sin(ph); }
        return juce::String(2.0 * std::sqrt(re * re + im * im) / n, 3);
    };
    const auto mag = [&](const juce::String& n) { return "[" + tone(audio[n], 440) + "/" + tone(audio[n], 660) + "/" + tone(audio[n], 880) + "]"; };
    check(residualDb(mix, sumOf({ audio[nameA], audio[nameB], audio[busName] }), 0, total) < -90,
          ("D80 the top-level stems sum to the mix (tones at 440/660/880 Hz): mix " + mag("Mix") + " A " + mag(nameA) + " B " + mag(nameB)
           + " bus " + mag(busName) + " C " + mag(nameC)).toRawUTF8());
    check(residualDb(audio[busName], audio[nameC], 0, total) < -90, "D80 the track stem through a bus is its channel alone");
    check(audio[nameA].getMagnitude(0, 0, total) > 0.19f && audio[nameA].getMagnitude(0, 0, total) < 0.21f, "D80 a stem at its level");

    // Mute is respected in the mix, solo is ignored; a muted source chosen explicitly still renders.
    check(session.setTrackState({ b }, false, true).wasOk() && session.trackMuted(b), "D80 mute B");
    check(session.setTrackState({ a }, true, true).wasOk() && session.trackSoloed(a), "D80 solo A");
    auto muted = settings;
    muted.sources = { idB };
    result = run(muted, outcome);
    check(result.wasOk() && outcome.files.size() == 2, "D80 render with a mute and a solo");
    const auto mixMuted = readAudio(fileFor(outcome.files, "Mix")->file), stemB = readAudio(fileFor(outcome.files, nameB)->file);
    check(residualDb(mixMuted, sumOf({ audio[nameA], audio[busName] }), 0, total) < -90, "D80 the mix leaves the muted track out and ignores solo");
    check(residualDb(stemB, audio[nameB], 0, total) < -90, "D80 a muted track chosen explicitly renders as if unmuted");
    check(session.trackMuted(b) && session.trackSoloed(a), "D80 mute and solo are back after the render");
    check(session.setTrackState({ b }, false, false).wasOk() && session.setTrackState({ a }, true, false).wasOk(), "D80 unmute and unsolo");

    // Real time renders the same files as offline.
    HostedRenderDriver rtDriver(session, rate);
    auto realTime = settings;
    realTime.sources = { idA };
    realTime.realTime = true;
    realTime.pattern = "rt $source";
    result = session.render(realTime, session.renderPlan(realTime), rx::lameExecutable({}), rtDriver.progress(), outcome);
    check(result.wasOk() && outcome.files.size() == 2 && rtDriver.liveOutputPeak > 0.1f, "D80 real-time render is audible");
    check(residualDb(readAudio(fileFor(outcome.files, "Mix")->file), mix, 0, total) < -90, "D80 real time equals offline");

    // Ranges: the loop locators, the selection and one set per range marker.
    check(session.setLocators(composer::locator::Kind::loop, composer::locator::Range { 1.0, 3.0 }).wasOk(), "D80 loop locators");
    auto loop = settings;
    loop.range = rx::RangeKind::loop;
    loop.sources = {};
    loop.tailSeconds = 0;
    result = run(loop, outcome);
    const auto loopRange = session.renderRanges(rx::RangeKind::loop);
    check(result.wasOk() && outcome.files.size() == 1 && loopRange.size() == 1, ("D80 loop render: " + result.getErrorMessage() + " files " + juce::String(static_cast<int>(outcome.files.size())) + " ranges " + juce::String(static_cast<int>(loopRange.size()))).toRawUTF8());
    const auto loopAudio = readAudio(outcome.files[0].file);
    check(std::abs(loopAudio.getNumSamples() - std::llround((loopRange[0].end - loopRange[0].start) * rate)) <= 1, "D80 the loop's length, no tail");
    const auto offset = static_cast<int>(std::llround(loopRange[0].start * rate));
    double worst = 0;
    for (int i = 0; i < loopAudio.getNumSamples() - 1; ++i) worst = std::max(worst, static_cast<double>(std::abs(loopAudio.getSample(0, i) - mix.getSample(0, offset + i))));
    check(worst < 1.0e-5, "D80 the loop file starts at the loop start");
    check(session.selectParts({ onlyAudioPart(session, 0), onlyAudioPart(session, 1) }), "D80 select two parts");
    const auto selection = session.renderRanges(rx::RangeKind::selection);
    check(selection.size() == 1 && std::abs(selection[0].start) < 1.0e-6 && std::abs(selection[0].end - 3.0) < 1.0e-3,
          ("D80 the selection range spans the selected parts: " + juce::String(selection.size() ? selection[0].start : -1) + " " + juce::String(selection.size() ? selection[0].end : -1) + " vs " + juce::String(project[0].end)).toRawUTF8());
    check(session.renderRanges(rx::RangeKind::markers).empty(), "D80 no range markers yet");
    juce::String lane;
    check(session.addMarkerLane("Cues", &lane).wasOk() && session.addMarker(lane, 0, 2, true).wasOk() && session.addMarker(lane, 2, 4, true).wasOk()
          && session.addMarker(lane, 1, 1, false).wasOk(), "D80 two range markers and a point marker");
    auto cues = settings;
    cues.range = rx::RangeKind::markers;
    cues.sources = { idA };
    cues.pattern = "$range - $source";
    const auto cuePlan = session.renderPlan(cues);
    check(cuePlan.size() == 4 && cuePlan[0].range != cuePlan[2].range, "D80 one file set per range marker, point markers ignored");
    result = run(cues, outcome);
    check(result.wasOk() && outcome.files.size() == 4, "D80 marker render");

    // Formats, bit depths and rates (headers and lengths).
    auto format = settings;
    format.sources = {};
    format.tailSeconds = 0;
    format.range = rx::RangeKind::loop;
    for (const auto& [kind, bits, fileRate] : std::vector<std::tuple<rx::Format, int, double>> {
             { rx::Format::wav, 16, 44100 }, { rx::Format::wav, 24, 48000 }, { rx::Format::aiff, 24, 96000 }, { rx::Format::flac, 16, 48000 } })
    {
        format.format = kind;
        format.bitDepth = bits;
        format.sampleRate = fileRate;
        format.pattern = rx::formatName(kind) + " " + juce::String(bits) + " " + juce::String(fileRate);
        result = run(format, outcome);
        check(result.wasOk() && outcome.files.size() == 1, ("D80 render " + format.pattern).toRawUTF8());
        double readRate = 0;
        int readBits = 0;
        const auto file = readAudio(outcome.files[0].file, &readRate, &readBits);
        check(outcome.files[0].file.hasFileExtension(rx::extension(kind)) && readRate == fileRate && readBits == bits
              && std::abs(file.getNumSamples() - std::llround((loopRange[0].end - loopRange[0].start) * fileRate)) <= 2,
              ("D80 header and length of " + format.pattern).toRawUTF8());
    }
    if (rx::lameExecutable({}).existsAsFile())
    {
        format.format = rx::Format::mp3;
        format.pattern = "mp3";
        result = run(format, outcome);
        check(result.wasOk() && outcome.files.size() == 1 && outcome.files[0].file.getSize() > 1000, "D80 MP3 through LAME");
        const auto at320 = outcome.files[0].file.getSize();
        format.mp3Kbps = 128;
        format.pattern = "mp3 128";
        result = run(format, outcome);
        check(result.wasOk() && outcome.files.size() == 1 && outcome.files[0].file.getSize() < at320 * 0.6, "D80 MP3 at 128 kb/s is smaller than at 320");
        std::cout << "D80 MP3 PASS\n";
    }
    else std::cout << "D80 MP3 skipped: no LAME executable\n";

    // Normalisation: peak per file, LUFS with a common gain (the mix the reference), true peak.
    const auto measured = [](const juce::File& f) { return rx::measure(f).value(); };
    auto norm = settings;
    norm.sources = { idA, idB };
    norm.normalise = rx::Normalise::peak;
    norm.peakTarget = -3;
    norm.commonGain = false;
    norm.pattern = "peak $source";
    result = run(norm, outcome);
    check(result.wasOk() && outcome.files.size() == 3, "D80 peak render");
    for (const auto& f : outcome.files)
        check(std::abs(measured(f.file).samplePeakDb + 3) < 0.1, ("D80 peak per file at -3 dBFS: " + f.source).toRawUTF8());
    norm.normalise = rx::Normalise::lufs;
    norm.lufsTarget = -23;
    norm.ceiling = -1;
    norm.commonGain = true;
    norm.pattern = "lufs $source";
    result = run(norm, outcome);
    check(result.wasOk(), "D80 LUFS render");
    const auto mixLufs = measured(fileFor(outcome.files, "Mix")->file);
    check(std::abs(mixLufs.integratedLufs + 23) < 0.1, ("D80 the mix at -23 LUFS: " + juce::String(mixLufs.integratedLufs)).toRawUTF8());
    const auto aLufs = measured(fileFor(outcome.files, nameA)->file), bLufs = measured(fileFor(outcome.files, nameB)->file);
    check(std::abs((aLufs.integratedLufs - bLufs.integratedLufs) - 20.0f * std::log10(0.2f / 0.15f)) < 0.3, "D80 a common gain keeps the stems in balance");
    norm.commonGain = false;
    norm.pattern = "lufs each $source";
    result = run(norm, outcome);
    for (const auto& f : outcome.files)
        check(std::abs(measured(f.file).integratedLufs + 23) < 0.1, ("D80 LUFS per file: " + f.source).toRawUTF8());

    // Keep both and names that exist.
    const auto again = session.renderPlan(settings, true);
    check(again[0].file.getFileNameWithoutExtension().endsWith(" 2"), "D80 keep both adds a number");

    // Cancel: the partial file goes and nothing is finished.
    auto cancelled = settings;
    cancelled.pattern = "cancelled $source";
    int calls = 0;
    result = session.render(cancelled, session.renderPlan(cancelled), {}, [&](const auto& p) { return p.preparing || ++calls < 2; }, outcome);
    check(result.failed() && outcome.files.empty(), "D80 a cancelled render fails with nothing finished");
    for (const auto& f : session.renderPlan(cancelled)) check(!f.file.exists(), "D80 a cancelled render leaves no file");

    // Presets and the last settings round-trip through save and reopen.
    check(session.saveRenderPreset("Film stems", settings).wasOk() && session.saveRenderPreset("Film stems", norm).wasOk()
          && session.saveRenderPreset("Mix only", loop).wasOk(), "D80 save presets (the same name replaces)");
    session.setLastRenderSettings(cues);
    const auto document = folder.getChildFile("Render.composer");
    check(session.save(document).wasOk() && session.open(document).wasOk(), "D80 save and reopen");
    const auto presets = session.renderPresets();
    check(presets.size() == 2 && presets[0].first == "Film stems" && presets[0].second == norm && presets[1].second == loop, "D80 presets reopen");
    check(session.lastRenderSettings() && *session.lastRenderSettings() == cues, "D80 the last settings reopen");
    // A document saved with Tracktion's master stage at -3 dB (every one before D80) opens at 0 dB and clean.
    te::Engine::getEngines()[0]->getActiveEdits().getEdits()[0]->getMasterVolumePlugin()->setVolumeDb(-3.0f);
    check(session.save(document).wasOk() && session.open(document).wasOk(), "D80 reopen a -3 dB document");
    check(std::abs(te::Engine::getEngines()[0]->getActiveEdits().getEdits()[0]->getMasterVolumePlugin()->getVolumeDb()) < 1.0e-4f && !session.isModified(),
          "D80 an older document's master stage opens at 0 dB, the document clean");
    folder.deleteRecursively();
    std::cout << "D80 render PASS\n";
}
