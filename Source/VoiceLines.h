#pragma once
#include "ChordNotes.h"
#include <map>

namespace composer::voice
{
// D154: the clean-up of a MIDI part and the voices found in it, as plain values. Positions are beats.

using chord::HeldNote;
using chord::VoiceSplit;
using chord::epsilon;

// A note may hold over the start of the next by a third of its length, half a beat at most: legato, not another voice.
inline constexpr double legatoShare = 1.0 / 3.0, legatoBeats = 0.5;
inline double legatoOverlap(const HeldNote& n) { return std::min(legatoBeats, (n.end - n.start) * legatoShare); }

// ---- Clean-up -----------------------------------------------------------------------------------

struct CleanUp
{
    double shortest = 0;    // notes shorter than this are removed; 0 keeps them all
    double together = 0;    // notes that start this close to a chord's first note start together; 0 moves none
    bool mergeSame = false; // a note that starts while its pitch still sounds becomes part of it; a legato overlap is a
                            // repeated note, so the first one ends there instead
};
struct Cleaned
{
    std::vector<HeldNote> notes; // as given, moved or lengthened where kept
    std::vector<int> into;       // per note: itself when kept, the note it was merged into, or -1 when removed
};
inline std::vector<size_t> inOnsetOrder(const std::vector<HeldNote>& notes)
{
    std::vector<size_t> order(notes.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&notes](size_t a, size_t b) { return notes[a].start < notes[b].start; });
    return order;
}
inline Cleaned clean(const std::vector<HeldNote>& notes, const CleanUp& settings)
{
    Cleaned result { notes, std::vector<int>(notes.size()) };
    const auto order = inOnsetOrder(notes);
    for (size_t i = 0; i < notes.size(); ++i) result.into[i] = static_cast<int>(i);
    if (settings.mergeSame)
    {
        std::map<int, size_t> sounding; // the last note kept of each pitch
        for (const auto i : order)
        {
            const auto found = sounding.find(notes[i].pitch);
            if (found == sounding.end() || result.notes[found->second].end <= notes[i].start + epsilon) { sounding[notes[i].pitch] = i; continue; }
            auto& held = result.notes[found->second];
            if (notes[i].start > held.start + epsilon && held.end - notes[i].start <= legatoOverlap(held) + epsilon)
            {
                held.end = notes[i].start;
                sounding[notes[i].pitch] = i;
                continue;
            }
            held.end = std::max(held.end, notes[i].end);
            result.into[i] = static_cast<int>(found->second);
        }
    }
    const auto kept = [&result](size_t i) { return result.into[i] == static_cast<int>(i); };
    if (settings.shortest > 0)
        for (size_t i = 0; i < notes.size(); ++i)
            if (kept(i) && result.notes[i].end - result.notes[i].start < settings.shortest - epsilon)
                for (auto& to : result.into)
                    if (to == static_cast<int>(i)) to = -1; // what was merged into it goes with it
    if (settings.together > 0)
    {
        std::vector<size_t> chord;
        const auto align = [&]
        {
            if (chord.size() < 2) return;
            double sum = 0;
            for (const auto i : chord) sum += result.notes[i].start;
            for (const auto i : chord)
            {
                auto& note = result.notes[i];
                const double start = sum / static_cast<double>(chord.size());
                note.end = std::max(note.end, start + epsilon * 2); // a speck never ends before it starts
                note.start = start;
            }
        };
        for (const auto i : order)
        {
            if (!kept(i)) continue;
            if (!chord.empty() && notes[i].start - notes[chord.front()].start > settings.together + epsilon) { align(); chord.clear(); }
            chord.push_back(i);
        }
        align();
    }
    return result;
}

// Notes that start this close together are one chord.
inline constexpr double chordSeconds = 0.025;

// ---- Chords -------------------------------------------------------------------------------------

