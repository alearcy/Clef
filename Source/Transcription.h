#pragma once
// D131: the parts of audio-to-MIDI transcription that need no model and no document: the instruments the composer
// can ask for, the cleaning of the model's notes, and the dynamics read from the audio. Times are seconds.
#include <juce_core/juce_core.h>
#include <algorithm>
#include <cmath>
#include <map>
#include <vector>

namespace composer::transcription
{
// The model's instrument groups; the ids are msl::InstrumentGroup's values (checked in MuscriptorBackend.cpp).
struct Instrument { int id; const char* name; };
inline constexpr Instrument instruments[] = {
    { 0, "Acoustic Piano" }, { 1, "Electric Piano" }, { 2, "Chromatic Percussion" }, { 3, "Organ" },
    { 4, "Acoustic Guitar" }, { 5, "Clean Electric Guitar" }, { 6, "Distorted Electric Guitar" },
    { 7, "Acoustic Bass" }, { 8, "Electric Bass" }, { 9, "Violin" }, { 10, "Viola" }, { 11, "Cello" },
    { 12, "Contrabass" }, { 13, "Harp" }, { 14, "Timpani" }, { 15, "String Ensemble" }, { 16, "Synth Strings" },
    { 17, "Voice" }, { 18, "Orchestra Hit" }, { 19, "Trumpet" }, { 20, "Trombone" }, { 21, "Tuba" },
    { 22, "French Horn" }, { 23, "Brass Section" }, { 24, "Soprano and Alto Sax" }, { 25, "Tenor Sax" },
    { 26, "Baritone Sax" }, { 27, "Oboe" }, { 28, "English Horn" }, { 29, "Bassoon" }, { 30, "Clarinet" },
    { 31, "Flutes" }, { 32, "Synth Lead" }, { 33, "Synth Pad" }, { 36, "Drums" } };

inline juce::String instrumentName(int id)
{
    for (const auto& instrument : instruments)
        if (instrument.id == id) return instrument.name;
    return "Instrument " + juce::String(id);
}

struct Family { const char* name; std::vector<int> ids; };
inline const std::vector<Family>& families()
{
    static const std::vector<Family> result {
        { "Strings", { 9, 10, 11, 12, 15 } }, { "Brass", { 19, 20, 21, 22, 23 } },
        { "Woodwinds", { 24, 25, 26, 27, 28, 29, 30, 31 } }, { "Keyboards", { 0, 1, 2, 3 } },
        { "Guitars", { 4, 5, 6 } }, { "Bass", { 7, 8 } }, { "Drums", { 14, 36 } }, { "Voice", { 17 } },
        { "Synth", { 16, 32, 33 } } };
    return result;
}

struct Note
{
    double onset = 0, offset = 0;
    int pitch = 60, instrument = 0, velocity = 100;
    bool operator== (const Note&) const = default;
};
struct Point
{
    double time = 0;
    int value = 0;
    bool operator== (const Point&) const = default;
};

inline constexpr double doubledSeconds = 0.05, shortestNote = 0.05;

// One pitch at one time is one note, on the instrument with more notes; a note ends where the next on its pitch
// and instrument starts and lasts at least shortestNote otherwise (drum hits arrive 10 ms long). Sorted by onset.
inline std::vector<Note> cleaned(std::vector<Note> notes)
{
    std::map<int, size_t> count;
    for (const auto& note : notes) ++count[note.instrument];
    std::stable_sort(notes.begin(), notes.end(), [&](const Note& a, const Note& b)
    {
        if (count[a.instrument] != count[b.instrument]) return count[a.instrument] > count[b.instrument];
        return a.instrument < b.instrument;
    });
    std::vector<Note> result;
    std::map<int, std::multimap<double, int>> taken; // pitch -> onset -> instrument
    for (const auto& note : notes)
    {
        auto& at = taken[note.pitch];
        const auto near = at.lower_bound(note.onset - doubledSeconds);
        if (near != at.end() && near->first <= note.onset + doubledSeconds) continue;
        at.emplace(note.onset, note.instrument);
        result.push_back(note);
    }
    std::sort(result.begin(), result.end(), [](const Note& a, const Note& b)
    { return a.onset != b.onset ? a.onset < b.onset : a.pitch < b.pitch; });
    std::map<std::pair<int, int>, size_t> last; // instrument, pitch -> index of the previous note
    for (size_t i = 0; i < result.size(); ++i)
    {
        auto& note = result[i];
        note.offset = std::max(note.offset, note.onset + shortestNote);
        const auto key = std::make_pair(note.instrument, note.pitch);
        if (const auto found = last.find(key); found != last.end())
            result[found->second].offset = std::min(result[found->second].offset, note.onset);
        last[key] = i;
    }
    return result;
}

// The audio level, in dB, of consecutive hops of envelopeHop seconds.
inline constexpr double envelopeHop = 0.01, levelRange = 40.0;
inline std::vector<float> envelope(const std::vector<float>& samples, double sampleRate)
{
    const auto hop = static_cast<size_t>(std::llround(sampleRate * envelopeHop));
    std::vector<float> result;
    if (hop == 0) return result;
    for (size_t start = 0; start < samples.size(); start += hop)
    {
        const auto end = std::min(samples.size(), start + hop);
        double sum = 0;
        for (size_t i = start; i < end; ++i) sum += static_cast<double>(samples[i]) * samples[i];
        result.push_back(static_cast<float>(10.0 * std::log10(sum / static_cast<double>(end - start) + 1.0e-12)));
    }
    return result;
}

// The level of the loudest passage: the 98th percentile of what is not silent.
inline double referenceLevel(const std::vector<float>& env)
{
    std::vector<float> audible;
    for (const auto level : env)
        if (level > -80.0f) audible.push_back(level);
    if (audible.empty()) return 0;
    const auto at = audible.begin() + static_cast<std::ptrdiff_t>((audible.size() - 1) * 98 / 100);
    std::nth_element(audible.begin(), at, audible.end());
    return *at;
}

// The loudest passage reads 120; levelRange dB below it reads 10.
inline int levelValue(double db, double reference)
{
    return juce::jlimit(1, 127, static_cast<int>(std::lround(120.0 + (db - reference) * 110.0 / levelRange)));
}

// The loudest hop in [from, to).
inline double peakLevel(const std::vector<float>& env, double from, double to)
{
    if (env.empty()) return -120.0;
    const auto first = static_cast<size_t>(juce::jlimit<juce::int64>(0, static_cast<juce::int64>(env.size()) - 1,
                                                                     static_cast<juce::int64>(from / envelopeHop)));
    const auto last = static_cast<size_t>(juce::jlimit<juce::int64>(static_cast<juce::int64>(first) + 1,
                                                                    static_cast<juce::int64>(env.size()),
                                                                    static_cast<juce::int64>(std::ceil(to / envelopeHop))));
    return *std::max_element(env.begin() + static_cast<std::ptrdiff_t>(first), env.begin() + static_cast<std::ptrdiff_t>(last));
}

inline void applyVelocities(std::vector<Note>& notes, const std::vector<float>& env)
{
    const auto reference = referenceLevel(env);
    for (auto& note : notes)
        note.velocity = levelValue(peakLevel(env, note.onset, std::min(note.offset, note.onset + 0.08)), reference);
}

// The level over time while notes sound, sampled every 50 ms and thinned to within 3 controller steps.
inline std::vector<Point> levelCurve(const std::vector<Note>& notes, const std::vector<float>& env)
{
    constexpr double step = 0.05, tolerance = 3.0;
    const auto reference = referenceLevel(env);
    std::vector<std::pair<double, double>> spans;
    for (const auto& note : notes) spans.emplace_back(note.onset, note.offset);
    std::sort(spans.begin(), spans.end());
    std::vector<std::pair<double, double>> sounding;
    for (const auto& span : spans)
        if (!sounding.empty() && span.first <= sounding.back().second + step)
            sounding.back().second = std::max(sounding.back().second, span.second);
        else sounding.push_back(span);

    std::vector<Point> result;
    for (const auto& [from, to] : sounding)
    {
        std::vector<Point> dense;
        for (int i = 0; from + i * step < to; ++i)
        {
            const auto time = from + i * step;
            dense.push_back({ time, levelValue(peakLevel(env, time, std::min(to, time + step)), reference) });
        }
        if (dense.empty()) continue;
        // Ramer-Douglas-Peucker, on the value distance from the straight segment.
        std::vector<bool> keep(dense.size(), false);
        keep.front() = keep.back() = true;
        std::vector<std::pair<size_t, size_t>> pending { { 0, dense.size() - 1 } };
        while (!pending.empty())
        {
            const auto [a, b] = pending.back();
            pending.pop_back();
            double worst = 0;
            size_t at = a;
            for (size_t i = a + 1; i < b; ++i)
            {
                const auto ratio = (dense[i].time - dense[a].time) / (dense[b].time - dense[a].time);
                const auto error = std::abs(dense[i].value - (dense[a].value + ratio * (dense[b].value - dense[a].value)));
                if (error > worst) { worst = error; at = i; }
            }
            if (worst <= tolerance) continue;
            keep[at] = true;
            pending.emplace_back(a, at);
            pending.emplace_back(at, b);
        }
        for (size_t i = 0; i < dense.size(); ++i)
            if (keep[i]) result.push_back(dense[i]);
    }
    return result;
}

// What one audio part gave: notes and level curve in seconds from the part's start.
struct Result
{
    std::vector<Note> notes;
    std::vector<Point> level;
};

// From the model's notes and the audio it heard (in the file's time) to the part's time, which is `stretch` part
// seconds per file second.
inline Result analyse(std::vector<Note> raw, const std::vector<float>& samples, double sampleRate, double stretch)
{
    Result result;
    result.notes = cleaned(std::move(raw));
    const auto env = envelope(samples, sampleRate);
    applyVelocities(result.notes, env);
    result.level = levelCurve(result.notes, env);
    for (auto& note : result.notes) { note.onset *= stretch; note.offset *= stretch; }
    for (auto& point : result.level) point.time *= stretch;
    return result;
}
}
