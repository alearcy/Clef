#pragma once
// F18: invalid plugin output. Two tone tracks into a master with a stateful one-pole smoother (as any filter, reverb
// or limiter, it keeps a value between blocks). An insert on the first track replaces one block of its left channel
// with NaN, +inf, -inf, a huge finite value or a subnormal decay; offline and live graphs, block 512. Checked: every
// output sample is finite, the other track keeps playing through the faulty block, the mix returns to the
// reference after it, legitimate (finite) headroom passes untouched, the fault is counted once per faulty block
// with the insert's identity. Rendered files: NaN and infinity are counted by measure and delivered as silence.
// Denormal cost: the smoother on a subnormal tail with flush-to-zero on and off (timing printed, not judged).
// Included after InstrumentRecallPlaybackChecks.h (f17::play), FreezePlaybackChecks.h and the tone helpers.
#include "AudioGuard.h"

namespace
{
namespace f18
{
enum class Kind { none, nan, positiveInfinity, negativeInfinity, huge, subnormal };
std::atomic<Kind> kind { Kind::none };
std::atomic<int> atBlock { 20 }, blocks { 0 };

float injected(Kind k, int i)
{
    switch (k)
    {
        case Kind::nan: return std::numeric_limits<float>::quiet_NaN();
        case Kind::positiveInfinity: return std::numeric_limits<float>::infinity();
        case Kind::negativeInfinity: return -std::numeric_limits<float>::infinity();
        case Kind::huge: return 1.0e30f;
        case Kind::subnormal: return std::numeric_limits<float>::denorm_min() * static_cast<float>(1 << 20) * std::pow(0.999f, static_cast<float>(i));
        case Kind::none: break;
    }
    return 0.0f;
}

// The faulty insert: passes its input, except one block of the left channel.
struct Injector : composer::HeldNoteInstrument
{
    Injector() : HeldNoteInstrument(true) {}
    void fillInPluginDescription(juce::PluginDescription& d) const override
    {
        d.name = "F18 injector"; d.fileOrIdentifier = "/test/F18-injector.vst3"; d.uniqueId = 0xF18; d.deprecatedUid = 0xF18;
        d.pluginFormatName = "VST3"; d.isInstrument = false; d.numInputChannels = d.numOutputChannels = 2;
    }
    const juce::String getName() const override { return "F18 injector"; }
    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        if (f18::blocks++ != atBlock.load() || kind.load() == Kind::none) return;
        for (int i = 0; i < audio.getNumSamples(); ++i) audio.setSample(0, i, injected(kind.load(), i));
    }
};

// A stateful master stage: y += 0.5 (x - y), per channel.
struct Smoother : composer::HeldNoteInstrument
{
    Smoother() : HeldNoteInstrument(true) {}
    void fillInPluginDescription(juce::PluginDescription& d) const override
    {
        d.name = "F18 smoother"; d.fileOrIdentifier = "/test/F18-smoother.vst3"; d.uniqueId = 0xF19; d.deprecatedUid = 0xF19;
        d.pluginFormatName = "VST3"; d.isInstrument = false; d.numInputChannels = d.numOutputChannels = 2;
    }
    const juce::String getName() const override { return "F18 smoother"; }
    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        for (int c = 0; c < std::min(2, audio.getNumChannels()); ++c)
            for (int i = 0; i < audio.getNumSamples(); ++i)
            {
                state[c] += 0.5f * (audio.getSample(c, i) - state[c]);
                audio.setSample(c, i, state[c]);
            }
    }
    void reset() override { state[0] = state[1] = 0; }
    float state[2] {};
};

bool allFinite(const juce::AudioBuffer<float>& a)
{
    for (int c = 0; c < a.getNumChannels(); ++c)
        for (int i = 0; i < a.getNumSamples(); ++i)
            if (!std::isfinite(a.getSample(c, i))) return false;
    return true;
}

juce::String name(Kind k)
{
    const char* names[] { "none", "NaN", "+inf", "-inf", "1e30", "subnormal" };
    return names[static_cast<int>(k)];
}