// Notes that start together, highest first, with the earlier notes still held under them.
struct Chord { double at = 0; std::vector<size_t> starting, held; };
struct Chords
{
    std::vector<Chord> list;
    std::vector<double> frees; // where each note leaves its voice free: its end, or the start of the note it overlaps in legato
    size_t sounding = 0;       // the most notes at once
    double close = epsilon;
};
inline Chords chordsOf(const std::vector<HeldNote>& notes, double together)
{
    Chords result;
    result.close = std::max(together, 0.0) + epsilon;
    const auto close = result.close;
    const auto order = inOnsetOrder(notes);
    std::vector<double> starts;
    for (const auto i : order) starts.push_back(notes[i].start);
    result.frees.resize(notes.size());
    for (size_t i = 0; i < notes.size(); ++i)
    {
        const auto& n = notes[i];
        const auto next = std::upper_bound(starts.begin(), starts.end(), std::max(n.start + close, n.end - legatoOverlap(n) - epsilon));
        result.frees[i] = next != starts.end() && *next < n.end ? *next : n.end;
    }
    for (const auto i : order)
    {
        if (result.list.empty() || notes[i].start - result.list.back().at > close) result.list.push_back({ notes[i].start, {}, {} });
        result.list.back().starting.push_back(i);
    }
    std::vector<size_t> held;
    for (auto& c : result.list)
    {
        held.erase(std::remove_if(held.begin(), held.end(), [&](size_t i) { return result.frees[i] <= c.at + close; }), held.end());
        c.held = held;
        std::stable_sort(c.starting.begin(), c.starting.end(), [&notes](size_t a, size_t b) { return notes[a].pitch > notes[b].pitch; });
        held.insert(held.end(), c.starting.begin(), c.starting.end());
        result.sounding = std::max(result.sounding, held.size());
    }
    return result;
}

// ---- Top down -----------------------------------------------------------------------------------

// The highest note sounding is voice 0, the next voice 1 and so on, at every chord. With fewer voices than notes the
// inner notes closest to each other share a voice.
inline VoiceSplit topDown(const std::vector<HeldNote>& notes, double together = 0, int most = 0)
{
    VoiceSplit result;
    result.voiceOf.assign(notes.size(), -1);
    const auto chords = chordsOf(notes, together);
    const auto voices = most > 0 ? std::min(chords.sounding, static_cast<size_t>(most)) : chords.sounding;
    result.voices = static_cast<int>(voices);
    for (const auto& c : chords.list)
    {
        auto sounding = c.held;
        sounding.insert(sounding.end(), c.starting.begin(), c.starting.end());
        std::stable_sort(sounding.begin(), sounding.end(), [&notes](size_t a, size_t b) { return notes[a].pitch > notes[b].pitch; });
        std::vector<size_t> first; // the place in `sounding` where each voice begins
        for (size_t i = 0; i < sounding.size(); ++i) first.push_back(i);
        while (first.size() > voices)
        {
            // Voices i - 1 and i become one: two inner ones when there are, so the top and the bottom stay whole.
            const bool inner = first.size() > 3;
            size_t found = inner ? 2 : 1;
            int distance = 128;
            for (size_t i = inner ? 2 : 1; i + (inner ? 1 : 0) < first.size(); ++i)
                if (const int d = notes[sounding[first[i] - 1]].pitch - notes[sounding[first[i]]].pitch; d < distance) { distance = d; found = i; }
            first.erase(first.begin() + static_cast<std::ptrdiff_t>(found));
        }
        for (size_t v = 0; v < first.size(); ++v)
            for (size_t i = first[v]; i < (v + 1 < first.size() ? first[v + 1] : sounding.size()); ++i)
                if (std::find(c.starting.begin(), c.starting.end(), sounding[i]) != c.starting.end())
                    result.voiceOf[sounding[i]] = static_cast<int>(v);
    }
    return result;
}

// ---- Follow lines -------------------------------------------------------------------------------

// In semitones of movement: crossing a voice that is sounding, resting the top or the bottom voice instead of an
// inner one, and adding a chord note to the top or the bottom voice.
inline constexpr double crossingCost = 5, outerRestCost = 0.5, outerChordCost = 12;

