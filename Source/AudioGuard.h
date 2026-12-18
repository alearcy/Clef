#pragma once
#include <atomic>
#include <cmath>
#include <cstdint>

// F18: invalid samples (NaN, positive or negative infinity) are replaced by silence where they can enter the
// mix or leave the computer: at every plugin node's output (Tracktion's own sanitiser only caught NaN), at the
// end of each Monitor FX route and at the device output. Finite samples, however large, pass unchanged: they
// are legitimate float headroom. The audio thread only counts; the message thread reports (no allocation, lock
// or wait here).
namespace composer::audioGuard
{
// The plugin whose output was last cleaned (Tracktion item ID), or `deviceOutput` for the Monitor FX stage.
inline constexpr std::uint64_t deviceOutput = ~std::uint64_t {};
inline std::atomic<std::uint32_t> faultCount { 0 };
inline std::atomic<std::uint64_t> lastSource { 0 };

// Zeroes every non-finite sample of one channel; true when it found one.
inline bool clean(float* data, int count) noexcept
{
    bool found = false;
    for (int i = 0; i < count; ++i)
        if (!std::isfinite(data[i]))
        {
            data[i] = 0.0f;
            found = true;
        }
    return found;
}

inline void report(std::uint64_t source) noexcept
{
    lastSource.store(source, std::memory_order_relaxed);
    faultCount.fetch_add(1, std::memory_order_release);
}
}
