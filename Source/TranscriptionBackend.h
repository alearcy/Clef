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

// One part's result from its analysis and the 16 kHz audio it heard. Worker threads only.
inline juce::Result decodePart(TranscriptionBackend& engine, const Analysis& analysis, const Settings& settings, const std::vector<float>& heard,
                               double stretch, const std::atomic<bool>& cancel, Result& result)
{
    std::vector<Note> notes;
    if (const auto status = engine.decode(analysis, settings, cancel, notes); status.failed()) return status;
    result = analyse(std::move(notes), heard, modelSampleRate, stretch);
    if (!settings.leftOut || (!settings.repair && settings.shortestNote <= 0)) return juce::Result::ok();
    auto loose = settings;
    loose.repair = false;
    loose.shortestNote = 0;
    std::vector<Note> all;
    if (const auto status = engine.decode(analysis, loose, cancel, all); status.failed()) return status;
    std::map<int, std::vector<double>> kept; // pitch -> onsets, ascending
    for (const auto& note : result.notes) kept[note.pitch].push_back(note.onset);
    for (auto& note : cleaned(std::move(all)))
    {
        note.onset *= stretch;
        note.offset *= stretch;
        const auto& onsets = kept[note.pitch];
        const auto near = std::lower_bound(onsets.begin(), onsets.end(), note.onset - doubledSeconds);
        if (near == onsets.end() || *near > note.onset + doubledSeconds) result.leftOut.push_back(note);
    }
    return juce::Result::ok();
}

// Dettato (Apache-2.0) in ONNX Runtime, its models from dettatoModelFolder().
std::unique_ptr<TranscriptionBackend> makeDettatoBackend();
// The app bundle's Resources/Dettato; the CLEF_DETTATO_MODELS environment variable overrides it (tests, development).
juce::File dettatoModelFolder();
}
