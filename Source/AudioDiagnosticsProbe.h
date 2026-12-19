#pragma once
// D135: what the audio callback records for the diagnostics. Included in Tracktion's DeviceManager TU
// (cmake/TracktionMidiSafety.cmake), so it depends on juce_core only. The callback is the single producer:
// bounded, lock-free, allocation-free work only. The message thread is the single consumer.
#include <juce_core/juce_core.h>
#include <array>
#include <atomic>
#include <cstdint>

namespace composer::audioDiagnostics
{
struct Block
{
    juce::int64 endTicks = 0; // juce::Time high-resolution ticks when the block finished
    float durationMs = 0, budgetMs = 0;
    bool silenced = false; // Tracktion muted the block because its load passed the limit: heard as a gap
    bool overrun() const noexcept { return silenced || (budgetMs > 0 && durationMs > budgetMs); }
};

struct Probe
{
    static constexpr std::uint32_t capacity = 8192; // power of two: indices wrap with the unsigned counters

    // Audio thread.
    void push(const Block& block) noexcept
    {
        blocks.fetch_add(1, std::memory_order_relaxed);
        if (block.overrun()) overruns.fetch_add(1, std::memory_order_relaxed);
        const auto write = writeIndex.load(std::memory_order_relaxed);
        if (write - readIndex.load(std::memory_order_acquire) >= capacity)
        {
            dropped.fetch_add(1, std::memory_order_relaxed); // counted above; only its duration is lost
            return;
        }
        ring[write % capacity] = block;
        writeIndex.store(write + 1, std::memory_order_release);
    }

    // Message thread.
    template <typename Visit>
    void drain(Visit&& visit)
    {
        auto read = readIndex.load(std::memory_order_relaxed);
        const auto write = writeIndex.load(std::memory_order_acquire);
        for (; read != write; ++read) visit(ring[read % capacity]);
        readIndex.store(read, std::memory_order_release);
    }

    std::atomic<std::uint64_t> blocks { 0 }, overruns { 0 }, dropped { 0 };

private:
    std::array<Block, capacity> ring {};
    std::atomic<std::uint32_t> writeIndex { 0 }, readIndex { 0 };
};

inline Probe probe;

// Times one device block (Tracktion's whole callback work, Monitor FX included) against its budget.
struct BlockTimer
{
    BlockTimer(int numSamples, double sampleRate) noexcept
        : start(juce::Time::getHighResolutionTicks()), budgetMs(sampleRate > 0 ? static_cast<float>(numSamples * 1000.0 / sampleRate) : 0.0f) {}
    ~BlockTimer()
    {
        const auto end = juce::Time::getHighResolutionTicks();
        probe.push({ end, static_cast<float>(juce::Time::highResolutionTicksToSeconds(end - start) * 1000.0), budgetMs, silenced });
    }
    void silence() noexcept { silenced = true; }
    BlockTimer(const BlockTimer&) = delete;
    BlockTimer& operator=(const BlockTimer&) = delete;

    const juce::int64 start;
    const float budgetMs;
    bool silenced = false;
};
}
