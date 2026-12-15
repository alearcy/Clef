#pragma once
// D132: articulations from how the notes are played, by simple rules on the part's notes. Beats, part-local. The
// thresholds are musical values of the engine, never stored in a library file nor shown.
#include "ArticulationMap.h"
#include <algorithm>
#include <map>
#include <vector>

namespace composer::classifier
{
using articulationmap::Articulation;

struct Note
{
    double start = 0, length = 0;
    int pitch = 60;
};
struct Change
{
    double beat = 0;
    Articulation articulation = Articulation::sustain;
    int notes = 0; // attacks it covers
    bool operator==(const Change&) const = default;
};

inline constexpr double overlap = 0.01,   // beats a note must overlap the next to be legato
                        sixteenth = 0.25, eighth = 0.5,
                        rest = 0.125,     // the shortest silence that counts as a rest: a 32nd
                        quarter = 1.0;
inline constexpr int spiccatoRun = 4, shortestRun = 2;

// One articulation per attack, decided by the highest note starting there; then runs too short to be meant
// (fewer than two attacks and under a quarter note) take their neighbour's. Returns where each articulation starts.
inline std::vector<Change> classify(const std::vector<Note>& notes)
{
    std::map<double, Note> top; // attack -> its highest note
    for (const auto& note : notes)
    {
        if (note.length <= 0) continue;
        auto [at, inserted] = top.try_emplace(note.start, note);
        if (!inserted && note.pitch > at->second.pitch) at->second = note;
    }
    std::vector<Note> line;
    for (const auto& [start, note] : top) line.push_back(note);
    const auto n = line.size();
    if (n == 0) return {};
    const auto end = [&](size_t i) { return line[i].start + line[i].length; };
    std::vector<Articulation> kinds(n, Articulation::sustain);
    std::vector<bool> shortRun(n, false);
    for (size_t i = 0; i < n;)
    {
        auto j = i;
        while (j < n && line[j].length <= sixteenth + 1.0e-9 && (j == i || line[j].start - line[j - 1].start <= eighth + 1.0e-9)) ++j;
        if (j - i >= static_cast<size_t>(spiccatoRun)) std::fill(shortRun.begin() + static_cast<std::ptrdiff_t>(i), shortRun.begin() + static_cast<std::ptrdiff_t>(j), true);
        i = std::max(j, i + 1);
    }
    for (size_t i = 0; i < n; ++i)
    {
        const bool last = i + 1 == n;
        // The legato transition plays on the note the previous one still holds, so both ends of an overlap are legato.
        if ((!last && end(i) > line[i + 1].start + overlap) || (i > 0 && end(i - 1) > line[i].start + overlap)) kinds[i] = Articulation::legato;
        else if (shortRun[i]) kinds[i] = Articulation::spiccato;
        else if (line[i].length <= eighth + 1.0e-9 && (last || line[i + 1].start - end(i) >= rest - 1.0e-9)) kinds[i] = Articulation::staccato;
    }

    std::vector<Change> runs;
    for (size_t i = 0; i < n; ++i)
        if (runs.empty() || runs.back().articulation != kinds[i]) runs.push_back({ line[i].start, kinds[i], 1 });
        else ++runs.back().notes;
    const auto span = [&](size_t r) { return (r + 1 < runs.size() ? runs[r + 1].beat : end(n - 1)) - runs[r].beat; };
    for (bool changed = true; changed && runs.size() > 1;)
    {
        changed = false;
        for (size_t r = 0; r < runs.size(); ++r)
        {
            if (runs[r].notes >= shortestRun || span(r) >= quarter - 1.0e-9) continue;
            const auto into = r > 0 ? r - 1 : r + 1; // the one before, or the next for the first
            runs[into].notes += runs[r].notes;
            runs[into].beat = std::min(runs[into].beat, runs[r].beat);
            runs.erase(runs.begin() + static_cast<std::ptrdiff_t>(r));
            for (size_t k = 1; k < runs.size();) // neighbours of one articulation join
                if (runs[k].articulation == runs[k - 1].articulation) { runs[k - 1].notes += runs[k].notes; runs.erase(runs.begin() + static_cast<std::ptrdiff_t>(k)); }
                else ++k;
            changed = true;
            break;
        }
    }
    return runs;
}
}
