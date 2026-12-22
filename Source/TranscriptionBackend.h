#pragma once
// D131, D139: the boundary with the transcription engine, in two steps: analyse (the part's audio -> an analysis,
// the slow network pass) and decode (an analysis + settings -> notes; quick, repeated by Adjust). Worker threads only.
#include "Transcription.h"
#include <atomic>
#include <functional>
#include <memory>

namespace composer::transcription
{
inline constexpr double modelSampleRate = 16000.0, drumSampleRate = 44100.0, drumSourceRate = 40000.0;

struct Audio
{
    std::vector<float> samples;      // mono at modelSampleRate
    std::vector<float> drumSamples;  // mono at drumSampleRate when the drum model should run, else empty
};

// What one network pass kept (the analysis cache); engine-specific.
class Analysis
{
public:
    virtual ~Analysis() = default;
    virtual size_t bytes() const = 0;
};

class TranscriptionBackend
{
public:
    virtual ~TranscriptionBackend() = default;
    // Prepares the engine; the first run on a Mac compiles its Core ML models, which can take seconds.
    virtual juce::Result load(const std::atomic<bool>& cancel) = 0;
    // `folder` holds the analysis's files and is removed with it. Cancelled: fails with "Cancelled.".
    virtual juce::Result analyse(const Audio&, const juce::File& folder, const std::atomic<bool>& cancel,
                                 const std::function<void(float)>& progress, std::shared_ptr<Analysis>& analysis) = 0;
    // Notes in the audio's time; instrument: a General MIDI program, or drumKit. Only drum hits carry a velocity.
    virtual juce::Result decode(const Analysis&, const Settings&, const std::atomic<bool>& cancel, std::vector<Note>& notes) = 0;
};

// Dettato (Apache-2.0) in ONNX Runtime, its models from dettatoModelFolder().
std::unique_ptr<TranscriptionBackend> makeDettatoBackend();
// The app bundle's Resources/Dettato; the CLEF_DETTATO_MODELS environment variable overrides it (tests, development).
juce::File dettatoModelFolder();
}
