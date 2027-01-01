#include "ProjectSession.h"
#include "HostedInstrumentChecks.h"
#include <tracktion_graph/tracktion_graph.h>
#include <tracktion_engine/../3rd_party/crill/seqlock_object.h>
#include <tracktion_engine/playback/graph/tracktion_TracktionEngineNode.h>
#include "ComposerTrackMutingNode.h" // the build-local definition the engine is built with (D150)
#include <tracktion_engine/playback/graph/tracktion_EditNodeBuilder.h>
#include "TrackMidiMuteNode.h"
#include <set>
#include <iostream>
#include <stdexcept>

namespace te = tracktion;
static void check(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }

struct PedalInstrument : composer::HeldNoteInstrument
{
    bool pedal = false, keyDown = false;
    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
    {
        ++blocks;
        audio.clear();
        for (const auto item : midi)
        {
            const auto m = item.getMessage();
            if (m.isNoteOn()) { keyDown = true; held = true; ++noteOns; }
            if (m.isNoteOff()) { keyDown = false; if (!pedal) held = false; }
            if (m.isAllNotesOff()) { keyDown = false; held = false; }
            if (m.isController() && m.getControllerNumber() == 64)
            {
                pedal = m.getControllerValue() >= 64;
                if (!pedal) { sustainChannels.fetch_or(1u << (m.getChannel() - 1)); if (!keyDown) held = false; }
            }
        }
        if (held)
            for (int channel = 0; channel < audio.getNumChannels(); ++channel)
                juce::FloatVectorOperations::fill(audio.getWritePointer(channel), 0.25f, audio.getNumSamples());
    }
};
struct ConstantAudio : te::graph::Node
{
    te::graph::NodeProperties getNodeProperties() override
    { te::graph::NodeProperties p; p.hasAudio = true; p.numberOfChannels = 2; p.nodeID = 12345; return p; }
    std::vector<Node*> getDirectInputNodes() override { return {}; }
    bool isReadyToProcess() override { return true; }
    void process(ProcessContext& pc) override
    {
        auto audio = te::graph::toAudioBuffer(pc.buffers.audio);
        for (int c = 0; c < audio.getNumChannels(); ++c)
            juce::FloatVectorOperations::fill(audio.getWritePointer(c), 0.25f, audio.getNumSamples());
    }
};
struct GraphRunner
{
    te::graph::PlayHead playHead;
    te::graph::PlayHeadState playHeadState {playHead};
    te::ProcessState processState;
    te::graph::NodePlayer player;
    choc::buffer::ChannelArrayBuffer<float> audio;
    te::MidiMessageArray midi;
    double rate;
    int size;
    int64_t position = 0;
    GraphRunner(te::AudioTrack& track, double sr, int block)
        : processState(playHeadState, track.edit.tempoSequence), audio(2, block), rate(sr), size(block)
    {
        te::CreateNodeParams params {processState};
        params.sampleRate = sr; params.blockSize = block; params.includeMasterPlugins = false;
        juce::Array<te::Track*> allowed {&track}; params.allowedTracks = &allowed;
        params.implicitlyIncludeSubmixChildTracks = false;
        player.setNode(te::createNodeForEdit(track.edit, params), sr, block);
        playHead.playSyncedToRange({});
    }
    void step()
    {
        audio.clear(); midi.clear();
        juce::Range<int64_t> range(position, position + size);
        playHead.setReferenceSampleRange(range);
        processState.update(rate, range, te::ProcessState::UpdateContinuityFlags::yes);
        player.process({static_cast<choc::buffer::FrameCount>(size), range, {audio, midi}});
        position += size;
    }
    float peak() { return te::graph::toAudioBuffer(audio.getView()).getMagnitude(0, size); }
};
static bool has(const te::MidiMessageArray& midi, const std::function<bool(const juce::MidiMessage&)>& predicate)
{
    for (const auto& m : midi) if (predicate(m)) return true;
    return false;
}
static void runCase(bool solo, double rate, int block)
{
    composer::ProjectSession session(juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("D21Playback-" + juce::Uuid().toString()));
    auto& engine = *te::Engine::getEngines()[0];
    auto& edit = *engine.getActiveEdits().getEdits()[0];
    check(session.addTrack().wasOk() && session.addPart(1, 0).wasOk(), "Create second safety target");
    session.selectTrack(0);
    auto* track = te::getAudioTracks(edit)[0];
    auto* other = te::getAudioTracks(edit)[1];
    // One channel per graph: see the note about the master routing in the MPE check above.
    for (auto* channel : te::getAudioTracks(edit)) channel->getOutput().setOutputToDefaultDevice(false);
    const auto silence = [&](bool value)
    { check(session.setTrackState({solo ? other->state : track->state}, solo, value).wasOk(), "Mute/solo model operation"); };
    const auto inject = [&](const juce::MidiMessage& m) { track->injectLiveMidiMessage(m, {}); };
    auto* otherClip = dynamic_cast<te::MidiClip*>(other->getClips()[0]);
    otherClip->setMidiChannel(te::MidiChannel(2));
    otherClip->getSequence().addNote(72, te::BeatPosition::fromBeats(0), te::BeatDuration::fromBeats(8), 100, 0, nullptr);
    auto* clip = dynamic_cast<te::MidiClip*>(track->getClips()[0]);
    clip->getSequence().addNote(60, te::BeatPosition::fromBeats(0), te::BeatDuration::fromBeats(8), 100, 0, nullptr);
    edit.dispatchPendingUpdatesSynchronously();
    {
        GraphRunner runner(*track, rate, block);
        GraphRunner unrelated(*other, rate, block);
        unrelated.step();
        check(has(unrelated.midi, [](const auto& m) { return m.isNoteOn() && m.getChannel() == 2; }), "Unrelated output channel sounds");
        runner.step();
        check(has(runner.midi, [](const auto& m) { return m.isNoteOn(); }), "External graph note-on");
        // Independent output channels may share a physical port. Channel 2
        // must not receive any channel-1 mute cleanup.
        inject(juce::MidiMessage::controllerEvent(1, 64, 127));
        inject(juce::MidiMessage::noteOff(1, 60));
        runner.step();
        silence(true);
        inject(juce::MidiMessage::noteOn(1, 67, static_cast<juce::uint8>(100)));
        runner.step();
        check(!runner.midi.isAllNotesOff, "External mute never sends a device-wide cleanup flag");
        check(!has(runner.midi, [](const auto& m) { return m.isNoteOn(); }), "Suppress external transition note-on");
        check(has(runner.midi, [](const auto& m) { return m.isController() && m.getControllerNumber() == 64 && m.getControllerValue() == 0; }),
            "External sustain-only voice receives pedal release");
        check(!has(runner.midi, [](const auto& m) { return m.getChannel() == 2 || m.isAllNotesOff() || m.isAllSoundOff(); }),
            "Cleanup is explicit and channel-scoped, not port-wide");
        unrelated.step();
        check(!unrelated.midi.isAllNotesOff && !has(unrelated.midi, [](const auto& m) { return m.isNoteOff(); }),
            "Mute/solo of another track leaves the unrelated channel held");
        runner.step();
        check(runner.midi.isEmpty() && !runner.midi.isAllNotesOff, "Muted graph stays MIDI-silent");
        silence(false); runner.step();
        check(!has(runner.midi, [](const auto& m) { return m.isNoteOn(); }), "Unmute does not retrigger held clip note");
    }
    clip->getSequence().clear(nullptr);
    PedalInstrument* instrument = nullptr;
    engine.getPluginManager().createPluginInstance = [&](const juce::PluginDescription&, double, int, juce::String&)
    { auto p = std::make_unique<PedalInstrument>(); instrument = p.get(); return p; };
    juce::PluginDescription description;
    composer::HeldNoteInstrument().fillInPluginDescription(description);
    check(session.loadInstrument(description).wasOk() && instrument, "Host deterministic pedal instrument");
    clip->getSequence().addNote(60, te::BeatPosition::fromBeats(0), te::BeatDuration::fromBeats(8), 100, 0, nullptr);
    edit.dispatchPendingUpdatesSynchronously();
    {
        GraphRunner runner(*track, rate, block);
        runner.step(); check(instrument->held && runner.peak() > 0, "Hosted clip sounds");
        silence(true); runner.step();
        check(!instrument->held, "Hosted held note released at mute");
        runner.step(); silence(false); runner.step();
        check(!instrument->held && instrument->noteOns == 1 && runner.peak() == 0, "No hosted held-note retrigger");
        inject(juce::MidiMessage::noteOn(1, 67, static_cast<juce::uint8>(100)));
        silence(true); runner.step();
        check(!instrument->held && instrument->noteOns == 1, "Hosted transition-block note-on is suppressed");
        inject(juce::MidiMessage::noteOff(1, 67)); runner.step();
        silence(false); runner.step();
        check(!instrument->held && runner.peak() == 0, "Unmute after muted live note-off stays silent");
        inject(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100))); runner.step();
        inject(juce::MidiMessage::controllerEvent(1, 64, 127));
        inject(juce::MidiMessage::noteOff(1, 60)); runner.step();
        check(instrument->held && instrument->pedal && !instrument->keyDown, "Pedal-only fixture holds voice after note-off");
        silence(true); runner.step();
        check(!instrument->held && !instrument->pedal, "Mute releases pedal independently of key-down state");
        runner.step(); silence(false); runner.step();
        check(!instrument->held && runner.peak() == 0, "Pedal-only voice cannot resume on unmute");
    }
    engine.getPluginManager().createPluginInstance = {};
    // Native audio fade behavior remains untouched by our MIDI gates.
    {
        te::graph::NodePlayer player(std::make_unique<te::TrackMutingNode>(
            std::make_unique<te::TrackMuteState>(*track, false, false), std::make_unique<ConstantAudio>(), false));
        player.prepareToPlay(rate, block);
        choc::buffer::ChannelArrayBuffer<float> audio(2, block);
        te::MidiMessageArray midi;
        int64_t position = 0;
        const auto step = [&]
        { audio.clear(); midi.clear(); player.process({static_cast<choc::buffer::FrameCount>(block), {position, position + block}, {audio, midi}}); position += block; };
        step(); silence(true); step();
        auto buffer = te::graph::toAudioBuffer(audio.getView());
        for (int sample = 0; sample < block; ++sample)
            check(std::abs(buffer.getSample(0, sample) - 0.25f * (1.0f - static_cast<float>(sample) / block)) < 1e-6f, "Native one-block audio fade");
        step(); check(te::graph::toAudioBuffer(audio.getView()).getMagnitude(0, block) == 0, "Audio exact silence while muted");
        silence(false);
    }
}
struct GateFeed : te::graph::Node
{
    te::MidiMessageArray events;
    GateFeed() { events.reserve(8192); }
    te::graph::NodeProperties getNodeProperties() override
    { te::graph::NodeProperties p; p.hasMidi = true; p.hasAudio = true; p.numberOfChannels = 2; p.nodeID = 0xd21111; return p; }
    std::vector<Node*> getDirectInputNodes() override { return {}; }
    bool isReadyToProcess() override { return true; }
    void process(ProcessContext& pc) override
    { pc.buffers.audio.clear(); pc.buffers.midi.copyFrom(events); events.clear(); }
};
static void checkGateBoundaries()
{
    composer::ProjectSession session(juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("D21Gate-" + juce::Uuid().toString()));
    auto& edit = *te::Engine::getEngines()[0]->getActiveEdits().getEdits()[0];
    auto& track = *te::getAudioTracks(edit)[0];
    te::TrackMuteState mute(track, false, false);
    GraphRunner runner(track, 48000, 64);
    GateFeed* feed = nullptr;
    te::ComposerTrackMidiGate* gate = nullptr;
    const auto install = [&]
    {
        auto f = std::make_unique<GateFeed>(); feed = f.get();
        auto g = std::make_unique<te::ComposerTrackMidiGate>(track, mute, std::move(f), true); gate = g.get();
        runner.player.setNode(std::move(g), 48000, 64);
    };
    const auto step = [&] { mute.update(); runner.step(); };
    const auto setMute = [&](bool value) { track.setMute(value); edit.updateMuteSoloStatuses(); };
    const auto send = [&](const juce::MidiMessage& message, te::MPESourceID source)
    { feed->events.addMidiMessage(message, 0.0, source); };
    install();
    for (te::MPESourceID id : {11u, 22u})
    {
        send(juce::MidiMessage::noteOn(2, 60, static_cast<juce::uint8>(100)), id);
        send(juce::MidiMessage::controllerEvent(2, 64, 127), id);
        send(juce::MidiMessage::controllerEvent(2, 66, 127), id);
    }
    step();
    send(juce::MidiMessage::noteOff(2, 60), 22); step();
    install(); // Replaces the graph while notes and both pedals remain held.
    setMute(true); step();
    check(runner.midi.size() == 5 && !runner.midi.isAllNotesOff, "Graph replacement preserves source-aware key and pedal ownership");
    int notes = 0, pedals = 0;
    for (const auto& m : runner.midi)
    {
        if (m.isNoteOff()) { ++notes; check(m.mpeSourceID == 11, "Other source note-off cannot erase held MPE source"); }
        if (m.isController()) { ++pedals; check(m.mpeSourceID == 11 || m.mpeSourceID == 22, "Pedal release retains source identity"); }
    }
    check(notes == 1 && pedals == 4, "Both MPE pedal sources release independently after key-up");
    setMute(false); step();
    // Exercise a full ownership table, back-shift deletion, and collision reuse.
    std::set<te::MPESourceID> active;
    for (te::MPESourceID id = 1; id <= 2048; ++id)
    { send(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100)), id); active.insert(id); }
    step();
    for (te::MPESourceID id = 1; id <= 2048; id += 2)
    { send(juce::MidiMessage::noteOff(1, 60), id); active.erase(id); }
    step();
    for (te::MPESourceID id = 3000; id < 4024; ++id)
    { send(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100)), id); active.insert(id); }
    step();
    setMute(true); step();
    check(runner.midi.size() == static_cast<int>(active.size()), "Full ownership table retains every independent source");
    for (const auto& m : runner.midi) check(m.isNoteOff() && active.erase(m.mpeSourceID) == 1, "Hash deletion/reuse releases exactly the retained sources");
    check(active.empty(), "No source lost during full-table deletion");
    setMute(false); step();
    for (te::MPESourceID id = 1; id <= 2047; ++id)
        send(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100)), id);
    step();
    for (te::MPESourceID id : {9000u, 9001u})
        feed->events.addMidiMessage(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100)), 0.0005, id);
    step();
    check(runner.midi.size() == 2047 && !has(runner.midi, [](const auto& m) { return m.isNoteOn(); }),
        "Ownership overflow releases known voices without forwarding an untracked note-on");
    for (te::MPESourceID id = 1; id <= 511; ++id)
        send(juce::MidiMessage::controllerEvent(1, 64, 127), id);
    step();
    for (te::MPESourceID id : {9000u, 9001u})
        feed->events.addMidiMessage(juce::MidiMessage::controllerEvent(1, 64, 127), 0.0005, id);
    step();
    check(runner.midi.size() == 511 && !has(runner.midi, [](const auto& m) { return m.isController() && m.getControllerValue() != 0; }),
        "Pedal ownership overflow admits no delayed pedal-down before cleanup");
    auto* storage = gate->getProcessedOutput().midi.begin();
    for (int i = 0; i < 5000; ++i) send(juce::MidiMessage::controllerEvent(1, 1, i % 128), 0);
    step();
    check(runner.midi.isEmpty() && gate->getProcessedOutput().midi.begin() == storage,
        "Oversized MIDI burst fails closed without growing callback output storage");
    const uint8_t payload[64] {};
    send(juce::MidiMessage::createSysExMessage(payload, 64), 0); step();
    check(runner.midi.isEmpty() && gate->getProcessedOutput().midi.begin() == storage,
        "Unsupported long/SysEx payloads are not copied on the performance callback");
    auto* first = te::getAudioTracks(edit)[0];
    check(session.addTrack().wasOk(), "Legacy duplicate output fixture");
    auto* second = te::getAudioTracks(edit)[1];
    first->getOutput().setOutputToDeviceID("midiout_d21_owned_fixture");
    check(session.setMidiOutput("midiout_d21_owned_fixture", second->state).failed()
        && session.midiOutputID(second->state).isEmpty(), "Duplicate external output is rejected before opening or changing routing");
    check(session.midiOutputOwner("midiout_d21_owned_fixture", second->state) == first->getName()
        && session.midiOutputOwner("midiout_d21_owned_fixture", first->state).isEmpty(),
        "Menu ownership lookup names the owning track without blocking its own re-selection");
    second->getOutput().setOutputToDeviceID("midiout_d21_owned_fixture");
    check(session.play().failed() && !session.isPlaying(), "Legacy/restored ambiguous output ownership blocks playback");
    session.setMonitoring(true, second->state);
    check(!session.monitoring(second->state), "Ambiguous live monitoring is not enabled");
}
struct MpePedalInstrument : composer::HeldNoteInstrument
{
    bool keys[17] {}, voices[17] {};
    unsigned pedals[17] {};
    bool supportsMPE() const override { return true; }
    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
    {
        audio.clear();
        for (const auto item : midi)
        {
            const auto m = item.getMessage();
            const int channel = m.getChannel();
            if (channel < 1 || channel > 16) continue;
            if (m.isNoteOn()) { keys[channel] = voices[channel] = true; ++noteOns; }
            if (m.isNoteOff() || m.isAllNotesOff())
            { keys[channel] = false; if (!pedals[channel]) voices[channel] = false; }
            if (m.isController() && (m.getControllerNumber() == 64 || m.getControllerNumber() == 66 || m.getControllerNumber() == 121))
            {
                const auto update = [&](int c)
                {
                    const unsigned bit = m.getControllerNumber() == 64 ? 1u : 2u;
                    if (m.getControllerNumber() == 121) pedals[c] = 0;
                    else if (m.getControllerValue() >= 64) pedals[c] |= bit;
                    else pedals[c] &= ~bit;
                    if (!pedals[c] && !keys[c]) voices[c] = false;
                };
                if (channel == 1) for (int c = 2; c <= 16; ++c) update(c);
                else update(channel);
            }
        }
        held = false;
        for (int c = 1; c <= 16; ++c) if (voices[c]) held = true;
        if (held) for (int c = 0; c < audio.getNumChannels(); ++c)
            juce::FloatVectorOperations::fill(audio.getWritePointer(c), 0.25f, audio.getNumSamples());
    }
};
static void checkMpePedal(bool solo, int pedal)
{
    composer::ProjectSession session(juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("D21Mpe-" + juce::Uuid().toString()));
    auto& engine = *te::Engine::getEngines()[0];
    auto& edit = *engine.getActiveEdits().getEdits()[0];
    check(session.addTrack().wasOk(), "MPE solo target"); session.selectTrack(0);
    auto& track = *te::getAudioTracks(edit)[0];
    auto& other = *te::getAudioTracks(edit)[1];
    // These checks isolate one channel's MIDI graph. D29 routes every musical channel into the
    // master track, and a master node would pull its sibling channels into the same graph, so the
    // fixture keeps the channels on the default output. Master routing has its own checks.
    for (auto* channel : te::getAudioTracks(edit)) channel->getOutput().setOutputToDefaultDevice(false);
    MpePedalInstrument* instrument = nullptr;
    engine.getPluginManager().createPluginInstance = [&](const juce::PluginDescription&, double, int, juce::String&)
    { auto p = std::make_unique<MpePedalInstrument>(); instrument = p.get(); return p; };
    juce::PluginDescription description; composer::HeldNoteInstrument().fillInPluginDescription(description);
    check(session.loadInstrument(description).wasOk(), "MPE instrument loaded");
    {
        GraphRunner runner(track, 48000, 64); runner.step();
        const auto send = [&](const juce::MidiMessage& m, te::MPESourceID source) { track.injectLiveMidiMessage(m, source); };
        send(juce::MidiMessage::noteOn(2, 60, static_cast<juce::uint8>(100)), 11);
        send(juce::MidiMessage::noteOn(2, 60, static_cast<juce::uint8>(100)), 22);
        send(juce::MidiMessage::controllerEvent(2, pedal, 127), 22); runner.step();
        check(instrument->voices[2] && instrument->voices[3], "Distinct sources remap to separate MPE member channels");
        send(juce::MidiMessage::noteOff(2, 60), 11); send(juce::MidiMessage::noteOff(2, 60), 22); runner.step();
        check(!instrument->voices[2] && instrument->voices[3], "Sparse pedal holds only the remapped source on member channel 3");
        check(session.setTrackState({solo ? other.state : track.state}, solo, true).wasOk(), "Mute MPE voice"); runner.step();
        check(!instrument->voices[2] && !instrument->voices[3], "Pedal cleanup reaches actual remapped destination channel");
        check(session.setTrackState({solo ? other.state : track.state}, solo, false).wasOk(), "Unmute MPE voice"); runner.step();
        check(!instrument->held && runner.peak() == 0 && instrument->noteOns == 2, "MPE pedal voice cannot resume or retrigger");
    }
    engine.getPluginManager().createPluginInstance = {};
}
// D31: the whole MIDI state of the track, not only a sounding note, must be in force after a locate.
// The graph is stepped across a locate, so the message stream the instrument would receive is measured
// instead of assumed. A pedal pressed in the earlier part is the case Tracktion cannot restore alone.
static void checkMidiStateChaseRender()
{
    composer::ProjectSession session(juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("D31Chase-" + juce::Uuid().toString()));
    auto& engine = *te::Engine::getEngines()[0];
    auto& edit = *engine.getActiveEdits().getEdits()[0];
    auto& track = *te::getAudioTracks(edit)[0];
    for (auto* channel : te::getAudioTracks(edit)) channel->getOutput().setOutputToDefaultDevice(false);
    check(session.addPart(0, 16, 8).wasOk(), "D31 render second part");
    const auto beat = [](double value) { return te::BeatPosition::fromBeats(value); };
    const auto editSeconds = [&edit, &beat](double value) { return edit.tempoSequence.toTime(beat(value)).inSeconds(); };
    const auto clipAt = [&edit, &beat](double value)
    {
        auto* path = te::getAudioTracks(edit)[0];
        for (auto* item : path->getClips())
            if (auto* midi = dynamic_cast<te::MidiClip*>(item))
                if (midi->getPosition().time.getStart() <= edit.tempoSequence.toTime(beat(value))
                    && midi->getPosition().time.getEnd() > edit.tempoSequence.toTime(beat(value)))
                    return midi;
        return static_cast<te::MidiClip*>(nullptr);
    };
    auto* first = clipAt(2.0);
    auto* second = clipAt(18.0);
    check(first != nullptr && second != nullptr && first != second, "D31 two chase parts");
    first->getSequence().addControllerEvent(beat(1.0), 1, 64 << 7, nullptr);
    first->getSequence().addControllerEvent(beat(2.0), 64, 127 << 7, nullptr);
    first->getSequence().addControllerEvent(beat(3.0), te::MidiControllerEvent::pitchWheelType, 9000, nullptr);
    first->getSequence().addControllerEvent(beat(4.0), te::MidiControllerEvent::channelPressureType, 90 << 7, nullptr);
    first->getSequence().addControllerEvent(beat(1.0), 6, 42 << 7, nullptr);
    second->getSequence().addNote(60, beat(1.0), te::BeatDuration::fromBeats(2), 100, 0, nullptr);
    second->getSequence().addControllerEvent(beat(1.0), 7, 99 << 7, nullptr);
    edit.dispatchPendingUpdatesSynchronously();
    session.refreshMidiChase();

    const auto isController = [](const juce::MidiMessage& m, int number, int value)
    { return m.isController() && m.getControllerNumber() == number && m.getControllerValue() == value; };
    const auto isAnyController = [](const juce::MidiMessage& m, int number)
    { return m.isController() && m.getControllerNumber() == number; };
    const auto count = [](const te::MidiMessageArray& midi, const std::function<bool(const juce::MidiMessage&)>& predicate)
    {
        int found = 0;
        for (const auto& m : midi) if (predicate(m)) ++found;
        return found;
    };
    const double rate = 44100.0;
    const int block = 256;
    const auto samplesFor = [rate](double beats) { return static_cast<int64_t>(beats * 0.5 * rate); };
    const auto locate = [&](GraphRunner& runner, double beats)
    {
        const auto target = samplesFor(beats);
        runner.position = target;
        runner.playHead.setReferenceSampleRange({target, target + 256});
        runner.playHead.setUserIsDragging(false);   // the same jump flag a real seek raises
    };
    {
        GraphRunner runner(track, rate, block);
        runner.step();
        check(count(runner.midi, [&](const auto& m) { return isAnyController(m, 64); }) == 0,
              "D31 state from a later part is never sent at the project start");

        locate(runner, 8.0);   // still inside the first part: Tracktion replays its own controllers
        runner.step();
        check(count(runner.midi, [&](const auto& m) { return isController(m, 64, 127); }) == 1,
              "D31 a pedal from the playing part is not duplicated");

        locate(runner, 18.0);  // into the second part, whose own content has no pedal
        runner.step();
        check(count(runner.midi, [&](const auto& m) { return isController(m, 64, 127); }) == 1,
              "D31 the pedal held from the earlier part reaches the instrument");
        check(count(runner.midi, [&](const auto& m) { return isController(m, 1, 64); }) == 1,
              "D31 modulation from the earlier part reaches the instrument");
        check(count(runner.midi, [](const auto& m) { return m.isPitchWheel(); }) == 1,
              "D31 pitch bend from the earlier part reaches the instrument");
        check(count(runner.midi, [](const auto& m) { return m.isChannelPressure(); }) == 1,
              "D31 channel pressure from the earlier part reaches the instrument");
        check(count(runner.midi, [](const auto& m) { return m.isNoteOn() && m.getNoteNumber() == 60; }) == 1,
              "D31 Tracktion still chases the note of the playing part");
        check(count(runner.midi, [&](const auto& m) { return isAnyController(m, 6); }) == 0,
              "D31 RPN data entry is never replayed on its own");
        check(count(runner.midi, [&](const auto& m) { return isAnyController(m, 7); }) == 1,
              "D31 state owned by the playing part is sent once by Tracktion");
        int pedalIndex = -1, noteIndex = -1;
        for (int i = 0; i < runner.midi.size(); ++i)
        {
            const juce::MidiMessage& message = runner.midi[i];
            if (pedalIndex < 0 && isController(message, 64, 127)) pedalIndex = i;
            if (noteIndex < 0 && message.isNoteOn() && message.getNoteNumber() == 60) noteIndex = i;
        }
        check(pedalIndex >= 0 && noteIndex >= 0 && pedalIndex < noteIndex,
              "D31 chased state arrives before the note that needs it");

        check(session.setMidiChaseEnabled(false).wasOk(), "D31 turn chase off");
        locate(runner, 18.0);
        runner.step();
        // The D21 gate may emit its own pedal release at 0; only the chased on-state is ours.
        check(count(runner.midi, [&](const auto& m) { return isController(m, 64, 127); }) == 0,
              "D31 with chase off the earlier pedal is not restored");
        check(count(runner.midi, [&](const auto& m) { return isAnyController(m, 1); }) == 0,
              "D31 with chase off no earlier controller is restored");
        check(session.setMidiChaseEnabled(true).wasOk(), "D31 turn chase back on");
        locate(runner, 18.0);
        runner.step();
        check(count(runner.midi, [&](const auto& m) { return isController(m, 64, 127); }) == 1,
              "D31 turning the setting back on restores the pedal");
        juce::ignoreUnused(editSeconds);
    }
}

