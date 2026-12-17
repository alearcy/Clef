#pragma once
// D131: transcribes audio part regions on its own thread. The owner polls done() on the message thread and then
// reads the outcome; destroying the job cancels it and waits.
#include "AudioAnalysis.h"
#include "TranscriptionBackend.h"
#include <juce_events/juce_events.h>

namespace composer::transcription
{
// A region as the part plays it (reversed included, not stretched), mono at modelSampleRate. Any thread.
juce::Result readRegion(const audioAnalysis::Region&, const std::atomic<bool>& cancel, std::vector<float>& samples);
// Band-limited (Hann-windowed sinc) resampling without delay.
std::vector<float> resample(const std::vector<float>&, double fromRate, double toRate);

class Job final : private juce::Thread
{
public:
    Job(std::unique_ptr<TranscriptionBackend>, juce::File model, std::vector<audioAnalysis::Region>, std::vector<int> instrumentIds);
    ~Job() override;
    bool done() const { return finished.load(std::memory_order_acquire); }
    // Until the model is loaded (the first run on a Mac compiles its shaders).
    bool preparing() const { return !loaded.load(std::memory_order_acquire) && !done(); }
    int current() const { return index.load(); } // the region being transcribed, 0-based
    int count() const { return static_cast<int>(inputs.size()); }
    float progress() const { return fraction.load(); } // of all regions
    void requestCancel() { cancel.store(true); }
    bool wasCancelled() const { return cancel.load(); }
    // After done(): one result per region, or a failure and no results.
    const juce::Result& outcome() const { jassert(done()); return status; }
    const std::vector<Result>& results() const { jassert(done()); return transcribed; }

private:
    void run() override;
    juce::Result work();
    std::unique_ptr<TranscriptionBackend> backend;
    juce::File model;
    std::vector<audioAnalysis::Region> inputs;
    std::vector<int> instrumentIds;
    std::vector<Result> transcribed;
    juce::Result status { juce::Result::ok() };
    std::atomic<bool> cancel { false }, finished { false }, loaded { false };
    std::atomic<float> fraction { 0 };
    std::atomic<int> index { 0 };
};
}