// The voice (0 = top) of each note, in the order given. Notes that start within `together` beats are one chord.
// There are as many voices as notes sounding at once, short legato overlaps left out, and at most `most` (0: no
// limit). Each voice goes on from its own last note with the smallest total movement; the notes of one chord never
// cross. With fewer voices than notes, the inner note closest to another joins that note's voice.
inline VoiceSplit followLines(const std::vector<HeldNote>& notes, double together = 0, int most = 0)
{
    VoiceSplit result;
    result.voiceOf.assign(notes.size(), -1);
    if (notes.empty()) return result;
    const auto found = chordsOf(notes, together);
    const auto& chords = found.list;
    const auto& frees = found.frees;
    const auto sounding = found.sounding;
    const auto close = found.close;
    const auto voices = most > 0 ? std::min(sounding, static_cast<size_t>(most)) : sounding;
    result.voices = static_cast<int>(voices);

    // The inner pitch closest to its neighbour, which is the one a chord can best share a voice for.
    const auto closest = [](const std::vector<int>& pitches) // highest first, three or more
    {
        size_t found = 1;
        int distance = 128;
        for (size_t i = 1; i + 1 < pitches.size(); ++i)
            if (const int d = std::min(pitches[i - 1] - pitches[i], pitches[i] - pitches[i + 1]); d < distance) { distance = d; found = i; }
        return found;
    };

    // Each voice starts from its mean pitch where all the voices sound, so a bass that enters alone is the bass.
    std::vector<double> last(voices, 0);
    size_t full = 0;
    for (const auto& c : chords)
    {
        if (c.held.size() + c.starting.size() < voices) continue;
        std::vector<int> pitches;
        for (const auto i : c.held) pitches.push_back(notes[i].pitch);
        for (const auto i : c.starting) pitches.push_back(notes[i].pitch);
        std::sort(pitches.rbegin(), pitches.rend());
        while (pitches.size() > voices) pitches.erase(pitches.begin() + (pitches.size() > 2 ? static_cast<std::ptrdiff_t>(closest(pitches)) : 1));
        for (size_t v = 0; v < voices; ++v) last[v] += pitches[v];
        ++full;
    }
    for (auto& pitch : last) pitch /= static_cast<double>(full); // the fullest chord always counts

    std::vector<double> busy(voices, -std::numeric_limits<double>::infinity());
    const auto isOuter = [voices](size_t v) { return voices > 2 && (v == 0 || v + 1 == voices); };
    for (const auto& c : chords)
    {
        std::vector<size_t> free, taken;
        for (size_t v = 0; v < voices; ++v) (busy[v] <= c.at + close ? free : taken).push_back(v);

        // More notes than free voices: the note closest to another sounding one waits to share a voice. The highest
        // and the lowest of the chord wait last.
        auto lines = c.starting;
        std::vector<size_t> shared;
        while (lines.size() > free.size())
        {
            size_t found = 0;
            double least = std::numeric_limits<double>::infinity();
            for (size_t i = 0; i < lines.size(); ++i)
            {
                const int pitch = notes[lines[i]].pitch;
                double distance = std::numeric_limits<double>::infinity();
                bool above = i > 0, below = i + 1 < lines.size();
                if (above) distance = std::min(distance, static_cast<double>(notes[lines[i - 1]].pitch - pitch));
                if (below) distance = std::min(distance, static_cast<double>(pitch - notes[lines[i + 1]].pitch));
                for (const auto v : taken)
                {
                    distance = std::min(distance, std::abs(last[v] - pitch));
                    (last[v] >= pitch ? above : below) = true;
                }
                if (!above || !below) distance += 128;
                if (distance < least) { least = distance; found = i; }
            }
            shared.push_back(lines[found]);
            lines.erase(lines.begin() + static_cast<std::ptrdiff_t>(found));
        }

        // The cheapest way to give the lines, highest first, to free voices in their order.
        const auto cost = [&](size_t note, size_t v)
        {
            const double pitch = notes[note].pitch;
            double total = std::abs(pitch - last[v]);
            for (const auto other : taken)
                if (other < v ? last[other] < pitch : last[other] > pitch) total += crossingCost;
            return total;
        };
        const auto rows = lines.size() + 1, columns = free.size() + 1;
        std::vector<double> best(rows * columns, std::numeric_limits<double>::infinity());
        std::vector<char> gives(rows * columns, 0);
        best[0] = 0;
        for (size_t j = 1; j < columns; ++j)
            for (size_t i = 0; i < rows; ++i)
            {
                const auto here = i * columns + j;
                best[here] = best[here - 1] + (isOuter(free[j - 1]) ? outerRestCost : 0.0);
                if (i == 0) continue;
                const auto given = best[here - columns - 1] + cost(lines[i - 1], free[j - 1]);
                if (given < best[here] - epsilon) { best[here] = given; gives[here] = 1; }
            }
        for (size_t i = lines.size(), j = free.size(); i > 0; --j)
        {
            if (!gives[i * columns + j]) continue;
            const auto note = lines[--i];
            const auto v = free[j - 1];
            result.voiceOf[note] = static_cast<int>(v);
            last[v] = notes[note].pitch;
            busy[v] = frees[note];
        }
        // A shared voice keeps the pitch of its line; it is free when its last note is.
        for (const auto note : shared)
        {
            size_t found = 0;
            double least = std::numeric_limits<double>::infinity();
            for (size_t v = 0; v < voices; ++v)
            {
                if (busy[v] <= c.at + close && std::none_of(lines.begin(), lines.end(), [&](size_t l) { return result.voiceOf[l] == static_cast<int>(v); })) continue;
                const double distance = std::abs(last[v] - notes[note].pitch) + (isOuter(v) ? outerChordCost : 0.0);
                if (distance < least) { least = distance; found = v; }
            }
            result.voiceOf[note] = static_cast<int>(found);
            busy[found] = std::max(busy[found], frees[note]);
        }
    }
    return result;
}
}
