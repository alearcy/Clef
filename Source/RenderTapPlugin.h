#pragma once
#include <tracktion_engine/tracktion_engine.h>
#include "AudioRecordQueue.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>

// F19: pass-through channel tap for audible real-time render. Inserted transiently on each
// captured channel (and on the master channel before MasterMonoPlugin) for the duration of a
// live playback pass, then removed before the render returns. Never persisted in the document
// and never appears in user insert lists.
//
// applyToBuffer performs no allocations, no locks and no I/O: it slices each incoming block
// against the target edit-time window [startSeconds, startSeconds + targetSamples / sampleRate)
// (already latency-compensated by Tracktion's PluginNode) and pushes stereo float blocks into
// composer::recording::Queue for background disk writing.
namespace composer::renderTap
{
inline constexpr const char* xmlTypeName = "composerRenderTap";

struct Target
{
    std::unique_ptr<juce::AudioFormatWriter> writer;
    recording::WriterState writerState;
    double startSeconds = 0.0;
    double sampleRate = 48000.0;
    juce::int64 targetSamples = 0;
    std::atomic<bool> armed { false };
    std::atomic<bool> started { false };
    std::atomic<bool> finished { false };
    std::atomic<juce::int64> capturedSamples { 0 };
    // Offline renders only (D150 freeze): the render thread writes the file itself, so no block can overflow a queue.
    bool direct = false;
    std::atomic<bool> writeFailed { false };
};

inline bool writeBlock(void* writerPtr, void*, juce::AudioBuffer<float>& block)
{
    auto* writer = static_cast<juce::AudioFormatWriter*>(writerPtr);
    return writer != nullptr && writer->writeFromAudioSampleBuffer(block, 0, block.getNumSamples());
}

class RenderTapPlugin final : public tracktion::Plugin
{
public:
    using Plugin::Plugin;

    static const char* getPluginName() { return "Render Tap"; }
    static const char* getShortName() { return "Tap"; }

    juce::String getName() const override { return "Render Tap"; }
    juce::String getPluginType() override { return xmlTypeName; }
    juce::String getSelectableDescription() override { return "Real-Time Render Tap"; }
    bool canBeAddedToClip() override { return false; }
    bool canBeAddedToRack() override { return false; }
    bool takesMidiInput() override { return false; }
    bool producesAudioWhenNoAudioInput() override { return false; }
    bool needsConstantBufferSize() override { return false; }
    BusLayout getBusses() const override { return BusLayout::singlePassThrough(); }

    void setTarget(Target* next) noexcept { target.store(next, std::memory_order_release); }

    void initialise(const tracktion::PluginInitialisationInfo&) override {}
    void deinitialise() override {}
    void reset() override {}

    void applyToBuffer(const tracktion::PluginRenderContext& fc) override
    {
        auto* t = target.load(std::memory_order_acquire);
        if (t == nullptr || !t->armed.load(std::memory_order_acquire) || t->finished.load(std::memory_order_acquire))
            return;
        auto* buffer = fc.destBuffer;
        if (!fc.isPlaying || buffer == nullptr || fc.bufferNumSamples <= 0 || buffer->getNumChannels() <= 0)
            return;

        const int num = fc.bufferNumSamples;
        int offset = 0;
        if (!t->started.load(std::memory_order_relaxed))
        {
            const double blockStart = fc.editTime.getStart().inSeconds();
            const double blockEnd = fc.editTime.getEnd().inSeconds();
            if (blockEnd <= t->startSeconds + 0.5 / std::max(1.0, t->sampleRate))
                return;
            if (blockStart < t->startSeconds)
                offset = juce::jlimit(0, num, static_cast<int>(std::llround((t->startSeconds - blockStart) * t->sampleRate)));
            if (offset >= num)
                return;
            t->started.store(true, std::memory_order_relaxed);
        }

        const auto captured = t->capturedSamples.load(std::memory_order_relaxed);
        const auto remaining = t->targetSamples - captured;
        if (remaining <= 0)
        {
            t->finished.store(true, std::memory_order_release);
            return;
        }
        const int toTake = static_cast<int>(std::min<juce::int64>(num - offset, remaining));
        if (toTake <= 0) return;

        const float* channels[2] {
            buffer->getReadPointer(0),
            buffer->getReadPointer(buffer->getNumChannels() > 1 ? 1 : 0)
        };
        if (t->direct)
        {
            const float* from[2] { channels[0] + offset, channels[1] + offset };
            if (!t->writer->writeFromFloatArrays(from, 2, toTake)) t->writeFailed.store(true, std::memory_order_relaxed);
        }
        else recording::Queue::instance().push(t->writerState, t->writer.get(), nullptr, channels, 2, fc.bufferStartSample + offset, toTake);

        const auto nextTotal = captured + toTake;
        t->capturedSamples.store(nextTotal, std::memory_order_release);
        if (nextTotal >= t->targetSamples)
            t->finished.store(true, std::memory_order_release);
    }

    void restorePluginStateFromValueTree(const juce::ValueTree&) override {}

private:
    std::atomic<Target*> target { nullptr };
};
}
