#pragma once
#include "TrackLatencyNode.h"
#include <juce_dsp/juce_dsp.h>

namespace
{
struct LatencyImpulseInstrument : composer::HeldNoteInstrument
{
    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
    {
        audio.clear();
        for (const auto event : midi)
            if (event.getMessage().isNoteOn())
                for (int c = 0; c < audio.getNumChannels(); ++c)
                    audio.setSample(c, event.samplePosition, 0.25f);
    }
};
struct LatencyTestEffect : composer::HeldNoteInstrument
{
    explicit LatencyTestEffect(int latency = 137) : HeldNoteInstrument(true), samples(latency) { setLatencySamples(samples); }
    bool acceptsMidi() const override { return false; }
    void fillInPluginDescription(juce::PluginDescription& d) const override
    {
        HeldNoteInstrument::fillInPluginDescription(d);
        d.name = "D38 delay"; d.isInstrument = false; d.numInputChannels = 2;
        d.fileOrIdentifier = "/test/D38.vst3"; d.uniqueId = 0xD38;
    }
    void prepareToPlay(double rate, int block) override
    {
        delay.setMaximumDelayInSamples(std::max(4096, samples));
        delay.prepare({rate, static_cast<juce::uint32>(block), 2}); delay.reset(); delay.setDelay(static_cast<float>(samples));
    }
    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        for (int c = 0; c < audio.getNumChannels(); ++c)
            for (int i = 0; i < audio.getNumSamples(); ++i)
            {
                delay.pushSample(c, audio.getSample(c, i));
                audio.setSample(c, i, delay.popSample(c));
            }
    }
    void processBlockBypassed(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override { processBlock(audio, midi); }
    int samples;
    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::None> delay {4096};
};

void checkLatencyEdit(double rate, int block)
{
    composer::ProjectSession session(juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("D38Graph-" + juce::Uuid().toString()));
    auto& engine = *te::Engine::getEngines()[0];
    auto& edit = *engine.getActiveEdits().getEdits()[0];
    engine.getPluginManager().createPluginInstance = [](const juce::PluginDescription& d, double, int, juce::String&)
        -> std::unique_ptr<juce::AudioPluginInstance>
    {
        if (d.isInstrument) return std::make_unique<LatencyImpulseInstrument>();
        return std::make_unique<LatencyTestEffect>();
    };
    juce::PluginDescription synth, effect;
    LatencyImpulseInstrument().fillInPluginDescription(synth);
    LatencyTestEffect().fillInPluginDescription(effect);
    auto a = session.trackIdentity(0);
    check(session.loadInstrument(synth).wasOk(), "PDC first instrument");
    std::vector<juce::ValueTree> added;
    check(session.addNotes({{1, 0.25, 60, 100}}, added).wasOk(), "PDC first impulse note");
    check(session.addTrack().wasOk() && session.addPart(1, 0).wasOk(), "PDC second track/part");
    auto b = session.trackIdentity(1);
    check(session.loadInstrument(synth).wasOk() && session.addNotes({{1, 0.25, 64, 100}}, added).wasOk(), "PDC second impulse note");
    check(session.loadEffect(effect, b).wasOk(), "PDC delayed external insert");
    int stage = 0;
    float renderedPeak = 0;
    const auto render = [&](int expectedPeaks, int expectedSeparation)
    {
        ++stage; renderedPeak = 0;
        edit.dispatchPendingUpdatesSynchronously();
        te::graph::PlayHead playHead;
        te::graph::PlayHeadState state {playHead};
        te::ProcessState process {state, edit.tempoSequence};
        te::CreateNodeParams params {process}; params.sampleRate = rate; params.blockSize = block;
        params.forRendering = true;
        te::graph::NodePlayer player;
        player.setNode(te::createNodeForEdit(edit, params), rate, block);
        check(player.getNode() != nullptr, "PDC edit graph allocated");
        playHead.playSyncedToRange({});
        choc::buffer::ChannelArrayBuffer<float> audio(2, block);
        te::MidiMessageArray midi;
        std::vector<int64_t> peaks;
        for (int64_t position = 0; position < static_cast<int64_t>(rate * 0.7); position += block)
        {
            audio.clear(); midi.clear();
            juce::Range<int64_t> range(position, position + block);
            playHead.setReferenceSampleRange(range);
            process.update(rate, range, te::ProcessState::UpdateContinuityFlags::yes);
            player.process({static_cast<choc::buffer::FrameCount>(block), range, {audio, midi}});
            auto buffer = te::graph::toAudioBuffer(audio.getView());
            renderedPeak = std::max(renderedPeak, buffer.getMagnitude(0, block));
            for (int i = 0; i < block; ++i) if (std::abs(buffer.getSample(0, i)) > 0.01f) peaks.push_back(position + i);
        }
        if (static_cast<int>(peaks.size()) != expectedPeaks)
            throw std::runtime_error("D38 impulse count at stage " + std::to_string(stage) + " rate " + std::to_string(rate)
                + " block " + std::to_string(block) + ": expected " + std::to_string(expectedPeaks) + ", got " + std::to_string(peaks.size())
                + " first/last " + (peaks.empty() ? "none" : std::to_string(peaks.front()) + "/" + std::to_string(peaks.back())));
        if (expectedPeaks == 2) check(peaks[1] - peaks[0] == expectedSeparation, "Signed offset renders exact relative sample difference");
        check(session.trackLatency(a).pdcWaitSamples >= 0 && session.trackLatency(b).pdcWaitSamples >= 0,
            "PDC telemetry comes from prepared graph");
        return std::pair(session.trackLatency(a).pdcWaitSamples, session.trackLatency(b).pdcWaitSamples);
    };
    te::ExternalPlugin* delayedPlugin = nullptr;
    for (auto* plugin : te::getAudioTracks(edit)[1]->pluginList)
        if (auto* external = dynamic_cast<te::ExternalPlugin*>(plugin); external && !static_cast<bool>(external->state["composerInstrument"]))
            delayedPlugin = external;
    check(delayedPlugin != nullptr, "Resolve latency fixture insert");
    const auto waits = render(1, 0);
    check(waits.first == 137 && waits.second == 0, "Unequal plugin latencies are balanced by native PDC");
    auto* delayProcessor = dynamic_cast<LatencyTestEffect*>(delayedPlugin->getAudioPluginInstance());
    check(delayProcessor != nullptr, "Resolve latency fixture processor");
    for (int changedLatency : {271, 137})
    {
        delayProcessor->samples = changedLatency;
        delayProcessor->delay.setDelay(static_cast<float>(changedLatency));
        delayProcessor->setLatencySamples(changedLatency);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
        const auto changedWaits = render(1, 0);
        check(changedWaits.first == changedLatency && changedWaits.second == 0,
            "Plugin-reported latency changes rebuild native compensation");
        check(std::abs(session.pluginLatencySeconds(b, 0) - changedLatency / rate) < 1.0e-9,
            "Plugin latency display follows the processor and prepared sample rate");
    }
    check(session.setEffectBypassed(0, b, true).wasOk(), "Bypass latency insert");
    render(1, 0); // Native external bypass retains its declared delay.
    check(session.setEffectBypassed(0, b, false).wasOk(), "Restore latency insert");
    const int offsetSamples = juce::roundToInt(rate * 0.01);
    for (double ms : {-10.0, 10.0})
    {
        check(session.setTrackTimeOffsetMs(a, ms).wasOk(), "Set signed playback offset");
        render(2, offsetSamples);
    }
    check(session.setTrackTimeOffsetMs(a, 0).wasOk(), "Reset offset");
    check(session.addBusTrack().wasOk(), "PDC subgroup bus");
    const auto bus = session.selectedTrackIdentity();
    check(session.setTrackOutput(a, bus).wasOk() && session.loadEffect(effect, bus).wasOk(), "PDC subgroup with processing latency");
    const auto busWaits = render(1, 0);
    const auto dryPeak = renderedPeak;
    check(busWaits.first == 0 && busWaits.second == 0, "Downstream bus processing is not mislabelled as PDC wait");
    check(session.setTrackTimeOffsetMs(bus, 10).wasOk(), "Downstream manual bus offset");
    check(render(2, offsetSamples) == busWaits, "Deliberate downstream delay is not counted as PDC wait");
    check(session.setTrackTimeOffsetMs(bus, 0).wasOk(), "Reset downstream offset");
    check(session.addFxTrack().wasOk(), "PDC FX return");
    const auto fx = session.selectedTrackIdentity();
    check(session.loadEffect(effect, fx).wasOk() && session.setSend(b, 0, true, 0, false).wasOk(), "PDC aux return with processing latency");
    const auto sendWaits = render(1, 0);
    check(renderedPeak > dryPeak * 1.25f, "Aligned aux impulse contributes audio instead of silently disappearing");
    const auto sendPeak = renderedPeak;
    check(sendWaits.first == 137 && sendWaits.second == 137, "PDC telemetry follows the maximum aux/dry path wait");
    check(session.loadEffect(effect, session.masterTrackIdentity()).wasOk(), "PDC master processing latency");
    check(render(1, 0) == sendWaits, "Master processing latency is separate from channel balancing waits");
    check(std::abs(renderedPeak - sendPeak) < 1.0e-5f, "Master latency processing preserves the aligned signal level");
    engine.getPluginManager().createPluginInstance = {};
}

struct LatencyEventSource : te::graph::Node
{
    explicit LatencyEventSource(int channel) : channel(channel) {}
    te::graph::NodeProperties getNodeProperties() override
    { te::graph::NodeProperties p; p.hasAudio = true; p.hasMidi = true; p.numberOfChannels = 2; p.nodeID = 3800 + channel; return p; }
    std::vector<Node*> getDirectInputNodes() override { return {}; }
    bool isReadyToProcess() override { return true; }
    void process(ProcessContext& pc) override
    {
        auto audio = te::graph::toAudioBuffer(pc.buffers.audio);
        const auto start = pc.referenceSampleRange.getStart();
        if (start <= 2048 && pc.referenceSampleRange.getEnd() > 2048)
        {
            const auto index = static_cast<int>(2048 - start);
            audio.setSample(channel, index, 0.5f);
            pc.buffers.midi.addMidiMessage(juce::MidiMessage::noteOn(channel + 1, 60, static_cast<juce::uint8>(100)), index / rate, {});
        }
    }
    void prepareToPlay(const te::graph::PlaybackInitialisationInfo& info) override { rate = info.sampleRate; }
    int channel; double rate = 48000;
};
void checkLatencyMidi(double rate, int block, double ms)
{
    composer::ProjectSession session(juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("D38Midi-" + juce::Uuid().toString()));
    check(session.addTrack().wasOk(), "MIDI offset peer");
    auto& engine = *te::Engine::getEngines()[0];
    auto& edit = *engine.getActiveEdits().getEdits()[0];
    auto tracks = te::getAudioTracks(edit);
    check(session.setTrackTimeOffsetMs(tracks[0]->state, ms).wasOk(), "MIDI signed offset");
    auto sum = std::make_unique<te::graph::SummingNode>();
    for (int channel = 0; channel < 2; ++channel)
        sum->addInput(std::make_unique<te::ComposerTrackLatencyNode>(*tracks[channel], std::make_unique<LatencyEventSource>(channel), rate));
    te::graph::NodePlayer player;
    player.setNode(std::move(sum), rate, block);
    choc::buffer::ChannelArrayBuffer<float> audio(2, block);
    te::MidiMessageArray midi;
    std::array<int64_t, 2> audioAt {-1, -1}, midiAt {-1, -1};
    for (int64_t position = 0; position < 4096; position += block)
    {
        audio.clear(); midi.clear();
        juce::Range<int64_t> range(position, position + block);
        player.process({static_cast<choc::buffer::FrameCount>(block), range, {audio, midi}});
        auto buffer = te::graph::toAudioBuffer(audio.getView());
        for (int c = 0; c < 2; ++c) for (int i = 0; i < block; ++i)
            if (buffer.getSample(c, i) > 0.1f) audioAt[c] = position + i;
        for (const auto& event : midi) if (event.isNoteOn())
            midiAt[event.getChannel() - 1] = position + std::llround(event.getTimeStamp() * rate);
    }
    check(audioAt == midiAt && audioAt[0] - audioAt[1] == juce::roundToInt(ms * rate / 1000),
        "Native delay and PDC preserve exact audio/MIDI signed offsets");
}
}
void checkLatencyReadingOwnership()
{
    composer::latency::Readings readings;
    int track = 0, absentTrack = 0, oldGraph = 0, newGraph = 0;
    auto old = std::make_shared<composer::latency::Reading>(); old->wait = 18667;
    readings.publish(&track, &oldGraph, nullptr, old);
    readings.publish(&absentTrack, &oldGraph, nullptr, old);
    check(readings.maximumWait(&track) == 18667, "Original graph publishes its PDC wait");
    auto first = std::make_shared<composer::latency::Reading>(); first->wait = 0;
    readings.publish(&track, &newGraph, &oldGraph, first);
    check(readings.maximumWait(&track) == 0, "A retained retired graph cannot keep the previous maximum");
    check(readings.maximumWait(&absentTrack) == -1, "A track absent from the replacement graph cannot keep retired telemetry");
    auto second = std::make_shared<composer::latency::Reading>(); second->wait = 32;
    readings.publish(&track, &newGraph, &oldGraph, second);
    check(readings.maximumWait(&track) == 32, "Distinct paths within the current graph still report the largest wait");
    first.reset(); second.reset();
    check(readings.maximumWait(&track) == -1, "Expired current graph cannot revive a retained retired graph");
}

