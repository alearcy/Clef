#pragma once
#include "VoiceLines.h"
#include <array>
#include <optional>

namespace composer::orchestra
{
// D154: from the notes of a source part to what each player plays, as plain values. Positions are beats.

// ---- Roles --------------------------------------------------------------------------------------

// A voice is known by its role, so the basses keep the Bass when the number of voices changes. From the top.
inline constexpr int mostVoices = 8;
inline constexpr std::array<const char*, mostVoices> roleNames { "Melody", "Second", "Third", "Middle", "Voice 5", "Voice 6", "Tenor", "Bass" };
inline constexpr int bassRole = mostVoices - 1;
// The roles of `voices` voices, highest first.
inline std::vector<int> rolesOf(int voices)
{
    switch (std::clamp(voices, 0, mostVoices))
    {
        case 0: return {};
        case 1: return { 0 };
        case 2: return { 0, 7 };
        case 3: return { 0, 3, 7 };
        case 4: return { 0, 1, 6, 7 };
        case 5: return { 0, 1, 3, 6, 7 };
        case 6: return { 0, 1, 2, 3, 6, 7 };
        case 7: return { 0, 1, 2, 3, 4, 6, 7 };
        default: return { 0, 1, 2, 3, 4, 5, 6, 7 };
    }
}

// ---- The voices of a source ---------------------------------------------------------------------

struct Settings
{
    int voices = 0; // 0: as many as sound together, at most eight
    bool topDown = false;
    bool removeShort = true, align = true, merge = true;
    double shortMs = 60, alignMs = 25;
    bool operator==(const Settings&) const = default;
};
inline constexpr double leastShortMs = 10, mostShortMs = 250, leastAlignMs = 5, mostAlignMs = 60;

// D132, D133 on the linked parts: articulations from the notes, dynamics as controllers and velocity, and CC7.
struct Expression
{
    bool classify = true, dynamics = true, levels = true;
    bool operator==(const Expression&) const = default;
};

struct SourceNote
{
    voice::HeldNote held;
    int velocity = 80;
    int role = -1; // the voice chosen by hand, or -1
};
struct Voices
{
    std::vector<voice::HeldNote> notes; // per source note, as the clean-up leaves it
    std::vector<int> role;              // per source note; -1 when the clean-up left it out
    std::vector<bool> corrected;        // per source note: its voice was chosen by hand
    std::vector<int> roles;             // the voices found, highest first
    int together = 0;                   // the most notes at once: what Auto takes
    int kept = 0, leftOut = 0, byHand = 0;
};
inline Voices findVoices(const std::vector<SourceNote>& source, const Settings& settings, double beatsPerSecond)
{
    std::vector<voice::HeldNote> held;
    for (const auto& n : source) held.push_back(n.held);
    const auto beats = [beatsPerSecond](double ms) { return ms / 1000.0 * beatsPerSecond; };
    const auto cleaned = voice::clean(held, { settings.removeShort ? beats(settings.shortMs) : 0.0, settings.align ? beats(settings.alignMs) : 0.0, settings.merge });
    Voices result;
    result.notes = cleaned.notes;
    result.role.assign(source.size(), -1);
    result.corrected.assign(source.size(), false);
    std::vector<voice::HeldNote> kept;
    std::vector<size_t> at;
    for (size_t i = 0; i < source.size(); ++i)
        if (cleaned.into[i] == static_cast<int>(i)) { kept.push_back(cleaned.notes[i]); at.push_back(i); }
    const auto together = beats(voice::chordSeconds * 1000.0);
    result.together = std::min(mostVoices, static_cast<int>(voice::chordsOf(kept, together).sounding));
    const auto most = settings.voices > 0 ? std::min(settings.voices, mostVoices) : mostVoices;
    const auto found = settings.topDown ? voice::topDown(kept, together, most) : voice::followLines(kept, together, most);
    result.roles = rolesOf(found.voices);
    for (size_t k = 0; k < kept.size(); ++k)
    {
        const auto i = at[k];
        result.role[i] = result.roles[static_cast<size_t>(found.voiceOf[k])];
        // A role that is not there now leaves the note where it was found, and takes it back when it returns.
        if (source[i].role >= 0 && std::find(result.roles.begin(), result.roles.end(), source[i].role) != result.roles.end())
        {
            result.role[i] = source[i].role;
            result.corrected[i] = true;
            ++result.byHand;
        }
    }
    result.kept = static_cast<int>(kept.size());
    result.leftOut = static_cast<int>(source.size() - kept.size());
    return result;
}

// ---- What a player plays ------------------------------------------------------------------------

struct Playing
{
    unsigned roles = 0; // a bit for each role
    int octave = 0;     // -3 to 3
    int doubling = 0;   // 1: also the octave above, -1: also the octave below
    int low = 0, high = 127;
};
inline constexpr int mostOctaves = 3;

// By octaves to the nearest one inside the range; the pitch itself when there is none (a range under an octave).
inline int intoRange(int pitch, int low, int high)
{
    int moved = pitch;
    while (moved < low) moved += 12;
    while (moved > high) moved -= 12;
    return moved >= low && moved <= high ? moved : pitch;
}
struct Played
{
    size_t note = 0; // its source note
    int pitch = 60;
    bool moved = false;   // out of the instrument's range: moved by octaves
    bool doubled = false; // the added octave
};
// Highest voice first at each start. A pitch already sounding from the same start is not played twice.
inline std::vector<Played> play(const Voices& voices, const Playing& player)
{
    std::vector<Played> result;
    if (player.roles == 0) return result;
    std::vector<size_t> order;
    for (size_t i = 0; i < voices.role.size(); ++i)
        if (voices.role[i] >= 0 && (player.roles >> voices.role[i] & 1u) != 0) order.push_back(i);
    std::stable_sort(order.begin(), order.end(), [&voices](size_t a, size_t b)
    {
        if (std::abs(voices.notes[a].start - voices.notes[b].start) > voice::epsilon) return voices.notes[a].start < voices.notes[b].start;
        return voices.notes[a].pitch > voices.notes[b].pitch;
    });
    size_t chord = 0;
    const auto add = [&](Played played)
    {
        for (size_t k = chord; k < result.size(); ++k) if (result[k].pitch == played.pitch) return;
        result.push_back(played);
    };
    for (const auto i : order)
    {
        if (!result.empty() && voices.notes[i].start > voices.notes[result.back().note].start + voice::epsilon) chord = result.size();
        const int asked = voices.notes[i].pitch + 12 * player.octave;
        const int pitch = std::clamp(intoRange(asked, player.low, player.high), 0, 127);
        add({ i, pitch, pitch != asked, false });
        if (player.doubling == 0) continue;
        if (const int octave = pitch + 12 * player.doubling; octave >= player.low && octave <= player.high) add({ i, octave, false, true });
    }
    return result;
}
}
