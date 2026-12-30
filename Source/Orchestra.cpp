// D154: the orchestrations of a project and their linked parts. See Orchestra.h for what is in the history.
#include "Orchestra.h"
#include "ProjectSessionHelpers.h"
#include "RackPerformanceNodes.h"
#include "TrackIcons.h"

namespace composer
{
namespace te = tracktion;
namespace
{
using namespace orchestra;

juce::String idOf(const juce::ValueTree& state) { return state[te::IDs::id].toString(); }
juce::ValueTree clipWithID(const juce::ValueTree& edit, const juce::String& id)
{
    if (id.isEmpty()) return {};
    for (const auto& track : edit)
        if (track.hasType(te::IDs::TRACK))
            for (const auto& item : track)
                if (te::Clip::isClipState(item) && idOf(item) == id) return item;
    return {};
}
juce::ValueTree rootOf(juce::ValueTree tree)
{
    while (tree.getParent().isValid()) tree = tree.getParent();
    return tree;
}
int number(const juce::ValueTree& tree, const juce::Identifier& id, int fallback = 0) { return tree.hasProperty(id) ? static_cast<int>(tree[id]) : fallback; }
bool on(const juce::ValueTree& tree, const juce::Identifier& id, bool fallback) { return tree.hasProperty(id) ? static_cast<bool>(tree[id]) : fallback; }

Settings settingsOf(const juce::ValueTree& item)
{
    Settings s;
    s.voices = juce::jlimit(0, mostVoices, number(item, voicesID));
    s.topDown = on(item, topDownID, s.topDown);
    s.removeShort = on(item, removeShortID, s.removeShort);
    s.align = on(item, alignID, s.align);
    s.merge = on(item, mergeID, s.merge);
    s.shortMs = juce::jlimit(leastShortMs, mostShortMs, static_cast<double>(item.getProperty(shortMsID, s.shortMs)));
    s.alignMs = juce::jlimit(leastAlignMs, mostAlignMs, static_cast<double>(item.getProperty(alignMsID, s.alignMs)));
    return s;
}
// What a part holds, for telling whether a written part was edited since.
juce::String contentStamp(const te::MidiClip& part)
{
    juce::String text;
    const auto beats = [](double value) { return juce::String(static_cast<juce::int64>(std::llround(value * 960.0 * 16.0))); };
    std::vector<juce::String> rows;
    for (auto* note : part.getSequence().getNotes())
        rows.push_back(beats(note->getStartBeat().inBeats()) + "," + beats(note->getLengthBeats().inBeats()) + "," + juce::String(note->getNoteNumber())
                       + "," + juce::String(note->getVelocity()));
    std::sort(rows.begin(), rows.end());
    for (const auto& row : rows) text << row << ";";
    text << beats(part.getPosition().getStart().inSeconds()) << "," << beats(part.getPosition().getLength().inSeconds());
    return juce::String::toHexString(text.hashCode64());
}
int playersWithVoices(const juce::ValueTree& item)
{
    int count = 0;
    for (const auto& player : item) if (number(player, rolesID) != 0) ++count;
    return count;
}
}

// ---- Links, read from the state ------------------------------------------------------------------

namespace orchestra
{
juce::ValueTree sourceOf(const juce::ValueTree& item) { return clipWithID(rootOf(item), item[sourceID].toString()); }
Link linkOf(const juce::ValueTree& part)
{
    if (!part.isValid()) return {};
    const auto list = rootOf(part).getChildWithName(listID);
    if (!list.isValid()) return {};
    const auto id = idOf(part);
    if (id.isEmpty()) return {};
    for (const auto& item : list)
    {
        if (item[sourceID].toString() == id) return { item, {}, true };
        for (const auto& player : item)
            if (player[linkedID].toString() == id) return sourceOf(item).isValid() ? Link { item, player, false } : Link {};
    }
    return {};
}
std::vector<juce::ValueTree> linkedParts(const juce::ValueTree& source)
{
    std::vector<juce::ValueTree> result;
    const auto link = linkOf(source);
    if (!link.source) return result;
    const auto edit = rootOf(source);
    for (const auto& player : link.item)
        if (const auto part = clipWithID(edit, player[linkedID].toString()); part.isValid()) result.push_back(part);
    return result;
}
}

juce::Result ProjectSession::partLocked(const juce::ValueTree& part) const
{
    if (partFrozen(part)) return juce::Result::fail(frozenMessage); // D81
    return linkOf(part).linked() ? juce::Result::fail(linkedMessage) : juce::Result::ok();
}
void ProjectSession::orchestrationLoses(const juce::ValueTree& part)
{
    auto link = linkOf(part);
    // The player of a deleted linked part rests; what a deleted source wrote stays, as ordinary parts.
    if (link.linked())
        for (const auto& id : { linkedID, rolesID }) link.player.removeProperty(id, &edit->getUndoManager());
    else if (link.source) Orchestra(*this).releaseAll(link.item);
}

// ---- The orchestrations --------------------------------------------------------------------------

juce::ValueTree Orchestra::list(bool create) const
{
    if (session.edit == nullptr) return {};
    return create ? session.edit->state.getOrCreateChildWithName(listID, &session.edit->getUndoManager()) : session.edit->state.getChildWithName(listID);
}
juce::ValueTree Orchestra::findPart(const juce::var& id) const { return session.edit == nullptr ? juce::ValueTree() : clipWithID(session.edit->state, id.toString()); }

std::vector<Orchestra::Item> Orchestra::items() const
{
    std::vector<Item> result;
    for (const auto& item : list())
        if (const auto source = sourceOf(item); source.isValid()) result.push_back({ item, source, source[te::IDs::name].toString() });
    return result;
}
juce::ValueTree Orchestra::current() const
{
    const auto all = items();
    const auto wanted = list()[shownID].toString();
    for (const auto& item : all) if (item.state[sourceID].toString() == wanted) return item.state;
    return all.empty() ? juce::ValueTree() : all.front().state;
}
void Orchestra::show(const juce::ValueTree& item)
{
    if (auto all = list(); all.isValid()) all.setProperty(shownID, item[sourceID], nullptr); // view state
}
juce::String Orchestra::openRefusal(const juce::ValueTree& part) const
{
    if (session.edit == nullptr || !part.isValid()) return "Select an audio or MIDI part to orchestrate.";
    const auto link = linkOf(part);
    if (link.source || link.linked()) return {};
    if (session.isRecording()) return "Stop recording before orchestrating.";
    if (session.findAudioPart(part) != nullptr) return regionOf(part) ? juce::String() : juce::String("The part's audio file is missing.");
    auto* midi = session.findPart(part);
    if (midi == nullptr) return "Select an audio or MIDI part to orchestrate.";
    if (midi->isLooping()) return "A looped part cannot be orchestrated. Turn its loop off first.";
    if (session.notes(part).empty()) return "The part has no notes to orchestrate.";
    return {};
}
std::optional<audioAnalysis::Region> Orchestra::regionOf(const juce::ValueTree& part) const
{
    auto* wave = session.findAudioPart(part);
    const auto length = session.audioFileSeconds(part); // 0: missing
    if (wave == nullptr || length <= 0) return {};
    const auto a = session.sourceSecondsOf(part, 0), b = session.sourceSecondsOf(part, wave->getPosition().getLength().inSeconds());
    audioAnalysis::Region region;
    region.file = session.audioOriginalFile(part);
    region.fileFrom = juce::jlimit(0.0, length, std::min(a, b));
    region.fileTo = juce::jlimit(region.fileFrom, length, std::max(a, b));
    region.stretch = ProjectSession::stretchRatioOf(*wave);
    region.reversed = wave->getIsReversed();
    return region.fileTo > region.fileFrom ? std::optional(region) : std::nullopt;
}
juce::Result Orchestra::open(const juce::ValueTree& part, const Hearing* hearing)
{
    if (const auto refusal = openRefusal(part); refusal.isNotEmpty()) return juce::Result::fail(refusal);
    if (const auto link = linkOf(part); link.item.isValid()) { show(link.item); return juce::Result::ok(); }
    juce::ValueTree item(itemID);
    item.setProperty(sourceID, part[te::IDs::id], nullptr);
    if (session.findAudioPart(part) != nullptr)
    {
        if (hearing == nullptr || hearing->result.notes.empty()) return juce::Result::fail("No notes were heard in the audio.");
        // Dettato has its own clean-up.
        for (const auto& id : { removeShortID, alignID, mergeID }) item.setProperty(id, false, nullptr);
        item.appendChild(heardTree(*hearing, {}), nullptr);
    }
    const auto result = session.inOneStep("Orchestrate", [&]
    {
        list(true).appendChild(item, &session.edit->getUndoManager());
        return juce::Result::ok();
    });
    if (result.failed()) return result;
    show(item);
    session.modified = true;
    return result;
}

// ---- What the players play -----------------------------------------------------------------------

juce::StringArray Orchestra::instruments()
{
    juce::StringArray names;
    for (const auto& range : rackNode::instrumentRanges()) names.add(range.name);
    return names;
}
juce::String Orchestra::instrumentOf(const juce::String& icon, const juce::String& trackName)
{
    static const std::map<juce::String, juce::String> known {
        { "violin", "Violin" }, { "viola", "Viola" }, { "cello", "Cello" }, { "doubleBass", "Double bass" }, { "harp", "Harp" }, { "piccolo", "Piccolo" },
        { "flute", "Flute" }, { "oboe", "Oboe" }, { "englishHorn", "Cor anglais" }, { "clarinet", "Clarinet" }, { "bassClarinet", "Bass clarinet" },
        { "bassoon", "Bassoon" }, { "contrabassoon", "Contrabassoon" }, { "horn", "Horn" }, { "trumpet", "Trumpet" }, { "trombone", "Trombone" },
        { "bassTrombone", "Bass trombone" }, { "tuba", "Tuba" }, { "timpani", "Timpani" }, { "glockenspiel", "Glockenspiel" }, { "xylophone", "Xylophone" },
        { "marimba", "Marimba" }, { "celesta", "Celesta" }, { "grandPiano", "Piano" }, { "uprightPiano", "Piano" }, { "electricPiano", "Piano" } };
    for (const auto& id : { icon, style::trackIcon::fromName(trackName) })
        if (const auto found = known.find(id.upToFirstOccurrenceOf(".", false, false)); found != known.end()) return found->second;
    return {};
}
Playing Orchestra::playingOf(const juce::ValueTree& player, const juce::ValueTree& track) const
{
    Playing result;
    result.roles = static_cast<unsigned>(number(player, rolesID)) & ((1u << mostVoices) - 1u);
    result.octave = juce::jlimit(-mostOctaves, mostOctaves, number(player, octaveID));
    result.doubling = juce::jlimit(-1, 1, number(player, doublingID));
    const auto chosen = player[instrumentID].toString();
    const auto name = chosen.isNotEmpty() ? chosen : instrumentOf(trackIcons::read(track), track[te::IDs::name].toString());
    for (const auto& range : rackNode::instrumentRanges()) if (name == range.name) { result.low = range.low; result.high = range.high; }
    return result;
}
juce::ValueTree Orchestra::heardOf(const juce::ValueTree& item) const { return previewed.isValid() && previewedItem == item ? previewed : item.getChildWithName(heardID); }
juce::ValueTree Orchestra::heardTree(const Hearing& hearing, const juce::ValueTree& before) const
{
    const auto& region = hearing.region;
    juce::ValueTree heard(heardID);
    heard.setProperty(fileID, region.file.getFileName(), nullptr);
    heard.setProperty(dettatoID, transcription::toText(hearing.settings), nullptr);
    // The corrected notes there were, by pitch: a note within doubledSeconds of one is that note.
    std::multimap<int, juce::ValueTree> corrected;
    if (before[fileID].toString() == region.file.getFileName())
        for (const auto& note : before) if (number(note, noteRoleID, -1) >= 0) corrected.emplace(static_cast<int>(note[te::IDs::p]), note);
    const auto add = [&](const transcription::Note& note, bool out)
    {
        const auto inFile = [&region](double partSeconds) { const auto at = partSeconds / region.stretch; return region.reversed ? region.fileTo - at : region.fileFrom + at; };
        const auto a = inFile(note.onset), b = inFile(note.offset);
        juce::ValueTree added(te::IDs::NOTE);
        added.setProperty(te::IDs::p, note.pitch, nullptr);
        added.setProperty(te::IDs::v, juce::jlimit(1, 127, note.velocity), nullptr);
        added.setProperty(te::IDs::c, 0, nullptr);
        added.setProperty(fromID, std::min(a, b), nullptr);
        added.setProperty(toID, std::max(a, b), nullptr);
        if (out) added.setProperty(leftOutID, true, nullptr);
        else
        {
            const auto& start = region.reversed ? toID : fromID;
            const auto [first, last] = corrected.equal_range(note.pitch);
            for (auto it = first; it != last; ++it)
                if (std::abs(static_cast<double>(it->second[start]) - a) <= transcription::doubledSeconds)
                {
                    added.setProperty(noteRoleID, it->second[noteRoleID], nullptr);
                    corrected.erase(it);
                    break;
                }
        }
        heard.appendChild(added, nullptr);
    };
    for (const auto& note : hearing.result.notes) add(note, false);
    for (const auto& note : hearing.result.leftOut) add(note, true);
    return heard;
}
Orchestra::Derived Orchestra::derive(const juce::ValueTree& item, const juce::ValueTree& source) const
{
    Derived result;
    auto* part = session.findAnyPart(source);
    if (part == nullptr) return result;
    result.length = clipBeats(*part);
    std::vector<SourceNote> notes;
    std::vector<Note> leftOut;
    const auto& tempo = session.edit->tempoSequence;
    if (const auto heard = heardOf(item); heard.isValid())
    {
        const auto from = part->getPosition().getStart();
        const auto first = tempo.toBeats(from).inBeats();
        std::vector<double> seconds; // from and to of each note, in the file, then where the part plays them now
        for (const auto& note : heard) { seconds.push_back(note[fromID]); seconds.push_back(note[toID]); }
        seconds = session.partSecondsOf(source, std::move(seconds));
        const auto beatAt = [&](size_t i) { return tempo.toBeats(from + te::TimeDuration::fromSeconds(seconds[i])).inBeats() - first; };
        size_t index = 0;
        for (const auto& note : heard)
        {
            const auto a = beatAt(index), b = beatAt(index + 1);
            index += 2;
            const auto start = std::max(0.0, std::min(a, b)), end = std::min(result.length, std::max(a, b));
            if (end - start <= voice::epsilon) continue; // outside the part
            const int pitch = note[te::IDs::p], role = number(note, noteRoleID, -1);
            if (on(note, leftOutID, false)) { leftOut.push_back({ note, start, end, pitch }); continue; }
            notes.push_back({ { start, end, pitch }, note[te::IDs::v], role < mostVoices ? role : -1 });
            result.notes.push_back({ note, start, end, pitch });
        }
    }
    else for (const auto& note : session.notes(source))
    {
        const auto start = std::max(0.0, note.value.start), end = std::min(result.length, note.value.start + note.value.duration);
        if (static_cast<bool>(note.identity[te::IDs::m]) || end - start <= voice::epsilon) continue; // muted, or outside the part
        const int role = number(note.identity, noteRoleID, -1);
        notes.push_back({ { start, end, note.value.pitch }, note.value.velocity, role >= 0 && role < mostVoices ? role : -1 });
        result.notes.push_back({ note.identity, start, end, note.value.pitch });
    }
    result.voices = findVoices(notes, settingsOf(item), tempo.getBeatsPerSecondAt(part->getPosition().getStart()));
    for (size_t i = 0; i < result.notes.size(); ++i)
    {
        auto& note = result.notes[i];
        note.role = result.voices.role[i];
        note.corrected = result.voices.corrected[i];
        if (note.role >= 0) { note.start = result.voices.notes[i].start; note.end = result.voices.notes[i].end; }
    }
    result.voices.leftOut += static_cast<int>(leftOut.size());
    result.notes.insert(result.notes.end(), leftOut.begin(), leftOut.end()); // after those the voices count
    return result;
}
std::vector<juce::ValueTree> Orchestra::notesFor(const Derived& derived, const Playing& playing) const
{
    std::vector<juce::ValueTree> result;
    for (const auto& played : play(derived.voices, playing))
    {
        const auto& from = derived.notes[played.note];
        juce::ValueTree note(te::IDs::NOTE);
        note.copyPropertiesFrom(from.note, nullptr); // velocity, colour and per-note data stay
        for (const auto& id : { noteRoleID, fromID, toID }) note.removeProperty(id, nullptr);
        note.setProperty(te::IDs::p, played.pitch, nullptr);
        note.setProperty(te::IDs::b, from.start, nullptr);
        note.setProperty(te::IDs::l, std::min(from.end, derived.length) - from.start, nullptr);
        result.push_back(std::move(note));
    }
    return result;
}
bool Orchestra::writeNotes(juce::ValueTree state, const std::vector<juce::ValueTree>& notes, bool compare) const
{
    auto* part = session.findPart(state);
    if (part == nullptr) return false;
    auto sequence = part->getSequence().state;
    std::vector<juce::ValueTree> now;
    for (const auto& child : sequence) if (child.hasType(te::IDs::NOTE)) now.push_back(child);
    const auto same = [](const juce::ValueTree& a, const juce::ValueTree& b)
    {
        for (const auto& id : { te::IDs::b, te::IDs::l })
            if (std::abs(static_cast<double>(a[id]) - static_cast<double>(b[id])) > 1.0e-6) return false;
        for (const auto& id : { te::IDs::p, te::IDs::v, te::IDs::c })
            if (static_cast<int>(a[id]) != static_cast<int>(b[id])) return false;
        return true;
    };
    bool differs = now.size() != notes.size();
    for (size_t i = 0; i < notes.size() && !differs; ++i) differs = !same(now[i], notes[i]);
    if (compare || !differs) return differs;
    // In place, outside the history: only what differs changes, so the notes that stay keep their identity.
    for (size_t i = 0; i < notes.size(); ++i)
    {
        if (i >= now.size()) sequence.appendChild(notes[i], nullptr);
        else if (!same(now[i], notes[i])) now[i].copyPropertiesFrom(notes[i], nullptr);
    }
    for (size_t i = now.size(); i > notes.size(); --i) sequence.removeChild(now[i - 1], nullptr);
    return true;
}
void Orchestra::sync()
{
    if (session.edit == nullptr || session.isRecording() || (syncGeneration == session.editGeneration())) return;
    for (const auto& [item, source, name] : items())
    {
        std::optional<Derived> derived;
        auto* from = session.findAnyPart(source);
        if (from == nullptr) continue;
        if (heardOf(item).isValid() && !regionOf(source)) continue; // its file is missing: the parts keep what they have
        for (const auto& player : item)
        {
            auto part = findPart(player[linkedID]);
            auto* to = session.findPart(part);
            if (to == nullptr || session.partFrozen(part)) continue; // a frozen player follows again once unfrozen
            // The source moved in a way that did not take its linked parts along (it grew, or its time was cut).
            if (const auto time = from->getPosition().time; std::abs((to->getPosition().getStart() - time.getStart()).inSeconds()) > 1.0e-6
                || std::abs((to->getPosition().getEnd() - time.getEnd()).inSeconds()) > 1.0e-6 || to->getPosition().getOffset().inSeconds() > 1.0e-6)
            {
                part.setProperty(te::IDs::offset, 0.0, nullptr);
                part.setProperty(te::IDs::start, time.getStart().inSeconds(), nullptr);
                part.setProperty(te::IDs::length, time.getLength().inSeconds(), nullptr);
                ClipOrder order;
                part.getParent().sort(order, nullptr, true);
            }
            if (!derived) derived = derive(item, source);
            writeNotes(part, notesFor(*derived, playingOf(player, part.getParent())));
        }
    }
    syncGeneration = session.editGeneration();
}

const Orchestra::Player* Orchestra::Picture::player(const juce::ValueTree& identity) const
{
    for (const auto& p : players) if (p.track == identity) return &p;
    return nullptr;
}
const Orchestra::Picture& Orchestra::picture()
{
    const auto item = current();
    if (pictureGeneration == session.editGeneration() && shown.item == item) return shown;
    pictureGeneration = session.editGeneration();
    shown = {};
    shown.item = item;
    if (!item.isValid()) return shown;
    shown.source = sourceOf(item);
    auto* source = session.findAnyPart(shown.source);
    if (source == nullptr) return shown;
    const auto time = source->getPosition().time;
    shown.name = source->getName();
    shown.track = source->getTrack()->getName();
    shown.start = session.edit->tempoSequence.toBeats(time.getStart()).inBeats();
    if (const auto heard = heardOf(item); heard.isValid())
    {
        shown.audio = true;
        shown.dettato = transcription::settingsFromText(heard[dettatoID].toString());
        const auto now = regionOf(shown.source);
        shown.sourceChanged = now && now->file.getFileName() != heard[fileID].toString();
        shown.stem = shown.source["composerStem"].toString();
        shown.warped = session.isWarped(shown.source);
        if (now) shown.sampleRate = te::AudioFile(session.edit->engine, now->file).getSampleRate();
    }
    shown.length = clipBeats(*source);
    shown.settings = settingsOf(item);
    auto derived = derive(item, shown.source);
    for (auto* track : channelTracks(*session.edit))
    {
        if (track == source->getTrack() || trackRole::read(track->state) != ProjectSession::TrackRole::hybrid || !trackKind::isMidi(track->state)) continue;
        juce::ValueTree player;
        for (const auto& candidate : item) if (candidate[trackID].toString() == idOf(track->state)) player = candidate;
        Player row;
        row.track = track->state;
        row.name = track->getName();
        row.icon = trackIcons::read(track->state);
        row.folder = session.trackFolder(track->state);
        row.colour = session.trackColour(track->state);
        row.muted = track->isMuted(false);
        row.soloed = track->isSolo(false);
        row.frozen = session.trackFrozen(track->state);
        const auto link = session.trackLink(track->state);
        row.silent = link ? link->problem.isNotEmpty() : session.instrumentSlot(track) == nullptr;
        row.playing = playingOf(player, track->state);
        row.instrument = player[instrumentID].toString().isNotEmpty() ? player[instrumentID].toString() : instrumentOf(row.icon, row.name);
        for (const auto& played : play(derived.voices, row.playing))
        {
            const auto& note = derived.notes[played.note];
            row.notes.push_back({ note.start, note.end, played.pitch, note.role, played.moved, played.doubled });
            if (played.moved) ++row.moved;
        }
        const auto linked = findPart(player[linkedID]), written = findPart(player[writtenID]);
        row.linked = linked.isValid();
        row.written = !row.linked && written.isValid();
        row.part = row.linked ? linked : written;
        row.outOfDate = row.frozen && row.linked && writeNotes(linked, notesFor(derived, row.playing), true);
        if (row.active())
        {
            for (auto* other : track->getClips())
                row.partHere |= other->state != linked && other->state != written && !other->isMuted() && other->getPosition().time.overlaps(time);
            shown.linked += row.linked;
            shown.written += row.written;
        }
        shown.players.push_back(std::move(row));
    }
    shown.sourcePlays = playersWithVoices(item) > 0 ? !source->isMuted() : on(item, playsID, false);
    shown.voices = std::move(derived.voices);
    shown.notes = std::move(derived.notes);
    return shown;
}

// ---- Changes -------------------------------------------------------------------------------------

juce::Result Orchestra::change(const juce::String& step, const std::function<juce::Result(juce::ValueTree)>& write)
{
    if (const auto kept = keepPreview(); kept.failed()) return kept;
    return change(step, current(), write);
}
juce::Result Orchestra::hear(const Hearing& hearing, const juce::String& step)
{
    dropPreview();
    return change(step, [&](juce::ValueTree item)
    {
        auto& history = session.edit->getUndoManager();
        const auto before = item.getChildWithName(heardID);
        if (!before.isValid()) return juce::Result::fail("The source is not an audio part.");
        const auto heard = heardTree(hearing, before);
        item.removeChild(before, &history);
        item.appendChild(heard, &history);
        return juce::Result::ok();
    });
}
void Orchestra::preview(const Hearing& hearing)
{
    const auto item = current();
    const auto before = item.getChildWithName(heardID);
    if (!before.isValid() || session.isRecording()) return;
    previewed = heardTree(hearing, before);
    previewedItem = item;
    invalidate();
    sync();
}
juce::Result Orchestra::keepPreview()
{
    const auto heard = std::exchange(previewed, {});
    const auto item = std::exchange(previewedItem, {});
    if (!heard.isValid()) return juce::Result::ok();
    invalidate();
    const auto before = item.getChildWithName(heardID);
    if (session.edit == nullptr || !item.isAChildOf(session.edit->state) || !before.isValid()) return juce::Result::ok(); // undone meanwhile, or another project
    if (heard[dettatoID] == before[dettatoID]) { sync(); return juce::Result::ok(); } // moved and put back
    return change("Adjust notes", item, [&](juce::ValueTree target)
    {
        auto& history = session.edit->getUndoManager();
        target.removeChild(before, &history);
        target.appendChild(heard, &history);
        return juce::Result::ok();
    });
}
void Orchestra::dropPreview()
{
    if (!previewing()) return;
    previewed = previewedItem = {};
    invalidate();
    sync();
}
juce::Result Orchestra::change(const juce::String& step, juce::ValueTree item, const std::function<juce::Result(juce::ValueTree)>& write)
{
    if (!item.isValid()) return juce::Result::fail("Nothing is orchestrated. Select an audio or MIDI part and choose Orchestrate.");
    if (session.isRecording()) return juce::Result::fail("Stop recording before changing the orchestra.");
    const auto result = session.inOneStep(step, [&] { return write(item); });
    if (result.wasOk())
    {
        session.restoreSelection();
        session.reconcileRouting();
        session.modified = true;
    }
    sync();
    return result;
}
juce::ValueTree Orchestra::playerOf(juce::ValueTree item, const juce::ValueTree& track, bool create)
{
    for (const auto& player : item) if (player[trackID].toString() == idOf(track)) return player;
    if (!create) return {};
    juce::ValueTree player(playerID);
    player.setProperty(trackID, track[te::IDs::id], nullptr);
    item.appendChild(player, &session.edit->getUndoManager());
    return player;
}
juce::ValueTree Orchestra::addPart(const juce::ValueTree& source, const juce::ValueTree& track)
{
    auto* from = session.findAnyPart(source);
    auto* to = session.channelOf(track);
    if (from == nullptr || to == nullptr) return {};
    const auto added = te::insertMIDIClip(*to, from->getName(), from->getPosition().time);
    return added != nullptr ? added->state : juce::ValueTree();
}
void Orchestra::removePart(const juce::ValueTree& part)
{
    if (auto* found = session.findPart(part)) found->removeFromParent();
}
// The source is muted while tracks play its voices, unless the composer chose Plays.
void Orchestra::applySourceMute(juce::ValueTree item)
{
    auto* source = session.findAnyPart(sourceOf(item));
    if (source == nullptr) return;
    auto& history = session.edit->getUndoManager();
    if (playersWithVoices(item) == 0) { source->setMuted(on(item, wasMutedID, false)); return; }
    item.setProperty(wasMutedID, source->isMuted(), &history);
    source->setMuted(!on(item, playsID, false));
}
juce::Result Orchestra::applyRoles(juce::ValueTree item, const juce::ValueTree& track, unsigned roles)
{
    if (session.trackFrozen(track)) return juce::Result::fail(ProjectSession::frozenMessage);
    if (session.channelOf(track) == nullptr) return juce::Result::fail("Track no longer exists.");
    auto& history = session.edit->getUndoManager();
    const bool before = playersWithVoices(item) > 0;
    auto player = playerOf(item, track, true);
    const auto linked = findPart(player[linkedID]), written = findPart(player[writtenID]);
    if (roles == 0)
    {
        removePart(linked);
        for (const auto& id : { rolesID, linkedID, writtenID, stampID }) player.removeProperty(id, &history);
    }
    else
    {
        player.setProperty(rolesID, static_cast<int>(roles), &history);
        if (!linked.isValid() && !written.isValid())
        {
            const auto part = addPart(sourceOf(item), track);
            if (!part.isValid()) return juce::Result::fail("Could not create the part.");
            player.setProperty(linkedID, part[te::IDs::id], &history);
        }
    }
    if (before != (playersWithVoices(item) > 0)) applySourceMute(item);
    return juce::Result::ok();
}
juce::Result Orchestra::setSettings(const Settings& wanted, const juce::String& step)
{
    if (settingsOf(current()) == wanted) return juce::Result::ok();
    return change(step, [&](juce::ValueTree item)
    {
        auto& history = session.edit->getUndoManager();
        item.setProperty(voicesID, wanted.voices, &history);
        item.setProperty(topDownID, wanted.topDown, &history);
        item.setProperty(removeShortID, wanted.removeShort, &history);
        item.setProperty(alignID, wanted.align, &history);
        item.setProperty(mergeID, wanted.merge, &history);
        item.setProperty(shortMsID, juce::jlimit(leastShortMs, mostShortMs, wanted.shortMs), &history);
        item.setProperty(alignMsID, juce::jlimit(leastAlignMs, mostAlignMs, wanted.alignMs), &history);
        return juce::Result::ok();
    });
}
juce::Result Orchestra::setRoles(const juce::ValueTree& track, unsigned roles)
{
    const auto before = static_cast<unsigned>(number(playerOf(current(), track, false), rolesID));
    if (before == roles) return juce::Result::ok();
    return change((roles & ~before) != 0 ? "Give voice" : "Take voice", [&](juce::ValueTree item) { return applyRoles(item, track, roles); });
}
juce::Result Orchestra::moveRole(const juce::ValueTree& from, const juce::ValueTree& to, int role)
{
    if (from == to || role < 0 || role >= mostVoices) return juce::Result::ok();
    return change("Move voice", [&](juce::ValueTree item)
    {
        const auto bit = 1u << role;
        const auto rolesNow = [&](const juce::ValueTree& track) { return static_cast<unsigned>(number(playerOf(item, track, false), rolesID)); };
        if (auto taken = applyRoles(item, to, rolesNow(to) | bit); taken.failed()) return taken; // first, so the source stays muted throughout
        return applyRoles(item, from, rolesNow(from) & ~bit);
    });
}
juce::Result Orchestra::setOctave(const juce::ValueTree& track, int octave)
{
    octave = juce::jlimit(-mostOctaves, mostOctaves, octave);
    if (number(playerOf(current(), track, false), octaveID) == octave) return juce::Result::ok();
    return change("Player octave", [&](juce::ValueTree item)
    { playerOf(item, track, true).setProperty(octaveID, octave, &session.edit->getUndoManager()); return juce::Result::ok(); });
}
juce::Result Orchestra::setDoubling(const juce::ValueTree& track, int doubling)
{
    doubling = juce::jlimit(-1, 1, doubling);
    if (number(playerOf(current(), track, false), doublingID) == doubling) return juce::Result::ok();
    return change("Double player", [&](juce::ValueTree item)
    { playerOf(item, track, true).setProperty(doublingID, doubling, &session.edit->getUndoManager()); return juce::Result::ok(); });
}
juce::Result Orchestra::setInstrument(const juce::ValueTree& track, const juce::String& instrument)
{
    if (instrument.isNotEmpty() && !instruments().contains(instrument)) return juce::Result::fail("Unknown instrument.");
    if (playerOf(current(), track, false)[instrumentID].toString() == instrument) return juce::Result::ok();
    return change("Player instrument", [&](juce::ValueTree item)
    {
        auto player = playerOf(item, track, true);
        if (instrument.isEmpty()) player.removeProperty(instrumentID, &session.edit->getUndoManager());
        else player.setProperty(instrumentID, instrument, &session.edit->getUndoManager());
        return juce::Result::ok();
    });
}
juce::Result Orchestra::setNoteRole(const std::vector<juce::ValueTree>& notes, int role)
{
    if (notes.empty()) return juce::Result::fail("Select notes to correct first.");
    return change("Correct voice", [&](juce::ValueTree)
    {
        for (auto note : notes)
        {
            if (role < 0) note.removeProperty(noteRoleID, &session.edit->getUndoManager());
            else note.setProperty(noteRoleID, juce::jlimit(0, mostVoices - 1, role), &session.edit->getUndoManager());
        }
        return juce::Result::ok();
    });
}
juce::Result Orchestra::clearCorrections()
{
    return change("Clear corrections", [&](juce::ValueTree item)
    {
        for (auto note : heardOf(item)) note.removeProperty(noteRoleID, &session.edit->getUndoManager());
        for (const auto& note : session.notes(sourceOf(item)))
            juce::ValueTree(note.identity).removeProperty(noteRoleID, &session.edit->getUndoManager());
        return juce::Result::ok();
    });
}
juce::Result Orchestra::setSourcePlays(bool plays)
{
    if (picture().sourcePlays == plays) return juce::Result::ok();
    return change(plays ? "Source plays" : "Source muted", [&](juce::ValueTree item)
    {
        item.setProperty(playsID, plays, &session.edit->getUndoManager());
        if (playersWithVoices(item) > 0)
            if (auto* source = session.findAnyPart(sourceOf(item))) source->setMuted(!plays);
        return juce::Result::ok();
    });
}

// ---- New players ---------------------------------------------------------------------------------

namespace
{
// Below the source and the tracks already made for it, in the source's folder.
int placeAfter(const juce::ValueTree& item, const te::Edit& edit)
{
    const auto tracks = channelTracks(edit);
    const auto source = sourceOf(item).getParent();
    const auto folder = source[trackFolder::trackProperty].toString();
    int place = 0;
    for (int i = 0; i < tracks.size(); ++i)
    {
        const auto& state = tracks[i]->state;
        bool made = state == source;
        if (state[trackFolder::trackProperty].toString() == folder)
            for (const auto& player : item) made |= on(player, "made", false) && player[trackID].toString() == idOf(state);
        if (made) place = i + 1;
    }
    return place;
}
}
juce::ValueTree Orchestra::newTrack(const juce::ValueTree& item, const juce::String& name, const juce::String& icon)
{
    juce::String unique = name;
    for (int n = 2; session.trackNames().contains(unique); ++n) unique = name + " " + juce::String(n);
    const int place = placeAfter(item, *session.edit);
    auto* track = session.insertChannel(unique, ProjectSession::TrackRole::hybrid);
    if (track == nullptr) return {};
    session.placeNewChannel(*track, place, sourceOf(item).getParent()[trackFolder::trackProperty].toString());
    if (style::trackIcon::find(icon) != nullptr) track->state.setProperty(trackIcons::property, icon, &session.edit->getUndoManager());
    playerOf(item, track->state, true).setProperty("made", true, &session.edit->getUndoManager());
    return track->state;
}
juce::Result Orchestra::addTrack(const juce::String& instrument, juce::ValueTree& created)
{
    return change("New player", [&](juce::ValueTree item)
    {
        created = newTrack(item, instrument, style::trackIcon::fromName(instrument));
        if (!created.isValid()) return juce::Result::fail("Unable to create the track.");
        if (instrumentOf(trackIcons::read(created), created[te::IDs::name].toString()) != instrument && instruments().contains(instrument))
            playerOf(item, created, true).setProperty(instrumentID, instrument, &session.edit->getUndoManager());
        return juce::Result::ok();
    });
}
juce::Result Orchestra::addPreset(const juce::ValueTree& preset, juce::StringArray& missing, juce::ValueTree& created)
{
    return change("New player", [&](juce::ValueTree item)
    {
        std::vector<juce::ValueTree> tracks;
        if (auto loaded = session.loadTrackPreset(preset, placeAfter(item, *session.edit), sourceOf(item).getParent()[trackFolder::trackProperty].toString(),
                                                  &missing, &tracks, false); loaded.failed()) return loaded;
        for (const auto& track : tracks)
            if (trackRole::read(track) == ProjectSession::TrackRole::hybrid && trackKind::isMidi(track))
            {
                playerOf(item, track, true).setProperty("made", true, &session.edit->getUndoManager());
                if (!created.isValid()) created = track;
            }
        return juce::Result::ok();
    });
}
const std::vector<Orchestra::Ensemble>& Orchestra::ensembles()
{
    static const std::vector<Ensemble> all {
        { "String Section", { { "Violins I", "violin.ensemble" }, { "Violins II", "violin.ensemble" }, { "Violas", "viola.ensemble" },
                              { "Cellos", "cello.ensemble" }, { "Basses", "doubleBass.ensemble" } } },
        { "String Quartet", { { "Violin I", "violin" }, { "Violin II", "violin" }, { "Viola", "viola" }, { "Cello", "cello" } } },
        { "Woodwinds", { { "Flute", "flute" }, { "Oboe", "oboe" }, { "Clarinet", "clarinet" }, { "Bassoon", "bassoon" } } },
        { "Brass", { { "Trumpets", "trumpet.ensemble" }, { "Horns", "horn.ensemble" }, { "Trombones", "trombone.ensemble" }, { "Tuba", "tuba" } } } };
    return all;
}
juce::Result Orchestra::addEnsemble(int index)
{
    if (index < 0 || index >= static_cast<int>(ensembles().size())) return juce::Result::fail("Unknown ensemble.");
    const auto& set = ensembles()[static_cast<size_t>(index)];
    return change(juce::String("New ") + set.name, [&](juce::ValueTree item)
    {
        const auto roles = derive(item, sourceOf(item)).voices.roles;
        const auto voices = static_cast<int>(roles.size()), players = static_cast<int>(set.players.size());
        // From the top, both ends covered: with fewer voices neighbours share one, with more each player takes several.
        const auto spread = [](int i, int from, int to) { return from < 2 ? 0 : juce::roundToInt(static_cast<double>(i) * (to - 1) / (from - 1)); };
        std::vector<unsigned> given(set.players.size(), 0u);
        for (int p = 0; voices > 0 && voices <= players && p < players; ++p) given[static_cast<size_t>(p)] |= 1u << roles[static_cast<size_t>(spread(p, players, voices))];
        for (int v = 0; voices > players && v < voices; ++v) given[static_cast<size_t>(spread(v, voices, players))] |= 1u << roles[static_cast<size_t>(v)];
        for (size_t p = 0; p < set.players.size(); ++p)
        {
            const auto track = newTrack(item, set.players[p].first, set.players[p].second);
            if (!track.isValid()) return juce::Result::fail("Unable to create the track.");
            if (given[p] != 0) if (auto result = applyRoles(item, track, given[p]); result.failed()) return result;
        }
        return juce::Result::ok();
    });
}

// ---- Writing -------------------------------------------------------------------------------------

// The linked part gives way to a copy with an identity of its own, so later edits of it and the notes sync() writes
// never meet in the history.
juce::Result Orchestra::release(juce::ValueTree, juce::ValueTree player)
{
    auto* linked = session.findPart(findPart(player[linkedID]));
    if (linked == nullptr) return juce::Result::ok();
    auto& history = session.edit->getUndoManager();
    const auto copied = te::ClipCopy::fromClip(*linked).withNewItemID(*session.edit);
    auto* added = dynamic_cast<te::MidiClip*>(te::insertClipCopy(*linked->getClipTrack(), te::ClipCopy::fromClipboardState(copied.getState().createCopy(), false)));
    if (added == nullptr) return juce::Result::fail("Could not write the part.");
    added->setPosition(linked->getPosition());
    for (auto& selected : session.partSelection) if (selected == linked->state) selected = added->state;
    if (session.clip.get() == linked) session.clip = added;
    linked->removeFromParent();
    player.removeProperty(linkedID, &history);
    player.setProperty(writtenID, added->state[te::IDs::id], &history);
    player.setProperty(stampID, contentStamp(*added), &history);
    return juce::Result::ok();
}
void Orchestra::releaseAll(juce::ValueTree item)
{
    sync();
    for (const auto& player : item) release(item, player);
}
juce::Result Orchestra::write(const juce::ValueTree& onlyPart)
{
    sync();
    if (onlyPart.isValid())
    {
        const auto link = linkOf(onlyPart);
        if (!link.linked()) return juce::Result::fail("The part is not linked.");
        show(link.item);
        return change("Write part", [&](juce::ValueTree item) { return release(item, link.player); });
    }
    if (picture().linked == 0) return juce::Result::fail("No linked part to write.");
    return change("Write to tracks", [&](juce::ValueTree item)
    {
        for (const auto& player : item) if (auto result = release(item, player); result.failed()) return result;
        return juce::Result::ok();
    });
}
int Orchestra::editedParts()
{
    int count = 0;
    for (const auto& player : current())
        if (auto* part = session.findPart(findPart(player[writtenID])); part != nullptr && contentStamp(*part) != player[stampID].toString()) ++count;
    return count;
}
juce::Result Orchestra::linkAgain(bool keepEdited)
{
    return change("Link again", [&](juce::ValueTree item)
    {
        auto& history = session.edit->getUndoManager();
        for (auto player : item)
        {
            if (number(player, rolesID) == 0 || findPart(player[linkedID]).isValid()) continue;
            juce::ValueTree track;
            for (auto* candidate : channelTracks(*session.edit)) if (idOf(candidate->state) == player[trackID].toString()) track = candidate->state;
            if (!track.isValid() || session.trackFrozen(track)) continue;
            const auto written = findPart(player[writtenID]);
            if (auto* part = session.findPart(written); part != nullptr && keepEdited && contentStamp(*part) != player[stampID].toString()) continue;
            const auto part = addPart(sourceOf(item), track);
            if (!part.isValid()) return juce::Result::fail("Could not create the part.");
            removePart(written);
            for (const auto& id : { writtenID, stampID }) player.removeProperty(id, &history);
            player.setProperty(linkedID, part[te::IDs::id], &history);
        }
        return juce::Result::ok();
    });
}
juce::Result Orchestra::remove()
{
    return change("Remove orchestration", [&](juce::ValueTree item)
    {
        auto& history = session.edit->getUndoManager();
        const auto source = sourceOf(item);
        for (const auto& player : item) removePart(findPart(player[linkedID]));
        for (const auto& note : session.notes(source)) juce::ValueTree(note.identity).removeProperty(noteRoleID, &history);
        if (auto* part = session.findAnyPart(source); part != nullptr && playersWithVoices(item) > 0) part->setMuted(on(item, wasMutedID, false));
        item.getParent().removeChild(item, &history);
        return juce::Result::ok();
    });
}
}
