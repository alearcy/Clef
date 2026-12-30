#pragma once
// D132: the notation dynamics of a part (D86 marks and hairpins) as a level over time, 0–127, for Write Dynamics.
// Beats are part-local. A crescendo opens late and a diminuendo drops early, both with soft ends.
#include "ScoreDynamics.h"
#include "ArticulationMap.h"
#include "ControllerCurve.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <vector>

namespace composer::dynamicsWrite
{
inline constexpr std::array<int, dynamics::levels> levelValues { 16, 32, 48, 64, 80, 96, 112, 127 };
inline constexpr int beforeFirstMark = 80; // mf
inline constexpr double hairpinStep = 0.125, stepEdge = 1.0 / 64.0;

// The share of a hairpin's change reached at `progress` (0–1): a smoothstep, delayed for a crescendo and mirrored
// (early) for a diminuendo.
inline double hairpinShape(double progress, bool crescendo)
{
    const auto smooth = [](double x) { return x * x * (3.0 - 2.0 * x); };
    const auto p = juce::jlimit(0.0, 1.0, progress);
    return crescendo ? smooth(std::pow(p, 1.4)) : 1.0 - smooth(std::pow(1.0 - p, 1.4));
}

// The level at `beat`: the last mark's; inside a hairpin, on its way from the level it starts at to the next mark
// (one level further when there is none); after it, the level it reached until the next mark.
inline double levelAt(const std::vector<dynamics::Mark>& marks, double beat)
{
    double level = beforeFirstMark;
    for (size_t i = 0; i < marks.size() && marks[i].beat <= beat + 1.0e-9; ++i)
    {
        const auto& mark = marks[i];
        if (!mark.hairpin()) { level = levelValues[static_cast<size_t>(mark.value)]; continue; }
        const bool crescendo = mark.value == 0;
        double target = juce::jlimit(1.0, 127.0, level + (crescendo ? 16.0 : -16.0));
        for (size_t j = i + 1; j < marks.size(); ++j)
            if (!marks[j].hairpin()) { target = levelValues[static_cast<size_t>(marks[j].value)]; break; }
        const auto progress = (beat - mark.beat) / mark.length;
        level = progress >= 1.0 ? target : level + (target - level) * hairpinShape(progress, crescendo);
    }
    return level;
}

// The level as controller points over [0, length): a point at the start, a step at each mark, samples along each
// hairpin; points that repeat the value on both sides are dropped.
inline std::vector<controller::Point> curve(const std::vector<dynamics::Mark>& marks, double length)
{
    std::vector<double> beats { 0.0 };
    for (const auto& mark : marks)
    {
        if (mark.beat > stepEdge) beats.push_back(mark.beat - stepEdge);
        beats.push_back(mark.beat);
        if (mark.hairpin())
            for (double b = mark.beat + hairpinStep; b < mark.beat + mark.length; b += hairpinStep) beats.push_back(b);
        if (mark.hairpin()) beats.push_back(mark.beat + mark.length);
    }
    std::sort(beats.begin(), beats.end());
    std::vector<controller::Point> points;
    for (const auto beat : beats)
    {
        if (beat < 0 || beat >= length || (!points.empty() && beat - points.back().beat < 1.0e-6)) continue;
        points.push_back({ beat, juce::jlimit(0, 127, static_cast<int>(std::lround(levelAt(marks, beat)))) });
    }
    std::vector<controller::Point> thinned;
    for (size_t i = 0; i < points.size(); ++i)
        if (i == 0 || i + 1 == points.size() || points[i].value != points[i - 1].value || points[i].value != points[i + 1].value)
            thinned.push_back(points[i]);
    return thinned;
}

// D133: the CC7 value that evens an articulation out. The reference articulation sits at 100, the MIDI default, so
// a quieter articulation can be raised as well as a louder one lowered; CC7 follows the MIDI volume curve
// (dB = 40 log10(value / 127)), so a 6 dB offset moves it by a factor of 10^(6/40). An unset offset counts as 0 dB.
inline constexpr int referenceVolume = 100;
inline double offsetOf(const articulationmap::Map& map, articulationmap::Articulation a)
{
    if (map.gain.reference == a) return 0.0;
    return map.gain.offsetsDb[static_cast<size_t>(a)].value_or(0.0);
}

inline bool levelsDiffer(const articulationmap::Map& map)
{
    for (size_t i = 0; i < articulationmap::articulationCount; ++i)
        if (map.articulations[i] && offsetOf(map, static_cast<articulationmap::Articulation>(i)) != 0.0) return true;
    return false;
}

inline int levelValue(const articulationmap::Map& map, articulationmap::Articulation a)
{
    return juce::jlimit(1, 127, static_cast<int>(std::lround(referenceVolume * std::pow(10.0, -offsetOf(map, a) / 40.0))));
}

// An articulation in force from a beat on; Sustain before the first.
struct InForce
{
    double beat = 0;
    articulationmap::Articulation articulation = articulationmap::Articulation::sustain;
};
// What Write Dynamics puts in a part: a velocity for the notes whose articulation takes its dynamics from it, and every
// point of the controllers it writes.
struct Written
{
    std::vector<std::optional<int>> velocities; // per attack
    std::map<int, std::vector<controller::Point>> controllers;
};
// `library` says what drives each articulation and how loud it is (null: the defaults); `levels`: D133's CC7.
inline Written written(const std::vector<dynamics::Mark>& marks, const std::vector<InForce>& changes, const articulationmap::Map* library,
                       const std::vector<double>& attacks, double length, bool levels = true)
{
    using articulationmap::Articulation;
    using articulationmap::Dynamics;
    const auto driverOf = [&](Articulation a)
    {
        const auto* def = library ? library->find(a) : nullptr;
        return def != nullptr ? def->dynamics() : articulationmap::defaultDynamics(a);
    };
    Written result;
    for (const auto attack : attacks)
    {
        auto now = Articulation::sustain;
        for (const auto& change : changes) if (change.beat <= attack + 1.0e-9) now = change.articulation;
        result.velocities.push_back(driverOf(now) != Dynamics::velocity ? std::nullopt
            : std::optional(juce::jlimit(1, 127, static_cast<int>(std::lround(levelAt(marks, attack))))));
    }
    // A controller follows the level over the whole part, so it never jumps when its articulation returns.
    std::set<Dynamics> drivers { driverOf(Articulation::sustain) };
    for (const auto& change : changes) drivers.insert(driverOf(change.articulation));
    for (const auto driver : drivers)
        if (driver != Dynamics::velocity) result.controllers[driver == Dynamics::cc1 ? 1 : 11] = curve(marks, length);
    // D133: CC7 steps with the articulation in force, so each one sounds as loud as its dynamic says.
    if (!levels || library == nullptr || !levelsDiffer(*library)) return result;
    auto& volume = result.controllers[7];
    const auto put = [&](double beat, int value)
    {
        const int last = volume.empty() ? -1 : volume.back().value;
        if (value == last) return;
        // A step, as the lane draws it: the old value holds up to a hair before the new one (like the dynamics curve).
        if (last >= 0 && beat > stepEdge) volume.push_back({ beat - stepEdge, last });
        volume.push_back({ beat, value });
    };
    put(0.0, levelValue(*library, Articulation::sustain));
    for (const auto& change : changes) put(std::max(0.0, change.beat), levelValue(*library, change.articulation));
    return result;
}
}
