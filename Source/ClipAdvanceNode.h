#pragma once
#include "ClipAdvance.h"
#include "RackPerformanceNodes.h"
#include "ArticulationDirections.h"
#include "LinkedTracks.h"

// D59.3b: included by the build-local Tracktion playback TU, like TrackLatencyNode.h. The feed wraps
// a track's clip nodes: their MIDI passes unchanged, and the same clips are read `readAhead` early for
// the track's Articulation Split (see ClipAdvance.h).
namespace tracktion::inline engine
{
class ComposerClipAdvanceNode final : public tracktion::graph::Node,
                                      public TracktionEngineNode
{
public:
    ComposerClipAdvanceNode (AudioTrack& t, std::unique_ptr<Node> in, ProcessState& ps, const TrackMuteState& m,
                             composer::advance::Channel::Ptr c, std::shared_ptr<const composer::advance::Timeline> events,
                             std::shared_ptr<const composer::midi::DirectionSnapshot> directions, bool advanceEnabled)
        : TracktionEngineNode (ps), trackID (t.itemID.getRawID()), input (std::move (in)), mute (m),
          channel (std::move (c)), timeline (std::move (events)), snapshot (std::move (directions)), advanced (advanceEnabled)
    {
        setOptimisations ({ tracktion::graph::ClearBuffers::no, tracktion::graph::AllocateAudioBuffer::no });
    }

    tracktion::graph::NodeProperties getNodeProperties() override
    {
        auto props = input->getNodeProperties();
        props.hasMidi = true;
        props.nodeID = static_cast<size_t> (trackID);
        hash_combine (props.nodeID, 0xD593B1u);
        return props;
    }
    std::vector<Node*> getDirectInputNodes() override { return { input.get() }; }
    bool isReadyToProcess() override { return input->hasProcessed(); }

    void prepareToPlay (const tracktion::graph::PlaybackInitialisationInfo& info) override
    {
        reserveMidiMessages (composer::midi::eventCapacity);
        input->reserveMidiMessages (composer::midi::eventCapacity);
        jassert(input->numOutputNodes == 1);
        // A rebuilt graph carries on reading where the previous one stopped: no second catch-up.
        if (info.nodeGraphToReplace != nullptr)
            if (auto* previous = findNodeWithID<ComposerClipAdvanceNode> (*info.nodeGraphToReplace, getNodeProperties().nodeID))
            {
                rebuilt = true;
                if (previous->preparedRate == info.sampleRate) wasPlaying = previous->wasPlaying.load();
            }
        preparedRate = info.sampleRate;
    }

    void process (ProcessContext& pc) override
    {
        const auto source = input->getProcessedOutput();
        setAudioOutput (input.get(), source.audio);
        const bool capacityFailed = source.midi.size() > composer::midi::eventCapacity;
        pc.buffers.midi.clear();
        // This wrapper is its input's sole consumer; moving avoids copying heap-backed SysEx.
        if (!capacityFailed) pc.buffers.midi.swapWith (source.midi);
        for (auto& message : pc.buffers.midi)
            if (snapshot && snapshot->find (message.composerAttack.part) != nullptr)
            {
                message.composerAttack.target = snapshot->target;
                message.composerAttack.epoch = snapshot->epoch;
                message.composerAttack.directed = true;
            }
        if (snapshot && !snapshot->supportedPath)
        {
            if (!snapshot->parts.empty() && getPlayHead().isPlaying() && !reportedUnsupported)
            { composer::midi::opaqueMidiEncountered = true; reportedUnsupported = true; }
            for (int i = pc.buffers.midi.size(); --i >= 0;)
                if (pc.buffers.midi[i].composerAttack.isDirected()) pc.buffers.midi.remove(i);
        }

        auto& c = *channel;
        for (const auto& m : pc.buffers.midi) c.noteSource (m.mpeSourceID);
        const auto range = getReferenceSampleRange();
        const auto rate = getSampleRate();
        ++c.serial;
        c.blockStart = range.getStart();
        c.blockSamples = static_cast<int>(range.getLength());
        c.sampleRate = rate;
        c.events.clear();
        c.reset = false;
        c.timeline = timeline.get();
        c.directions = snapshot.get();
        c.advanced = advanced;
        c.overflow = capacityFailed;
        c.rebuilt = rebuilt;
        c.unsupportedPath = snapshot && !snapshot->supportedPath && !snapshot->parts.empty();
        rebuilt = false;

        if (! getPlayHead().isPlaying())
        {
            if (wasPlaying) { c.reset = true; c.open.clear(); }
            wasPlaying = false;
            return;
        }
        if (! wasPlaying || getPlayHeadState().didPlayheadJump())
        {
            c.reset = true;
            c.resetTime = getEditTimeRange().getStart().inSeconds();
            readUpTo = range.getStart();
            c.open.clear();
            if (advanced) sustained (c, c.resetTime, range.getStart());
        }
        else if (c.rebuilt && advanced)
        {
            c.resetTime = getEditTimeRange().getStart().inSeconds();
            c.open.clear();
            sustained (c, getEditTimeRange().getStart().inSeconds(), range.getStart(), false);
        }
        wasPlaying = true;
        if (!advanced || c.unsupportedPath) return;
        const auto aheadEnd = range.getEnd() + static_cast<int64_t> (std::llround (composer::advance::readAhead * rate));
        const auto from = std::max (readUpTo.load(), range.getStart());
        readUpTo = aheadEnd;
        if (! mute.shouldTrackBeAudible() && ! mute.shouldTrackMidiBeProcessed()) return;
        if (from >= aheadEnd) return;

        const auto split = tracktion::graph::referenceSampleRangeToSplitTimelineRange (getPlayHead(), { from, aheadEnd });
        read (c, split.timelineRange1, from, rate);
        if (split.isSplit)
        {
            const auto wrap = from + split.timelineRange1.getLength();
            // Notes still sounding at the loop's end end there, as Tracktion's clip nodes do.
            const auto loopEnd = split.timelineRange1.getEnd();
            c.open.drain ([&](const composer::midi::Routes::Route& route)
            {
                if (route.due < loopEnd) return false;
                c.append ({ wrap, juce::MidiMessage::noteOff (route.key / 128 + 1, route.key % 128), route.context });
                return true;
            });
            read (c, split.timelineRange2, wrap, rate);
        }
    }

private:
    // Clip events in a timeline range, stamped from the reference sample where the range starts.
    void read (composer::advance::Channel& c, juce::Range<int64_t> timelineRange, int64_t referenceStart, double rate)
    {
        if (timeline == nullptr || timelineRange.isEmpty()) return;
        const auto t0 = static_cast<double> (timelineRange.getStart()) / rate, t1 = static_cast<double> (timelineRange.getEnd()) / rate;
        auto at = std::lower_bound (timeline->begin(), timeline->end(), t0,
                                    [] (const composer::advance::Timed& t, double time) { return t.time < time; });
        for (; at != timeline->end() && at->time < t1; ++at)
        {
            const auto& m = at->message;
            if (m.isNoteOn() && !c.open.add (at->context, static_cast<int>(slot (m)), 0,
                                            static_cast<int64_t>(std::llround(at->offTime * rate)))) c.overflow = true;
            else if (m.isNoteOff()) c.open.take (at->context, static_cast<int>(slot (m)));
            c.append ({ referenceStart + static_cast<int64_t> (std::llround ((at->time - t0) * rate)), m, at->context, at->time, at->offTime });
        }
    }
    // Notes that started before a start and still sound there play at once.
    void sustained (composer::advance::Channel& c, double time, int64_t now, bool emit = true)
    {
        if (timeline == nullptr) return;
        for (const auto& t : *timeline)
        {
            if (t.time >= time) break;
            if (t.message.isNoteOn() && t.offTime > time)
            {
                if (emit) c.append ({ now, t.message, t.context, t.time, t.offTime });
                if (!c.open.add (t.context, static_cast<int>(slot (t.message)), 0,
                                 static_cast<int64_t>(std::llround(t.offTime * c.sampleRate)))) c.overflow = true;
            }
        }
    }
    static size_t slot (const juce::MidiMessage& m)
    {
        return static_cast<size_t> ((juce::jlimit (1, 16, m.getChannel()) - 1) * 128 + m.getNoteNumber());
    }

    const uint64_t trackID;
    std::unique_ptr<Node> input;
    const TrackMuteState& mute;
    composer::advance::Channel::Ptr channel;
    std::shared_ptr<const composer::advance::Timeline> timeline;
    std::shared_ptr<const composer::midi::DirectionSnapshot> snapshot;
    const bool advanced;
    std::atomic<int64_t> readUpTo { 0 };
    std::atomic<bool> wasPlaying { false };
    double preparedRate = 0;
    bool rebuilt = false, reportedUnsupported = false;
};

// The track's MIDI clips as one timeline of edit-time events, as Tracktion's clip nodes play them.
inline std::shared_ptr<const composer::advance::Timeline> composerClipTimeline (AudioTrack& track, const CreateNodeParams& params,
                                                                            const composer::midi::DirectionSnapshot& snapshot)
{
    auto timeline = std::make_shared<composer::advance::Timeline>();
    const auto link = composer::linkedTrack::linkOf (track); // D151: its notes leave on the track's channel
    for (auto* clip : track.getClips())
    {
        auto* midiClip = dynamic_cast<MidiClip*> (clip);
        if (midiClip == nullptr || midiClip->isMuted() || midiClip->getClipSlot() != nullptr) continue;
        if (params.allowedClips != nullptr && ! params.allowedClips->contains (clip)) continue;
        auto sequence = midiClip->getSequenceLooped().exportToPlaybackMidiSequence (*midiClip, MidiList::TimeBase::seconds, false);
        sequence.updateMatchedPairs();
        const auto range = midiClip->getEditTimeRange();
        const auto sourceEnd = composer::renderSourceEnd::seconds.load(); // F12
        const double start = range.getStart().inSeconds();
        const double end = sourceEnd >= 0.0 ? juce::jmin (sourceEnd, range.getEnd().inSeconds()) : range.getEnd().inSeconds();
        for (int i = 0; i < sequence.getNumEvents(); ++i)
        {
            const auto* event = sequence.getEventPointer (i);
            auto m = event->message;
            if (link && m.getChannel() > 0) m.setChannel (link.channel);
            const double time = start + m.getTimeStamp();
            composer::midi::AttackContext context;
            context.part = midiClip->itemID.getRawID();
            context.sourceTime = time;
            context.position = composer::midi::AttackContext::Position::editSeconds;
            if (snapshot.find (context.part) != nullptr)
            { context.directed = true; context.target = snapshot.target; context.epoch = snapshot.epoch; }
            if (m.isNoteOff() || time < start - 1.0e-9 || time >= end) continue; // note-offs come with their note-on
            if (m.isNoteOn())
            {
                const double off = juce::jlimit (time, end, event->noteOffObject != nullptr ? start + event->noteOffObject->message.getTimeStamp() : end);
                timeline->push_back ({ time, off, m, context });
                timeline->push_back ({ off, 0.0, juce::MidiMessage::noteOff (m.getChannel(), m.getNoteNumber()), context });
            }
            else timeline->push_back ({ time, 0.0, m, context });
        }
    }
    // At one time a note-off goes first, so a repeated note is struck again.
    std::stable_sort (timeline->begin(), timeline->end(), [] (const composer::advance::Timed& a, const composer::advance::Timed& b)
    {
        if (a.time != b.time) return a.time < b.time;
        return a.message.isNoteOff() && ! b.message.isNoteOff();
    });
    return timeline;
}

// Called by the builder for a track's clip nodes: wraps them in a feed when an Articulation Split
// takes the track's MIDI straight from Rack In.
inline std::unique_ptr<tracktion::graph::Node> composerAdvanceClips (AudioTrack& track, std::unique_ptr<tracktion::graph::Node> node,
                                                                    const CreateNodeParams& params, const TrackMuteState& mute)
{
    auto* eligible = composer::rackNode::advancedSplit (track);
    composer::rackNode::followAdvance (track, eligible);
    composer::rackNode::ArticulationSplitNode* split = nullptr;
    for (auto* plugin : track.pluginList)
        if (auto* rack = dynamic_cast<RackInstance*> (plugin); rack != nullptr && rack->type != nullptr)
            for (auto* child : rack->type->getPlugins())
                if (auto* articulation = dynamic_cast<composer::rackNode::ArticulationSplitNode*> (child)) split = articulation;
    if (split == nullptr || node == nullptr) return node;
    auto snapshot = std::make_shared<composer::midi::DirectionSnapshot>();
    snapshot->target = split->itemID.getRawID();
    static std::atomic<std::uint64_t> epoch { 0 };
    snapshot->epoch = ++epoch;
    snapshot->supportedPath = !composer::directions::unsupportedMidiPath(track, split->itemID.toString());
    const auto targets = composer::directions::targets (track.edit);
    for (const auto& target : targets)
    {
        if (target.track != track.state || target.node != split->itemID.toString()) continue;
        for (auto part : composer::directions::parts (track.edit))
        {
            if (part.track != track.state || std::none_of (part.changes.begin(), part.changes.end(), [&](const auto& d)
                { return composer::directions::resolve (d, target).has_value(); })) continue;
            composer::midi::DirectionPart binding;
            binding.id = EditItemID::fromID (part.identity).getRawID();
            binding.visibleStart = part.start; binding.visibleEnd = part.end;
            // A resumed attack can precede a visible trim; compile its original source window too.
            const auto base = composer::directions::origin (part, track.edit.tempoSequence);
            const auto first = part.loopLength > 0 ? base + std::floor ((part.start - base) / part.loopLength) * part.loopLength : base;
            part.start = first;
            const auto firstTime = track.edit.tempoSequence.toTime (BeatPosition::fromBeats (first));
            part.offsetSeconds = part.proxy ? (firstTime - track.edit.tempoSequence.toTime (BeatPosition::fromBeats (base))).inSeconds()
                : (first - base) / track.edit.tempoSequence.getBeatsPerSecondAt (firstTime);
            std::vector<composer::directions::Span> spans;
            if (composer::directions::compile ({ part }, { target }, track.edit.tempoSequence, spans).failed()) snapshot->valid = false;
            for (const auto& span : spans)
            {
                const auto row = std::find (target.rows.begin(), target.rows.end(), span.row);
                binding.spans.push_back ({ span.start, span.end,
                    track.edit.tempoSequence.toTime (BeatPosition::fromBeats (span.start)).inSeconds(),
                    track.edit.tempoSequence.toTime (BeatPosition::fromBeats (span.end)).inSeconds(),
                    span.available && row != target.rows.end() ? static_cast<int> (row - target.rows.begin()) : composer::midi::unavailableDirection });
            }
            snapshot->parts.push_back (std::move (binding));
        }
    }
    std::sort (snapshot->parts.begin(), snapshot->parts.end(), [](const auto& a, const auto& b) { return a.id < b.id; });
    auto timeline = eligible ? composerClipTimeline (track, params, *snapshot) : nullptr;
    return makeNode<ComposerClipAdvanceNode> (track, std::move (node), params.processState, mute, split->feed,
                                            std::move (timeline), std::move (snapshot), eligible != nullptr);
}
}
