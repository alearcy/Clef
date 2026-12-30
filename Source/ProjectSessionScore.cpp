// D86: the data the score lane writes. Display only: nothing here changes playback, and the one path back to the
// MIDI is applyWrittenTiming.
#include "ProjectSession.h"
#include "ArticulationDirections.h"
#include "MusicXml.h"
#include <map>
#include <set>

namespace te = tracktion;

namespace composer
{
namespace
{
const juce::Identifier scoreState("SCORE"), faithful("faithful"), smallest("smallest"), tuplets("tuplets"),
    removeShort("removeShort"), removeOverlaps("removeOverlaps"), clefChoice("clef"), handSplit("handSplit"),
    transposition("transposition");

// The key signature of a scale: sharps (positive) or flats of its relative major.
int fifthsOf(const chord::Scale& scale)
{
    static const int offsets[] { 0, 9, 9, 9, 2, 4, 5, 7, 11 };
    const auto major = chord::wrap(scale.key - offsets[static_cast<int>(scale.mode)]);
    const auto fifths = chord::wrap(major * 7);
    return fifths > 6 ? fifths - 12 : fifths;
}

bool isMinor(chord::Mode mode)
{
    return mode == chord::Mode::naturalMinor || mode == chord::Mode::harmonicMinor || mode == chord::Mode::melodicMinor;
}

// A transposed key stays within seven accidentals.
int transposedFifths(int fifths, int semitones)
{
    auto result = fifths + chord::wrap(semitones * 7);
    while (result > 6) result -= 12;
    while (result < -6) result += 12;
    return result;
}

// The degree a chord's interval stands for, so its tone takes that letter.
int degreeOf(const chord::Chord& c, int interval)
{
    switch (interval)
    {
        case 0: return 1;
        case 2: return 2;
        case 3: return c.quality == chord::Quality::minor || c.quality == chord::Quality::diminished ? 3 : 9;
        case 4: return 3;
        case 5: return 4;
        case 6: return 5;
        case 7: return 5;
        case 8: return 5;
        case 9: return c.quality == chord::Quality::diminished && c.extension != chord::Extension::sixth ? 7 : 6;
        case 10: case 11: return 7;
        case 13: case 14: case 15: return 9;
        case 17: case 18: return 11;
        case 20: case 21: return 13;
        default: return 1;
    }
}

score::ChordSymbol symbolOf(const chord::Event& event, const chord::Scale& scale, int semitones)
{
    auto chord = event.chord;
    chord.root = chord::wrap(chord.root + semitones);
    auto key = scale;
    key.key = chord::wrap(key.key + semitones);
    const auto name = chord::noteName(chord.root, key);
    score::ChordSymbol symbol;
    symbol.start = event.start;
    symbol.end = event.end;
    symbol.rootStep = juce::String("CDEFGAB").indexOfChar(name[0]);
    symbol.rootAlter = name.endsWithChar('#') ? 1 : name.length() > 1 ? -1 : 0;
    for (const auto interval : chord::intervals(chord))
        symbol.tones.emplace_back(interval % 12, degreeOf(chord, interval));
    return symbol;
}

// What a track plays: its unmuted notes at their project beats (loops unrolled, trimmed notes left out), the
// notation dynamics and the articulation in force, all in project beats and at concert pitch.
struct Played
{
    std::vector<score::SourceNote> notes;
    std::vector<dynamics::Mark> dynamics;
    std::vector<std::pair<double, juce::String>> articulations; // row identity from a beat on
};

Played playedOf(te::AudioTrack& track)
{
    Played result;
    auto& tempo = track.edit.tempoSequence;
    std::vector<te::MidiClip*> clips;
    for (auto* item : track.getClips())
        if (auto* clip = dynamic_cast<te::MidiClip*>(item); clip != nullptr && !clip->isMuted()) clips.push_back(clip);
    std::stable_sort(clips.begin(), clips.end(), [](auto* a, auto* b) { return a->getPosition().getStart() < b->getPosition().getStart(); });
    for (auto* clip : clips)
    {
        const auto part = directions::describe(*clip);
        const auto base = directions::origin(part, tempo);
        auto changes = part.changes;
        std::stable_sort(changes.begin(), changes.end(), [](const auto& a, const auto& b) { return a.beat < b.beat; });
        const bool looped = part.loopLength > 0;
        const int first = looped ? static_cast<int>(std::floor((part.start - base) / part.loopLength)) : 0;
        const int last = looped ? static_cast<int>(std::ceil((part.end - base) / part.loopLength)) : 0;
        for (int repeat = first; repeat <= last; ++repeat)
        {
            const auto shift = looped ? base + repeat * part.loopLength - part.loopStart : base;
            const auto from = looped ? std::max(part.start, shift + part.loopStart) : part.start;
            const auto to = looped ? std::min(part.end, shift + part.loopStart + part.loopLength) : part.end;
            if (to - from <= 1.0e-6) continue;
            for (auto* note : clip->getSequence().getNotes())
            {
                const auto start = shift + note->getStartBeat().inBeats();
                if (note->isMute() || start < from - 1.0e-6 || start >= to - 1.0e-6) continue;
                result.notes.push_back({ static_cast<int>(result.notes.size()), start,
                                         std::min(note->getLengthBeats().inBeats(), to - start),
                                         note->getNoteNumber(), note->getVelocity() });
            }
            juce::String row;
            for (const auto& change : changes)
                if (shift + change.beat <= from + 1.0e-6) row = change.row;
            result.articulations.emplace_back(from, row);
            for (const auto& change : changes)
                if (shift + change.beat > from + 1.0e-6 && shift + change.beat < to) result.articulations.emplace_back(shift + change.beat, change.row);
        }
        for (auto mark : dynamics::read(clip->state))
            if (mark.beat >= 0 && part.start + mark.beat < part.end)
            {
                mark.beat += part.start;
                result.dynamics.push_back(mark);
            }
    }
    return result;
}

juce::String staffName(const score::Score& written, int transposition)
{
    static const char* const names[] { "Treble", "Bass", "Alto", "Tenor", "Rhythm" };
    juce::String text = written.staves.size() > 1 ? "Grand staff" : names[static_cast<int>(written.staves.front().clef)];
    if (transposition != 0)
        text << juce::String::fromUTF8(" \xc2\xb7 transposing ") << (transposition > 0 ? "+" : "") << transposition;
    return text;
}

// The project beats of whole bars covering [from, to).
std::vector<meter::Bar> barsCovering(const std::vector<meter::Change>& changes, double from, double to)
{
    return to > from ? meter::barsBetween(changes, from, to - 1.0e-6) : std::vector<meter::Bar>();
}

juce::String kindOf(const chord::Chord& c)
{
    using chord::Quality;
    using chord::Extension;
    if (c.quality == Quality::power) return "power";
    if (c.quality == Quality::sus2) return "suspended-second";
    if (c.quality == Quality::sus4) return "suspended-fourth";
    if (c.quality == Quality::augmented) return c.extension == Extension::seventh ? "augmented-seventh" : "augmented";
    if (c.quality == Quality::diminished)
    {
        const auto tones = chord::intervals(c);
        if (std::find(tones.begin(), tones.end(), 10) != tones.end()) return "half-diminished";
        return c.extension == Extension::seventh ? "diminished-seventh" : "diminished";
    }
    const bool minor = c.quality == Quality::minor;
    const juce::String quality = c.majorSeventh ? (minor ? "major-minor" : "major") : minor ? "minor" : "dominant";
    switch (c.extension)
    {
        case Extension::sixth: case Extension::sixNine: return minor ? "minor-sixth" : "major-sixth";
        case Extension::seventh: return c.majorSeventh && minor ? "major-minor" : quality + "-seventh";
        case Extension::ninth: return quality + "-ninth";
        case Extension::eleventh: return quality + "-11th";
        case Extension::thirteenth: return quality + "-13th";
        default: return minor ? "minor" : "major";
    }
}

// One staff of a written document and the tracks it takes its notes from.
struct Staff
{
    juce::String name;
    std::vector<te::AudioTrack*> tracks;
    std::optional<bool> slurs; // Unset: slurred when its notes are a single line.
};

// A track's articulation changes by name (the rack output the row selects).
std::vector<std::pair<double, juce::String>> namedArticulations(const ProjectSession& session, te::AudioTrack& track,
                                                                const Played& played)
{
    std::map<juce::String, juce::String> rows;
    for (const auto& rack : session.racks(track.state))
        for (const auto& node : rack.nodes)
            for (const auto& output : node.outputs)
                if (output.via.isNotEmpty()) rows[output.via] = output.name;
    std::vector<std::pair<double, juce::String>> result;
    for (const auto& [beat, row] : played.articulations)
    {
        const auto found = rows.find(row);
        result.emplace_back(beat, found != rows.end() ? found->second : juce::String());
    }
    return result;
}

// What a staff plays. Merged tracks keep their own articulation where each of their notes starts.
struct StaffMusic
{
    std::vector<score::SourceNote> notes;
    std::vector<dynamics::Mark> dynamics;
    std::vector<std::pair<double, juce::String>> articulations;
};

StaffMusic musicOf(const ProjectSession& session, const Staff& staff)
{
    StaffMusic result;
    for (auto* track : staff.tracks)
    {
        const auto played = playedOf(*track);
        const auto names = namedArticulations(session, *track, played);
        result.notes.insert(result.notes.end(), played.notes.begin(), played.notes.end());
        result.dynamics.insert(result.dynamics.end(), played.dynamics.begin(), played.dynamics.end());
        if (staff.tracks.size() == 1) result.articulations = names;
        else
            for (const auto& note : played.notes)
            {
                juce::String name;
                for (const auto& [beat, value] : names)
                    if (beat <= note.start + 0.01) name = value;
                result.articulations.emplace_back(note.start, name);
            }
    }
    if (staff.tracks.size() > 1)
    {
        const auto byStart = [](const auto& a, const auto& b) { return a.start < b.start; };
        std::stable_sort(result.notes.begin(), result.notes.end(), byStart);
        std::stable_sort(result.articulations.begin(), result.articulations.end(),
                         [](const auto& a, const auto& b) { return a.first < b.first; });
        result.articulations.erase(std::unique(result.articulations.begin(), result.articulations.end(),
                                               [](const auto& a, const auto& b) { return a.second == b.second; }),
                                   result.articulations.end());
    }
    return result;
}

// The staves over whole bars, as D117 writes them. `concert` leaves only the octave transpositions; without a scale,
// `concertKey` is every staff's key (unset: each infers its own).
musicxml::Document documentOf(const ProjectSession& session, const std::vector<Staff>& staves,
                              const std::vector<meter::Bar>& bars, bool concert,
                              std::optional<score::KeySignature> concertKey = {})
{
    const auto from = bars.front().start, to = bars.back().start + bars.back().length;
    const auto changes = session.timeSignatures();

    std::vector<score::MeterChange> meters;
    for (const auto& bar : bars)
        if (meters.empty() || meters.back().numerator != bar.numerator || meters.back().denominator != bar.denominator)
            meters.push_back({ bar.number - bars.front().number, bar.numerator, bar.denominator });
    // The scale in force at the start, then each change at its bar.
    std::vector<std::pair<int, chord::Scale>> scales;
    if (!session.scaleChanges().empty())
    {
        scales.emplace_back(0, session.scaleAt(from));
        for (const auto& change : session.scaleChanges())
            if (change.start > from + 1.0e-6 && change.start < to)
                if (meter::Bar bar; meter::barAt(changes, change.start, bar))
                    scales.emplace_back(bar.number - bars.front().number, change.scale);
    }

    musicxml::Document document;
    const auto map = session.tempoPoints();
    document.tempos.push_back({ 0, conductor::bpmAt(map, from), false });
    for (const auto& point : map)
    {
        if (point.beat <= from + 1.0e-6) document.tempos.front().ramp = point.curve == 0;
        else if (point.beat < to) document.tempos.push_back({ point.beat - from, point.bpm, point.curve == 0 });
    }

    for (size_t i = 0; i < staves.size(); ++i)
    {
        const auto music = musicOf(session, staves[i]);
        const auto settings = session.scoreSettings(staves[i].tracks.front()->state);
        const auto shift = concert && settings.transposition % 12 != 0 ? 0 : settings.transposition;
        musicxml::Part part;
        part.name = staves[i].name;
        part.settings = settings.display;
        if (staves[i].tracks.size() > 1) part.settings.removeOverlaps = false; // Overlaps become voices.
        part.transposition = shift;
        auto& input = part.input;
        input.meters = meters;
        input.length = to - from;
        for (auto note : music.notes)
        {
            const auto end = std::min(note.start + note.length, to);
            note.start = std::max(note.start, from);
            if (end - note.start <= 1.0e-6) continue;
            note.length = end - note.start;
            note.start -= from;
            note.id = static_cast<int>(input.notes.size());
            input.notes.push_back(note);
        }
        part.slurs = staves[i].slurs.value_or(score::transcribe(input, part.settings).staves.size() == 1
                                              && musicxml::isSingleLine(input.notes));
        if (scales.empty() && concertKey)
            input.key = score::KeySignature { transposedFifths(concertKey->fifths, shift), concertKey->minor };
        else if (scales.empty() && !input.notes.empty())
        {
            auto key = score::inferKey(input.notes);
            key.fifths = transposedFifths(key.fifths, shift);
            input.key = key;
        }
        else if (scales.empty())
            input.key = score::KeySignature { transposedFifths(0, shift), false };
        for (const auto& [bar, scale] : scales)
        {
            const score::KeySignature key { transposedFifths(fifthsOf(scale), shift), isMinor(scale.mode) };
            if (!input.key) input.key = key;
            input.keys.push_back({ bar, key });
        }
        for (auto& note : input.notes) note.pitch = juce::jlimit(0, 127, note.pitch + shift);
        for (const auto& event : session.chords())
        {
            if (event.end <= from || event.start >= to) continue;
            auto symbol = symbolOf(event, session.scaleAt(event.start), shift);
            symbol.start -= from;
            symbol.end -= from;
            input.chords.push_back(symbol);
            if (i != 0) continue;
            musicxml::Harmony harmony;
            harmony.beat = std::max(0.0, symbol.start);
            harmony.rootStep = symbol.rootStep;
            harmony.rootAlter = symbol.rootAlter;
            auto written = event.chord;
            written.root = chord::wrap(written.root + shift);
            harmony.kind = kindOf(written);
            harmony.text = chord::suffix(written);
            if (event.chord.bass >= 0 && chord::wrap(event.chord.bass) != chord::wrap(event.chord.root))
            {
                auto key = session.scaleAt(event.start);
                key.key = chord::wrap(key.key + shift);
                const auto bass = chord::noteName(chord::wrap(event.chord.bass + shift), key);
                harmony.bassStep = juce::String("CDEFGAB").indexOfChar(bass[0]);
                harmony.bassAlter = bass.endsWithChar('#') ? 1 : bass.length() > 1 ? -1 : 0;
            }
            document.harmony.push_back(harmony);
        }
        for (auto mark : music.dynamics)
        {
            // A hairpin that starts before the range keeps what is left of it.
            if (mark.beat < from && mark.beat + mark.length <= from) continue;
            if (mark.beat < from) { mark.length -= from - mark.beat; mark.beat = from; }
            if (mark.beat >= to) continue;
            mark.beat -= from;
            part.dynamics.push_back(mark);
        }
        juce::String inForce;
        for (const auto& [beat, name] : music.articulations)
        {
            if (beat >= to) continue;
            if (beat <= from) inForce = name;
            else part.articulations.emplace_back(beat - from, name);
        }
        part.articulations.insert(part.articulations.begin(), { 0.0, inForce });
        document.parts.push_back(std::move(part));
    }
    return document;
}
}

bool ProjectSession::hasScoreExportNotes() const
{
    for (auto* track : te::getAudioTracks(*edit))
        for (auto* item : track->getClips())
            if (auto* clip = dynamic_cast<te::MidiClip*>(item); clip != nullptr && !clip->isMuted() && !clip->getSequence().getNotes().isEmpty())
                return true;
    return false;
}

std::vector<ProjectSession::ScoreExportTrack> ProjectSession::scoreExportTracks() const
{
    std::vector<ScoreExportTrack> result;
    for (auto* track : te::getAudioTracks(*edit))
    {
        auto played = playedOf(*track);
        if (played.notes.empty()) continue;
        const auto settings = scoreSettings(track->state);
        score::Input input;
        input.notes = played.notes;
        const bool grand = score::transcribe(input, settings.display).staves.size() > 1;
        auto shifted = input;
        for (auto& note : shifted.notes) note.pitch = juce::jlimit(0, 127, note.pitch + settings.transposition);
        ScoreExportTrack entry;
        entry.track = track->state;
        entry.name = track->getName();
        entry.staff = staffName(score::transcribe(shifted, settings.display), settings.transposition);
        entry.muted = track->isMuted(false);
        entry.slursAllowed = !grand;
        entry.slurs = !grand && musicxml::isSingleLine(played.notes);
        result.push_back(std::move(entry));
    }
    return result;
}

std::pair<int, int> ProjectSession::scoreExportBars(bool loopRange) const
{
    double from = 0, to = 0;
    if (loopRange)
    {
        const auto loop = loopRangeInBeats();
        from = loop.startBeats;
        to = loop.endBeats;
    }
    else
        for (auto* track : te::getAudioTracks(*edit))
            for (const auto& note : playedOf(*track).notes)
                to = std::max(to, note.start + note.length);
    const auto bars = barsCovering(timeSignatures(), from, to);
    if (bars.empty()) return {};
    return { bars.front().number, bars.back().number };
}

juce::Result ProjectSession::exportMusicXml(const juce::File& file, const std::vector<ScoreExportChoice>& chosen,
                                            bool loopRange) const
{
    std::vector<Staff> staves;
    double from = 0, to = 0;
    for (auto* track : te::getAudioTracks(*edit))
        for (const auto& choice : chosen)
            if (choice.track == track->state) staves.push_back({ track->getName(), { track }, choice.slurs });
    for (const auto& staff : staves)
        for (const auto& note : playedOf(*staff.tracks.front()).notes) to = std::max(to, note.start + note.length);
    if (loopRange)
    {
        const auto loop = loopRangeInBeats();
        from = loop.startBeats;
        to = loop.endBeats;
    }
    const auto bars = barsCovering(timeSignatures(), from, to);
    if (staves.empty() || bars.empty()) return juce::Result::fail("There is nothing to export: choose a track with notes in the range.");
    auto document = documentOf(*this, staves, bars, false);
    document.title = file.getFileNameWithoutExtension();

    // Whole or not at all.
    juce::TemporaryFile temporary(file);
    if (!temporary.getFile().replaceWithText(musicxml::write(document), false, false, "\n")
        || !temporary.overwriteTargetFileWithTemporary())
        return juce::Result::fail("The MusicXML file could not be written.");
    return juce::Result::ok();
}

print::Settings ProjectSession::scorePrintSettings() const
{
    const auto state = edit->state.getChildWithName(print::stateType);
    auto settings = print::fromState(state);
    if (!state.isValid()) settings.title = documentFile.getFileNameWithoutExtension();

    // Deleted tracks leave their instrument; tracks that gained notes join at the end.
    std::set<juce::String> existing, listed;
    for (auto* track : te::getAudioTracks(*edit)) existing.insert(track->state[te::IDs::id].toString());
    for (auto& instrument : settings.instruments)
        for (int i = instrument.tracks.size(); --i >= 0;)
        {
            if (existing.count(instrument.tracks[i]) == 0 || !listed.insert(instrument.tracks[i]).second)
                instrument.tracks.remove(i);
        }
    std::erase_if(settings.instruments, [](const auto& instrument) { return instrument.tracks.isEmpty(); });
    for (const auto& track : scoreExportTracks())
        if (const auto id = track.track[te::IDs::id].toString(); listed.count(id) == 0)
            settings.instruments.push_back({ track.name, { id }, !track.muted });
    return settings;
}

void ProjectSession::setScorePrintSettings(const print::Settings& settings)
{
    if (settings == scorePrintSettings() && edit->state.getChildWithName(print::stateType).isValid()) return;
    edit->state.removeChild(edit->state.getChildWithName(print::stateType), nullptr);
    edit->state.appendChild(print::toState(settings), nullptr);
    modified = true;
}

print::Source ProjectSession::scorePrintSource(const print::Settings& settings, int instrument) const
{
    // The range is the project's, so the score and every part number their bars alike.
    std::vector<Staff> all;
    std::vector<int> indices;
    for (int i = 0; i < static_cast<int>(settings.instruments.size()); ++i)
    {
        const auto& wanted = settings.instruments[static_cast<size_t>(i)];
        Staff staff { wanted.name, {}, std::nullopt };
        for (const auto& id : wanted.tracks)
            for (auto* track : te::getAudioTracks(*edit))
                if (track->state[te::IDs::id].toString() == id) staff.tracks.push_back(track);
        if (staff.tracks.empty() || (instrument >= 0 ? i != instrument && !wanted.included : !wanted.included)) continue;
        all.push_back(std::move(staff));
        indices.push_back(i);
    }
    double from = 0, to = 0;
    std::vector<score::SourceNote> sounding;
    for (const auto& staff : all)
        for (const auto& note : musicOf(*this, staff).notes)
        {
            to = std::max(to, note.start + note.length);
            sounding.push_back(note);
        }
    if (settings.loopRange)
    {
        const auto loop = loopRangeInBeats();
        from = loop.startBeats;
        to = loop.endBeats;
    }
    print::Source source;
    const auto bars = barsCovering(timeSignatures(), from, to);
    if (instrument >= 0)
        for (size_t i = all.size(); i-- > 0;)
            if (indices[i] != instrument) all.erase(all.begin() + static_cast<std::ptrdiff_t>(i));
    if (all.empty() || bars.empty()) return source;

    // One key for the whole piece, so the score and the parts agree.
    std::optional<score::KeySignature> key;
    if (!sounding.empty()) key = score::inferKey(sounding);
    auto& document = source.document = documentOf(*this, all, bars, instrument < 0 && !settings.transposedScore, key);
    document.firstBar = bars.front().number;
    document.multiRests = instrument >= 0;
    document.hideEmptyStaves = instrument < 0 && settings.hideEmptyStaves;
    if (!settings.chords) document.harmony.clear();
    if (instrument < 0)
        for (size_t i = 0; i < all.size();)
        {
            const auto family = print::familyOf(all[i].name);
            auto end = i + 1;
            while (end < all.size() && print::familyOf(all[end].name) == family) ++end;
            if (family != print::Family::other && end - i > 1) document.brackets.emplace_back(static_cast<int>(i), static_cast<int>(end - 1));
            i = end;
        }
    from = bars.front().start;
    if (settings.rehearsalMarks)
        for (const auto& marker : markers())
            if (marker.start >= from - 1.0e-6 && marker.start < bars.back().start + bars.back().length)
                document.rehearsals.emplace_back(marker.start - from, marker.name);
    if (settings.timecode)
        for (const auto& bar : bars)
            source.timecodes[bar.number] = formatPosition(timecode::Format::timecode, bar.start);
    return source;
}

ProjectSession::ScoreTrackSettings ProjectSession::scoreSettings(const juce::ValueTree& track) const
{
    ScoreTrackSettings result;
    const auto state = track.getChildWithName(scoreState);
    if (!state.isValid()) return result;
    auto& s = result.display;
    s.faithful = juce::jlimit(0.0, 1.0, static_cast<double>(state.getProperty(faithful, s.faithful)));
    const int value = state.getProperty(smallest, s.smallestValue);
    if (value == 4 || value == 8 || value == 16 || value == 32 || value == 64) s.smallestValue = value;
    s.tuplets = state.getProperty(tuplets, s.tuplets);
    s.removeShortNotes = state.getProperty(removeShort, s.removeShortNotes);
    s.removeOverlaps = state.getProperty(removeOverlaps, s.removeOverlaps);
    s.clef = static_cast<score::ClefChoice>(juce::jlimit(0, static_cast<int>(score::ClefChoice::rhythm),
                                                         static_cast<int>(state[clefChoice])));
    s.handSplit = juce::jlimit(0, 127, static_cast<int>(state[handSplit]));
    result.transposition = juce::jlimit(-36, 36, static_cast<int>(state[transposition]));
    return result;
}

juce::Result ProjectSession::setScoreSettings(const juce::ValueTree& identity, const ScoreTrackSettings& settings)
{
    for (auto* track : te::getAudioTracks(*edit))
    {
        if (track->state != identity) continue;
        const auto& s = settings.display;
        auto state = track->state.getOrCreateChildWithName(scoreState, nullptr);
        state.setProperty(faithful, juce::jlimit(0.0, 1.0, s.faithful), nullptr);
        state.setProperty(smallest, s.smallestValue, nullptr);
        state.setProperty(tuplets, s.tuplets, nullptr);
        state.setProperty(removeShort, s.removeShortNotes, nullptr);
        state.setProperty(removeOverlaps, s.removeOverlaps, nullptr);
        state.setProperty(clefChoice, static_cast<int>(s.clef), nullptr);
        state.setProperty(handSplit, s.handSplit, nullptr);
        state.setProperty(transposition, settings.transposition, nullptr);
        modified = true;
        return juce::Result::ok();
    }
    return juce::Result::fail("The track of these score settings no longer exists.");
}

std::vector<dynamics::Mark> ProjectSession::scoreDynamics(const juce::ValueTree& identity) const
{
    return dynamics::read(identity);
}

juce::Result ProjectSession::setScoreDynamics(const juce::ValueTree& identity, std::vector<dynamics::Mark> marks,
                                              const juce::String& undoName)
{
    auto* part = findPart(identity);
    if (part == nullptr) return juce::Result::fail("Select a MIDI part before writing dynamics.");
    if (auto locked = partLocked(part->state); locked.failed()) return locked; // D154
    for (const auto& mark : marks)
        if (!dynamics::isValid(mark) || mark.beat < 0) return juce::Result::fail("A dynamic is outside the part.");
    std::stable_sort(marks.begin(), marks.end(), [](const auto& a, const auto& b) { return a.beat < b.beat; });
    if (marks == dynamics::read(part->state)) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction(undoName);
    dynamics::write(part->state, marks, &history);
    modified = true;
    return juce::Result::ok();
}

std::vector<ProjectSession::ScoreTrack> ProjectSession::scoreTracks() const
{
    const auto origin = editorOriginInBeats();
    std::map<juce::String, std::vector<NoteEdit>> byPart;
    for (const auto& note : notes())
        byPart[partOfNote(note.identity)[te::IDs::id].toString()].push_back(note);
    std::set<te::Track*> open;
    const auto parts = editorParts(false);
    for (auto* part : parts)
        if (auto* track = part->getTrack()) open.insert(track);
    if (open.empty()) return {};

    std::vector<score::MeterChange> meters;
    for (const auto& change : timeSignatures())
    {
        meter::Bar bar;
        if (meter::barAt(timeSignatures(), change.startBeat, bar))
            meters.push_back({ bar.number - 1, change.numerator, change.denominator });
    }
    const bool hasKey = !scaleChanges().empty();
    const auto scale = scaleAt(origin);
    const auto harmony = chords();
    const auto length = origin + editorLengthInBeats();

    std::vector<ScoreTrack> result;
    for (auto* track : te::getAudioTracks(*edit))
    {
        if (!open.contains(track)) continue;
        ScoreTrack written;
        written.track = track->state;
        written.name = track->getName();
        written.settings = scoreSettings(track->state);
        const auto shift = scoreRollView().transposed ? written.settings.transposition : 0;
        auto& input = written.input;
        input.meters = meters;
        input.length = length;
        if (hasKey) input.key = score::KeySignature { transposedFifths(fifthsOf(scale), shift), isMinor(scale.mode) };
        for (const auto& event : harmony)
            input.chords.push_back(symbolOf(event, scaleAt(event.start), shift));
        for (auto* part : parts)
        {
            if (part->getTrack() != track) continue;
            for (const auto& note : byPart[part->state[te::IDs::id].toString()])
            {
                input.notes.push_back({ static_cast<int>(written.notes.size()), note.value.start + origin,
                                        note.value.duration, juce::jlimit(0, 127, note.value.pitch + shift),
                                        note.value.velocity });
                written.notes.push_back(note.identity);
            }
        }
        for (auto* part : parts)
        {
            if (part->getTrack() != track) continue;
            const auto start = partStartInBeats(*part), length = editorLengthInBeats();
            for (auto mark : dynamics::read(part->state))
                if (mark.beat >= 0 && mark.beat < length)
                {
                    mark.beat += start;
                    written.dynamics.push_back(mark);
                }
        }
        std::map<juce::String, juce::String> names;
        for (const auto& rack : racks(track->state))
            for (const auto& node : rack.nodes)
                for (const auto& output : node.outputs)
                    if (output.via.isNotEmpty()) names[output.via] = output.name;
        for (auto* part : parts)
            if (part->getTrack() == track)
                for (const auto& direction : articulationDirections(part->state))
                    if (const auto found = names.find(direction.row); found != names.end())
                        written.directions.emplace_back(articulationSourceOrigin(part->state) + direction.beat, found->second);
        // An inferred key of a transposed part is the concert one moved, not a fresh estimate.
        if (!hasKey && shift != 0 && !input.notes.empty())
        {
            auto concert = input.notes;
            for (auto& note : concert) note.pitch = juce::jlimit(0, 127, note.pitch - shift);
            auto inferred = score::inferKey(concert);
            inferred.fifths = transposedFifths(inferred.fifths, shift);
            input.key = inferred;
        }
        result.push_back(std::move(written));
    }
    return result;
}

juce::Result ProjectSession::applyWrittenTiming(const std::vector<juce::ValueTree>& selected)
{
    const auto origin = editorOriginInBeats();
    std::vector<NoteEdit> changes;
    const auto current = notes();
    for (const auto& track : scoreTracks())
    {
        auto input = track.input;
        const auto spans = score::writtenSpans(score::transcribe(input, track.settings.display));
        for (const auto& [id, span] : spans)
        {
            if (id < 0 || id >= static_cast<int>(track.notes.size())) continue;
            const auto& identity = track.notes[static_cast<size_t>(id)];
            if (!selected.empty() && std::find(selected.begin(), selected.end(), identity) == selected.end()) continue;
            for (auto note : current)
            {
                if (note.identity != identity) continue;
                note.value.start = static_cast<double>(span.first) / score::ticksPerQuarter - origin;
                note.value.duration = static_cast<double>(span.second - span.first) / score::ticksPerQuarter;
                changes.push_back(note);
                break;
            }
        }
    }
    if (changes.empty()) return juce::Result::fail("There are no written notes to apply.");
    return editNotes(changes, "Apply written timing");
}
}