// D28 follow-up: two authored controller points ramp in playback. The real track graph is stepped and
// the values it emits are measured: intermediate values in order, the bend heard as painted, switches
// held, a locate inside the ramp resuming on the curve, and the same stream at two block sizes.
static void checkControllerRampRender()
{
    namespace controller = composer::controller;
    composer::ProjectSession session(juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("D28Ramp-" + juce::Uuid().toString()));
    auto& engine = *te::Engine::getEngines()[0];
    auto& edit = *engine.getActiveEdits().getEdits()[0];
    auto& track = *te::getAudioTracks(edit)[0];
    for (auto* channel : te::getAudioTracks(edit)) channel->getOutput().setOutputToDefaultDevice(false);
    const auto part = session.selectedPart();
    check(session.setControllerPoints(part, 1, {{1.0, 0}, {3.0, 127}}).wasOk(), "D28 ramp: CC1 from 0 to 127");
    check(session.setControllerPoints(part, 64, {{1.0, 0}, {3.0, 127}}).wasOk(), "D28 ramp: a sustain switch");
    check(session.setControllerPoints(part, controller::pitchBendType, {{1.0, 16383}, {3.0, 0}}).wasOk(), "D28 ramp: a falling bend");
    edit.dispatchPendingUpdatesSynchronously();
    struct Value { double time; int value; };
    const double rate = 48000.0;
    const auto beatOf = [&](double seconds) { return edit.tempoSequence.toBeats(te::TimePosition::fromSeconds(seconds)).inBeats(); };
    const auto play = [&](int block, double fromBeat, double toBeat, const std::function<bool(const juce::MidiMessage&)>& wanted,
                          const std::function<int(const juce::MidiMessage&)>& valueOf)
    {
        std::vector<Value> values;
        GraphRunner runner(track, rate, block);
        runner.step();
        const auto start = static_cast<int64_t>(edit.tempoSequence.toTime(te::BeatPosition::fromBeats(fromBeat)).inSeconds() * rate);
        runner.position = start;
        runner.playHead.setReferenceSampleRange({start, start + block});
        runner.playHead.setUserIsDragging(false);
        while (beatOf(static_cast<double>(runner.position) / rate) < toBeat)
        {
            const auto blockStart = static_cast<double>(runner.position) / rate;
            runner.step();
            for (const auto& m : runner.midi)
                if (wanted(m)) values.push_back({blockStart + m.getTimeStamp(), valueOf(m)});
        }
        return values;
    };
    const auto cc = [](int number) { return [number](const juce::MidiMessage& m) { return m.isController() && m.getControllerNumber() == number; }; };
    const auto ccValue = [](const juce::MidiMessage& m) { return m.getControllerValue(); };
    const auto bendValue = [](const juce::MidiMessage& m) { return m.getPitchWheelValue(); };
    const auto isBend = [](const juce::MidiMessage& m) { return m.isPitchWheel(); };

    const auto ramp = play(256, 0.0, 3.5, cc(1), ccValue);
    const auto ascending = std::is_sorted(ramp.begin(), ramp.end(), [](const Value& a, const Value& b) { return a.value < b.value; });
    const auto inside = std::count_if(ramp.begin(), ramp.end(), [&](const Value& v) { return beatOf(v.time) > 1.01 && beatOf(v.time) < 2.99; });
    check(ramp.size() > 100 && ascending && inside > 100 && ramp.front().value == 0 && ramp.back().value == 127,
          "D28 two distant CC1 points play every intermediate value, in order");
    const auto near = [&](const std::vector<Value>& values, double beat)
    {
        const Value* best = nullptr;
        for (const auto& v : values) if (beatOf(v.time) <= beat + 1.0e-6) best = &v;
        return best != nullptr ? best->value : -1;
    };
    check(std::abs(near(ramp, 2.0) - 64) <= 1, "D28 the straight ramp is halfway at its middle");
    const auto other = play(64, 0.0, 3.5, cc(1), ccValue);
    bool same = other.size() == ramp.size();
    for (size_t i = 0; same && i < ramp.size(); ++i)
        same = other[i].value == ramp[i].value && std::abs(other[i].time - ramp[i].time) <= 1.5 / rate;
    check(same, "D28 the ramp is the same stream at 64 and 256 sample blocks");

    const auto pedal = play(256, 0.0, 3.5, cc(64), ccValue);
    check(std::all_of(pedal.begin(), pedal.end(), [](const Value& v) { return v.value == 0 || v.value == 127; }) && pedal.size() <= 3,
          "D28 a switch controller stays a held step");
    const auto bend = play(256, 0.0, 3.5, isBend, bendValue);
    check(bend.size() > 100 && bend.front().value == 16383 && bend.back().value == 0
          && std::is_sorted(bend.begin(), bend.end(), [](const Value& a, const Value& b) { return a.value > b.value; })
          && std::abs(near(bend, 2.0) - 8192) <= 140,
          "D28 pitch bend descends through 14-bit values");

    const auto resumed = play(256, 2.0, 2.05, cc(1), ccValue);
    check(!resumed.empty() && std::abs(resumed.front().value - 64) <= 2, "D28 a locate inside the ramp resumes on its value");

    // Bend the segment: the played middle follows the painted curve.
    check(session.setControllerPoints(part, 1, {{1.0, 0, 0.5}, {3.0, 127}}).wasOk(), "D28 bend the CC1 segment");
    edit.dispatchPendingUpdatesSynchronously();
    const auto bent = play(256, 0.0, 3.5, cc(1), ccValue);
    const auto expected = juce::roundToInt(controller::valueAt(session.controllerPoints(part, 1), 1, 2.0));
    check(std::abs(expected - 64) > 10 && std::abs(near(bent, 2.0) - expected) <= 1,
          "D28 a bent segment plays the value its curve paints");
}

