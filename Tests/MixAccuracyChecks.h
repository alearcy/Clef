#pragma once
// E12: summing precision and automation timing, against the limits in Specs/E12-Mix-And-Automation-Accuracy.md.
// Summing: 2, 16 and 128 channels of distinct tones at varied gains and pans, rendered offline, against a
// double-precision reference from the files and Tracktion's pan law; the stems' sum; a cancelling pair; L/R identity.
// Automation: fader and pan steps between block boundaries, rendered at several rates and block sizes, and a render
// that starts after the step. Results are printed for the evidence. Included after ConversionMeteringChecks.h.

#include <tracktion_engine/playback/graph/tracktion_TracktionNodePlayer.h> // the transport's player (not in the module header)

namespace
{
namespace e12
{
// The edit rendered offline from `startSeconds` (a seek when it is not 0) for `seconds`.
juce::AudioBuffer<float> render(te::Edit& edit, double rate, int block, double startSeconds, double seconds)
{
    edit.dispatchPendingUpdatesSynchronously();
    te::graph::PlayHead playHead;
    te::graph::PlayHeadState state { playHead };
    te::ProcessState process { state, edit.tempoSequence };
    te::CreateNodeParams params { process };
    params.sampleRate = rate;
    params.blockSize = block;
    params.forRendering = true;
    te::graph::NodePlayer player;
    player.setNode(te::createNodeForEdit(edit, params), rate, block);
    check(player.getNode() != nullptr, "E12 edit graph");
    playHead.playSyncedToRange({});
    const auto start = static_cast<int64_t>(std::llround(startSeconds * rate));
    const auto total = static_cast<int>(rate * seconds);
    juce::AudioBuffer<float> result(2, total + block);
    result.clear();
    choc::buffer::ChannelArrayBuffer<float> audio(2, static_cast<choc::buffer::FrameCount>(block));
    te::MidiMessageArray midi;
    for (int64_t done = 0; done < total; done += block)
    {
        audio.clear();
        midi.clear();
        const juce::Range<int64_t> range(start + done, start + done + block);
        playHead.setReferenceSampleRange(range);
        process.update(rate, range, te::ProcessState::UpdateContinuityFlags::yes);
        player.process({ static_cast<choc::buffer::FrameCount>(block), range, { audio, midi } });
        auto buffer = te::graph::toAudioBuffer(audio.getView());
        for (int c = 0; c < 2; ++c) result.copyFrom(c, static_cast<int>(done), buffer, c, 0, block);
    }
    result.setSize(2, total, true);
    return result;
}

juce::File writeStereo(const juce::File& file, double rate, int frames, const std::function<float(int)>& sample)
{
    file.deleteFile();
    juce::AudioBuffer<float> audio(2, frames);
    for (int i = 0; i < frames; ++i) audio.setSample(0, i, sample(i)), audio.setSample(1, i, sample(i));
    juce::WavAudioFormat format;
    std::unique_ptr<juce::OutputStream> stream(file.createOutputStream().release());
    auto writer = format.createWriterFor(stream, juce::AudioFormatWriterOptions().withSampleRate(rate).withNumChannels(2)
        .withBitsPerSample(32).withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
    check(writer != nullptr && writer->writeFromAudioSampleBuffer(audio, 0, frames), "E12 a fixture file");
    return file;
}

struct Fixture
{
    composer::ProjectSession& session;
    te::Edit& edit;
    const juce::File folder;

    te::AudioTrack* newChannel()
    {
        check(session.addAudioTrack().wasOk(), "E12 an audio track");
        for (auto* track : te::getAudioTracks(edit))
            if (track->state == session.selectedTrackIdentity()) return track;
        check(false, "E12 the new channel");
        return nullptr;
    }

    void part(te::AudioTrack& track, const juce::File& file, double seconds)
    {
        for (auto* clip : track.getClips()) clip->removeFromParent();
        check(track.insertWaveClip(file.getFileNameWithoutExtension(), file, { { te::TimePosition(), te::TimeDuration::fromSeconds(seconds) }, {} }, false) != nullptr,
              "E12 a part");
    }

    void clear()
    {
        for (auto* track : te::getAudioTracks(edit))
            if (track != masterTrack())
            {
                for (auto* clip : track->getClips()) clip->removeFromParent();
                track->setMute(true);
            }
    }

    te::AudioTrack* masterTrack()
    {
        for (auto* track : te::getAudioTracks(edit))
            if (track->getName() == composer::ProjectSession::masterTrackName) return track;
        return nullptr;
    }

    // The master channel's own fader gains (it is a channel like the others; Tracktion's master stage at 0 dB).
    std::pair<double, double> masterGains()
    {
        float l = 1, r = 1;
        if (auto* master = masterTrack())
            if (auto* fader = master->getVolumePlugin())
                te::getGainsFromVolumeFaderPositionAndPan(fader->getSliderPos(), fader->getPan(), fader->getPanLaw(), l, r);
        return { l, r };
    }
};

double rmsDb(const juce::AudioBuffer<float>& audio, const std::vector<std::vector<double>>& reference, int from, int to, double* peak = nullptr)
{
    double error = 0, signal = 0, worst = 0;
    for (int c = 0; c < 2; ++c)
        for (int i = from; i < to; ++i)
        {
            const double e = audio.getSample(c, i) - reference[(size_t) c][(size_t) i];
            error += e * e;
            signal += reference[(size_t) c][(size_t) i] * reference[(size_t) c][(size_t) i];
            worst = std::max(worst, std::abs(e));
        }
    if (peak != nullptr) *peak = worst;
    return 10.0 * std::log10(std::max(1.0e-300, error) / std::max(1.0e-300, signal));
}

void checkSumming(Fixture& f)
{
    const double rate = 48000, seconds = 1.0;
    const int frames = static_cast<int>(rate * seconds);
    // The anti-click fade on every part edge (D70) is left out of the comparison.
    const int edge = static_cast<int>(rate * 0.05);
    std::vector<te::AudioTrack*> channels;
    for (const int count : { 2, 16, 128 })
    {
        f.clear();
        while ((int) channels.size() < count) channels.push_back(f.newChannel());
        std::vector<std::vector<double>> reference(2, std::vector<double>((size_t) frames, 0.0));
        const auto [masterL, masterR] = f.masterGains();
        for (int k = 0; k < count; ++k)
        {
            auto& track = *channels[(size_t) k];
            track.setMute(false);
            const double hertz = 50.0 + 97.3 * k, level = 0.4 / std::sqrt((double) count);
            std::vector<float> samples((size_t) frames);
            for (int i = 0; i < frames; ++i) samples[(size_t) i] = static_cast<float>(level * std::sin(juce::MathConstants<double>::twoPi * hertz * i / rate + k));
            f.part(track, writeStereo(f.folder.getChildFile("e12-sum-" + juce::String(count) + "-" + juce::String(k) + ".wav"), rate, frames, [&](int i) { return samples[(size_t) i]; }), seconds);
            auto* fader = track.getVolumePlugin();
            fader->setVolumeDb(static_cast<float>(-((k * 7) % 25)));
            fader->setPan(static_cast<float>(((k * 37) % 21 - 10) / 10.0));
            float l = 0, r = 0;
            te::getGainsFromVolumeFaderPositionAndPan(fader->getSliderPos(), fader->getPan(), fader->getPanLaw(), l, r);
            for (int i = 0; i < frames; ++i)
            {
                reference[0][(size_t) i] += masterL * l * (double) samples[(size_t) i];
                reference[1][(size_t) i] += masterR * r * (double) samples[(size_t) i];
            }
        }
        const auto mix = render(f.edit, rate, 512, 0, seconds);
        double peak = 0;
        const auto residual = rmsDb(mix, reference, edge, frames - edge, &peak);
        std::cout << "E12 sum " << count << " channels: residual " << residual << " dB RMS, worst " << juce::Decibels::gainToDecibels(peak, -300.0) << " dBFS\n";
        check(residual <= -110.0, ("E12 the mix within -110 dB of the double reference: " + juce::String(count)).toRawUTF8());
        if (count == 16)
        {
            // The channels' stems (each alone), summed in double, against the mix.
            std::vector<std::vector<double>> stems(2, std::vector<double>((size_t) frames, 0.0));
            for (int k = 0; k < count; ++k)
            {
                for (int j = 0; j < count; ++j) channels[(size_t) j]->setMute(j != k);
                const auto stem = render(f.edit, rate, 512, 0, seconds);
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < frames; ++i) stems[(size_t) c][(size_t) i] += stem.getSample(c, i);
            }
            for (auto* channel : channels) channel->setMute(false);
            const auto stemResidual = rmsDb(mix, stems, edge, frames - edge);
            std::cout << "E12 stems of 16 summed: residual " << stemResidual << " dB RMS\n";
            check(stemResidual <= -90.0, "E12 the stems sum to the mix");
        }
    }
    // A tone and its inverse at the same gain cancel; a centred channel leaves L and R identical.
    {
        f.clear();
        std::vector<float> samples((size_t) frames);
        for (int i = 0; i < frames; ++i) samples[(size_t) i] = static_cast<float>(0.5 * std::sin(juce::MathConstants<double>::twoPi * 441.7 * i / rate));
        const auto plus = writeStereo(f.folder.getChildFile("e12-plus.wav"), rate, frames, [&](int i) { return samples[(size_t) i]; });
        const auto minus = writeStereo(f.folder.getChildFile("e12-minus.wav"), rate, frames, [&](int i) { return -samples[(size_t) i]; });
        for (int k = 0; k < 2; ++k)
        {
            channels[(size_t) k]->setMute(false);
            channels[(size_t) k]->getVolumePlugin()->setVolumeDb(-3.7f);
            channels[(size_t) k]->getVolumePlugin()->setPan(0.0f);
            f.part(*channels[(size_t) k], k == 0 ? plus : minus, seconds);
        }
        const auto cancelled = render(f.edit, rate, 512, 0, seconds);
        const auto peak = std::max(cancelled.getMagnitude(0, 0, frames), cancelled.getMagnitude(1, 0, frames));
        std::cout << "E12 cancelling pair: peak " << juce::Decibels::gainToDecibels(peak, -300.0f) << " dBFS\n";
        check(peak <= juce::Decibels::decibelsToGain(-140.0f), "E12 a tone and its inverse cancel");
        channels[1]->setMute(true);
        const auto alone = render(f.edit, rate, 512, 0, seconds);
        bool same = true;
        for (int i = 0; i < frames && same; ++i) same = alone.getSample(0, i) == alone.getSample(1, i);
        std::cout << "E12 centred channel L == R: " << same << "\n";
        check(same, "E12 a centred channel leaves L and R identical");
    }
}

// First sample from `from` where channel c's magnitude crosses `level` (in the direction from above to below).
int crossing(const juce::AudioBuffer<float>& audio, int c, int from, double level)
{
    for (int i = from; i < audio.getNumSamples(); ++i)
        if (std::abs(audio.getSample(c, i)) <= level) return i;
    return -1;
}

void checkAutomation(Fixture& f)
{
    f.clear();
    auto* track = f.newChannel();
    track->setMute(false);
    const double fileRate = 48000;
    const double stepAt = 1.00031, seconds = 1.5;
    // DC at 0.5 is the gain itself; a 48 kHz file at every render rate only for the 48 kHz case, so make one per rate.
    const auto [masterL, masterR] = f.masterGains();
    auto* fader = track->getVolumePlugin();
    const auto law = fader->getPanLaw();
    const float high = te::decibelsToVolumeFaderPosition(0.0f), low = te::decibelsToVolumeFaderPosition(-12.0f);
    struct Step { const char* name; te::AutomatableParameter* parameter; float from, to; int channel; };
    const Step steps[] { { "fader 0 to -12 dB", fader->volParam.get(), high, low, 0 }, { "pan centre to 60% left", fader->panParam.get(), 0.0f, -0.6f, 1 } };
    const auto gainOf = [&](const Step& s, float value, int channel)
    {
        float l = 0, r = 0;
        te::getGainsFromVolumeFaderPositionAndPan(s.parameter == fader->volParam.get() ? value : high, s.parameter == fader->panParam.get() ? value : 0.0f, law, l, r);
        return 0.5 * (channel == 0 ? masterL * l : masterR * r);
    };
    for (const auto& s : steps)
    {
        fader->setVolumeDb(0.0f);
        fader->setPan(0.0f);
        auto& curve = s.parameter->getCurve();
        curve.clear(nullptr);
        curve.addPoint(te::TimePosition(), s.from, 0.0f, nullptr);
        curve.addPoint(te::TimePosition::fromSeconds(stepAt), s.from, 0.0f, nullptr);
        curve.addPoint(te::TimePosition::fromSeconds(stepAt + 1.0e-6), s.to, 0.0f, nullptr);
        const double before = gainOf(s, s.from, s.channel), after = gainOf(s, s.to, s.channel);
        double worstOnset = 0, worstSettled = 0;
        for (const double rate : { 44100.0, 48000.0, 96000.0 })
        {
            f.part(*track, writeStereo(f.folder.getChildFile("e12-dc-" + juce::String(rate) + ".wav"), rate, static_cast<int>(rate * 2), [](int) { return 0.5f; }), 2.0);
            for (const int block : { 64, 256, 512, 997, 1024 })
            {
                const auto out = render(f.edit, rate, block, 0, seconds);
                const auto at = crossing(out, s.channel, static_cast<int>(rate * (stepAt - 0.1)), 0.5 * (before + after));
                const double onsetMs = at < 0 ? 1.0e9 : (at / rate - (stepAt + 0.0075)) * 1000.0;
                const auto settledIndex = static_cast<int>((stepAt + 0.020) * rate);
                const double settledDb = juce::Decibels::gainToDecibels(std::abs(out.getSample(s.channel, settledIndex)) / after);
                worstOnset = std::max(worstOnset, std::abs(onsetMs));
                worstSettled = std::max(worstSettled, std::abs(settledDb));
                std::cout << "E12 " << s.name << " " << rate << " Hz block " << block << ": midpoint " << onsetMs << " ms from expected, at +20 ms "
                          << settledDb << " dB from the new value\n";
            }
            // A render starting after the step is at the new value once the part's 40-sample de-click after a jump is over.
            const auto seek = render(f.edit, rate, 512, stepAt + 0.1, 0.05);
            const double firstDb = juce::Decibels::gainToDecibels(std::abs(seek.getSample(s.channel, 40)) / after);
            std::cout << "E12 " << s.name << " " << rate << " Hz seek after the step: sample 40 " << firstDb << " dB from the new value\n";
            check(std::abs(firstDb) <= 0.01, ("E12 a seek starts at the new value: " + juce::String(s.name)).toRawUTF8());
        }
        std::cout << "E12 " << s.name << ": worst onset " << worstOnset << " ms, worst level at +20 ms " << worstSettled << " dB\n";
        check(worstOnset <= 1.0, ("E12 the step lands within 1 ms: " + juce::String(s.name)).toRawUTF8());
        check(worstSettled <= 0.01, ("E12 the level settles: " + juce::String(s.name)).toRawUTF8());
        curve.clear(nullptr);
    }
}

// A hosted effect whose Gain parameter (0..1, linear) is read once per processBlock, as plugins do.
struct GainEffect : composer::HeldNoteInstrument
{
    GainEffect() : HeldNoteInstrument(true) {}
    bool acceptsMidi() const override { return false; }
    void fillInPluginDescription(juce::PluginDescription& d) const override
    {
        HeldNoteInstrument::fillInPluginDescription(d);
        d.name = "E12 gain"; d.isInstrument = false; d.numInputChannels = 2;
        d.fileOrIdentifier = "/test/E12-gain.vst3"; d.uniqueId = 0xE12; d.deprecatedUid = 0xE12;
    }
    const juce::String getName() const override { return "E12 gain"; }
    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override { audio.applyGain(gain->get()); }
};

// The edit as the transport plays it (a live graph), looping [loopStart, loopEnd) from loopStart when loopEnd > 0.
juce::AudioBuffer<float> playLive(te::Edit& edit, double rate, int block, double seconds, double loopStart = 0, double loopEnd = 0)
{
    edit.dispatchPendingUpdatesSynchronously();
    te::graph::PlayHead playHead;
    te::graph::PlayHeadState state { playHead };
    te::ProcessState process { state, edit.tempoSequence };
    te::CreateNodeParams params { process };
    params.sampleRate = rate;
    params.blockSize = block;
    te::TracktionNodePlayer player(process); // splits a block at the loop end, as the transport does
    player.setNode(te::createNodeForEdit(edit, params), rate, block);
    check(player.getNode() != nullptr, "E12 a live graph");
    if (loopEnd > loopStart) playHead.play({ std::llround(loopStart * rate), std::llround(loopEnd * rate) }, true);
    else playHead.playSyncedToRange({});
    const auto total = static_cast<int>(rate * seconds);
    juce::AudioBuffer<float> result(2, total + block);
    result.clear();
    choc::buffer::ChannelArrayBuffer<float> audio(2, static_cast<choc::buffer::FrameCount>(block));
    te::MidiMessageArray midi;
    for (int64_t position = 0; position < total; position += block)
    {
        audio.clear();
        midi.clear();
        const juce::Range<int64_t> range(position, position + block);
        player.process({ static_cast<choc::buffer::FrameCount>(block), range, { audio, midi } });
        auto buffer = te::graph::toAudioBuffer(audio.getView());
        for (int c = 0; c < 2; ++c) result.copyFrom(c, static_cast<int>(position), buffer, c, 0, block);
    }
    result.setSize(2, total, true);
    return result;
}

// A fader step written through the session at a beat, then tempo maps changed under it; a step inside a loop on
// every pass; a hosted plugin's parameter step; the live graph against the offline render.
void checkTempoLoopsHostedAndLive(Fixture& f)
{
    f.clear();
    auto* track = f.newChannel();
    track->setMute(false);
    const auto identity = f.session.selectedTrackIdentity();
    const double rate = 48000;
    f.part(*track, writeStereo(f.folder.getChildFile("e12-dc-long.wav"), rate, static_cast<int>(rate * 8), [](int) { return 0.5f; }), 8.0);
    auto* fader = track->getVolumePlugin();
    fader->setVolumeDb(0.0f);
    fader->setPan(0.0f);
    const auto [masterL, masterR] = f.masterGains();
    const float high = te::decibelsToVolumeFaderPosition(0.0f), low = te::decibelsToVolumeFaderPosition(-12.0f);
    const auto gainAt = [&](float position) { float l = 0, r = 0; te::getGainsFromVolumeFaderPositionAndPan(position, 0.0f, fader->getPanLaw(), l, r); return 0.5 * masterL * l; };
    const double before = gainAt(high), after = gainAt(low), midpoint = 0.5 * (before + after);

    // Tempo: the step is on beat 9.37 (part-independent); each map moves it, the render follows the map.
    const double stepBeat = 9.37;
    check(f.session.setAutomationPoints(identity, "channel/volume", { { 0.0, high, 0.0 }, { stepBeat, high, 0.0 }, { stepBeat + 1.0e-4, low, 0.0 } }).wasOk(),
          "E12 a fader step through the session");
    struct Map { const char* name; std::vector<composer::conductor::Point> points; };
    const std::vector<Map> maps {
        { "120 bpm", { { 0.0, 120.0 } } },
        { "120 then 90 bpm at beat 4", { { 0.0, 120.0 }, { 4.0, 90.0 } } },
        { "120 ramping to 70 bpm over beats 2-8", { { 0.0, 120.0, 0.0f }, { 8.0, 70.0 } } },
    };
    for (const auto& map : maps)
    {
        check(f.session.setTempoPoints(map.points, "E12 tempo").wasOk(), "E12 a tempo map");
        const double stepAt = f.edit.tempoSequence.toTime(te::BeatPosition::fromBeats(stepBeat)).inSeconds();
        const auto points = f.session.automationPoints(identity, "channel/volume");
        const bool onBeat = points.size() == 3 && std::abs(points[1].beat - stepBeat) < 1.0e-6;
        for (const int block : { 256, 997 })
        {
            const auto out = render(f.edit, rate, block, 0, stepAt + 0.2);
            const auto at = crossing(out, 0, static_cast<int>(rate * (stepAt - 0.1)), midpoint);
            const double onsetMs = at < 0 ? 1.0e9 : (at / rate - (stepAt + 0.0075)) * 1000.0;
            std::cout << "E12 tempo " << map.name << " block " << block << ": step on beat " << stepBeat << " at " << stepAt << " s, midpoint "
                      << onsetMs << " ms from expected, point still on its beat " << onBeat << "\n";
            check(onBeat && std::abs(onsetMs) <= 1.0, ("E12 the step follows the tempo map: " + juce::String(map.name)).toRawUTF8());
        }
    }
    check(f.session.setTempoPoints({ { 0.0, 120.0 } }, "E12 tempo").wasOk(), "E12 the tempo back");

    // Loop 0.9-1.2 s over a step at 1.00031 s: every pass steps at the same place.
    {
        auto& curve = fader->volParam->getCurve();
        curve.clear(nullptr);
        curve.addPoint(te::TimePosition(), high, 0.0f, nullptr);
        curve.addPoint(te::TimePosition::fromSeconds(1.00031), high, 0.0f, nullptr);
        curve.addPoint(te::TimePosition::fromSeconds(1.00031 + 1.0e-6), low, 0.0f, nullptr);
        for (const int block : { 256, 997 })
        {
            const auto out = playLive(f.edit, rate, block, 1.5, 0.9, 1.2);
            double worst = 0;
            for (int pass = 0; pass < 5; ++pass)
            {
                const auto passStart = static_cast<int>(std::llround(pass * 0.3 * rate));
                const auto at = crossing(out, 0, passStart + static_cast<int>(0.05 * rate), midpoint);
                const double onsetMs = at < 0 ? 1.0e9 : ((at - passStart) / rate - (1.00031 + 0.0075 - 0.9)) * 1000.0;
                worst = std::max(worst, std::abs(onsetMs));
                std::cout << "E12 loop block " << block << " pass " << pass << ": midpoint " << onsetMs << " ms from expected\n";
            }
            check(worst <= 1.0, ("E12 every loop pass steps within 1 ms, block " + juce::String(block)).toRawUTF8());
        }
    }

    // Live graph against the offline render: the same samples.
    {
        const auto offline = render(f.edit, rate, 512, 0, 1.5);
        const auto live = playLive(f.edit, rate, 512, 1.5);
        // Starting the transport ramps the output in over about 20 ms (de-click); the render starts at full level.
        const int settle = static_cast<int>(rate * 0.03);
        float worst = 0;
        int fadeEnd = 0;
        for (int i = 0; i < settle; ++i) if (std::abs(offline.getSample(0, i) - live.getSample(0, i)) > 1.0e-6f) fadeEnd = i + 1;
        for (int c = 0; c < 2; ++c)
            for (int i = settle; i < offline.getNumSamples(); ++i) worst = std::max(worst, std::abs(offline.getSample(c, i) - live.getSample(c, i)));
        std::cout << "E12 live against offline (fader step): start fade " << fadeEnd << " samples, then worst difference " << juce::Decibels::gainToDecibels(worst, -300.0f) << " dBFS\n";
        check(worst <= juce::Decibels::decibelsToGain(-90.0f) * 0.5f, "E12 the live graph plays what the render writes");
        fader->volParam->getCurve().clear(nullptr);
    }

    // A hosted plugin's parameter step lands at the first automation sub-block (128 samples, 256 at 96 kHz)
    // starting at or after its breakpoint; the plugin applies it from that sub-block's first sample.
    {
        auto& engine = *te::Engine::getEngines()[0];
        auto previous = engine.getPluginManager().createPluginInstance;
        engine.getPluginManager().createPluginInstance = [previous](const juce::PluginDescription& d, double r, int b, juce::String& e)
            -> std::unique_ptr<juce::AudioPluginInstance>
        {
            if (d.name == "E12 gain") return std::make_unique<GainEffect>();
            return previous ? previous(d, r, b, e) : nullptr;
        };
        juce::PluginDescription description;
        GainEffect().fillInPluginDescription(description);
        check(f.session.loadEffect(description, identity).wasOk(), "E12 a hosted gain effect");
        te::AutomatableParameter* gain = nullptr;
        for (auto* plugin : track->pluginList)
            if (auto* external = dynamic_cast<te::ExternalPlugin*>(plugin))
                for (auto* parameter : external->getAutomatableParameters())
                    if (parameter->getParameterName() == "Gain") gain = parameter;
        check(gain != nullptr, "E12 the hosted Gain parameter");
        const double stepAt = 1.00031;
        auto& curve = gain->getCurve();
        curve.clear(nullptr);
        curve.addPoint(te::TimePosition(), 1.0f, 0.0f, nullptr);
        curve.addPoint(te::TimePosition::fromSeconds(stepAt), 1.0f, 0.0f, nullptr);
        curve.addPoint(te::TimePosition::fromSeconds(stepAt + 1.0e-6), 0.25f, 0.0f, nullptr);
        const double full = before;
        for (const double r : { 44100.0, 48000.0, 96000.0 })
        {
            f.part(*track, writeStereo(f.folder.getChildFile("e12-dc-hosted-" + juce::String(r) + ".wav"), r, static_cast<int>(r * 2), [](int) { return 0.5f; }), 2.0);
            const int subBlock = std::max(128, 128 * juce::roundToInt(r / 44100.0));
            for (const int block : { 64, 256, 512, 997, 1024 })
            {
                const auto out = render(f.edit, r, block, 0, 1.2);
                const auto at = crossing(out, 0, static_cast<int>(r * (stepAt - 0.1)), 0.5 * (full + 0.25 * full));
                const double lateMs = at < 0 ? 1.0e9 : (at / r - stepAt) * 1000.0;
                std::cout << "E12 hosted Gain step " << r << " Hz block " << block << ": applied " << lateMs << " ms after its breakpoint (sub-block "
                          << subBlock / r * 1000.0 << " ms)\n";
                check(lateMs >= -0.05 && lateMs <= subBlock / r * 1000.0 + 0.05, ("E12 a hosted parameter step within one sub-block, block " + juce::String(block)).toRawUTF8());
            }
        }
        curve.clear(nullptr);
        engine.getPluginManager().createPluginInstance = previous;
    }
}
}
}

void checkMixAccuracy()
{
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("E12-" + juce::Uuid().toString());
    folder.createDirectory();
    {
        composer::ProjectSession session(folder.getChildFile("Settings"));
        e12::Fixture fixture { session, freezeEdit(), folder };
        e12::checkSumming(fixture);
        e12::checkAutomation(fixture);
        e12::checkTempoLoopsHostedAndLive(fixture);
    }
    folder.deleteRecursively();
    std::cout << "E12 PASS\n";
}