void checkLatencyRemoval()
{
    composer::ProjectSession session(juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("D38Removal-" + juce::Uuid().toString()));
    auto& engine = *te::Engine::getEngines()[0];
    auto& edit = *engine.getActiveEdits().getEdits()[0];
    auto& io = engine.getDeviceManager().getHostedAudioDeviceInterface();
    te::HostedAudioDeviceInterface::Parameters params;
    params.inputChannels = 0; params.outputChannels = 2; params.sampleRate = 48000; params.blockSize = 128;
    io.initialise(params); io.prepareToPlay(params.sampleRate, params.blockSize);
    check(session.initialisePlayback().wasOk(), "Prepare latency-removal device");
    engine.getPluginManager().createPluginInstance = [](const juce::PluginDescription& d, double, int, juce::String&)
        -> std::unique_ptr<juce::AudioPluginInstance>
    {
        if (d.isInstrument) return std::make_unique<LatencyImpulseInstrument>();
        return std::make_unique<LatencyTestEffect>(18667);
    };
    juce::PluginDescription synth, effect;
    LatencyImpulseInstrument().fillInPluginDescription(synth); LatencyTestEffect().fillInPluginDescription(effect);
    const auto a = session.trackIdentity(0);
    std::vector<juce::ValueTree> notes;
    check(session.loadInstrument(synth).wasOk() && session.addNotes({{0, 1, 60, 100}}, notes).wasOk(), "First latency-removal source");
    check(session.addTrack().wasOk() && session.addPart(1, 0).wasOk(), "Second latency-removal source");
    const auto b = session.trackIdentity(1);
    check(session.loadInstrument(synth).wasOk() && session.addNotes({{0, 1, 64, 100}}, notes).wasOk()
        && session.loadEffect(effect, b).wasOk(), "Parallel high-latency path");
    juce::MessageManager::getInstance()->runDispatchLoopUntil(120);
    check(session.initialisePlayback().wasOk(), "Settle the latency-removal device");
    juce::AudioBuffer<float> buffer(2, params.blockSize); juce::MidiBuffer midi;
    const auto process = [&] { buffer.clear(); midi.clear(); io.processBlock(buffer, midi); };
    check(session.seek(0).wasOk() && session.play().wasOk(), "Play original high-latency graph");
    for (int i = 0; i < 100; ++i) process();
    check(session.trackLatency(a).pdcWaitSamples == 18667 && std::abs(session.playbackLatencySeconds() - 18667.0 / 48000) < 1.0e-9,
        "Original graph reports actual parallel PDC wait");
    check(session.removeEffect(0, b).wasOk() && session.effectNames(b).isEmpty(), "Remove the last high-latency insert");
    check(session.seek(0).wasOk() && session.play().wasOk(), "Play rebuilt graph after removal");
    auto* context = edit.getTransport().getCurrentPlaybackContext();
    check(context && context->getLatencySamples() == 0 && session.playbackLatencySeconds() == 0,
        "Removing the last delayed path removes actual graph latency");
    int firstSound = -1;
    for (int i = 0; i < 4; ++i)
    {
        process();
        for (int sample = 0; sample < params.blockSize; ++sample)
            if (firstSound < 0 && std::abs(buffer.getSample(0, sample)) > 0.01f) firstSound = i * params.blockSize + sample;
    }
    check(firstSound >= 0 && firstSound < params.blockSize, "Audio starts in the first block without the removed PDC delay");
    check(context->getAudibleTimelineTime().inSeconds() > 0, "The audible playhead no longer counts down the removed latency");
    const auto wait = session.trackLatency(a).pdcWaitSamples;
    if (wait != 0) throw std::runtime_error("Removed insert left stale displayed PDC wait: expected 0, got " + std::to_string(wait));
    session.stop();
    check(session.play().wasOk(), "Repeat Play/Stop after removal");
    process();
    check(session.trackLatency(a).pdcWaitSamples == 0 && session.playbackLatencySeconds() == 0,
        "Repeated Play/Stop cannot revive the removed latency");
    session.stop(); engine.getPluginManager().createPluginInstance = {};
    std::cout << "D38 latency removal clears audio delay, startup countdown and displayed PDC wait PASS\n";
}