void checkRenderedFiles(const juce::File& folder)
{
    // A float file with one NaN and one -inf per channel: counted, measured without them and delivered as silence.
    juce::AudioBuffer<float> audio(2, 4800);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < audio.getNumSamples(); ++i) audio.setSample(c, i, 0.25f * std::sin(0.05f * static_cast<float>(i)));
    for (int c = 0; c < 2; ++c) { audio.setSample(c, 100, std::numeric_limits<float>::quiet_NaN()); audio.setSample(c, 200, -std::numeric_limits<float>::infinity()); }
    const auto source = folder.getChildFile("f18-invalid.wav");
    {
        juce::WavAudioFormat format;
        std::unique_ptr<juce::OutputStream> stream(source.createOutputStream().release());
        auto writer = format.createWriterFor(stream, juce::AudioFormatWriterOptions().withSampleRate(48000).withNumChannels(2)
            .withBitsPerSample(32).withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
        check(writer != nullptr && writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples()), "F18 a float file with invalid samples");
    }
    const auto m = rx::measure(source);
    check(m && m->invalid == 4 && std::isfinite(m->integratedLufs) && m->samplePeakDb < 0, "F18 measure counts NaN and infinity and ignores them");
    for (const int bits : { 16, 32 })
    {
        rx::Settings s;
        s.bitDepth = bits;
        const auto out = folder.getChildFile("f18-out-" + juce::String(bits) + ".wav");
        check(rx::finish(source, out, s, 0, {}, 1).wasOk(), "F18 finish");
        const auto delivered = readAudio(out);
        check(allFinite(delivered) && delivered.getSample(0, 100) == 0 && delivered.getSample(1, 200) == 0
                  && std::abs(delivered.getSample(0, 101) - audio.getSample(0, 101)) < 1.0e-4f,
              ("F18 invalid samples delivered as silence, the rest unchanged, " + juce::String(bits) + " bits").toRawUTF8());
    }
    std::cout << "F18 rendered files PASS\n";
}

void checkDenormalCost()
{
    // The smoother fed a subnormal tail for many blocks, flush-to-zero on (as Tracktion's audio threads) and off.
    const auto run = [](bool flush)
    {
        std::unique_ptr<juce::ScopedNoDenormals> guard;
        if (flush) guard = std::make_unique<juce::ScopedNoDenormals>();
        Smoother smoother;
        juce::AudioBuffer<float> block(2, 512);
        juce::MidiBuffer midi;
        std::vector<double> times;
        for (int b = 0; b < 2000; ++b)
        {
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < 512; ++i) block.setSample(c, i, injected(Kind::subnormal, i));
            const auto start = juce::Time::getHighResolutionTicks();
            smoother.processBlock(block, midi);
            times.push_back(juce::Time::highResolutionTicksToSeconds(juce::Time::getHighResolutionTicks() - start) * 1.0e6);
        }
        std::sort(times.begin(), times.end());
        return std::pair(times[times.size() / 2], times[times.size() * 99 / 100]);
    };
    const auto off = run(false), on = run(true);
    std::cout << "F18 denormal cost, smoother 2x512 per block: denormals on median " << off.first << " us p99 " << off.second
              << "; flushed median " << on.first << " us p99 " << on.second << "\n";
}
}
}

