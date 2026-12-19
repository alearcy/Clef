#pragma once
#include <array>

namespace composer::trackHeight
{
inline constexpr int minimum = 24, normal = 38, maximum = 320, step = 4;
inline constexpr std::array<int, 6> presets { minimum, 30, normal, 76, 152, 304 };
inline constexpr std::array<const char*, 6> names { "Micro", "Mini", "Normal", "Big", "Jumbo", "Huge" };
inline constexpr const char* property = "composerTrackHeight";
// A track's height steps through the presets, so every track keeps one of five heights: a drag snaps to the
// nearest preset; Increase and Decrease move one preset (a larger height from an older project steps down).
inline constexpr int nearest(int height)
{
    int best = presets.front();
    for (const auto preset : presets)
        if ((height > preset ? height - preset : preset - height) < (height > best ? height - best : best - height)) best = preset;
    return best;
}
inline constexpr int stepped(int height, bool up)
{
    if (up) { for (const auto preset : presets) if (preset > height) return preset; return height; }
    for (auto it = presets.rbegin(); it != presets.rend(); ++it) if (*it < height) return *it;
    return height;
}
}
