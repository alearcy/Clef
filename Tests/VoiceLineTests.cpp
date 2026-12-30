// D154: the clean-up of a MIDI part and Follow lines, the voices found in it.
#include "Orchestration.h"
#include <iostream>
#include <random>
#include <stdexcept>

using namespace composer::voice;

namespace
{
using Voices = std::vector<int>;
using Notes = std::vector<HeldNote>;

void require(bool condition, const juce::String& message)
{
    if (!condition) throw std::runtime_error(message.toStdString());
}
void requireVoices(const VoiceSplit& found, int voices, const Voices& expected, const juce::String& message)
{
    juce::String text;
    for (const auto v : found.voiceOf) text << v << " ";
    require(found.voices == voices && found.voiceOf == expected, message + ": " + juce::String(found.voices) + " voices, " + text);
}
bool near(double a, double b) { return std::abs(a - b) < 1.0e-9; }

void lines()
{
    require(followLines({}).voices == 0 && followLines({}).voiceOf.empty(), "No notes, no voices");
    requireVoices(followLines({ { 0, 1, 60 }, { 1, 2, 62 }, { 2, 3, 64 } }), 1, { 0, 0, 0 }, "A plain line");
    requireVoices(followLines({ { 0, 1.2, 60 }, { 1, 2.2, 62 }, { 2, 3, 64 } }), 1, { 0, 0, 0 }, "A legato line is one voice");
    requireVoices(followLines({ { 0, 2, 60 }, { 1, 3, 62 }, { 2, 4, 64 } }), 2, { 1, 0, 1 }, "Notes held half their length are two voices");
    requireVoices(followLines({ { 0, 1, 60 }, { 0, 1, 67 }, { 0, 1, 64 }, { 1, 2, 60 }, { 1, 2, 69 }, { 1, 2, 65 } }), 3,
                  { 2, 0, 1, 2, 0, 1 }, "Chords in any order: the top note is the first voice");
    requireVoices(followLines({ { 0, 1, 60 }, { 0, 1, 60 } }), 2, { 0, 1 }, "A unison keeps the order given");

    // The board "Finding the voices": a legato melody that rests for a bar, over a held chord.
    const Notes fragment { { 0, 1.55, 79 }, { 1.5, 3.05, 77 }, { 3, 4.05, 76 }, { 4, 6.05, 77 }, { 6, 8.05, 74 }, { 12, 14.05, 79 }, { 14, 16, 81 },
                           { 0, 4, 70 }, { 4, 8, 70 }, { 8, 12, 69 }, { 12, 16, 70 }, { 0, 4, 65 }, { 4, 8, 67 }, { 8, 12, 67 }, { 12, 16, 65 },
                           { 0, 8, 46 }, { 8, 12, 48 }, { 12, 16, 46 } };
    const Voices whole { 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3 };
    requireVoices(followLines(fragment), 4, whole, "The melody keeps its voice through legato and a rest");
    require(composer::chord::splitVoices(fragment).voices == 5, "The top-down rule makes five voices of it");

    // A transcription's chords are never exactly together.
    auto loose = fragment;
    const double late[] { 0.02, 0, 0.03, 0.01 };
    for (size_t i = 0; i < loose.size(); ++i) loose[i].start += late[i % 4];
    requireVoices(followLines(loose, 0.034), 4, whole, "Notes that start within 25 ms are one chord");

    requireVoices(followLines({ { 0, 2, 40 }, { 2, 4, 43 }, { 2, 4, 64 }, { 2, 4, 72 }, { 4, 6, 41 } }), 3, { 2, 2, 1, 0, 2 },
                  "A bass that enters alone and stays alone is the bass");
    requireVoices(followLines({ { 0, 4, 60 }, { 0, 4, 64 }, { 0, 4, 67 }, { 2, 3, 84 } }), 4, { 3, 2, 1, 0 }, "A top note over held voices is the top voice");
    requireVoices(followLines({ { 0, 1, 60 }, { 0, 1, 64 }, { 0, 1, 67 }, { 0, 1, 71 }, { 1, 2, 60 }, { 1, 2, 71 } }), 4, { 3, 2, 1, 0, 3, 0 },
                  "The top and the bottom go on while the inner voices rest");
    // The lower voice climbs next to the held upper one: it stays the lower voice.
    requireVoices(followLines({ { 0, 6, 72 }, { 0, 2, 60 }, { 2, 4, 67 }, { 4, 6, 71 } }), 2, { 0, 1, 1, 1 }, "A voice climbing under a held one");
}

void fewerVoices()
{
    const Notes chords { { 0, 2, 76 }, { 0, 2, 67 }, { 0, 2, 64 }, { 0, 2, 48 }, { 2, 4, 77 }, { 2, 4, 69 }, { 2, 4, 65 }, { 2, 4, 41 } };
    requireVoices(followLines(chords, 0, 3), 3, { 0, 1, 1, 2, 0, 1, 1, 2 }, "Three voices for four notes: the inner two share one");
    const auto two = followLines(chords, 0, 2);
    require(two.voices == 2 && two.voiceOf[0] == 0 && two.voiceOf[3] == 1 && two.voiceOf[4] == 0 && two.voiceOf[7] == 1, "Two voices: the melody and the bass");
    requireVoices(followLines(chords, 0, 1), 1, Voices(8, 0), "One voice takes everything");
    require(followLines(chords, 0, 8).voices == 4, "A limit above the notes sounding changes nothing");
    // An inner note that enters over held voices joins the closest inner one.
    requireVoices(followLines({ { 0, 4, 76 }, { 0, 4, 64 }, { 0, 4, 48 }, { 2, 4, 67 } }, 0, 3), 3, { 0, 1, 2, 1 }, "A late chord note joins its neighbour");
}

// What must hold for any part: every note has a voice, and with enough voices none sounds over itself beyond legato.
void anyPart()
{
    std::mt19937 random(154);
    const auto pick = [&random](int from, int to) { return std::uniform_int_distribution<int>(from, to)(random); };
    for (int round = 0; round < 300; ++round)
    {
        Notes notes;
        for (int i = pick(1, 60); i > 0; --i)
        {
            const double start = pick(0, 64) / 4.0;
            notes.push_back({ start, start + pick(1, 16) / 4.0, pick(30, 96) });
        }
        const int most = round % 3 == 0 ? 0 : pick(1, 6);
        const auto found = followLines(notes, 0, most);
        require(found.voices > 0 && (most == 0 || found.voices <= most), "The number of voices");
        for (const auto v : found.voiceOf) require(v >= 0 && v < found.voices, "Every note has a voice");
        require(followLines(notes, 0, most).voiceOf == found.voiceOf, "The same part gives the same voices");
        if (most > 0) continue;
        for (size_t a = 0; a < notes.size(); ++a)
            for (size_t b = 0; b < notes.size(); ++b)
                if (a != b && found.voiceOf[a] == found.voiceOf[b] && notes[b].start >= notes[a].start)
                    require(notes[a].end - notes[b].start <= std::min(legatoBeats, (notes[a].end - notes[a].start) * legatoShare) + epsilon,
                            "Two notes of one voice overlap beyond legato");
    }
    Notes large;
    for (int i = 0; i < 20000; ++i) { const double start = i / 4 * 0.5; large.push_back({ start, start + 0.6, 84 - i % 4 * 9 - i / 4 % 5 }); }
    const auto from = juce::Time::getMillisecondCounterHiRes();
    require(followLines(large, 0.03).voices == 4, "Twenty thousand notes in four voices");
    const auto took = juce::Time::getMillisecondCounterHiRes() - from;
    std::cout << "20000 notes: " << took << " ms\n";
    require(took < 1000, "Voices of a long part are found in well under a second");
}

void cleaning()
{
    const Notes part { { 0, 2, 60 }, { 0.02, 2, 64 }, { 1, 4, 60 }, { 3, 3.05, 72 }, { 4.03, 5, 62 }, { 4, 5, 65 }, { 4.2, 5, 69 } };
    const auto untouched = clean(part, {});
    require(untouched.into == Voices({ 0, 1, 2, 3, 4, 5, 6 }) && near(untouched.notes[1].start, 0.02), "Every clean-up off changes nothing");

    const auto shorter = clean(part, { 0.08, 0, false });
    require(shorter.into == Voices({ 0, 1, 2, -1, 4, 5, 6 }), "Only the speck is removed");
    require(clean({ { 0, 0.5, 60 } }, { 0.5, 0, false }).into == Voices { 0 }, "A note as long as the limit stays");

    const auto merged = clean(part, { 0, 0, true });
    require(merged.into == Voices({ 0, 1, 0, 3, 4, 5, 6 }) && near(merged.notes[0].start, 0) && near(merged.notes[0].end, 4), "The second C is part of the first");
    require(clean({ { 0, 1, 60 }, { 1, 2, 60 } }, { 0, 0, true }).into == Voices({ 0, 1 }), "A repeated note that only touches stays");
    const auto repeated = clean({ { 0, 1.1, 60 }, { 1, 2.1, 60 }, { 2, 3, 60 } }, { 0, 0, true });
    require(repeated.into == Voices({ 0, 1, 2 }) && near(repeated.notes[0].end, 1) && near(repeated.notes[1].end, 2) && near(repeated.notes[2].end, 3),
            "Repeated notes that overlap slightly stay apart, each ending where the next starts");
    require(clean({ { 0, 3, 60 }, { 1, 2, 60 }, { 2, 4, 60 } }, { 0, 0, true }).into == Voices({ 0, 0, 0 }), "A chain becomes one note");
    require(clean({ { 0, 0.05, 60 }, { 0.02, 0.06, 60 } }, { 0.08, 0, true }).into == Voices({ -1, -1 }), "What a removed speck had taken goes with it");
    require(clean({ { 0, 0.05, 60 }, { 0.02, 1, 60 } }, { 0.08, 0, true }).into == Voices({ 0, 0 }), "Merged first, a broken note is long enough to stay");

    const auto aligned = clean(part, { 0, 0.034, false });
    require(near(aligned.notes[0].start, 0.01) && near(aligned.notes[1].start, 0.01) && near(aligned.notes[4].start, 4.015) && near(aligned.notes[5].start, 4.015)
                && near(aligned.notes[6].start, 4.2) && near(aligned.notes[2].start, 1) && near(aligned.notes[0].end, 2), "Chords start at their mean, ends stay");
    const auto speck = clean({ { 0, 0.001, 60 }, { 0.03, 1, 64 } }, { 0, 0.034, false });
    require(speck.notes[0].end > speck.notes[0].start, "An aligned speck still ends after it starts");
}
void topDownVoices()
{
    // Four notes, the bass alone at first: by rank from the top, the bass alone is the top voice.
    const Notes notes { { 0, 1, 40 }, { 1, 2, 72 }, { 1, 2, 64 }, { 1, 2, 60 }, { 1, 2, 40 } };
    requireVoices(topDown(notes), 4, { 0, 0, 1, 2, 3 }, "Top down goes by rank");
    requireVoices(followLines(notes), 4, { 3, 0, 1, 2, 3 }, "where Follow lines keeps the bass");
    requireVoices(topDown({ { 0, 1, 72 }, { 0, 1, 65 }, { 0, 1, 64 }, { 0, 1, 40 } }, 0, 3), 3, { 0, 1, 1, 2 }, "Fewer voices: the inner notes share one");
    requireVoices(topDown({ { 0, 1, 72 }, { 0, 1, 65 }, { 0, 1, 64 }, { 0, 1, 40 } }, 0, 2), 2, { 0, 0, 0, 1 }, "Two voices: each inner note joins its neighbour");
    requireVoices(topDown({ { 0, 1, 72 }, { 0, 1, 40 } }, 0, 1), 1, { 0, 0 }, "One voice takes all");
}
void orchestration()
{
    using namespace composer::orchestra;
    for (int n = 1; n <= mostVoices; ++n)
    {
        const auto roles = rolesOf(n);
        require(static_cast<int>(roles.size()) == n && roles.front() == 0 && (n == 1 || roles.back() == bassRole) && std::is_sorted(roles.begin(), roles.end()),
                "The first voice is the Melody and the last the Bass, whatever their number");
    }
    // Four voices over one bar at 60 BPM, with a speck.
    std::vector<SourceNote> source { { { 0, 1, 76 } }, { { 0, 1, 67 } }, { { 0, 1, 60 } }, { { 0, 1, 36 } }, { { 0.5, 0.52, 90 } } };
    Settings settings;
    auto found = findVoices(source, settings, 1.0);
    require(found.roles == std::vector<int>({ 0, 1, 6, 7 }) && found.role == std::vector<int>({ 0, 1, 6, 7, -1 }) && found.kept == 4 && found.leftOut == 1 && found.together == 4,
            "Four voices, the speck left out");
    settings.voices = 3;
    require(findVoices(source, settings, 1.0).role == std::vector<int>({ 0, 3, 3, 7, -1 }), "Three voices keep the Melody and the Bass");
    source[1].role = 6; // by hand: the second voice's note to the Tenor
    found = findVoices(source, settings, 1.0);
    require(found.role[1] == 3 && found.byHand == 0, "A correction waits while its role is not there");
    settings.voices = 0;
    found = findVoices(source, settings, 1.0);
    require(found.role[1] == 6 && found.corrected[1] && found.byHand == 1, "and is back with it");
    source[1].role = -1;
    found = findVoices(source, settings, 1.0);

    const auto pitches = [&found](const Playing& player)
    {
        std::vector<int> result;
        for (const auto& n : play(found, player)) result.push_back(n.pitch);
        return result;
    };
    require(play(found, {}).empty(), "A player without a voice rests");
    require(pitches({ 1u | 1u << 7 }) == std::vector<int>({ 76, 36 }), "A player may have several voices");
    require(pitches({ 1u << 7, 1, 0, 28, 67 }) == std::vector<int>({ 48 }), "Octave");
    require(pitches({ 1u, 0, 1, 55, 103 }) == std::vector<int>({ 76, 88 }) && pitches({ 1u, 0, 1, 55, 80 }) == std::vector<int>({ 76 }),
            "The doubling stays inside the instrument");
    const auto low = play(found, { 1u << 7, 0, 0, 55, 103 });
    require(low.size() == 1 && low[0].pitch == 60 && low[0].moved, "A note under the range moves up to the nearest octave inside it");
    require(intoRange(110, 55, 103) == 98 && intoRange(60, 61, 64) == 60, "and down from above; a range without that note leaves it");
    require(pitches({ 1u | 2u, 0, 0, 60, 71 }) == std::vector<int>({ 64, 67 }), "Each voice on its own octave");
    require(pitches({ 1u << 6 | 1u << 7, 0, 0, 60, 71 }) == std::vector<int>({ 60 }), "Two voices folded on one pitch play it once");
}
}

int main()
{
    try
    {
        lines();
        fewerVoices();
        anyPart();
        cleaning();
        topDownVoices();
        orchestration();
        std::cout << "Voice line tests passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
