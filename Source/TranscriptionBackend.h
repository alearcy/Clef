#pragma once
// D131: the boundary with the transcription engine. Audio in (16 kHz mono), notes out. Worker threads only.
#include "Transcription.h"
#include <atomic>
#include <functional>
#include <memory>

namespace composer::transcription
{
inline constexpr double modelSampleRate = 16000.0;

class TranscriptionBackend
{
public:
    virtual ~TranscriptionBackend() = default;
    // Loads the weights; the first call on a Mac can take seconds before `cancel` is seen.
    virtual juce::Result load(const juce::File& model, const std::atomic<bool>& cancel) = 0;
    // `instrumentIds` restricts the notes to those groups. Note velocities are not set.
    virtual juce::Result transcribe(const std::vector<float>& samples, const std::vector<int>& instrumentIds,
                                    const std::atomic<bool>& cancel, const std::function<void(float)>& progress,
                                    std::vector<Note>& notes) = 0;
};

std::unique_ptr<TranscriptionBackend> makeMuscriptorBackend();
}
