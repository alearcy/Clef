#pragma once
#include "LatencyPlaybackChecks.h"

// D26, D38, D67: what the composer does to tracks, inserts and sends while the music plays must not be heard as a gap.
namespace
{
// A steady level while a note is held, its own for each pitch, so the sum says which track went missing.
struct SteadyInstrument : composer::HeldNoteInstrument
{
    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
    {
        audio.clear();
        int position = 0;
        const auto fill = [&](int to)
        {
            float level = 0;
            for (int pitch = 0; pitch < 128; ++pitch) if (on[(size_t) pitch]) level += static_cast<float>(1 << (pitch - 60)) * 0.02f;
            for (int c = 0; c < audio.getNumChannels(); ++c)
                for (int i = position; i < to; ++i) audio.setSample(c, i, level);
            position = to;
        };
        for (const auto event : midi)
        {
            fill(event.samplePosition);
            const auto message = event.getMessage();
            if (message.isNoteOnOrOff()) on[(size_t) message.getNoteNumber()] = message.isNoteOn();
            if (message.isAllNotesOff()) on.fill(false);
        }
        fill(audio.getNumSamples());
    }
    std::array<bool, 128> on {};
};

}

void checkLiveChanges(int block, bool report)
{
    composer::ProjectSession session(juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("D67Live-" + juce::Uuid().toString()));
    auto& engine = *te::Engine::getEngines()[0];
    auto& io = engine.getDeviceManager().getHostedAudioDeviceInterface();
    te::HostedAudioDeviceInterface::Parameters params;
    params.inputChannels = 0; params.outputChannels = 2; params.sampleRate = 48000; params.blockSize = block;
    io.initialise(params); io.prepareToPlay(params.sampleRate, params.blockSize);
    check(session.initialisePlayback().wasOk(), "Prepare the live-change device");
    engine.getDeviceManager().setCpuLimitBeforeMuting(1.0e9); // a busy computer must not mute a block here
    int effectLatency = 0;
    engine.getPluginManager().createPluginInstance = [&effectLatency](const juce::PluginDescription& d, double, int, juce::String&)
        -> std::unique_ptr<juce::AudioPluginInstance>
    {
        if (d.isInstrument) return std::make_unique<SteadyInstrument>();
        return std::make_unique<LatencyTestEffect>(effectLatency);
    };
    juce::PluginDescription synth, effect;
    SteadyInstrument().fillInPluginDescription(synth);
    LatencyTestEffect().fillInPluginDescription(effect);
    te::MidiInputDevice* input = nullptr;
    for (const auto& device : engine.getDeviceManager().getMidiInDevices())
        if (auto* any = dynamic_cast<te::VirtualMidiInputDevice*>(device.get()); any && any->useAllInputs) input = device.get();
    check(input != nullptr, "The Any input");
    // Two tracks that play the keyboard when selected, one that never does (it waits after its instrument, as an
    // audio track does) and one that plays 180 ms early, so every other one waits.
    std::vector<juce::ValueTree> tracks, notes;
    for (int i = 0; i < 4; ++i)
    {
        if (i > 0) check(session.addTrack().wasOk() && session.addPart(i, 0).wasOk(), "A track with a part");
        tracks.push_back(session.trackIdentity(i));
        check(session.selectTrack(i) && session.loadInstrument(synth).wasOk()
            && session.addNotes({{0, 200, 60 + i, 100}}, notes).wasOk(), "A held note on each track");
        check(session.setMidiInput(i < 2 ? input->getDeviceID() : juce::String(), tracks.back()).wasOk(), "Track input");
    }
    check(session.setTrackTimeOffsetMs(tracks[3], -180).wasOk() && session.selectTrack(0), "The advanced track");

    juce::AudioBuffer<float> buffer(2, block); juce::MidiBuffer midi;
    const auto run = [&](int samples)
    {
        std::vector<float> heard;
        for (int position = 0; position < samples; position += block)
        {
            buffer.clear(); midi.clear(); io.processBlock(buffer, midi);
            for (int i = 0; i < block; ++i) heard.push_back(buffer.getSample(0, i));
        }
        return heard;
    };
    const auto pump = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil(80); };
    pump();
    check(session.seek(0).wasOk() && session.play().wasOk(), "Play the held notes");
    run(48000);
    const auto steady = run(block).back();
    check(steady > 0.01f, "The held notes sound");
    juce::StringArray failures;
    // `allowed` is the gap a change of the graph's own latency cannot avoid.
    const auto change = [&](const juce::String& name, int allowed, auto&& action)
    {
        action();
        std::vector<float> heard;
        for (int i = 0; i < 4; ++i) { pump(); const auto part = run(4800); heard.insert(heard.end(), part.begin(), part.end()); }
        const auto later = run(24000); heard.insert(heard.end(), later.begin(), later.end());
        int wrong = 0; float low = steady, high = steady;
        for (const auto s : heard) { if (std::abs(s - steady) > steady * 0.002f) ++wrong; low = std::min(low, s); high = std::max(high, s); }
        const auto line = name + ": " + (session.isPlaying() ? juce::String("playing") : juce::String("STOPPED")) + ", "
            + juce::String(wrong) + " samples off, level " + juce::String(low / steady, 2) + " to " + juce::String(high / steady, 2);
        if (report) std::cout << "  " << line << std::endl;
        if (!session.isPlaying() || wrong > allowed) failures.add(line);
        if (!session.isPlaying()) { check(session.play().wasOk(), "Play again"); pump(); run(48000); }
    };
    change("nothing", 0, [] {});
    change("select another MIDI track", 0, [&] { session.selectTrack(1); });
    change("select a track without input", 0, [&] { session.selectTrack(2); });
    change("select the advanced track", 0, [&] { session.selectTrack(3); });
    change("back to the first track", 0, [&] { session.selectTrack(0); });
    change("monitor another track", 0, [&] { session.setMonitorMode(composer::ProjectSession::MonitorMode::on, tracks[1]); });
    change("monitoring off", 0, [&] { session.setMonitorMode(composer::ProjectSession::MonitorMode::off, tracks[1]); });
    change("effect on a MIDI track", 0, [&] { check(session.loadEffect(effect, tracks[0]).wasOk(), "insert"); });
    change("effect on a track that waits", 0, [&] { check(session.loadEffect(effect, tracks[2]).wasOk(), "insert"); });
    change("effect on the advanced track", 0, [&] { check(session.loadEffect(effect, tracks[3]).wasOk(), "insert"); });
    change("effect on the master", 0, [&] { check(session.loadEffect(effect, session.masterTrackIdentity()).wasOk(), "insert"); });
    change("remove an effect", 0, [&] { check(session.removeEffect(0, tracks[2]).wasOk(), "remove"); });
    juce::ValueTree fx;
    change("new FX track", 0, [&] { check(session.addFxTrack().wasOk(), "fx"); fx = session.selectedTrackIdentity(); });
    change("effect on the FX track", 0, [&] { check(session.loadEffect(effect, fx).wasOk(), "fx insert"); });
    change("new rack on it", 0, [&] { check(session.addRack(fx).wasOk(), "rack"); }); // empty, so it is silent (D59)
    int bus = -1;
    for (const auto& channel : session.fxBuses()) if (channel.track == fx) bus = channel.bus;
    change("new send", 0, [&] { check(session.setSend(tracks[1], bus, true, 0.0, false).wasOk(), "send"); });
    change("send before the fader", 0, [&] { check(session.setSend(tracks[1], bus, true, 0.0, true).wasOk(), "send"); });
    change("remove the send", 0, [&] { check(session.removeSend(tracks[1], bus).wasOk(), "send"); });
    effectLatency = 64;
    change("effect with 64 samples of latency", 64 * 4, [&] { check(session.loadEffect(effect, tracks[2]).wasOk(), "insert"); });
    change("remove it", 64 * 4, [&] { check(session.removeEffect(0, tracks[2]).wasOk(), "remove"); });
    change("the same on the advanced track", 64 * 4, [&] { check(session.loadEffect(effect, tracks[3]).wasOk(), "insert"); });
    change("remove it there", 64 * 4, [&] { check(session.removeEffect(1, tracks[3]).wasOk(), "remove"); });
    // D67: a key held while the selection leaves its track is released there, and the music goes on.
    session.setMonitorMode(composer::ProjectSession::MonitorMode::automatic, tracks[1]);
    check(session.selectTrack(0), "Play the keyboard on the first track");
    pump(); run(4800);
    input->handleIncomingMidiMessage(juce::MidiMessage::noteOn(1, 64, (juce::uint8) 100), input->getMPESourceID());
    check(run(4800).back() > steady * 1.5f, "The selected track plays the key");
    change("select another track with a key held", block * 2, [&] { session.selectTrack(1); });
    input->handleIncomingMidiMessage(juce::MidiMessage::noteOff(1, 64), input->getMPESourceID());
    input->handleIncomingMidiMessage(juce::MidiMessage::noteOn(1, 64, (juce::uint8) 100), input->getMPESourceID());
    check(run(4800).back() > steady * 1.5f, "The newly selected track plays the key");
    input->handleIncomingMidiMessage(juce::MidiMessage::noteOff(1, 64), input->getMPESourceID());
    run(block); // at once: Tracktion drops live MIDI that finds the device idle for more than about 100 ms, as in change()
    change("release the key", 0, [] {});
    session.stop(); engine.getPluginManager().createPluginInstance = {};
    if (!failures.isEmpty()) throw std::runtime_error(("Changes during playback, block " + juce::String(block) + ":\n  " + failures.joinIntoString("\n  ")).toStdString());
    std::cout << "D67 D26 changes during playback, block " << block << " PASS\n";
}
