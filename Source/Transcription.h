#pragma once
// D131, D139: the parts of audio-to-MIDI transcription that need no model and no document: the instruments and the
// settings, the cleaning of the model's notes, and the dynamics read from the audio. Times are seconds.
#include "TempoAnalysis.h"
#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>
#include <algorithm>
#include <cmath>
#include <map>
#include <vector>

namespace composer::transcription
{
// D139: the instruments Dettato's grouper names (its 73), by the General MIDI program a track of each is written
// with, and the drum kit. Families group them for the instrument menu.
inline constexpr int drumKit = 128; // Note::instrument of a drum hit
struct Instrument { int id; const char* name; };
inline constexpr Instrument instruments[] = {
    { 0, "Piano" }, { 4, "Electric Piano" }, { 6, "Harpsichord" }, { 7, "Clavinet" }, { 46, "Harp" }, { 8, "Celesta" },
    { 9, "Glockenspiel" }, { 10, "Music Box" }, { 11, "Vibraphone" }, { 12, "Marimba" }, { 13, "Xylophone" },
    { 14, "Tubular Bells" }, { 15, "Dulcimer" }, { 108, "Kalimba" }, { 112, "Tinkle Bell" }, { 114, "Steel Drums" },
    { 16, "Organ" }, { 19, "Church Organ" }, { 20, "Reed Organ" }, { 21, "Accordion" }, { 22, "Harmonica" },
    { 24, "Acoustic Guitar" }, { 26, "Electric Guitar" }, { 104, "Sitar" }, { 105, "Banjo" }, { 106, "Shamisen" },
    { 107, "Koto" }, { 32, "Double Bass" }, { 33, "Electric Bass" }, { 38, "Synth Bass" }, { 40, "Violin" },
    { 41, "Viola" }, { 42, "Cello" }, { 44, "String Ensemble" }, { 50, "Synth Strings" }, { 52, "Voice" },
    { 54, "Synth Voice" }, { 56, "Trumpet" }, { 57, "Trombone" }, { 58, "Tuba" }, { 60, "French Horn" },
    { 61, "Brass Section" }, { 62, "Synth Brass" }, { 64, "Soprano Sax" }, { 65, "Alto Sax" }, { 66, "Tenor Sax" },
    { 67, "Baritone Sax" }, { 68, "Oboe" }, { 69, "English Horn" }, { 70, "Bassoon" }, { 71, "Clarinet" },
    { 109, "Bagpipe" }, { 111, "Shanai" }, { 72, "Piccolo" }, { 73, "Flute" }, { 74, "Recorder" }, { 75, "Pan Flute" },
    { 76, "Blown Bottle" }, { 77, "Shakuhachi" }, { 78, "Whistle" }, { 79, "Ocarina" }, { 55, "Orchestra Hit" },
    { 80, "Synth Lead" }, { 88, "Synth Pad" }, { 96, "Synth Effects" }, { 47, "Timpani" }, { 113, "Agogo" },
    { 115, "Woodblock" }, { 116, "Taiko" }, { 117, "Melodic Tom" }, { 118, "Synth Drum" }, { 119, "Reverse Cymbal" },
    { 120, "Sound Effect" }, { drumKit, "Drums" } };

inline juce::String instrumentName(int id)
{
    for (const auto& instrument : instruments)
        if (instrument.id == id) return instrument.name;
    return "Instrument " + juce::String(id);
}

// `program`: the instrument a family's notes are written as with One instrument.
struct Family { const char* name; std::vector<int> ids; int program; };
inline const std::vector<Family>& families()
{
    static const std::vector<Family> result {
        { "Strings", { 40, 41, 42, 32, 44, 50 }, 44 }, { "Brass", { 56, 57, 58, 60, 61, 62 }, 61 },
        { "Woodwinds", { 72, 73, 74, 68, 69, 71, 70, 64, 65, 66, 67, 75, 77, 79 }, 73 },
        { "Keyboards", { 0, 4, 6, 7, 8, 16, 19, 20, 21, 9, 11, 12, 13, 14 }, 0 }, { "Guitars", { 24, 26, 46, 104, 105, 106, 107 }, 24 },
        { "Bass", { 32, 33, 38 }, 33 }, { "Voice", { 52, 54 }, 52 }, { "Synth", { 80, 88, 96, 38, 50, 62 }, 80 } };
    return result;
}

// What the composer can tune (Spec D139 › Dialog); the defaults are the models' own config.json values.
struct Settings
{
    bool detectInstruments = true;      // the grouper: a track per instrument found; else every note on `instrument`
    int instrument = 0;                 // a General MIDI program, for one instrument
    bool drums = false;                 // the drum-kit model (sources of 40 kHz or more)
    double onset = 0.25, offset = 0.3, frame = 0.4, secondVoice = 0.3;
    bool twoVoices = true;              // the transcriber's second voice per key
    int lowFrames = 2, suppression = 3, offsetStart = 2;
    bool repair = true;                 // Clean-up: the evidence repairer
    double keep = 0.4, insert = 0.6;
    double shortestNote = 0;            // seconds; 0 keeps every note
    int smallestTrack = 30;             // notes
    double drumThreshold = 0.5;
    int drumGap = 3;                    // frames of 20 ms
    bool leftOut = false;               // D154: Result::leftOut too; not a choice of the composer, not stored
    // The project tempo from the audio (Spec D139 › Tempo).
    struct Tempo
    {
        bool set = false;
        tempoAnalysis::Mode mode = tempoAnalysis::Mode::constant;
        bool roundWhole = true, warp = true; // Constant and Sections only
        int numerator = 4, denominator = 4;  // the meter at the part's start
        int source = -1;                     // index of the part the tempo is read from; -1: the strongest attacks
        bool operator== (const Tempo&) const = default;
    } tempo;
    bool operator== (const Settings&) const = default;
};

// D139: how ProjectSession::addTranscription writes a result, and what it wrote.
struct Writing
{
    // transcribe: one undo step of its own. preview (Adjust): removes `replace` and writes the notes in an undo step
    // left open, rolled back by the next preview or by cancel and closed by apply.
    enum class Step { transcribe, preview, apply, cancel } step = Step::transcribe;
    Settings settings;
    std::vector<juce::ValueTree> replace; // preview: the tracks the transcription wrote
    // Each warped audio part's (heard, placed) part seconds: written by transcribe, read by preview.
    std::vector<std::pair<juce::ValueTree, std::vector<std::pair<double, double>>>> warps;
    bool previewOpen = false;             // kept by the caller between steps
    juce::String tempoSummary;            // out: empty when the tempo was not set
    std::vector<juce::ValueTree> tracks, parts; // out: the MIDI tracks and parts written
};

// D139: the dialog's macros (0–100 %, 50 % the default) and the values they drive, piecewise linear.
namespace macros
{
inline double piecewise(int percent, double low, double middle, double high)
{
    const auto x = juce::jlimit(0, 100, percent);
    return x <= 50 ? low + (middle - low) * x / 50.0 : middle + (high - middle) * (x - 50) / 50.0;
}
inline double onset(int sensitivity) { return piecewise(sensitivity, 0.60, 0.25, 0.08); }
inline double secondVoice(int sensitivity) { return 0.3 * onset(sensitivity) / 0.25; }
inline double frame(int noteLength) { return piecewise(noteLength, 0.65, 0.40, 0.15); }
inline double drum(int sensitivity) { return piecewise(sensitivity, 0.80, 0.50, 0.20); }
// The percent whose value is `value`, or -1 (Custom) when none is within 0.0005.
inline int percentOf(double value, double (*mapping)(int))
{
    for (int p = 0; p <= 100; ++p)
        if (std::abs(mapping(p) - value) < 5e-4) return p;
    return -1;
}
// Clean-up: Off, Gentle, Standard, Strong as repairer keep / insert.
inline constexpr double cleanupKeep[] { 0, 0.25, 0.40, 0.55 }, cleanupInsert[] { 0, 0.75, 0.60, 0.50 };
inline int cleanupOf(const Settings& s) // -1: Custom
{
    if (!s.repair) return 0;
    for (int i = 1; i < 4; ++i)
        if (std::abs(s.keep - cleanupKeep[i]) < 5e-4 && std::abs(s.insert - cleanupInsert[i]) < 5e-4) return i;
    return -1;
}
}

// The last used settings, kept in the app's properties.
inline juce::String toText(const Settings& s)
{
    auto* o = new juce::DynamicObject();
    o->setProperty("detect", s.detectInstruments); o->setProperty("instrument", s.instrument); o->setProperty("drums", s.drums);
    o->setProperty("onset", s.onset); o->setProperty("offset", s.offset); o->setProperty("frame", s.frame);
    o->setProperty("secondVoice", s.secondVoice); o->setProperty("twoVoices", s.twoVoices); o->setProperty("lowFrames", s.lowFrames);
    o->setProperty("suppression", s.suppression); o->setProperty("offsetStart", s.offsetStart); o->setProperty("repair", s.repair);
    o->setProperty("keep", s.keep); o->setProperty("insert", s.insert); o->setProperty("shortest", s.shortestNote);
    o->setProperty("smallestTrack", s.smallestTrack); o->setProperty("drumThreshold", s.drumThreshold); o->setProperty("drumGap", s.drumGap);
    o->setProperty("tempo", s.tempo.set); o->setProperty("tempoMode", static_cast<int>(s.tempo.mode));
    o->setProperty("round", s.tempo.roundWhole); o->setProperty("warp", s.tempo.warp);
    return juce::JSON::toString(juce::var(o), true);
}

inline Settings settingsFromText(const juce::String& text)
{
    Settings s;
    const auto v = juce::JSON::parse(text);
    if (!v.isObject()) return s;
    const auto get = [&](const char* key, auto fallback) -> decltype(fallback)
    {
        const auto x = v.getProperty(key, juce::var());
        if (x.isVoid()) return fallback;
        if constexpr (std::is_same_v<decltype(fallback), bool>) return static_cast<bool>(x);
        else if constexpr (std::is_same_v<decltype(fallback), int>) return static_cast<int>(x);
        else return static_cast<double>(x);
    };
    s.detectInstruments = get("detect", s.detectInstruments); s.instrument = get("instrument", s.instrument); s.drums = get("drums", s.drums);
    s.onset = juce::jlimit(0.01, 0.99, get("onset", s.onset)); s.offset = juce::jlimit(0.01, 0.99, get("offset", s.offset));
    s.frame = juce::jlimit(0.01, 0.99, get("frame", s.frame)); s.secondVoice = juce::jlimit(0.01, 0.99, get("secondVoice", s.secondVoice));
    s.twoVoices = get("twoVoices", s.twoVoices); s.lowFrames = juce::jlimit(1, 20, get("lowFrames", s.lowFrames));
    s.suppression = juce::jlimit(1, 20, get("suppression", s.suppression)); s.offsetStart = juce::jlimit(1, 20, get("offsetStart", s.offsetStart));
    s.repair = get("repair", s.repair); s.keep = juce::jlimit(0.01, 0.99, get("keep", s.keep)); s.insert = juce::jlimit(0.01, 0.99, get("insert", s.insert));
    s.shortestNote = juce::jlimit(0.0, 0.25, get("shortest", s.shortestNote)); s.smallestTrack = juce::jlimit(1, 500, get("smallestTrack", s.smallestTrack));
    s.drumThreshold = juce::jlimit(0.01, 0.99, get("drumThreshold", s.drumThreshold)); s.drumGap = juce::jlimit(1, 20, get("drumGap", s.drumGap));
    s.tempo.set = get("tempo", s.tempo.set);
    s.tempo.mode = static_cast<tempoAnalysis::Mode>(juce::jlimit(0, 2, get("tempoMode", static_cast<int>(s.tempo.mode))));
    s.tempo.roundWhole = get("round", s.tempo.roundWhole); s.tempo.warp = get("warp", s.tempo.warp);
    return s;
}

struct Note
{
    double onset = 0, offset = 0;
    int pitch = 60, instrument = 0, velocity = 100;
    bool operator== (const Note&) const = default;
};
// A notation dynamic: a level mark (ppp 0 … fff 7) or, with a length, a hairpin (0 crescendo, 1 diminuendo).
struct Dynamic
{
    double time = 0, length = 0;
    int value = 0;
    bool hairpin() const { return length > 0; }
    bool operator== (const Dynamic&) const = default;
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

// Pitched notes only: drum hits keep the drum model's velocity (D139).
inline void applyVelocities(std::vector<Note>& notes, const std::vector<float>& env)
{
    const auto reference = referenceLevel(env);
    for (auto& note : notes)
        if (note.instrument != drumKit) note.velocity = levelValue(peakLevel(env, note.onset, std::min(note.offset, note.onset + 0.08)), reference);
}

// The audio level as notation dynamics: the loudest passage is ff and each dynamicStep dB below is one level softer.
// A mark where the level settles on a new step; a hairpin where it moves by two levels or more through short steps
// in one direction, without a rest, over a second or more (a quicker move is a sudden change: one mark). The level is smoothed over about 0.4 s and holds until it passes a boundary by
// 1.5 dB, so a single accent makes no mark.
inline constexpr int loudestLevel = 6, softestLevel = 0, highestLevel = 7;
inline constexpr double dynamicStep = 5.0;
inline std::vector<Dynamic> dynamicsOf(const std::vector<Note>& notes, const std::vector<float>& env)
{
    constexpr double step = 0.05, hysteresis = 1.5, settle = 1.0, joined = 0.2;
    constexpr int halfWindow = 4;
    const auto reference = referenceLevel(env);
    std::vector<std::pair<double, double>> spans;
    for (const auto& note : notes) spans.emplace_back(note.onset, note.offset);
    std::sort(spans.begin(), spans.end());
    std::vector<std::pair<double, double>> sounding;
    for (const auto& span : spans)
        if (!sounding.empty() && span.first <= sounding.back().second + step)
            sounding.back().second = std::max(sounding.back().second, span.second);
        else sounding.push_back(span);

    struct Run { double start, end; int level; };
    std::vector<Run> runs;
    for (const auto& [from, to] : sounding)
    {
        std::vector<double> dense;
        for (int i = 0; from + i * step < to; ++i)
            dense.push_back(peakLevel(env, from + i * step, std::min(to, from + (i + 1) * step)));
        int level = -1;
        for (size_t i = 0; i < dense.size(); ++i)
        {
            const auto first = i < halfWindow ? 0 : i - halfWindow, last = std::min(dense.size() - 1, i + halfWindow);
            double sum = 0;
            for (auto j = first; j <= last; ++j) sum += dense[j];
            const auto exact = loudestLevel + (sum / static_cast<double>(last - first + 1) - reference) / dynamicStep;
            const auto nearest = juce::jlimit(softestLevel, highestLevel, static_cast<int>(std::lround(exact)));
            if (level < 0 || (nearest != level && std::abs(exact - level) > 0.5 + hysteresis / dynamicStep)) level = nearest;
            const auto time = from + static_cast<double>(i) * step, end = std::min(to, time + step);
            if (!runs.empty() && runs.back().level == level) runs.back().end = end;
            else runs.push_back({ time, end, level });
        }
    }

    std::vector<Dynamic> result;
    if (runs.empty()) return result;
    result.push_back({ runs.front().start, 0, runs.front().level });
    for (size_t i = 0; i + 1 < runs.size();)
    {
        const auto direction = runs[i + 1].level > runs[i].level ? 1 : -1;
        auto k = i + 1;
        if (runs[k].start - runs[i].end <= joined)
            while (k + 1 < runs.size() && runs[k].end - runs[k].start < settle && runs[k + 1].start - runs[k].end <= joined
                   && (runs[k + 1].level - runs[k].level) * direction > 0) ++k;
        // Two or more steps one way: a hairpin when the move takes a second or more, else a sudden change.
        if (k > i + 1 && runs[k].start - runs[i + 1].start >= settle)
            result.push_back({ runs[i + 1].start, runs[k].start - runs[i + 1].start, direction > 0 ? 0 : 1 });
        result.push_back({ runs[k].start, 0, runs[k].level });
        i = k;
    }
    return result;
}

// Marks closer than `gap` to the mark before them, with no hairpin between, replace it: the later, settled level
// wins. A mark repeating the level in force is dropped. Times in any unit, ascending.
inline std::vector<Dynamic> merged(const std::vector<Dynamic>& dynamics, double gap)
{
    std::vector<Dynamic> result;
    for (const auto& dynamic : dynamics)
    {
        if (!dynamic.hairpin())
        {
            if (!result.empty() && !result.back().hairpin() && dynamic.time - result.back().time < gap) result.pop_back();
            if (!result.empty() && !result.back().hairpin() && result.back().value == dynamic.value) continue;
        }
        result.push_back(dynamic);
    }
    return result;
}

// What one audio part gave: notes and notation dynamics in seconds from the part's start.
struct Result
{
    std::vector<Note> notes;
    std::vector<Dynamic> dynamics;
    std::vector<Note> leftOut;  // what Clean-up and Shortest note took away, when Settings::leftOut asks
    tempoAnalysis::Beats beats; // in the part's time, when the tempo is to be set
};

// From the model's notes and the audio it heard (in the file's time) to the part's time, which is `stretch` part
// seconds per file second.
inline Result analyse(std::vector<Note> raw, const std::vector<float>& samples, double sampleRate, double stretch)
{
    Result result;
    result.notes = cleaned(std::move(raw));
    const auto env = envelope(samples, sampleRate);
    applyVelocities(result.notes, env);
    result.dynamics = dynamicsOf(result.notes, env);
    for (auto& note : result.notes) { note.onset *= stretch; note.offset *= stretch; }
    for (auto& dynamic : result.dynamics) { dynamic.time *= stretch; dynamic.length *= stretch; }
    return result;
}
}
