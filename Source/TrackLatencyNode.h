#pragma once
#include "TrackLatency.h"
#include "TrackKindNodes.h"

namespace tracktion::inline engine
{
// A positive offset delays the channel's parts and is deliberately not compensated away.
// A negative offset declares extra latency without delaying this channel: native PDC delays its
// peers instead. Thus an advance remains causal for live input and never moves musical objects.
// `peerAdvance` is the largest advance of the other channels, given to a channel that plays live input: its
// parts wait here, before the instrument, and the declared latency saves the channel the same wait after it,
// so what is played live (AttackContext::live) sounds at once.
class ComposerTrackLatencyNode final : public tracktion::graph::Node
{
public:
    ComposerTrackLatencyNode(AudioTrack& track, std::unique_ptr<Node> source, double sampleRate, int peerAdvance = 0)
        : input(std::move(source)), trackKey(&track), reading(std::make_shared<composer::latency::Reading>())
    {
        const auto samples = offsetSamples(track, sampleRate);
        latencyAdjustment = -samples;
        partsDelay = std::max(0, peerAdvance + samples);
        if (partsDelay > 0 && input->getNodeProperties().numberOfChannels > 0)
            delayedAudio = makeNode<tracktion::graph::LatencyNode>(input.get(), partsDelay);
        setOptimisations({tracktion::graph::ClearBuffers::no, tracktion::graph::AllocateAudioBuffer::no});
    }
    static int offsetSamples(const AudioTrack& track, double sampleRate)
    {
        const double saved = static_cast<double>(track.state.getProperty("composerTimeOffsetMs", 0.0));
        const auto ms = std::isfinite(saved) ? juce::jlimit(-1000.0, 1000.0, saved) : 0.0;
        return juce::roundToInt(ms * sampleRate / 1000.0);
    }
    tracktion::graph::NodeProperties getNodeProperties() override
    {
        auto props = input->getNodeProperties();
        props.latencyNumSamples += partsDelay + latencyAdjustment;
        hash_combine(props.nodeID, 0xD38001u);
        return props;
    }
    std::vector<Node*> getDirectInputNodes() override
    {
        if (delayedAudio) return {input.get(), delayedAudio.get()};
        return {input.get()};
    }
    bool isReadyToProcess() override { return input->hasProcessed() && (!delayedAudio || delayedAudio->hasProcessed()); }
    void prepareToPlay(const tracktion::graph::PlaybackInitialisationInfo& info) override
    {
        rate = info.sampleRate;
        preparedMidi.reserve(4096);
        // A rebuilt graph still delivers what the last one held back, so no note-off is lost.
        if (auto* old = findNodeWithIDIfNonZero<ComposerTrackLatencyNode>(info.nodeGraphToReplace, getNodeProperties().nodeID))
            waiting = old->waiting;
        if (!waiting && partsDelay > 0)
        {
            waiting = std::make_shared<std::vector<MidiMessageWithSource>>();
            waiting->reserve(waitingCapacity);
        }
        reading->wait.store(downstreamWait(info.nodeGraph));
        composer::latency::Readings::instance().publish(trackKey, &info.nodeGraph, info.nodeGraphToReplace, reading);
    }
    void process(ProcessContext& pc) override
    {
        const auto source = input->getProcessedOutput();
        if (delayedAudio) setAudioOutput(delayedAudio.get(), delayedAudio->getProcessedOutput().audio);
        else setAudioOutput(input.get(), source.audio);
        auto& out = pc.buffers.midi;
        if (!prepared) { out.swapWith(preparedMidi); prepared = true; }
        if (!waiting || (partsDelay == 0 && waiting->empty())) { out.copyFrom(source.midi); return; }

        out.clear();
        out.isAllNotesOff = source.midi.isAllNotesOff;
        const auto samples = pc.referenceSampleRange.getLength();
        const auto delay = partsDelay / rate, block = static_cast<double>(samples) / rate;
        for (const auto& message : source.midi)
        {
            // A full store sends the message early instead of allocating or losing a note-off.
            if (message.composerAttack.live || waiting->size() == waiting->capacity()) { out.add(message); continue; }
            waiting->push_back(message);
            waiting->back().addToTimeStamp(delay);
        }
        std::erase_if(*waiting, [&](auto& message)
        {
            // In whole samples: a rounding error must not pull the next block's first event into this one's last sample.
            if (std::llround(message.getTimeStamp() * rate) < samples)
            {
                out.add(message, std::max(0.0, message.getTimeStamp()));
                return true;
            }
            message.addToTimeStamp(-block);
            return false;
        });
        out.sortByTimestamp();
    }
private:
    // Count actual balancing LatencyNodes downstream, not downstream plugin processing time.
    // Sends can give one channel several output paths; report the largest balancing wait.
    // F07: one pass over the graph gives every channel's wait (the longest path from the root, parents first);
    // each channel takes its own and leaves it, so a graph rebuild no longer walks the graph once per track.
    int downstreamWait(tracktion::graph::NodeGraph& graph)
    {
        thread_local struct { const void* graph = nullptr; std::unordered_map<const Node*, int> waits; } computed;
        if (computed.graph != &graph || !computed.waits.contains(this))
        {
            computed.graph = &graph;
            computed.waits.clear();
            std::unordered_map<const Node*, int> distance; // absent: not reachable from the root
            distance[graph.rootNode.get()] = 0;
            for (auto it = graph.orderedNodes.rbegin(); it != graph.orderedNodes.rend(); ++it) // outputs before inputs
            {
                auto* node = *it;
                const auto found = distance.find(node);
                if (found == distance.end()) continue;
                const auto here = found->second;
                if (auto* channel = dynamic_cast<ComposerTrackLatencyNode*>(node)) computed.waits[channel] = here;
                for (auto* child : node->getDirectInputNodes())
                {
                    // D100: the delay that aligns audio parts with the Plugin slot is within the channel, not a wait.
                    auto delay = dynamic_cast<tracktion::graph::LatencyNode*>(node) && !dynamic_cast<ComposerAudioPartTapNode*>(child)
                        ? node->getNodeProperties().latencyNumSamples - child->getNodeProperties().latencyNumSamples : 0;
                    // A downstream channel's deliberate delay is not a balancing wait.
                    if (auto* manual = dynamic_cast<ComposerTrackLatencyNode*>(node); manual && manual->latencyAdjustment < 0)
                        delay += manual->latencyAdjustment;
                    // A partial sum can be negative on a reachable path (a channel's deliberate delay above it).
                    if (const auto [it2, added] = distance.try_emplace(child, here + delay); !added)
                        it2->second = std::max(it2->second, here + delay);
                }
            }
        }
        const auto mine = computed.waits.find(this);
        if (mine == computed.waits.end()) return -1; // not reachable from the root
        const auto wait = mine->second;
        computed.waits.erase(mine);
        return wait;
    }

    static constexpr int waitingCapacity = 8192;
    std::unique_ptr<Node> input, delayedAudio;
    std::shared_ptr<std::vector<MidiMessageWithSource>> waiting; // only for a delay; shared with the graph that replaces this one
    const void* trackKey;
    std::shared_ptr<composer::latency::Reading> reading;
    MidiMessageArray preparedMidi;
    bool prepared = false;
    double rate = 44100.0;
    int latencyAdjustment = 0, partsDelay = 0;
};
}
