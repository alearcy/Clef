#pragma once

// Included by the build-local Tracktion playback TU. Native Tracktion owns
// audibility, audio fades and the block snapshot; these gates only own MIDI.
namespace tracktion::inline engine
{
class ComposerTrackMidiGate final : public tracktion::graph::Node
{
public:
    // D151: `linkedChannel` is the MIDI channel of a linked track, 0 for every other track.
    ComposerTrackMidiGate(AudioTrack& t, const TrackMuteState& mute, std::unique_ptr<Node> in, bool output, int linkedChannel = 0)
        : track(t), muteState(mute), input(std::move(in)), channel(linkedChannel), outputGate(output)
    {
        setOptimisations({tracktion::graph::ClearBuffers::no, tracktion::graph::AllocateAudioBuffer::no});
    }
    tracktion::graph::NodeProperties getNodeProperties() override
    {
        auto props = input->getNodeProperties();
        props.hasMidi = true;
        props.nodeID = static_cast<size_t>(track->itemID.getRawID());
        hash_combine(props.nodeID, outputGate ? 0xD21002u : 0xD21001u);
        return props;
    }
    std::vector<Node*> getDirectInputNodes() override { return {input.get()}; }
    bool isReadyToProcess() override { return input->hasProcessed(); }

private:
    // Bounded, source-aware ownership. Identical channel/pitch from different
    // clips or live sources must remain independent before an MPE remapper.
    template <size_t Size> struct Owners
    {
        std::array<uint64_t, Size> keys {};
        size_t count = 0;
        static size_t hash(uint64_t key)
        {
            key = (key ^ (key >> 30)) * 0xbf58476d1ce4e5b9ULL;
            key = (key ^ (key >> 27)) * 0x94d049bb133111ebULL;
            return static_cast<size_t>(key ^ (key >> 31));
        }
        void erase(size_t hole)
        {
            keys[hole] = 0;
            --count;
            // Back-shift deletion avoids tombstone accumulation in long sessions.
            for (size_t visited = 0, scan = (hole + 1) & (Size - 1);
                 visited < Size && keys[scan] != 0; ++visited, scan = (scan + 1) & (Size - 1))
            {
                const size_t ideal = hash(keys[scan]) & (Size - 1);
                if (((scan - ideal) & (Size - 1)) >= ((hole - ideal) & (Size - 1)))
                {
                    keys[hole] = keys[scan]; keys[scan] = 0; hole = scan;
                }
            }
        }
        bool set(uint64_t key, bool on)
        {
            const size_t start = hash(key);
            for (size_t n = 0; n < Size; ++n)
            {
                const size_t index = (start + n) & (Size - 1);
                if (keys[index] == key) { if (!on) erase(index); return true; }
                if (keys[index] == 0)
                {
                    if (on) { keys[index] = key; ++count; }
                    return true;
                }
            }
            return !on;
        }
        template <typename Fn> void release(Fn fn)
        {
            if (count == 0) return;
            for (auto& key : keys)
            {
                if (key != 0) fn(key);
                key = 0;
            }
            count = 0;
        }
    };
    struct State { Owners<2048> notes; Owners<512> pedals; int channel = 0; };
    void prepareToPlay(const tracktion::graph::PlaybackInitialisationInfo& info) override
    {
        if (auto* old = findNodeWithIDIfNonZero<ComposerTrackMidiGate>(info.nodeGraphToReplace, getNodeProperties().nodeID))
            state = old->state;
        if (!state) state = std::make_shared<State>();
        // At most two cleanup sets (2560 each) plus 2048 source events.
        // Transfer preallocated storage to the Node on its first callback.
        preparedOutput.reserve(8192);
    }
    static uint64_t keyFor(const MidiMessageWithSource& message, int value)
    {
        return (uint64_t(message.mpeSourceID) << 16) | (uint64_t(message.getChannel()) << 8) | uint64_t(value);
    }
    void release(MidiMessageArray& out)
    {
        state->notes.release([&](uint64_t key)
        {
            out.addMidiMessage(juce::MidiMessage::noteOff(int((key >> 8) & 0xff), int(key & 0xff)),
                0.0, MPESourceID(key >> 16));
        });
        // Pedal ownership survives key-up, and preserves each MPE source ID.
        state->pedals.release([&](uint64_t key)
        {
            out.addMidiMessage(juce::MidiMessage::controllerEvent(int((key >> 8) & 0xff), int(key & 0xff), 0),
                0.0, MPESourceID(key >> 16));
        });
    }
    void process(ProcessContext& pc) override
    {
        const auto source = input->getProcessedOutput();
        setAudioOutput(input.get(), source.audio);
        auto& out = pc.buffers.midi;
        if (!primed) { out.swapWith(preparedOutput); primed = true; }
        out.clear();
        // D151: notes held when a linked track changes its channel end on the channel they started on.
        if (state->channel != channel) { release(out); state->channel = channel; }
        // Share PluginNode's exact block snapshot, not a new mid-block atomic read.
        // D150: the notes also reach an instrument heard only through its output channels.
        if (!muteState.composerPassesNotes(outputGate) || source.midi.size() > 2048)
        {
            release(out);
            return; // Oversized bursts fail closed: release owned voices, never allocate or send untracked note-ons.
        }
        // Admit the complete batch before emitting any activation. Conservative
        // headroom counting is intentional: failure must not place cleanup at
        // t=0 ahead of a partially forwarded note-on later in this block.
        size_t notes = source.midi.isAllNotesOff ? 0 : state->notes.count;
        size_t pedals = source.midi.isAllNotesOff ? 0 : state->pedals.count;
        for (const auto& message : source.midi)
        {
            if (message.isNoteOn()) ++notes;
            if (message.isController() && (message.getControllerNumber() == 64 || message.getControllerNumber() == 66)
                && message.getControllerValue() >= 64) ++pedals;
        }
        if (notes > 2048 || pedals > 512) { release(out); return; }
        if (source.midi.isAllNotesOff) release(out);
        for (const auto& message : source.midi)
        {
            // SysEx/long payload performance is not supported by this MIDI
            // editor. JUCE deep-copies such payloads even with event reservation.
            if (message.getRawDataSize() > 3) continue;
            bool tracked = true;
            if (message.isNoteOnOrOff())
                tracked = state->notes.set(keyFor(message, message.getNoteNumber()), message.isNoteOn());
            else if (message.isController() && (message.getControllerNumber() == 64 || message.getControllerNumber() == 66))
                tracked = state->pedals.set(keyFor(message, message.getControllerNumber()), message.getControllerValue() >= 64);
            if (!tracked) { jassertfalse; out.clear(); release(out); return; }
            out.add(message);
        }
        // Explicit track-owned releases replace the dispatcher's port-wide flag.
        out.isAllNotesOff = false;
    }
    juce::ReferenceCountedObjectPtr<AudioTrack> track;
    // Owned by the native TrackMutingNode downstream; its input owns the pre gate.
    const TrackMuteState& muteState;
    std::unique_ptr<Node> input;
    std::shared_ptr<State> state;
    MidiMessageArray preparedOutput;
    const int channel;
    bool outputGate = false, primed = false;
};
}
