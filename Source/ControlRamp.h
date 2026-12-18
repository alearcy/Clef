#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>

// F13: a smoothed control whose live ramp belongs to the processing thread alone.
//
// Any thread may publish a target or ask the ramp to jump to its target; neither touches the ramp.
// The processing thread calls follow() once per block, which consumes those requests and returns the
// ramp to advance. prepare() is the one exception: it writes the ramp directly, so it is called only
// from Plugin::initialise(), which Tracktion runs on the message thread while no graph holds the plugin.
// Lock-free, allocation-free and wait-free on every path.
namespace composer
{
class ControlRamp
{
public:
    using Ramp = juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear>;

    explicit ControlRamp(float initial) : ramp(initial), published(initial) {}

    // No graph processing the plugin.
    void prepare(double sampleRate, double rampSeconds, float value)
    {
        ramp.reset(sampleRate, rampSeconds);
        ramp.setCurrentAndTargetValue(value);
        published.store(value, std::memory_order_relaxed);
        jump.store(false, std::memory_order_relaxed);
    }

    // Any thread. The next block ramps to the target (publish) or starts on it (publishAndJump).
    void publish(float target) noexcept { published.store(target, std::memory_order_relaxed); }
    void publishAndJump(float target) noexcept
    {
        published.store(target, std::memory_order_relaxed);
        jump.store(true, std::memory_order_release);
    }
    void requestJump() noexcept { jump.store(true, std::memory_order_release); }
    float target() const noexcept { return published.load(std::memory_order_relaxed); }

    // Processing thread: follow the published target.
    Ramp& follow() noexcept
    {
        const bool snap = jump.exchange(false, std::memory_order_acquire);
        return apply(published.load(std::memory_order_relaxed), snap);
    }
    // Processing thread: follow a target the block itself reads (an automated parameter value).
    Ramp& follow(float value) noexcept { return apply(value, jump.exchange(false, std::memory_order_acquire)); }

private:
    Ramp& apply(float value, bool snap) noexcept
    {
        if (snap) ramp.setCurrentAndTargetValue(value);
        else ramp.setTargetValue(value);
        return ramp;
    }

    Ramp ramp;
    std::atomic<float> published;
    std::atomic<bool> jump { false };
};
}