// D06.2: Play via in the real track graph. The chord lane is voiced, published and played by the
// target track's own graph: sample-accurate note ons and offs beside the track's parts, the chord in
// force started on a locate, everything released on stop, the track's mute obeyed, and nothing
// written into the parts.
static void checkChordPlayViaRender()
{
    composer::ProjectSession session(juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("D062PlayVia-" + juce::Uuid().toString()));
    auto& engine = *te::Engine::getEngines()[0];
    auto& edit = *engine.getActiveEdits().getEdits()[0];
    auto& track = *te::getAudioTracks(edit)[0];
    for (auto* channel : te::getAudioTracks(edit)) channel->getOutput().setOutputToDefaultDevice(false);
    const auto named = [](const char* text) { return *composer::chord::parse(text); };
    check(session.addChord(2, 4, named("C")).wasOk() && session.addChord(4, 6, named("F")).wasOk(), "D06.2 two chords");
    edit.dispatchPendingUpdatesSynchronously();
    const double rate = 44100.0;
    const int block = 256;
    const auto samplesFor = [rate](double beats) { return static_cast<int64_t>(beats * 0.5 * rate); }; // 120 bpm
    struct Heard { int64_t sample; int pitch; bool on; };
    const auto run = [&](GraphRunner& runner, double untilBeat)
    {
        std::vector<Heard> heard;
        while (runner.position < samplesFor(untilBeat))
        {
            const auto start = runner.position;
            runner.step();
            for (const auto& m : runner.midi)
                if (m.isNoteOn() || m.isNoteOff())
                    heard.push_back({ start + juce::roundToInt(m.getTimeStamp() * rate), m.getNoteNumber(), m.isNoteOn() });
        }
        return heard;
    };
    const auto locate = [&](GraphRunner& runner, double beats)
    {
        const auto target = samplesFor(beats);
        runner.position = target;
        runner.playHead.setReferenceSampleRange({target, target + 256});
        runner.playHead.setUserIsDragging(false);
    };
    const auto pitches = [](const std::vector<Heard>& heard, bool on)
    {
        std::multiset<int> found;
        for (const auto& h : heard) if (h.on == on) found.insert(h.pitch);
        return found;
    };
    {
        GraphRunner runner(track, rate, block);
        check(run(runner, 7.0).empty(), "D06.2 with Play via None the chord track makes no sound");
    }
    check(session.setChordPlayVia(session.trackIdentity(0)).wasOk(), "D06.2 Play via the track");
    {
        GraphRunner runner(track, rate, block);
        const auto heard = run(runner, 7.0);
        check(heard.size() == 12, "D06.2 two triads: six note ons and six note offs");
        const std::multiset<int> c { 60, 64, 67 }, f { 60, 65, 69 };
        std::multiset<int> firstOn, secondOn, firstOff, secondOff;
        bool accurate = true, offBeforeOn = true;
        int lastOffAtChange = -1, firstOnAtChange = -1;
        for (int i = 0; i < static_cast<int>(heard.size()); ++i)
        {
            const auto& h = heard[static_cast<size_t>(i)];
            const auto at = [&h](int64_t sample) { return std::abs(h.sample - sample) <= 1; };
            if (h.on && at(samplesFor(2))) firstOn.insert(h.pitch);
            else if (!h.on && at(samplesFor(4))) { firstOff.insert(h.pitch); lastOffAtChange = i; }
            else if (h.on && at(samplesFor(4))) { secondOn.insert(h.pitch); if (firstOnAtChange < 0) firstOnAtChange = i; }
            else if (!h.on && at(samplesFor(6))) secondOff.insert(h.pitch);
            else accurate = false;
        }
        offBeforeOn = lastOffAtChange >= 0 && firstOnAtChange >= 0 && lastOffAtChange < firstOnAtChange;
        check(accurate && firstOn == c && firstOff == c && secondOn == f && secondOff == f,
              "D06.2 each chord starts and ends on its beat, to the sample");
        check(offBeforeOn, "D06.2 at a chord change the old chord is released before the new one starts");

        locate(runner, 3.0);
        runner.step();
        std::multiset<int> located;
        for (const auto& m : runner.midi) if (m.isNoteOn()) located.insert(m.getNoteNumber());
        check(located == c, "D06.2 a locate inside a chord starts it at once");
        runner.playHead.stop();
        runner.step();
        std::multiset<int> released;
        for (const auto& m : runner.midi) if (m.isNoteOff()) released.insert(m.getNoteNumber());
        // The D21 gate releases the notes it owns on a stop as well, so each release may arrive twice.
        check(std::set<int>(released.begin(), released.end()) == std::set<int>(c.begin(), c.end())
                  && !has(runner.midi, [](const auto& m) { return m.isNoteOn(); }),
              "D06.2 stopping releases the chord");
        runner.step();
        check(!has(runner.midi, [](const auto& m) { return m.isNoteOn() || m.isNoteOff(); }), "D06.2 a stopped transport sends nothing more");
    }
    {
        // The target's mute applies: the D21 gate sits after the chord node.
        check(session.setTrackState({ track.state }, false, true).wasOk(), "D06.2 mute the target");
        GraphRunner runner(track, rate, block);
        check(pitches(run(runner, 7.0), true).empty(), "D06.2 a muted target plays no chord");
        check(session.setTrackState({ track.state }, false, false).wasOk(), "D06.2 unmute the target");
    }
    {
        // A lane edit while the graph exists is picked up: the snapshot is republished, not the graph rebuilt.
        GraphRunner runner(track, rate, block);
        check(session.addChord(0, 2, named("G")).wasOk(), "D06.2 a chord at the start");
        const auto heard = run(runner, 1.0);
        check(pitches(heard, true) == std::multiset<int>({ 55, 59, 62 }), "D06.2 the new chord plays in the same graph");
        check(session.setChordPlayVia({}).wasOk(), "D06.2 Play via None");
        runner.step();
        std::multiset<int> released;
        for (const auto& m : runner.midi) if (m.isNoteOff()) released.insert(m.getNoteNumber());
        check(released == std::multiset<int>({ 55, 59, 62 }), "D06.2 Play via None releases what sounds");
        check(pitches(run(runner, 7.0), true).empty(), "D06.2 and nothing plays afterwards");
    }
    for (const auto& part : session.parts())
        check(session.notes(part.identity).empty(), "D06.2 nothing is written into the target's parts");
}