void checkInvalidSamplesPlayback()
{
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("F18Invalid-" + juce::Uuid().toString());
    folder.createDirectory();
    f18::checkRenderedFiles(folder);
    f18::checkDenormalCost();
    composer::ProjectSession session(folder.getChildFile("Settings"));
    auto& engine = *te::Engine::getEngines()[0];
    const double rate = 48000;
    const int block = 512;
    engine.getPluginManager().createPluginInstance = [](const juce::PluginDescription& d, double, int, juce::String&)
        -> std::unique_ptr<juce::AudioPluginInstance>
    {
        if (d.name == "F18 injector") return std::make_unique<f18::Injector>();
        return std::make_unique<f18::Smoother>();
    };
    juce::PluginDescription injector, smoother;
    f18::Injector().fillInPluginDescription(injector);
    f18::Smoother().fillInPluginDescription(smoother);
    const auto tone = [&](const juce::String& name, double hertz)
    {
        check(session.addAudioTrack().wasOk(), "F18 an audio track");
        const auto track = session.selectedTrackIdentity();
        check(session.importAudio({ writeToneWave(folder.getChildFile(name + ".wav"), rate, 1.5, hertz, 0.2f) }, track, 0).wasOk(), "F18 a tone on it");
        finishImport(session);
        return track;
    };
    const auto first = tone("a", 440);
    tone("b", 330);
    check(session.loadEffect(injector, first).wasOk(), "F18 the faulty insert");
    check(session.loadEffect(smoother, session.masterTrackIdentity()).wasOk(), "F18 a stateful master stage");
    te::EditItemID injectorID;
    for (auto* track : te::getAudioTracks(freezeEdit()))
        for (auto* plugin : track->pluginList)
            if (plugin->getName() == "F18 injector") injectorID = plugin->itemID;
    check(injectorID.isValid(), "F18 the insert's identity");

    const double seconds = 1.2;
    const int faulty = f18::atBlock.load() * block;
    for (const bool live : { false, true })
    {
        const auto label = juce::String(live ? " live" : " offline");
        const auto run = [&](f18::Kind k)
        {
            f18::kind = k;
            f18::blocks = 0;
            return live ? f17::play(freezeEdit(), rate, block, seconds, [](int64_t) {}) : renderBuffer(freezeEdit(), rate, block, seconds);
        };
        const auto reference = run(f18::Kind::none);
        check(reference.getMagnitude(0, faulty, block) > 0.2f, ("F18 the reference plays" + label).toRawUTF8());
        for (const auto k : { f18::Kind::nan, f18::Kind::positiveInfinity, f18::Kind::negativeInfinity, f18::Kind::huge, f18::Kind::subnormal })
        {
            const auto what = f18::name(k) + label;
            const auto faultsBefore = composer::audioGuard::faultCount.load();
            const auto out = run(k);
            const bool invalid = k == f18::Kind::nan || k == f18::Kind::positiveInfinity || k == f18::Kind::negativeInfinity;
            check(f18::allFinite(out), ("F18 every output sample is finite: " + what).toRawUTF8());
            check(out.getMagnitude(1, faulty, block) > 0.1f, ("F18 the healthy channel and track play through the faulty block: " + what).toRawUTF8());
            if (invalid)
                check(out.getMagnitude(0, faulty, block) > 0.1f, ("F18 the other track plays on the faulty side: " + what).toRawUTF8());
            if (k == f18::Kind::huge)
                check(out.getMagnitude(0, faulty, block) > 1.0e29f, ("F18 finite headroom passes untouched: " + what).toRawUTF8());
            const auto after = faulty + 3 * block;
            const auto db = residualDb(reference, out, after, out.getNumSamples());
            check(db < -90.0, ("F18 the mix returns to the reference after the faulty block: " + what + " " + juce::String(db, 1) + " dB").toRawUTF8());
            const auto counted = composer::audioGuard::faultCount.load() - faultsBefore;
            check(invalid ? counted >= 1 : counted == 0, ("F18 faults counted only for invalid samples: " + what + " " + juce::String(counted)).toRawUTF8());
            if (invalid)
                check(composer::audioGuard::lastSource.load() == injectorID.getRawID(), ("F18 the fault names the insert: " + what).toRawUTF8());
            std::cout << "F18 " << what << " PASS, residual after " << db << " dB, faults " << counted << "\n";
        }
    }
    f18::kind = f18::Kind::none;
    const auto notice = session.takeInvalidAudioNotice();
    check(notice.startsWith("F18 injector on ") && notice.contains("NaN or infinity"), ("F18 the notice names the plugin: " + notice).toRawUTF8());
    check(session.takeInvalidAudioNotice().isEmpty(), "F18 one notice, not a flood");
    folder.deleteRecursively();
}
