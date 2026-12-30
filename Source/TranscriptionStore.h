#pragma once
// D139: what Adjust Transcription works from (Spec D139 › Analysis cache): for each transcription of this session,
// the analyses of its parts with the audio they heard, the settings used and the tracks it wrote. At most 8 GB of
// analyses are kept, the oldest transcription dropped first; a record whose tracks are gone is dropped. A worker
// decodes a record again with new settings for the preview. The store is used on the message thread; decodes run on
// its own thread.
#include "AudioAnalysis.h"
#include "TranscriptionBackend.h"
#include <juce_events/juce_events.h>
#include <memory>

namespace composer::transcription
{
struct KeptPart
{
    juce::ValueTree audio;                // the audio part
    audioAnalysis::Region region;         // what was read
    std::shared_ptr<Analysis> analysis;
    std::vector<float> samples;           // the 16 kHz audio the analysis heard
    tempoAnalysis::Beats beats;
};

struct Record
{
    int id = 0;
    Settings settings;                    // the ones applied last
    std::vector<KeptPart> parts;
    std::vector<juce::ValueTree> tracks, midiParts; // written by the transcription (or its last Adjust)
    std::vector<std::pair<juce::ValueTree, std::vector<std::pair<double, double>>>> warps; // Writing::warps
    juce::String tempoSummary;            // empty when it did not set the tempo
    juce::int64 notesHash = 0;            // the notes as written: a different hash means hand edits since
    int noteCount = 0;
    bool orchestra = false;               // D154: the analysis of an orchestrated part: one part, no tracks
};

// The notes of these MIDI parts, for Record::notesHash.
juce::int64 notesHash(const std::vector<juce::ValueTree>& midiParts);

class Store final : private juce::Thread, private juce::AsyncUpdater
{
public:
    static constexpr size_t defaultLimit = size_t(8) << 30;
    explicit Store(size_t limit = defaultLimit);
    ~Store() override;
    // Takes ownership; drops the oldest records over the limit.
    int add(Record);
    Record* find(int id);
    // The record that wrote this MIDI part, if it is still kept.
    Record* recordOf(const juce::ValueTree& midiPart);
    // D154: a record that heard all this audio part plays now, an orchestra's first, else the newest. By file name: the
    // first save moves an untitled project's files.
    const Record* hearing(const juce::ValueTree& audio, const audioAnalysis::Region& now) const;
    // The orchestra's own record of it, made from the one that heard it (they share the analysis); 0 when none did.
    int orchestraRecord(const juce::ValueTree& audio, const audioAnalysis::Region& now);
    std::function<std::unique_ptr<TranscriptionBackend>()> engine { makeDettatoBackend }; // the checks give their own
    void remove(int id);
    // Drops the records `alive` rejects (their tracks are gone, or another document is open).
    void prune(const std::function<bool(const Record&)>& alive);
    size_t bytes() const;
    void clear();

    // Decodes every part of the record with `settings` on the worker; `done` runs on the message thread with one
    // result per part (in the parts' order), or a failure. A newer request replaces one not yet started; the
    // previous `done` is not called.
    void decode(int id, Settings settings, std::function<void(juce::Result, std::vector<Result>, double seconds)> done);
    bool decoding() const { return busy.load(); }
    // Forgets a request not yet answered: its `done` is not called (the dialog closed).
    void drop();

private:
    void run() override;
    void handleAsyncUpdate() override;
    const size_t limit;
    std::vector<std::unique_ptr<Record>> records;
    int nextId = 1;
    std::unique_ptr<TranscriptionBackend> backend; // worker only
    bool loaded = false;
    juce::CriticalSection lock;
    struct Request
    {
        int id = 0;
        Settings settings;
        std::vector<std::pair<std::shared_ptr<Analysis>, std::pair<std::vector<float>, double>>> parts;
        std::vector<tempoAnalysis::Beats> beats;
        std::function<void(juce::Result, std::vector<Result>, double)> done;
    };
    std::optional<Request> pending;
    struct Answer
    {
        juce::Result status { juce::Result::ok() };
        std::vector<Result> results;
        double seconds = 0;
        std::function<void(juce::Result, std::vector<Result>, double)> done;
        int generation = 0;
    };
    std::optional<Answer> answered;
    int generation = 0;
    std::atomic<bool> busy { false }, cancel { false };
    juce::WaitableEvent wake;
};
}