// F07: a part deleted while its note sounds is released once the graph is rebuilt (Tracktion's own release, kept). The rebuilt track finds its node
// in the replaced graph through an index (Source/CombiningNodeLookup.h); the graph is rebuilt twice in a row, so the
// second lookup starts from an index built for the first.
static void checkRemovedPartReleasesNote()
{
    composer::ProjectSession session(juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("F07Release-" + juce::Uuid().toString()));
    auto& engine = *te::Engine::getEngines()[0];
    auto& edit = *engine.getActiveEdits().getEdits()[0];
    auto& track = *te::getAudioTracks(edit)[0];
    for (auto* channel : te::getAudioTracks(edit)) channel->getOutput().setOutputToDefaultDevice(false);
    const auto part = session.selectedPart();
    std::vector<juce::ValueTree> added;
    check(session.addNotes({{0.0, 8.0, 90, 100}, {0.0, 8.0, 91, 100}}, added).wasOk(), "F07 two long notes");
    check(session.addPart(0, 16, 4).wasOk(), "F07 a later part on the same track");
    // Tracktion releases the notes of a vanished part only for parts played by its looping MIDI node (no proxy).
    for (auto* clip : track.getClips()) if (auto* midi = dynamic_cast<te::MidiClip*>(clip)) midi->setUsesProxy(false);
    edit.dispatchPendingUpdatesSynchronously();
    const double rate = 48000.0;
    const int block = 256;
    GraphRunner runner(track, rate, block);
    const auto rebuild = [&]
    {
        te::CreateNodeParams params {runner.processState};
        params.sampleRate = rate; params.blockSize = block; params.includeMasterPlugins = false;
        juce::Array<te::Track*> allowed {&track}; params.allowedTracks = &allowed;
        params.implicitlyIncludeSubmixChildTracks = false;
        runner.player.setNode(te::createNodeForEdit(edit, params), rate, block);
    };
    const auto heard = [&](int blocks, const std::function<bool(const juce::MidiMessage&)>& wanted)
    {
        bool found = false;
        for (int i = 0; i < blocks; ++i) { runner.step(); found |= has(runner.midi, wanted); }
        return found;
    };
    check(heard(40, [](const auto& m) { return m.isNoteOn() && m.getNoteNumber() == 90; }), "F07 the note sounds");
    rebuild(); // the index now describes this graph
    check(!heard(4, [](const auto& m) { return m.isNoteOff() || m.isAllNotesOff(); }), "F07 a rebuild alone releases nothing");
    check(session.deleteParts({part}).wasOk(), "F07 delete the sounding part");
    edit.dispatchPendingUpdatesSynchronously();
    rebuild();
    check(heard(4, [](const auto& m) { return (m.isNoteOff() && m.getNoteNumber() == 90) || m.isAllNotesOff(); }),
          "F07 the deleted part's note is released");
}

