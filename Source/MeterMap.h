#pragma once
#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace composer::meter
{
// D43: the time-signature map of a document, as pure arithmetic so the piano roll, the arrangement
// ruler and the MIDI import share one conversion. Every value is in quarter-note beats, the unit the
// whole session already speaks; `startBeat` is an absolute project position.
struct Change
{
    double startBeat = 0;
    int numerator = 4, denominator = 4;
};

// A document always starts with a change at beat 0. A later change starts a new bar where it sits,
// so the bar that contains it simply ends early.
inline bool isValid(int numerator, int denominator)
{
    if (numerator < 1 || numerator > 64) return false;
    switch (denominator)
    {
        case 1: case 2: case 4: case 8: case 16: case 32: return true;
        default: return false;
    }
}

// Length of one bar in quarter-note beats: 3/4 is 3, 6/8 is 3, 5/8 is 2.5, 12/8 is 6.
inline double barLength(const Change& change)
{
    return static_cast<double>(change.numerator) * 4.0 / static_cast<double>(change.denominator);
}

struct Bar
{
    int number = 1;          // 1-based, as the ruler shows it
    double start = 0;        // project beat of its first beat
    double length = 4;       // quarter-note beats, shortened by a change inside the bar
    int numerator = 4, denominator = 4;
};

// The change in force at `beat`: the last one starting at or before it.
inline const Change* changeAt(const std::vector<Change>& changes, double beat)
{
    const Change* found = changes.empty() ? nullptr : &changes.front();
    for (const auto& change : changes)
    {
        if (change.startBeat <= beat + 1.0e-9) found = &change;
        else break;
    }
    return found;
}

// Bars intersecting [fromBeat, toBeat). The walk always starts at the first change, so bar numbers
// and bar origins stay authoritative even when the visible range begins mid-bar.
inline std::vector<Bar> barsBetween(const std::vector<Change>& changes, double fromBeat, double toBeat)
{
    std::vector<Bar> bars;
    if (changes.empty() || !(toBeat > fromBeat)) return bars;
    int number = 1;
    for (size_t index = 0; index < changes.size(); ++index)
    {
        const auto& change = changes[index];
        const auto length = barLength(change);
        if (!(length > 0)) break;
        const auto sectionEnd = index + 1 < changes.size()
            ? changes[index + 1].startBeat : std::numeric_limits<double>::infinity();
        for (auto start = change.startBeat; start < sectionEnd - 1.0e-9; start += length)
        {
            if (start >= toBeat) return bars;
            const auto end = std::min(start + length, sectionEnd);
            if (end > fromBeat)
                bars.push_back({number, start, end - start, change.numerator, change.denominator});
            ++number;
        }
    }
    return bars;
}

// The bar that contains `beat`, or the nearest one when the position is past the last change.
inline bool barAt(const std::vector<Change>& changes, double beat, Bar& result)
{
    const auto bars = barsBetween(changes, beat, beat + 1.0e-6);
    if (bars.empty()) return false;
    result = bars.front();
    return true;
}

// D48: at a low zoom only every 2nd, 4th, 8th... bar keeps its line or label, so they stay at least
// `minPixels` apart; a bar that starts a new meter always stays.
inline int thinningStride(const std::vector<Bar>& bars, double pixelsPerBeat, double minPixels)
{
    if (bars.empty() || !(pixelsPerBeat > 0)) return 1;
    double shortest = std::numeric_limits<double>::infinity();
    // Nominal lengths: a bar cut short by a meter change must not thin the whole ruler.
    for (const auto& bar : bars) shortest = std::min(shortest, barLength({ 0, bar.numerator, bar.denominator }));
    int stride = 1;
    while (stride < (1 << 20) && shortest * pixelsPerBeat * stride < minPixels) stride *= 2;
    return stride;
}

inline std::vector<Bar> thinned(std::vector<Bar> bars, double pixelsPerBeat, double minPixels)
{
    const int stride = thinningStride(bars, pixelsPerBeat, minPixels);
    if (stride == 1) return bars;
    std::vector<Bar> kept;
    for (size_t i = 0; i < bars.size(); ++i)
    {
        const bool newMeter = i > 0 && (bars[i].numerator != bars[i - 1].numerator || bars[i].denominator != bars[i - 1].denominator);
        if ((bars[i].number - 1) % stride == 0 || newMeter) kept.push_back(bars[i]);
    }
    return kept;
}
}
