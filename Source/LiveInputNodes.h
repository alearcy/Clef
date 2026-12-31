#pragma once
#include "ClipAdvanceNode.h"
#include "TrackLatencyNode.h"

// D38: included by the build-local Tracktion playback TU. Live MIDI on a monitored track sounds at once, even while
// another track's negative time offset makes the parts of every other track wait.
namespace tracktion::inline engine
{
// Marks what arrives from the track's MIDI inputs, so ComposerTrackLatencyNode can tell it from the parts.
class ComposerLiveMidiNode final : public tracktion::graph::Node
{
public:
    explicit ComposerLiveMidiNode (std::unique_ptr<Node> source) : input (std::move (source))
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
        pc.buffers.midi.copyFrom (source.midi);
        for (auto& message : pc.buffers.midi) message.composerAttack.live = true;
    }
private:
    std::unique_ptr<Node> input;
    MidiMessageArray preparedMidi;
    bool prepared = false;
};

// How far the most advanced channel plays ahead, for a MIDI track that plays live input; 0 leaves the wait to PDC.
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