void checkTrackStatePlayback()
{
    checkRemovedPartReleasesNote();
    checkControllerRampRender();
    checkGateBoundaries();
    for (bool solo : {false, true}) for (int pedal : {64, 66}) checkMpePedal(solo, pedal);
    int cases = 0;
    for (bool solo : {false, true})
        for (double rate : {44100.0, 48000.0, 96000.0})
            for (int block : {64, 512}) { runCase(solo, rate, block); ++cases; }
    checkMidiStateChaseRender();
    checkChordPlayViaRender();
    std::cout << "D21 playback safety PASS: " << cases << " mute/solo rate/block cases\n"
              << "D31 MIDI state chase render PASS\n"
              << "D06.2 chord Play via render PASS\n"
              << "D28 controller ramp render PASS\n"
              << "F07 deleted part releases its note PASS\n";
}

#include "LatencyPlaybackChecks.h"
#include "LiveChangePlaybackChecks.h"
#include "TrackKindPlaybackChecks.h"
#include "AudioEditingPlaybackChecks.h"
#include "AudioFadePlaybackChecks.h"
#include "StretchPlaybackChecks.h"
#include "AudioQuantisePlaybackChecks.h"
#include "StretchModePlaybackChecks.h"
#include "TranspositionPlaybackChecks.h"
#include "AraPlaybackChecks.h"
#include "TrackAraChecks.h"
#include "AudioProcessPlaybackChecks.h"
#include "GainCurvePlaybackChecks.h"
#include "GluePlaybackChecks.h"
#include "RenderPlaybackChecks.h"
#include "OfflineEffectChecks.h"
#include "FreezePlaybackChecks.h"
#include "RackUndoPlaybackChecks.h"
#include "BouncePlaybackChecks.h"
#include "MergePlaybackChecks.h"
#include "TrackInputChecks.h"
#include "TrackDisable.h"
#include "DisablePlaybackChecks.h"
#include "InstrumentOutputChecks.h"
#include "LinkedTrackChecks.h"
#include "InstrumentRecallPlaybackChecks.h"
#include "ConversionMeteringChecks.h"
#include "MixAccuracyChecks.h"
#include "InvalidSamplesPlaybackChecks.h"