void checkLatencyStopPosition()
{
    composer::ProjectSession session(juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("D38Stop-" + juce::Uuid().toString()));
    auto& engine = *te::Engine::getEngines()[0];
    auto& edit = *engine.getActiveEdits().getEdits()[0];
    auto& io = engine.getDeviceManager().getHostedAudioDeviceInterface();
    te::HostedAudioDeviceInterface::Parameters params;
    params.inputChannels = 0; params.outputChannels = 2; params.sampleRate = 48000; params.blockSize = 128;
    io.initialise(params); io.prepareToPlay(params.sampleRate, params.blockSize);
    check(session.initialisePlayback().wasOk(), "Prepare high-latency transport device");
    engine.getPluginManager().createPluginInstance = [](const juce::PluginDescription&, double, int, juce::String&)
        -> std::unique_ptr<juce::AudioPluginInstance> { return std::make_unique<LatencyTestEffect>(96000); };
    juce::PluginDescription effect; LatencyTestEffect().fillInPluginDescription(effect);
    check(session.loadEffect(effect, session.masterTrackIdentity()).wasOk(), "Add two-second latency to the master");
    check(session.save(juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("D38Stop-" + juce::Uuid().toString() + ".composer")).wasOk(), "Save high-latency transport fixture");
    juce::MessageManager::getInstance()->runDispatchLoopUntil(120);
    check(session.initialisePlayback().wasOk(), "Settle the hosted device before transport assertions");
    const bool hadUndo = session.canUndo();
    juce::AudioBuffer<float> buffer(2, params.blockSize); juce::MidiBuffer midi;
    const auto render = [&](int blocks)
    {
        for (int i = 0; i < blocks; ++i) { buffer.clear(); midi.clear(); io.processBlock(buffer, midi); }
    };
    for (int blocks : {20, 1200})
    {
        check(session.seek(4).wasOk() && session.play().wasOk(), "Start high-latency playback at an explicit position");
        render(blocks);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(80);
        auto* context = edit.getTransport().getCurrentPlaybackContext();
        check(context && context->getLatencySamples() == 96000, "Measure the actual native graph delay");
        check(std::abs(session.playbackLatencySeconds() - 2.0) < 1.0e-9, "Startup status reports native graph latency, not CPU cost");
        check(session.isPlaying(), "High-latency fixture remains playing before Stop");
        const auto audible = context->getAudibleTimelineTime();
        const auto processing = context->getPosition();
        check(processing > audible, "Processing is ahead of audible playback while priming or running");
        const auto expectedBeat = edit.tempoSequence.toBeats(audible).inBeats();
        session.stop();
        render(8);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(80);
        if (std::abs(session.positionInBeats() - expectedBeat) > 1.0e-8)
            throw std::runtime_error("High-latency Stop jumped: expected audible beat " + std::to_string(expectedBeat)
                + ", got " + std::to_string(session.positionInBeats()));
        check(!session.isModified() && session.canUndo() == hadUndo, "Play/Stop do not dirty the document or history");
    }
    check(session.seek(20).wasOk() && session.play().wasOk(), "Start at a new position before an audio callback");
    session.stop(); render(8); juce::MessageManager::getInstance()->runDispatchLoopUntil(80);
    check(std::abs(session.positionInBeats() - 20) < 1.0e-8, "Immediate Stop preserves a pending locate, not the previous audible time");
    engine.getPluginManager().createPluginInstance = {};
    std::cout << "D38 high-latency Stop preserves audible position before/after priming PASS\n";
}

