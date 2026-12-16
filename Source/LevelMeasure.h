#pragma once
// D134: the level of each articulation of a library as the loaded instrument plays it. Pure maths; the render is
// the session's (ProjectSessionMeasure.cpp). Each articulation plays one test note at three dynamics, one slot of
// slotSeconds after another in a single render; its level is the loudest 100 ms of each slot (a short note is measured at its body, not averaged with silence), averaged in dB.
#include "ArticulationMap.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <vector>

namespace composer::levelMeasure
{
inline constexpr std::array<int, 3> dynamicLevels { 48, 80, 112 }; // p, mf, f
inline constexpr double noteSeconds = 2.0, slotSeconds = 3.0, windowSeconds = 0.1, silenceDb = -80.0;
inline constexpr int testPitch = 60;

struct Slot { articulationmap::Articulation articulation; int level; double start; };

inline std::vector<Slot> layout(const std::vector<articulationmap::Articulation>& articulations)
{
    std::vector<Slot> slots;
    for (const auto a : articulations)
        for (const auto level : dynamicLevels) slots.push_back({ a, level, static_cast<double>(slots.size()) * slotSeconds });
    return slots;
}

// The loudest `windowSeconds` (100 ms) of the samples in dB (RMS, mono mix already done); a floor value for silence.
inline double loudestWindowDb(const std::vector<float>& samples, double rate)
{
    const auto window = static_cast<size_t>(std::max(1.0, windowSeconds * rate));
    if (samples.size() < window) return -200.0;
    const auto hop = std::max<size_t>(1, window / 8);
    double best = 0.0, sum = 0.0;
    for (size_t i = 0; i < window; ++i) sum += static_cast<double>(samples[i]) * samples[i];
    best = sum;
    for (size_t start = hop; start + window <= samples.size(); start += hop)
    {
        for (size_t i = start - hop; i < start; ++i) sum -= static_cast<double>(samples[i]) * samples[i];
        for (size_t i = start - hop + window; i < start + window && i < samples.size(); ++i) sum += static_cast<double>(samples[i]) * samples[i];
        best = std::max(best, sum);
    }
    const auto mean = std::max(0.0, best) / static_cast<double>(window);
    return mean > 0.0 ? 10.0 * std::log10(mean) : -200.0;
}

struct Outcome
{
    std::array<std::optional<double>, articulationmap::articulationCount> levelDb, offsetDb;
    std::array<bool, articulationmap::articulationCount> measured {}, silent {};
    bool referenceSilent = false;
};

// `slotDb` holds one dB value per slot of layout(). An articulation whose three slots are all below the silence floor
// is silent. Offsets are against `reference` (0.1 dB, limited to -24..24); with a silent reference nothing is offset.
inline Outcome evaluate(const std::vector<Slot>& slots, const std::vector<double>& slotDb, articulationmap::Articulation reference)
{
    Outcome outcome;
    std::array<double, articulationmap::articulationCount> sum {};
    std::array<int, articulationmap::articulationCount> count {};
    for (size_t i = 0; i < slots.size() && i < slotDb.size(); ++i)
    {
        const auto a = static_cast<size_t>(slots[i].articulation);
        outcome.measured[a] = true;
        if (slotDb[i] > silenceDb) { sum[a] += slotDb[i]; ++count[a]; }
    }
    for (size_t a = 0; a < sum.size(); ++a)
    {
        if (!outcome.measured[a]) continue;
        if (count[a] == 0) outcome.silent[a] = true;
        else outcome.levelDb[a] = sum[a] / count[a];
    }
    const auto ref = static_cast<size_t>(reference);
    outcome.referenceSilent = outcome.measured[ref] && !outcome.levelDb[ref];
    if (!outcome.referenceSilent && outcome.levelDb[ref])
        for (size_t a = 0; a < sum.size(); ++a)
            if (outcome.levelDb[a])
                outcome.offsetDb[a] = a == ref ? 0.0 : std::clamp(std::round((*outcome.levelDb[a] - *outcome.levelDb[ref]) * 10.0) / 10.0, -24.0, 24.0);
    return outcome;
}
}
