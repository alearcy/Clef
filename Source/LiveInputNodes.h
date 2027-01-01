#pragma once
#include "ClipAdvanceNode.h"
#include "LiveInputGate.h"
#include "TrackLatencyNode.h"

// D38: included by the build-local Tracktion playback TU. Live MIDI on a monitored track sounds at once, even while
// another track's negative time offset makes the parts of every other track wait.
namespace tracktion::inline engine
{
// Marks what arrives from the track's MIDI inputs, so ComposerTrackLatencyNode can tell it from the parts, and lets it
// pass only while the track monitors (D67). When the gate closes, the keys and pedals still down are released.
class ComposerLiveMidiNode final : public tracktion::graph::Node
{
public:
    ComposerLiveMidiNode (std::unique_ptr<Node> source, std::shared_ptr<composer::liveInput::Gate> trackGate)
        : input (std::move (source)), gate (std::move (trackGate))
    {
        setOptimisations ({ tracktion::graph::ClearBuffers::no, tracktion::graph::AllocateAudioBuffer::no });
    }
    tracktion::graph::NodeProperties getNodeProperties() override
    {
        auto props = input->getNodeProperties();
        if (props.nodeID != 0) hash_combine (props.nodeID, 0xD38002u);
        return props;
    }
    std::vector<Node*> getDirectInputNodes() override { return { input.get() }; }
    bool isReadyToProcess() override { return input->hasProcessed(); }
    void prepareToPlay (const tracktion::graph::PlaybackInitialisationInfo&) override { preparedMidi.reserve (4096); }
    void process (ProcessContext& pc) override
    {
        const auto source = input->getProcessedOutput();
        setAudioOutput (input.get(), source.audio);
        if (! prepared) { pc.buffers.midi.swapWith (preparedMidi); prepared = true; }
        auto& out = pc.buffers.midi;
        out.clear();
        if (gate->open.load (std::memory_order_acquire))
        {
            out.copyFrom (source.midi);
            if (source.midi.isAllNotesOff) gate->count = 0;
            for (const auto& message : source.midi)
                if (message.isNoteOnOrOff()) gate->set (keyOf (message, false, message.getNoteNumber()), message.isNoteOn());
                else if (message.isSustainPedalOn() || message.isSostenutoPedalOn()) gate->set (keyOf (message, true, message.getControllerNumber()), true);
                else if (message.isSustainPedalOff() || message.isSostenutoPedalOff()) gate->set (keyOf (message, true, message.getControllerNumber()), false);
        }
        else
        {
            for (size_t i = 0; i < gate->count; ++i)
            {
                const auto key = gate->down[i];
                const int channel = int ((key >> 8) & 0xff), number = int (key & 0x7f);
                out.addMidiMessage ((key & pedal) != 0 ? juce::MidiMessage::controllerEvent (channel, number, 0)
                                                       : juce::MidiMessage::noteOff (channel, number),
                                    0.0, MPESourceID (key >> 16));
            }
            gate->count = 0;
        }
        for (auto& message : out) message.composerAttack.live = true;
    }
private:
    static constexpr juce::uint64 pedal = 0x80;
    static juce::uint64 keyOf (const MidiMessageWithSource& message, bool isPedal, int number)
    {
        return (juce::uint64 (message.mpeSourceID) << 16) | (juce::uint64 (message.getChannel()) << 8)
             | (isPedal ? pedal : 0) | juce::uint64 (number);
    }
    std::unique_ptr<Node> input;
    std::shared_ptr<composer::liveInput::Gate> gate;
    MidiMessageArray preparedMidi;
    bool prepared = false;
};

// How far the most advanced channel plays ahead, for a MIDI track that has a live input (heard
// now or not, so that monitoring it changes nothing here); 0 leaves the wait to PDC.
// Message thread, graph construction only.
inline int composerPeerAdvance (AudioTrack& track, const CreateNodeParams& params, bool playsLiveInput)
{
    if (! playsLiveInput || params.forRendering
        || composer::trackRole::read (track.state) != composer::trackRole::Role::hybrid
        || composer::trackKind::read (track.state) != composer::trackKind::Kind::midi)
        return 0;
    // An Articulation Split reads its parts ahead of the track's MIDI, on the undelayed clock.
    for (auto* plugin : track.pluginList)
        if (auto* rack = dynamic_cast<RackInstance*> (plugin); rack != nullptr && rack->type != nullptr)
            for (auto* child : rack->type->getPlugins())
                if (dynamic_cast<composer::rackNode::ArticulationSplitNode*> (child) != nullptr) return 0;
    int advance = 0;
    for (auto* other : getAudioTracks (track.edit))
        if (composer::trackRole::read (other->state) == composer::trackRole::Role::hybrid && other->isProcessing (true))
            advance = std::max (advance, -ComposerTrackLatencyNode::offsetSamples (*other, params.sampleRate));
    return advance;
}
}