void checkLatencyRecordingPreview()
{
    composer::ProjectSession session(juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("D38Preview-" + juce::Uuid().toString()));
    auto& engine = *te::Engine::getEngines()[0];
    auto& edit = *engine.getActiveEdits().getEdits()[0];
    auto& io = engine.getDeviceManager().getHostedAudioDeviceInterface();
    te::HostedAudioDeviceInterface::Parameters params;
    params.inputChannels = 0; params.outputChannels = 2; params.sampleRate = 48000; params.blockSize = 128;
    io.initialise(params); io.prepareToPlay(params.sampleRate, params.blockSize);
    check(session.initialisePlayback().wasOk(), "Prepare recording-preview device");
    engine.getPluginManager().createPluginInstance = [](const juce::PluginDescription& d, double, int, juce::String&)
        -> std::unique_ptr<juce::AudioPluginInstance>
    {
        if (d.isInstrument) return std::make_unique<LatencyImpulseInstrument>();
        return std::make_unique<LatencyTestEffect>(196204);
    };
    juce::PluginDescription synth, effect;
    LatencyImpulseInstrument().fillInPluginDescription(synth);
    LatencyTestEffect().fillInPluginDescription(effect);
    check(session.loadInstrument(synth).wasOk()
        && session.loadEffect(effect, session.masterTrackIdentity()).wasOk(), "Load recording-preview latency chain");
    juce::MessageManager::getInstance()->runDispatchLoopUntil(120);
    te::MidiInputDevice* input = nullptr;
    for (const auto& device : engine.getDeviceManager().getMidiInDevices())
        if (auto* virtualInput = dynamic_cast<te::VirtualMidiInputDevice*>(device.get());
            virtualInput && virtualInput->useAllInputs) input = device.get();
    check(input && session.setMidiInput(input->getDeviceID()).wasOk()
        && session.setTempo(90).wasOk() && session.seek(8).wasOk() && session.record().wasOk(), "Record Any with large PDC at nonzero origin");
    juce::AudioBuffer<float> buffer(2, params.blockSize); juce::MidiBuffer midi;
    const auto render = [&](int blocks)
    {
        for (int i = 0; i < blocks; ++i) { buffer.clear(); midi.clear(); io.processBlock(buffer, midi); }
    };
    render(1800);
    auto* context = edit.getTransport().getCurrentPlaybackContext();
    check(context && context->getLatencySamples() == 196204 && session.isRecording(), "Recording graph has reported four-second delay");
    input->handleIncomingMidiMessage(juce::MidiMessage::noteOn(1, 62, (juce::uint8)93), input->getMPESourceID());
    render(100); juce::MessageManager::getInstance()->runDispatchLoopUntil(80); session.updateRecordingPreview();
    auto preview = session.recordingPreview();
    if (!preview || preview->notes.size() != 1 || preview->notes[0].value.duration <= 0.1)
        throw std::runtime_error("Held preview with PDC: count " + std::to_string(preview ? preview->notes.size() : 0)
            + ", cursor " + std::to_string(session.positionInBeats())
            + ", start " + std::to_string(preview && !preview->notes.empty() ? preview->notes[0].value.start : -1)
            + ", duration " + std::to_string(preview && !preview->notes.empty() ? preview->notes[0].value.duration : -1));
    input->handleIncomingMidiMessage(juce::MidiMessage::noteOff(1, 62), input->getMPESourceID());
    render(10); session.updateRecordingPreview();
    preview = session.recordingPreview();
    check(preview && preview->notes.size() == 1, "Released latency preview remains visible");
    const auto expectedStart = preview->part.start + preview->notes[0].value.start;
    const auto expectedDuration = preview->notes[0].value.duration;
    session.stop();
    check(session.notes().size() == 1 && !session.recordingPreview(), "Native Stop commits one recorded note");
    const auto parts = session.parts();
    const auto part = std::find_if(parts.begin(), parts.end(), [&](const auto& p) { return p.identity == session.selectedPart(); });
    check(part != parts.end(), "Committed recording part is selected");
    check(std::abs(part->start + session.notes()[0].value.start - expectedStart) < 0.002
        && std::abs(session.notes()[0].value.duration - expectedDuration) < 0.002,
        "Latency preview and native committed note keep the same start and duration");
    engine.getPluginManager().createPluginInstance = {};
    std::cout << "D38 large-PDC recording preview matches native commit PASS\n";
}

