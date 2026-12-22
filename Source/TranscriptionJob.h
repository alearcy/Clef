#pragma once
// D131, D139: transcribes audio part regions on its own thread: the engine's analysis, then its decode. The owner polls done() on the message thread and then
// reads the outcome; destroying the job cancels it and waits.
#include "AudioAnalysis.h"
#include "TranscriptionBackend.h"
#include <juce_events/juce_events.h>

namespace composer::transcription
{
// A region as the part plays it (reversed included, not stretched), mono at modelSampleRate, and at drumSampleRate
// into `drumSamples` when it is given and the file's rate is drumSourceRate or more. Any thread.
juce::Result readRegion(const audioAnalysis::Region&, const std::atomic<bool>& cancel, std::vector<float>& samples,
                        std::vector<float>* drumSamples = nullptr);
// Band-limited (Hann-windowed sinc) resampling without delay.
std::vector<float> resample(const std::vector<float>&, double fromRate, double toRate);

// D139: the beats of a part (its time) from its 16 kHz audio and its transcribed notes. Any thread.
tempoAnalysis::Beats beatsOf(const std::vector<float>& samples, const std::vector<Note>& notes, double stretch, int beatsPerBar);

class Job final : private juce::Thread
{
public:
    // cache: where the analyses keep their files (a folder per part, removed with the analysis).
    Job(std::unique_ptr<TranscriptionBackend>, std::vector<audioAnalysis::Region>, Settings, juce::File cache);
    ~Job() override;
    bool done() const { return finished.load(std::memory_order_acquire); }
    // Until the engine is loaded (the first run on a Mac compiles its models).
    bool preparing() const { return !loaded.load(std::memory_order_acquire) && !done(); }
    int current() const { return index.load(); } // the region being transcribed, 0-based
    int count() const { return static_cast<int>(inputs.size()); }
    float progress() const { return fraction.load(); } // of all regions
    void requestCancel() { cancel.store(true); }
    bool wasCancelled() const { return cancel.load(); }
    const Settings& settings() const { return wanted; }
    // After done(): one result and one analysis per region, or a failure and none.
    const juce::Result& outcome() const { jassert(done()); return status; }
    const std::vector<Result>& results() const { jassert(done()); return transcribed; }
    const std::vector<std::shared_ptr<Analysis>>& analyses() const { jassert(done()); return kept; }
    // The 16 kHz audio each analysis heard, for Adjust (D139).
    const std::vector<std::vector<float>>& audio() const { jassert(done()); return heard; }
    const std::vector<audioAnalysis::Region>& regions() const { return inputs; }
    enum class Stage { reading, finding, cleaning, detecting, tempo };
    Stage stage() const { return static_cast<Stage>(step.load()); }

private:
    void run() override;
    juce::Result work();
    std::unique_ptr<TranscriptionBackend> backend;
    std::vector<audioAnalysis::Region> inputs;
    Settings wanted;
    juce::File cache;
    std::vector<Result> transcribed;
    std::vector<std::shared_ptr<Analysis>> kept;
    std::vector<std::vector<float>> heard;
    std::atomic<int> step { 0 };
    juce::Result status { juce::Result::ok() };
    std::atomic<bool> cancel { false }, finished { false }, loaded { false };
    std::atomic<float> fraction { 0 };
    std::atomic<int> index { 0 };
};
}
