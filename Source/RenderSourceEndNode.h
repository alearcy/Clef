#pragma once
#include "RenderSourceEnd.h"

// F12: included by the build-local Tracktion playback TU, like MidiStateChaseNode.h. In a render graph it stops one
// kind of source at the end of the export range; everything downstream (instrument releases, reverbs, delays,
// latency compensation) runs on into the tail.
// audio: placed on a track's clip or frozen-file node, silences it from the boundary.
// midi: placed before the track's plugin chain, drops later messages and releases held notes and pedals there.
namespace tracktion::inline engine
{
class ComposerSourceEndNode final : public tracktion::graph::Node,
                                    public TracktionEngineNode
{
public:
    enum class Kind { audio, midi };

    ComposerSourceEndNode (std::unique_ptr<Node> in, ProcessState& ps, double endSeconds, Kind k)
        : TracktionEngineNode (ps), input (std::move (in)), end (endSeconds), kind (k) {}

    tracktion::graph::NodeProperties getNodeProperties() override
    {
        auto props = input->getNodeProperties();
        if (props.nodeID != 0) hash_combine (props.nodeID, kind == Kind::audio ? 0xF12A0u : 0xF12B0u);
        return props;
    }
    std::vector<Node*> getDirectInputNodes() override { return { input.get() }; }
    bool isReadyToProcess() override { return input->hasProcessed(); }
    void prepareToPlay (const tracktion::graph::PlaybackInitialisationInfo& info) override
    {
        latency = input->getNodeProperties().latencyNumSamples; // what the input delays still belongs to the range
        if (auto* old = findNodeWithIDIfNonZero<ComposerSourceEndNode> (info.nodeGraphToReplace, getNodeProperties().nodeID))
            state = old->state;
        if (! state) state = std::make_shared<State>();
    }

    void process (ProcessContext& pc) override
    {
        auto source = input->getProcessedOutput();
        const auto range = getTimelineSampleRange();
        const auto boundary = static_cast<int64_t> (std::llround (end * getSampleRate())) + latency;
        const auto frames = static_cast<int64_t> (source.audio.getNumFrames());
        const auto kept = juce::jlimit<int64_t> (0, frames, boundary - range.getStart());

        auto& audio = pc.buffers.audio;
        choc::buffer::copy (audio, source.audio);
        if (kind == Kind::audio && kept < frames)
            audio.getFrameRange ({ static_cast<choc::buffer::FrameCount> (kept), static_cast<choc::buffer::FrameCount> (frames) }).clear();

        auto& midi = pc.buffers.midi;
        if (kind == Kind::audio)
        {
            midi.copyFrom (source.midi);
            return;
        }
        const auto cut = (static_cast<double> (boundary - range.getStart()) - 0.5) / getSampleRate();
        midi.clear();
        midi.isAllNotesOff = source.midi.isAllNotesOff;
        for (auto& message : source.midi)
        {
            if (message.getTimeStamp() >= cut) continue;
            midi.add (message);
            if (message.isNoteOn()) state->held[slot (message)] = message;
            else if (message.isNoteOff()) state->held[slot (message)].reset();
        }
        if (state->released || boundary >= range.getEnd()) return;

        state->released = true;
        const auto at = static_cast<double> (juce::jmax<int64_t> (0, boundary - range.getStart())) / getSampleRate();
        for (auto& note : state->held)
        {
            if (! note) continue;
            auto off = *note;
            static_cast<juce::MidiMessage&> (off) = juce::MidiMessage::noteOff (note->getChannel(), note->getNoteNumber());
            midi.add (std::move (off), at);
            note.reset();
        }
        for (int channel = 1; channel <= 16; ++channel)
            for (const int pedal : { 64, 66 })
                midi.addMidiMessage (juce::MidiMessage::controllerEvent (channel, pedal, 0), at, MPESourceID());
    }

private:
    static size_t slot (const juce::MidiMessage& m) { return static_cast<size_t> ((m.getChannel() - 1) * 128 + m.getNoteNumber()); }

    struct State
    {
        std::array<std::optional<MidiMessageWithSource>, 16 * 128> held;
        bool released = false;
    };

    std::unique_ptr<Node> input;
    const double end;
    const Kind kind;
    int64_t latency = 0;
    std::shared_ptr<State> state;
};

// The node itself when this graph is not a bounded render.
inline std::unique_ptr<tracktion::graph::Node> composerSourceEnd (std::unique_ptr<tracktion::graph::Node> node, const CreateNodeParams& params,
                                                                 ComposerSourceEndNode::Kind kind)
{
    const auto end = composer::renderSourceEnd::seconds.load();
    if (node == nullptr || end < 0.0) return node;
    return tracktion::graph::makeNode<ComposerSourceEndNode> (std::move (node), params.processState, end, kind);
}
}
