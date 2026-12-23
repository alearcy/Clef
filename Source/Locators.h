#pragma once
#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>

namespace composer::locator
{
// D90: the loop, punch and project ranges, in project beats so a tempo or meter change keeps them
// on their bars. A range is never empty.
enum class Kind { loop, punch, project };
struct Range
{
    double start = 0, end = 0;
    bool valid() const { return std::isfinite(start) && std::isfinite(end) && start >= 0 && end > start; }
    bool operator==(const Range&) const = default;
};

// The locator band at the bottom of both rulers: one row per kind, in this order.
inline constexpr int rowHeight = 12, bandHeight = 3 * rowHeight;
inline Kind kindAtRow(int y) { return static_cast<Kind>(std::clamp(y / rowHeight, 0, 2)); }
inline int rowTop(Kind kind) { return static_cast<int>(kind) * rowHeight; }

// What a press grabbed: empty row space (a new range), the body (move) or one edge (resize).
enum class Grip { none, body, start, end };
inline constexpr float edgeTolerance = 5.0f;
inline Grip gripAt(const std::optional<Range>& range, float x, const std::function<float(double)>& xOf)
{
    if (!range) return Grip::none;
    const auto left = xOf(range->start), right = xOf(range->end);
    // The nearer edge wins when a short range puts both inside the tolerance.
    const auto toLeft = std::abs(x - left), toRight = std::abs(x - right);
    if (std::min(toLeft, toRight) <= edgeTolerance) return toRight < toLeft ? Grip::end : Grip::start;
    return x > left && x < right ? Grip::body : Grip::none;
}

// The range a drag shows; it may be invalid, and the caller refuses to commit an invalid one.
// `snap` is the surface's grid snap (identity with Alt). A body move keeps the length.
inline Range dragged(const std::optional<Range>& original, Grip grip, double downBeat, double beat,
                     const std::function<double(double)>& snap)
{
    if (grip == Grip::none || !original)
    {
        const auto a = snap(std::max(0.0, downBeat)), b = snap(std::max(0.0, beat));
        return { std::min(a, b), std::max(a, b) };
    }
    auto result = *original;
    if (grip == Grip::body)
    {
        const auto length = original->end - original->start;
        result.start = std::max(0.0, snap(original->start + beat - downBeat));
        result.end = result.start + length;
    }
    else if (grip == Grip::start) result.start = snap(std::max(0.0, beat));
    else result.end = snap(std::max(0.0, beat));
    return result;
}
}
