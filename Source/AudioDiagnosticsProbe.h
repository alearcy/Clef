#pragma once
// D135: what the audio callback records for the diagnostics. Included in Tracktion's playback TU
// (cmake/TracktionMidiSafety.cmake), so it depends on juce_core only. The callback is the single producer:
// lock-free, allocation-free work only. The message thread is the single consumer.
#include <juce_core/juce_core.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>

namespace composer::audioDiagnostics
{
// One plugin's processing time in one block. The address only identifies the plugin: it may be gone, so it is compared
// with the live ones (pluginAt) and never followed.
struct PluginTime { const void* plugin = nullptr; float ms = 0; };
using SlowestPlugins = std::array<PluginTime, 3>; // slowest first; empty entries have no plugin

struct Block
{
    juce::int64 endTicks = 0; // juce::Time high-resolution ticks when the block finished
    float durationMs = 0, budgetMs = 0;
    bool silenced = false; // Tracktion muted the block because its load passed the limit: heard as a gap
    SlowestPlugins slowest {};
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

// The slowest plugins of the block being processed. Several audio threads add to it at once.
class SlowestOfBlock
{
public:
    void clear() noexcept { for (auto& slot : slots) slot.store(0, std::memory_order_relaxed); }
    void add(const void* plugin, double ms) noexcept
    {
        const auto entry = pack(plugin, ms);
        for (;;)
        {
            // Slots only grow within a block, so the smallest one read here is still the smallest if it has not changed.
            auto* smallest = &slots[0];
            auto value = smallest->load(std::memory_order_relaxed);
            for (auto& slot : slots)
                if (const auto v = slot.load(std::memory_order_relaxed); v < value) smallest = &slot, value = v;
            if (entry <= value || smallest->compare_exchange_weak(value, entry, std::memory_order_relaxed)) return;
        }
    }
    SlowestPlugins get() const noexcept
    {
        SlowestPlugins result;
        for (size_t i = 0; i < slots.size(); ++i) result[i] = unpack(slots[i].load(std::memory_order_relaxed));
        std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) { return a.ms > b.ms; });
        return result;
    }

private:
    // Time and plugin in one word, so both change together: microseconds in the top 20 bits (up to a second), which
    // orders the entries by time, and the address (47 bits, a multiple of 8) in the lower 44.
    static constexpr int addressBits = 44;
    static constexpr std::uint64_t maxMicroseconds = (1u << 20) - 1;
    static std::uint64_t pack(const void* plugin, double ms) noexcept
    {
        const auto us = static_cast<std::uint64_t>(juce::jlimit(0.0, static_cast<double>(maxMicroseconds), ms * 1000.0));
        return us << addressBits | static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(plugin)) >> 3;
    }
    static PluginTime unpack(std::uint64_t entry) noexcept
    {
        return { reinterpret_cast<const void*>(static_cast<std::uintptr_t>((entry & ((std::uint64_t(1) << addressBits) - 1)) << 3)),
                 static_cast<float>(entry >> addressBits) / 1000.0f };
    }
    std::array<std::atomic<std::uint64_t>, std::tuple_size_v<SlowestPlugins>> slots {};
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
};

inline SlowestOfBlock slowestOfBlock;

// Times one plugin in the block being processed: a hosted or built-in plugin of a project, or one of Monitor FX.
// Null: nothing is timed (offline renders).
struct PluginTimer
{
    explicit PluginTimer(const void* pluginToTime) noexcept
        : plugin(pluginToTime), start(plugin != nullptr ? juce::Time::getHighResolutionTicks() : 0) {}
    ~PluginTimer()
    {
        if (plugin != nullptr)
            slowestOfBlock.add(plugin, juce::Time::highResolutionTicksToSeconds(juce::Time::getHighResolutionTicks() - start) * 1000.0);
    }
    PluginTimer(const PluginTimer&) = delete;
    PluginTimer& operator=(const PluginTimer&) = delete;

    const void* const plugin;
    const juce::int64 start;
};

// Times one device block (Tracktion's whole callback work, Monitor FX included) against its budget.
struct BlockTimer
{
    BlockTimer(int numSamples, double sampleRate) noexcept
        : start(juce::Time::getHighResolutionTicks()), budgetMs(sampleRate > 0 ? static_cast<float>(numSamples * 1000.0 / sampleRate) : 0.0f)
    { slowestOfBlock.clear(); }
    ~BlockTimer()
    {
        const auto end = juce::Time::getHighResolutionTicks();
        probe.push({ end, static_cast<float>(juce::Time::highResolutionTicksToSeconds(end - start) * 1000.0), budgetMs, silenced, slowestOfBlock.get() });
    }
    void silence() noexcept { silenced = true; }
    BlockTimer(const BlockTimer&) = delete;
    BlockTimer& operator=(const BlockTimer&) = delete;

    const juce::int64 start;
    const float budgetMs;
    bool silenced = false;
};
}