// A channel with a negative time offset makes the parts of every other channel wait. Live input must not.
void checkLiveInputWithPeerAdvance(int block)
{
    composer::ProjectSession session(juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("D38Live-" + juce::Uuid().toString()));
    auto& engine = *te::Engine::getEngines()[0];
    auto& edit = *engine.getActiveEdits().getEdits()[0];
    auto& io = engine.getDeviceManager().getHostedAudioDeviceInterface();
    te::HostedAudioDeviceInterface::Parameters params;
    params.inputChannels = 0; params.outputChannels = 2; params.sampleRate = 48000; params.blockSize = block;
    io.initialise(params); io.prepareToPlay(params.sampleRate, params.blockSize);
    check(session.initialisePlayback().wasOk(), "Prepare live-input device");
    bool held = false;
    engine.getPluginManager().createPluginInstance = [&held](const juce::PluginDescription&, double, int, juce::String&)
        -> std::unique_ptr<juce::AudioPluginInstance>
    {
        if (held) return std::make_unique<composer::HeldNoteInstrument>();
        return std::make_unique<LatencyImpulseInstrument>();
    };
    juce::PluginDescription synth; LatencyImpulseInstrument().fillInPluginDescription(synth);
    std::vector<juce::ValueTree> notes;
    const auto played = session.trackIdentity(0);
    check(session.loadInstrument(synth).wasOk() && session.addNotes({{1, 0.25, 60, 100}}, notes).wasOk(), "Played channel with a part");
    te::MidiInputDevice* input = nullptr;
    for (const auto& device : engine.getDeviceManager().getMidiInDevices())
        if (auto* any = dynamic_cast<te::VirtualMidiInputDevice*>(device.get()); any && any->useAllInputs) input = device.get();
    check(input && session.setMidiInput(input->getDeviceID(), played).wasOk(), "Any input on the played channel");
    check(session.addTrack().wasOk() && session.addPart(1, 0).wasOk(), "Advanced channel");
    const auto advanced = session.trackIdentity(1);
    check(session.loadInstrument(synth).wasOk() && session.addNotes({{1, 0.25, 64, 100}}, notes).wasOk()
        && session.setTrackTimeOffsetMs(advanced, -180).wasOk(), "Advanced channel plays 180 ms early");
    check(session.setMidiInput({}, advanced).wasOk(), "The advanced channel takes no input");
    const int advance = 8640;

    juce::AudioBuffer<float> buffer(2, block); juce::MidiBuffer midi;
    const auto peaks = [&](int samples)
    {
        std::vector<int> found;
        for (int position = 0; position < samples; position += block)
        {
            buffer.clear(); midi.clear(); io.processBlock(buffer, midi);
            for (int i = 0; i < block; ++i) if (std::abs(buffer.getSample(0, i)) > 0.01f) found.push_back(position + i);
        }
        return found;
    };
    const auto settle = [&]
    {
        juce::MessageManager::getInstance()->runDispatchLoopUntil(60);
        check(session.initialisePlayback().wasOk(), "Settle live-input device");
        peaks(advance * 3);
    };
    const auto live = [&](const char* when)
    {
        input->handleIncomingMidiMessage(juce::MidiMessage::noteOn(1, 72, (juce::uint8) 100), input->getMPESourceID());
        const auto heard = peaks(advance * 2);
        input->handleIncomingMidiMessage(juce::MidiMessage::noteOff(1, 72), input->getMPESourceID());
        peaks(block);
        if (heard.size() != 1 || heard[0] >= block)
            throw std::runtime_error(std::string("Live note ") + when + ": expected one sound in the first block, got "
                + std::to_string(heard.size()) + " first at sample " + (heard.empty() ? "none" : std::to_string(heard[0])));
    };
    const auto parts = [&]
    {
        check(session.seek(0).wasOk() && session.play().wasOk(), "Play both parts");
        auto found = peaks(48000);
        check(session.isPlaying(), "Parts keep playing");
        return found;
    };

    session.setMonitoring(false, played); settle();
    const auto expected = parts();
    check(expected.size() == 2 && expected[1] - expected[0] == advance, "The offset separates the parts without monitoring");
    session.stop();
    session.setMonitoring(true, played); settle();
    live("while stopped");
    if (const auto monitored = parts(); monitored != expected)
    {
        std::string text = "Monitoring a channel keeps every part where it was: expected";
        for (auto at : expected) text += " " + std::to_string(at);
        text += ", got";
        for (auto at : monitored) text += " " + std::to_string(at);
        throw std::runtime_error(text);
    }
    check(edit.getTransport().getCurrentPlaybackContext()->getLatencySamples() == advance, "The graph latency is the advance, once");
    live("while playing");
    session.stop();

    // A note-off still waiting when the graph is rebuilt reaches the instrument.
    held = true;
    check(session.loadInstrument(synth, std::vector<juce::ValueTree> { played }).wasOk(), "Sustaining instrument");
    settle();
    check(session.seek(0).wasOk() && session.play().wasOk(), "Play a held note");
    const int noteOff = juce::roundToInt(1.25 * 48000 * 60 / session.tempo());
    check(!peaks(noteOff + advance / 2).empty(), "The held note sounds");
    session.setMonitoring(false, played);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(60);
    peaks(advance * 3);
    check(session.isPlaying() && peaks(advance).empty(), "A graph rebuilt while a note-off waits leaves no hanging note");
    session.stop(); engine.getPluginManager().createPluginInstance = {};
    std::cout << "D38 live input beside an advanced channel, block " << block << " PASS\n";
}

