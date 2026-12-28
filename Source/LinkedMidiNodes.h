#pragma once
#include "LinkedNotes.h"
#include "LinkedTracks.h"

// D151: included by the build-local Tracktion playback TU. What a linked track's MIDI nodes send to its link node
// leaves on a bus of the instrument, as a sidechain does, and joins the instrument's input past every node of the
// instrument track; Tracktion's bus and SummingNode keep the sources aligned. No allocation, lock or I/O on the audio
// thread: MIDI storage is reserved in prepareToPlay.
namespace tracktion::inline engine
{
constexpr int composerLinkedMidiCapacity = 8192;

// Every channel message of a linked track on the track's channel, before its gate and its MIDI nodes.
class ComposerLinkedChannelNode final : public tracktion::graph::Node
{
public:
    ComposerLinkedChannelNode (std::unique_ptr<Node> source, int midiChannel) : input (std::move (source)), channel (midiChannel)
    {
        setOptimisations ({ tracktion::graph::ClearBuffers::no, tracktion::graph::AllocateAudioBuffer::no });
    }
    tracktion::graph::NodeProperties getNodeProperties() override
    {
        auto props = input->getNodeProperties();
        hash_combine (props.nodeID, 0xD15101u);
        return props;
    }
    std::vector<Node*> getDirectInputNodes() override { return { input.get() }; }
    bool isReadyToProcess() override { return input->hasProcessed(); }
    void prepareToPlay (const tracktion::graph::PlaybackInitialisationInfo&) override { preparedMidi.reserve (composerLinkedMidiCapacity); }
    void process (ProcessContext& pc) override
    {
        const auto source = input->getProcessedOutput();
        setAudioOutput (input.get(), source.audio);
        if (! prepared) { pc.buffers.midi.swapWith (preparedMidi); prepared = true; }
        pc.buffers.midi.clear();
        pc.buffers.midi.isAllNotesOff = source.midi.isAllNotesOff;
        for (const auto& message : source.midi)
        {
            if (message.getRawDataSize() > 3) continue; // the gate after this node drops them anyway
            pc.buffers.midi.add (message);
            if (message.getChannel() > 0) pc.buffers.midi[pc.buffers.midi.size() - 1].setChannel (channel);
        }
    }
private:
    std::unique_ptr<Node> input;
    const int channel;
    MidiMessageArray preparedMidi;
    bool prepared = false;
};

// What the link node lets through: MIDI alone, under the linked track's own source ID.
class ComposerLinkedSourceNode final : public tracktion::graph::Node
{
public:
    ComposerLinkedSourceNode (std::shared_ptr<Node> source, MPESourceID id) : input (std::move (source)), sourceID (id) {}
    tracktion::graph::NodeProperties getNodeProperties() override
    {
        tracktion::graph::NodeProperties props;
        const auto source = input->getNodeProperties();
        props.hasMidi = true;
        props.latencyNumSamples = source.latencyNumSamples;
        props.nodeID = source.nodeID;
        hash_combine (props.nodeID, 0xD15102u);
        return props;
    }
    std::vector<Node*> getDirectInputNodes() override { return { input.get() }; }
    bool isReadyToProcess() override { return input->hasProcessed(); }
    void prepareToPlay (const tracktion::graph::PlaybackInitialisationInfo&) override { preparedMidi.reserve (composerLinkedMidiCapacity); }
    void process (ProcessContext& pc) override
    {
        if (! prepared) { pc.buffers.midi.swapWith (preparedMidi); prepared = true; }
        pc.buffers.midi.clear();
        for (const auto& message : input->getProcessedOutput().midi)
        {
            pc.buffers.midi.add (message);
            pc.buffers.midi[pc.buffers.midi.size() - 1].mpeSourceID = sourceID;
        }
    }
private:
    std::shared_ptr<Node> input;
    const MPESourceID sourceID;
    MidiMessageArray preparedMidi;
    bool prepared = false;
};

inline int composerLinkedBusID (EditItemID instrument)
{
    size_t id = 0xD15103u;
    hash_combine (id, instrument.getRawID());
    return static_cast<int> (id);
}

// The end of a linked track's chain: its MIDI on the instrument's bus, nothing for the track's own output.
inline std::unique_ptr<tracktion::graph::Node> composerLinkedSend (std::shared_ptr<tracktion::graph::Node> node, const Plugin& link)
{
    const auto instrument = EditItemID::fromString (link.state[composer::rackNode::linkInstrumentID].toString());
    auto source = makeNode<ComposerLinkedSourceNode> (std::move (node), composer::linkedTrack::sourceID (link));
    std::shared_ptr<tracktion::graph::Node> send = makeNode<SendNode> (std::move (source), composerLinkedBusID (instrument));
    return makeNode<ComposerModulatorSinkNode> (std::move (send), static_cast<size_t> (link.itemID.getRawID()));
}

// The instrument's input when other tracks play it: its own MIDI and theirs, each note owned by who plays it. All of it
// leaves under one source ID: the linked tracks chose their channels, so Tracktion must not move them for MPE.
class ComposerLinkedInputNode final : public tracktion::graph::Node
{
public:
    ComposerLinkedInputNode (std::unique_ptr<Node> sum, tracktion::graph::ConnectedNode* rackInput, EditItemID instrument,
                             std::shared_ptr<composer::linkedTrack::HeldNotes> state)
        : connected (rackInput), input (std::move (sum)), instrumentID (static_cast<size_t> (instrument.getRawID())), held (std::move (state))
    {
        setOptimisations ({ tracktion::graph::ClearBuffers::no, tracktion::graph::AllocateAudioBuffer::no });
    }
    tracktion::graph::NodeProperties getNodeProperties() override
    {
        auto props = input->getNodeProperties();
        props.hasMidi = true;
        hash_combine (props.nodeID, instrumentID);
        hash_combine (props.nodeID, 0xD15104u);
        return props;
    }
    std::vector<Node*> getDirectInputNodes() override { return { input.get() }; }
    bool isReadyToProcess() override { return input->hasProcessed(); }
    void prepareToPlay (const tracktion::graph::PlaybackInitialisationInfo&) override { preparedMidi.reserve (composerLinkedMidiCapacity); }
    void process (ProcessContext& pc) override
    {
        using composer::linkedTrack::HeldNotes;
        const auto source = input->getProcessedOutput();
        setAudioOutput (input.get(), source.audio);
        auto& out = pc.buffers.midi;
        if (! prepared) { out.swapWith (preparedMidi); prepared = true; }
        out.clear();
        const auto release = [&out] (int key, double time)
        {
            if (key < HeldNotes::notes) out.addMidiMessage (juce::MidiMessage::noteOff (key / 128 + 1, key % 128), time, playedID);
            else out.addMidiMessage (juce::MidiMessage::controllerEvent ((key - HeldNotes::notes) / 2 + 1, (key - HeldNotes::notes) % 2 ? 66 : 64, 0), time, playedID);
        };
        held->settle ([&] (int key) { release (key, 0.0); });
        out.isAllNotesOff = source.midi.isAllNotesOff;
        if (source.midi.isAllNotesOff) held->clear();
        for (const auto& message : source.midi)
        {
            const auto id = message.mpeSourceID;
            const int channel = message.getChannel(), controller = message.isController() ? message.getControllerNumber() : -1;
            const auto pass = [&]
            {
                out.add (message);
                out[out.size() - 1].mpeSourceID = playedID;
            };
            if (message.isNoteOn()) { held->press (id, HeldNotes::noteKey (channel, message.getNoteNumber())); pass(); }
            else if (message.isNoteOff()) { if (held->lift (id, HeldNotes::noteKey (channel, message.getNoteNumber()))) pass(); }
            else if (controller == 64 || controller == 66)
            {
                const auto key = HeldNotes::pedalKey (channel, controller == 66);
                if (message.getControllerValue() >= 64) { held->press (id, key); pass(); }
                else if (held->lift (id, key)) pass();
            }
            else if (message.isAllNotesOff() || message.isAllSoundOff())
            {
                if (held->liftChannel (id, channel - 1, [&] (int key) { release (key, message.getTimeStamp()); })) pass();
            }
            else pass();
        }
    }
    tracktion::graph::ConnectedNode* const connected; // the rack builder adds the instrument's cables to it
private:
    static constexpr MPESourceID playedID = 0x7fffffffu;
    std::unique_ptr<Node> input;
    const size_t instrumentID;
    std::shared_ptr<composer::linkedTrack::HeldNotes> held;
    MidiMessageArray preparedMidi;
    bool prepared = false;
};

// Set when a graph is built, for the instruments in it.
inline composer::linkedTrack::Index& composerLinkedIndex() { static composer::linkedTrack::Index links; return links; }

// Wraps the input of an instrument that other tracks play. The first graph without them keeps the node, to release what
// they held.
inline std::unique_ptr<tracktion::graph::Node> composerLinkedInput (Plugin& plugin, std::unique_ptr<tracktion::graph::Node> node, bool rendering,
                                                                    tracktion::graph::ConnectedNode* connected = nullptr)
{
    using composer::linkedTrack::HeldNotes;
    struct Playing { std::weak_ptr<HeldNotes> state; bool linked = false; };
    static std::map<std::pair<const Edit*, uint64_t>, Playing> playing; // live graphs only; message thread
    const auto& links = composerLinkedIndex();
    const auto found = links.find (plugin.itemID.getRawID());
    const bool linked = found != links.end();
    std::shared_ptr<HeldNotes> before;
    const auto key = std::make_pair (static_cast<const Edit*> (&plugin.edit), static_cast<uint64_t> (plugin.itemID.getRawID()));
    if (! rendering)
        if (const auto last = playing.find (key); last != playing.end())
        {
            before = last->second.state.lock();
            if (before == nullptr || (! linked && ! last->second.linked && before->isSettled())) { playing.erase (last); before = nullptr; }
        }
    if (! linked && before == nullptr) return node;
    auto state = std::make_shared<HeldNotes> (linked ? found->second : std::vector<uint32_t>(), before);
    if (! rendering)
    {
        std::erase_if (playing, [] (const auto& entry) { return entry.second.state.expired(); });
        playing[key] = { state, linked };
    }
    if (linked)
    {
        auto sum = std::make_unique<SummingNode>();
        sum->addInput (std::move (node));
        sum->addInput (makeNode<ReturnNode> (composerLinkedBusID (plugin.itemID), std::make_optional (static_cast<size_t> (plugin.itemID.getRawID()))));
        node = std::move (sum);
    }
    return makeNode<ComposerLinkedInputNode> (std::move (node), connected, plugin.itemID, std::move (state));
}
}
