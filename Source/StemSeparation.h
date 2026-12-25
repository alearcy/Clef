#pragma once
// D146: stem separation without a window or a document (Specs/D146-Stem-Separation.md): the choice of stems, the
// engine's boundary, and the job that reads audio part regions, separates them on its own thread and writes one file
// per new track. ProjectSession turns the files into tracks (ProjectSessionStems.cpp).
#include "AudioAnalysis.h"
#include "Demucs.h"
#include <juce_events/juce_events.h>
#include <array>

namespace composer::stems
{
// In the order of the dialog and of the new tracks.
enum class Stem { vocals, drums, bass, guitar, piano, other };
inline constexpr int stemCount = 6;
juce::String nameOf(Stem);
using Choice = std::array<bool, stemCount>; // by Stem
inline bool any(const Choice& choice) { return std::find(choice.begin(), choice.end(), true) != choice.end(); }
// The tracks a choice makes: its stems, then Rest (the stems left out, together) unless every stem is chosen.
juce::StringArray tracksOf(const Choice&);
// "101111": the application setting; anything unreadable, or no stem at all, is every stem.
juce::String toText(const Choice&);
Choice choiceFromText(const juce::String&);

// The part to separate and what it plays.
struct Source
{
    juce::ValueTree part;
    juce::String name;
    audioAnalysis::Region region;
};
// What the selected audio parts give, or why they cannot be separated.
struct Plan
{
    std::vector<Source> sources;
    juce::String refusal;
};
constexpr double longestSeconds = 3600; // of all the parts together

class Backend
{
public:
    virtual ~Backend() = default;
    // Prepares the engine; the first run on a Mac compiles the network, which takes about 20 seconds.
    virtual void load() = 0;
    // One demucs::Model window. Both throw std::exception when they fail.
    virtual void separate(const std::vector<float>& mix, std::vector<float>& stems) = 0;
};
// Demucs 4.1.0 in ONNX Runtime, its network from demucsModelFolder().
std::unique_ptr<Backend> makeDemucsBackend();
// The app bundle's Resources/Demucs; the CLEF_DEMUCS_MODELS environment variable overrides it (tests, development).
juce::File demucsModelFolder();

// One region's files, in tracksOf(choice)'s order: the samples [first, first + count) of the region's file at `rate`.
struct Separated
{
    std::vector<juce::File> files;
    double rate = 0;
    juce::int64 first = 0, count = 0;
};

// The owner polls done() on the message thread, then moves the files it keeps out of the folder. Destroying the job
// cancels it, waits, and deletes the folder with what is left in it.
class Job final : private juce::Thread
{
public:
    // folder: created for the job; freeBytes: what its volume has free.
    Job(std::unique_ptr<Backend>, std::vector<audioAnalysis::Region>, Choice, juce::File folder, juce::int64 freeBytes);
    ~Job() override;
    bool done() const { return finished.load(std::memory_order_acquire); }
    bool preparing() const { return step.load() == Stage::preparing && !done(); }
    int current() const { return index.load(); } // the region being separated, 0-based
    float progress() const { return fraction.load(); } // of all regions, by length
    void requestCancel() { cancel.store(true); }
    bool wasCancelled() const { return cancel.load(); }
    const Choice& choice() const { return chosen; }
    // After done(): one entry per region, or a failure and none.
    const juce::Result& outcome() const { jassert(done()); return status; }
    const std::vector<Separated>& results() const { jassert(done()); return separated; }

private:
    enum class Stage { preparing, separating };
    struct Input;
    void run() override;
    void work();
    void separateOne(Input&, float before, float share);
    std::unique_ptr<Backend> backend;
    std::vector<audioAnalysis::Region> regions;
    Choice chosen;
    juce::File folder;
    juce::int64 freeBytes;
    std::vector<Separated> separated;
    juce::Result status { juce::Result::ok() };
    std::atomic<Stage> step { Stage::preparing };
    std::atomic<bool> cancel { false }, finished { false };
    std::atomic<float> fraction { 0 };
    std::atomic<int> index { 0 };
};
}