void checkPlaybackStartup()
{
    // Hosted callbacks advance sample time without waiting for a physical device clock.
    std::cout << "D38 startup uses a manually pumped clock; cold Play includes native sync timeouts, not device timing\n";
    for (double rate : {48000.0, 96000.0}) for (int block : {128, 512}) for (int latency : {0, 18667, 96000})
    {
        composer::ProjectSession session(juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("D38Startup-" + juce::Uuid().toString()));
        auto& engine = *te::Engine::getEngines()[0];
        auto& edit = *engine.getActiveEdits().getEdits()[0];
        auto& io = engine.getDeviceManager().getHostedAudioDeviceInterface();
        te::HostedAudioDeviceInterface::Parameters params;
        params.inputChannels = 0; params.outputChannels = 2; params.sampleRate = rate; params.blockSize = block;
        io.initialise(params); io.prepareToPlay(rate, block);
        check(session.initialisePlayback().wasOk(), "Prepare startup measurement device");
        engine.getPluginManager().createPluginInstance = [latency](const juce::PluginDescription& d, double, int, juce::String&)
            -> std::unique_ptr<juce::AudioPluginInstance>
        {
            if (d.isInstrument) return std::make_unique<LatencyImpulseInstrument>();
            return std::make_unique<LatencyTestEffect>(latency);
        };
        juce::PluginDescription synth, effect;
        LatencyImpulseInstrument().fillInPluginDescription(synth); LatencyTestEffect().fillInPluginDescription(effect);
        std::vector<juce::ValueTree> notes;
        check(session.loadInstrument(synth).wasOk() && session.addNotes({{0, 1, 60, 100}}, notes).wasOk()
            && session.loadEffect(effect, session.masterTrackIdentity()).wasOk(), "Startup impulse and delayed master");
        juce::MessageManager::getInstance()->runDispatchLoopUntil(120);
        check(session.initialisePlayback().wasOk(), "Settle startup device notifications");
        juce::AudioBuffer<float> buffer(2, block); juce::MidiBuffer midi;
        for (bool reuseContext : {false, true})
        {
            session.stop();
            if (!reuseContext) edit.getTransport().freePlaybackContext();
            check(session.seek(0).wasOk(), "Locate startup impulse");
            const auto begin = juce::Time::getMillisecondCounterHiRes();
            check(session.play().wasOk(), "Start measured playback");
            const auto commandMs = juce::Time::getMillisecondCounterHiRes() - begin;
            auto* context = edit.getTransport().getCurrentPlaybackContext();
            check(context && context->getLatencySamples() == latency, "Startup graph has the fixture's declared delay");
            int firstSound = -1;
            const auto renderBegin = juce::Time::getMillisecondCounterHiRes();
            for (int position = 0; position < latency + 4 * block; position += block)
            {
                buffer.clear(); midi.clear(); io.processBlock(buffer, midi);
                check(session.isPlaying(), "Measured transport remains playing");
                for (int sample = 0; sample < block; ++sample)
                    if (firstSound < 0 && std::abs(buffer.getSample(0, sample)) > 0.01f) firstSound = position + sample;
                if (position + block < latency)
                    check(std::abs(context->getAudibleTimelineTime().inSeconds()) < 1.0e-9,
                        "Audible cursor waits while actual plugin latency fills");
            }
            const auto renderMs = juce::Time::getMillisecondCounterHiRes() - renderBegin;
            if (firstSound != latency)
                throw std::runtime_error("Startup impulse: expected sample " + std::to_string(latency)
                    + ", got " + std::to_string(firstSound) + " rate " + std::to_string(rate)
                    + " block " + std::to_string(block) + " reused " + std::to_string(reuseContext));
            check(context->getAudibleTimelineTime().inSeconds() > 0, "Audible cursor advances after priming");
            std::cout << "D38 startup rate=" << rate << " block=" << block << " latency=" << latency
                << " reused=" << reuseContext << " play_ms=" << commandMs << " first_sound_sample=" << firstSound
                << " signal_delay_ms=" << firstSound * 1000.0 / rate << " render_wall_ms=" << renderMs << '\n';
        }
        session.stop(); engine.getPluginManager().createPluginInstance = {};
    }
    std::cout << "D38 startup command vs callback latency PASS; physical timing NOT VERIFIED\n";
}

void checkLatencyPlayback()
{
    checkLatencyReadingOwnership();
    checkLatencyRemoval();
    checkLatencyStopPosition();
    checkLatencyRecordingPreview();
    for (int block : {128, 256}) checkLiveInputWithPeerAdvance(block);
    for (double rate : {44100.0, 48000.0, 96000.0}) for (int block : {64, 512})
    {
        checkLatencyEdit(rate, block);
        for (double ms : {-10.0, 0.0, 10.0}) checkLatencyMidi(rate, block, ms);
    }
    std::cout << "D38 native PDC, bypass, bus, aux, master and signed audio/MIDI offsets PASS: 3 rates x 2 blocks\n";
}
