#include "ProjectSession.h"
#include "ChordInput.h"
#include "ChordPlayback.h"
#include "VoiceLines.h"

// D06.1: the chord lane's model (chords and scale changes on the edit state, under the edit's undo
// manager), the chord heard on the MIDI inputs and armed chord recording. D06.2: writing chords
// into a track, the write settings, Play via and the audition. Message thread only, except
// ChordInput::handleIncomingMidiMessage, which runs on the MIDI thread.
namespace composer
{
namespace te = tracktion;

namespace
{
const juce::Identifier chordListId ("COMPOSERCHORDS"), chordItem ("CHORD"), scaleItem ("SCALE"),
    idProperty ("id"), startProperty ("start"), endProperty ("end"), rootProperty ("root"), qualityProperty ("quality"),
    extensionProperty ("extension"), majorSeventhProperty ("majorSeventh"), alterationsProperty ("alterations"),
    bassProperty ("bass"), keyProperty ("key"), modeProperty ("mode"), lockedProperty ("locked");

// Values come from a file: every field is clamped to what the model can hold.
chord::Chord readChord(const juce::ValueTree& item)
{
    chord::Chord c;
    c.root = chord::wrap(static_cast<int>(item[rootProperty]));
    c.quality = static_cast<chord::Quality>(std::clamp(static_cast<int>(item[qualityProperty]), 0, static_cast<int>(chord::Quality::power)));
    c.extension = static_cast<chord::Extension>(std::clamp(static_cast<int>(item[extensionProperty]), 0, static_cast<int>(chord::Extension::sixNine)));
    c.majorSeventh = static_cast<bool>(item[majorSeventhProperty]);
    c.alterations = static_cast<int>(item[alterationsProperty]) & ((1 << chord::alterationCount) - 1);
    const int bass = item.hasProperty(bassProperty) ? static_cast<int>(item[bassProperty]) : -1;
    c.bass = bass < 0 ? -1 : chord::wrap(bass);
    if (c.bass == c.root) c.bass = -1;
    return c;
}

juce::ValueTree chordTree(const chord::Event& e)
{
    juce::ValueTree tree(chordItem, { { idProperty, e.id }, { startProperty, e.start }, { endProperty, e.end },
        { rootProperty, e.chord.root }, { qualityProperty, static_cast<int>(e.chord.quality) },
        { extensionProperty, static_cast<int>(e.chord.extension) }, { majorSeventhProperty, e.chord.majorSeventh },
        { alterationsProperty, e.chord.alterations }, { bassProperty, e.chord.bass } });
    // Written only when set, so a lane without locks reads exactly as D06.1 wrote it.
    if (e.lockInversion) tree.setProperty(lockedProperty, true, nullptr);
    return tree;
}

bool finite(double value) { return std::isfinite(value); }
}

void ProjectSession::syncChordInput()
{
    if (!chordInput) chordInput = std::make_unique<ChordInput>();
    std::vector<te::PhysicalMidiInputDevice*> available;
    for (const auto& device : engine->getDeviceManager().getMidiInDevices())
        if (auto* physical = dynamic_cast<te::PhysicalMidiInputDevice*>(device.get())) available.push_back(physical);
    // A vanished device must never be touched again: it is only forgotten.
    std::erase_if(chordInputDevices, [&](auto* device)
    { return std::find(available.begin(), available.end(), device) == available.end(); });
    for (auto* device : available)
        if (std::find(chordInputDevices.begin(), chordInputDevices.end(), device) == chordInputDevices.end())
        {
            device->addListener(chordInput.get());
            chordInputDevices.push_back(device);
        }
}

void ProjectSession::detachChordInput()
{
    if (!chordInput) return;
    for (const auto& device : engine->getDeviceManager().getMidiInDevices())
        if (auto* physical = dynamic_cast<te::PhysicalMidiInputDevice*>(device.get()))
            if (std::find(chordInputDevices.begin(), chordInputDevices.end(), physical) != chordInputDevices.end())
                physical->removeListener(chordInput.get());
    chordInputDevices.clear();
}

std::vector<int> ProjectSession::chordInputPitches() const
{
    std::vector<int> result;
    if (!chordInput) return result;
    for (int pitch = 0; pitch < 128; ++pitch)
        if (chordInput->held[(size_t) pitch].load(std::memory_order_relaxed) > 0
            || chordInput->sustained[(size_t) pitch].load(std::memory_order_relaxed))
            result.push_back(pitch);
    return result;
}

juce::ValueTree ProjectSession::chordList(bool create)
{
    if (!edit) return {};
    return create ? edit->state.getOrCreateChildWithName(chordListId, &edit->getUndoManager())
                  : edit->state.getChildWithName(chordListId);
}

std::vector<chord::Event> ProjectSession::chords() const
{
    std::vector<chord::Event> result;
    if (!edit) return result;
    for (const auto& item : edit->state.getChildWithName(chordListId))
    {
        if (!item.hasType(chordItem)) continue;
        chord::Event e { static_cast<int>(item[idProperty]), item[startProperty], item[endProperty], readChord(item),
                         static_cast<bool>(item[lockedProperty]) };
        if (e.id <= 0 || !finite(e.start) || !finite(e.end) || e.start < 0 || e.end <= e.start + chord::epsilon) continue;
        result.push_back(e);
    }
    return chord::sorted(result);
}

std::optional<chord::Event> ProjectSession::chordById(int id) const
{
    for (const auto& e : chords())
        if (e.id == id) return e;
    return {};
}

std::vector<chord::ScaleEvent> ProjectSession::scaleChanges() const
{
    std::vector<chord::ScaleEvent> result;
    if (!edit) return result;
    for (const auto& item : edit->state.getChildWithName(chordListId))
    {
        if (!item.hasType(scaleItem)) continue;
        chord::ScaleEvent s { static_cast<int>(item[idProperty]), item[startProperty],
            { chord::wrap(static_cast<int>(item[keyProperty])),
              static_cast<chord::Mode>(std::clamp(static_cast<int>(item[modeProperty]), 0, chord::modeCount - 1)) } };
        if (s.id <= 0 || !finite(s.start) || s.start < 0) continue;
        result.push_back(s);
    }
    return chord::sorted(result);
}

chord::Scale ProjectSession::scaleAt(double beat) const { return chord::scaleAt(scaleChanges(), beat); }

namespace
{
std::vector<int> chordIds(const std::vector<chord::Event>& events)
{
    std::vector<int> ids;
    for (const auto& e : events) ids.push_back(e.id);
    return ids;
}
}

// Writes the whole lane in place of the stored chords, keeping the scale changes.
static void storeChords(juce::ValueTree list, const std::vector<chord::Event>& events, juce::UndoManager& undo)
{
    for (int i = list.getNumChildren(); --i >= 0;)
        if (list.getChild(i).hasType(chordItem)) list.removeChild(i, &undo);
    for (const auto& e : events) list.appendChild(chordTree(e), &undo);
}

static void storeScales(juce::ValueTree list, const std::vector<chord::ScaleEvent>& scales, juce::UndoManager& undo)
{
    for (int i = list.getNumChildren(); --i >= 0;)
        if (list.getChild(i).hasType(scaleItem)) list.removeChild(i, &undo);
    for (const auto& s : scales)
        list.appendChild(juce::ValueTree(scaleItem, { { idProperty, s.id }, { startProperty, s.start },
            { keyProperty, s.scale.key }, { modeProperty, static_cast<int>(s.scale.mode) } }), &undo);
}

// D113: chords and scale changes move with whole-project time. A chord that straddles inserted time is split around
// it, the second piece with a new id.
void ProjectSession::shiftChordTime(const range::TimeEdit& time)
{
    auto list = chordList(false);
    if (!list.isValid()) return;
    auto& undo = edit->getUndoManager();
    const auto existing = chords();
    int fresh = 1;
    for (const auto& e : existing) fresh = std::max(fresh, e.id + 1);
    std::vector<chord::Event> kept;
    for (const auto& event : existing)
    {
        bool first = true;
        for (const auto& [from, to] : range::pieces(event.start, event.end, time))
        {
            auto piece = event;
            piece.start = from;
            piece.end = to;
            if (!first) piece.id = fresh++;
            first = false;
            kept.push_back(piece);
        }
    }
    if (kept != existing) storeChords(list, kept, undo);
    const auto scales = scaleChanges();
    const auto moved = range::events(scales, &chord::ScaleEvent::start, time);
    if (moved != scales) storeScales(list, moved, undo);
}

// D113: Delete takes the chords out of [from, to); one that straddles it is cut around it, the later piece with a new id.
void ProjectSession::clearChordTime(double from, double to)
{
    auto list = chordList(false);
    if (!list.isValid()) return;
    const auto existing = chords();
    int fresh = 1;
    for (const auto& e : existing) fresh = std::max(fresh, e.id + 1);
    std::vector<chord::Event> kept;
    for (const auto& event : existing)
    {
        bool first = true;
        for (const auto& [start, end] : range::outside(event.start, event.end, from, to))
        {
            auto piece = event;
            piece.start = start;
            piece.end = end;
            if (!first) piece.id = fresh++;
            first = false;
            kept.push_back(piece);
        }
    }
    if (kept != existing) storeChords(list, kept, edit->getUndoManager());
}

// D113: a copy's chords and scale changes written into the time an insert opened at `at`. `scaleBefore` is the scale
// that was in force at `at`, which takes over again after the slot.
void ProjectSession::placeChordTime(const std::vector<chord::Event>& chordsCopied, const std::vector<chord::ScaleEvent>& scalesCopied,
                                    double at, double length, const chord::Scale& scaleBefore)
{
    auto& undo = edit->getUndoManager();
    auto list = chordList(true);
    const auto existing = chords();
    int fresh = 1;
    for (const auto& e : existing) fresh = std::max(fresh, e.id + 1);
    std::vector<chord::Event> placed;
    for (auto event : chordsCopied)
    {
        event.id = fresh++;
        event.start += at;
        event.end += at;
        placed.push_back(event);
    }
    if (!placed.empty()) storeChords(list, chord::place(existing, placed), undo);
    const auto current = scaleChanges();
    int freshScale = 1;
    for (const auto& s : current) freshScale = std::max(freshScale, s.id + 1);
    const auto result = range::slot<chord::ScaleEvent>(current, &chord::ScaleEvent::start, scalesCopied, { 0, at, scaleBefore }, at, length,
        [](const chord::ScaleEvent& a, const chord::ScaleEvent& b) { return a.scale == b.scale; },
        [&](chord::ScaleEvent& e) { e.id = freshScale++; });
    if (result != current) storeScales(list, result, undo);
}

juce::Result ProjectSession::addChord(double start, double end, const chord::Chord& value, int* createdId)
{
    if (!edit) return juce::Result::fail("No composition is open.");
    if (!finite(start) || !finite(end) || start < 0 || end <= start + chord::epsilon)
        return juce::Result::fail("A chord needs a length.");
    const auto existing = chords();
    chord::Event e { chord::firstFreeId(chordIds(existing)), start, end, value };
    edit->getUndoManager().beginNewTransaction("Add chord");
    storeChords(chordList(true), chord::place(existing, { e }), edit->getUndoManager());
    if (createdId) *createdId = e.id;
    modified = true;
    refreshChordPlayback();
    return juce::Result::ok();
}

juce::Result ProjectSession::updateChords(const std::vector<chord::Event>& changed, const juce::String& undoName)
{
    if (!edit) return juce::Result::fail("No composition is open.");
    if (changed.empty()) return juce::Result::ok();
    for (const auto& e : changed)
        if (e.id <= 0 || !finite(e.start) || !finite(e.end) || e.start < 0 || e.end <= e.start + chord::epsilon)
            return juce::Result::fail("A chord needs a length.");
    edit->getUndoManager().beginNewTransaction(undoName);
    storeChords(chordList(true), chord::place(chords(), changed), edit->getUndoManager());
    modified = true;
    refreshChordPlayback();
    return juce::Result::ok();
}

juce::Result ProjectSession::removeChords(const std::vector<int>& ids)
{
    if (!edit) return juce::Result::fail("No composition is open.");
    auto remaining = chords();
    const auto before = remaining.size();
    std::erase_if(remaining, [&ids](const chord::Event& e) { return std::find(ids.begin(), ids.end(), e.id) != ids.end(); });
    if (remaining.size() == before) return juce::Result::fail("Select a chord first.");
    edit->getUndoManager().beginNewTransaction(ids.size() == 1 ? "Delete chord" : "Delete chords");
    storeChords(chordList(true), remaining, edit->getUndoManager());
    modified = true;
    refreshChordPlayback();
    return juce::Result::ok();
}

juce::Result ProjectSession::addScaleChange(double start, const chord::Scale& scale, int* createdId)
{
    if (!edit) return juce::Result::fail("No composition is open.");
    if (!finite(start) || start < 0) return juce::Result::fail("A scale change needs a position.");
    const auto existing = scaleChanges();
    for (auto s : existing)
        if (std::abs(s.start - start) < chord::epsilon)
        {
            s.scale = scale;
            if (createdId) *createdId = s.id;
            return updateScaleChange(s);
        }
    std::vector<int> used;
    for (const auto& s : existing) used.push_back(s.id);
    const int id = chord::firstFreeId(used);
    auto& undo = edit->getUndoManager();
    undo.beginNewTransaction("Add scale change");
    chordList(true).appendChild(juce::ValueTree(scaleItem, { { idProperty, id }, { startProperty, start },
        { keyProperty, scale.key }, { modeProperty, static_cast<int>(scale.mode) } }), &undo);
    if (createdId) *createdId = id;
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::updateScaleChange(const chord::ScaleEvent& changed)
{
    if (!edit) return juce::Result::fail("No composition is open.");
    if (!finite(changed.start) || changed.start < 0) return juce::Result::fail("A scale change needs a position.");
    auto list = chordList(false);
    for (auto item : list)
        if (item.hasType(scaleItem) && static_cast<int>(item[idProperty]) != changed.id
            && std::abs(static_cast<double>(item[startProperty]) - changed.start) < chord::epsilon)
            return juce::Result::fail("Another scale change already starts there.");
    for (auto item : list)
        if (item.hasType(scaleItem) && static_cast<int>(item[idProperty]) == changed.id)
        {
            auto& undo = edit->getUndoManager();
            undo.beginNewTransaction("Change scale");
            item.setProperty(startProperty, changed.start, &undo);
            item.setProperty(keyProperty, chord::wrap(changed.scale.key), &undo);
            item.setProperty(modeProperty, static_cast<int>(changed.scale.mode), &undo);
            modified = true;
            return juce::Result::ok();
        }
    return juce::Result::fail("That scale change no longer exists.");
}

juce::Result ProjectSession::removeScaleChanges(const std::vector<int>& ids)
{
    if (!edit) return juce::Result::fail("No composition is open.");
    auto list = chordList(false);
    auto& undo = edit->getUndoManager();
    bool any = false;
    for (int i = list.getNumChildren(); --i >= 0;)
        if (const auto item = list.getChild(i); item.hasType(scaleItem)
            && std::find(ids.begin(), ids.end(), static_cast<int>(item[idProperty])) != ids.end())
        {
            if (!any) undo.beginNewTransaction("Delete scale change");
            any = true;
            list.removeChild(i, &undo);
        }
    if (!any) return juce::Result::fail("Select a scale change first.");
    modified = true;
    return juce::Result::ok();
}

void ProjectSession::setChordLaneArmed(bool armed)
{
    // Disarming mid-take keeps what was heard: Stop still commits it.
    chordLaneView.armed = armed;
    if (armed) chordLaneView.shown = true;
    if (!armed && chordTakeOnly) stop();
}

std::optional<std::vector<chord::Event>> ProjectSession::recordingChordLane() const
{
    if (!chordTake || !edit) return {};
    auto heard = chordTakeEvents;
    auto current = chordTake->events;
    const auto now = std::max(0.0, snapToGrid(chordTakeLastBeat, viewZoom().arrangementPixelsPerBeat));
    if (chordTake->current && !current.empty()) current.back().end = std::max(current.back().end, now);
    heard.insert(heard.end(), current.begin(), current.end());
    auto lane = chords();
    for (auto e : heard)
    {
        if (e.end <= e.start + chord::epsilon) continue;
        e.id = chord::firstFreeId(chordIds(lane));
        lane = chord::place(lane, { e });
    }
    return lane;
}

void ProjectSession::setChordEditorListening(bool listening)
{
    if (listening == chordEditorListening) return;
    chordEditorListening = listening;
    updateMidiInputs();
}

juce::ValueTree ProjectSession::chordListeningTrack() const
{
    if (!edit || !(chordEditorListening || chordTake)) return {};
    if (const auto via = chordPlayVia(); via.isValid()) return via;
    const auto selected = selectedTrackIdentity();
    auto* track = resolveTrack(selected);
    return track && trackKind::isMidi(track->state) ? track->state : juce::ValueTree();
}

void ProjectSession::beginChordTake()
{
    chordTake.emplace();
    chordTakeEvents.clear();
    // A looped take starts at the loop start, as Tracktion picks it; the count-in before it is not heard.
    chordTakeStart = loopEnabled ? loopRangeInBeats().startBeats : positionInBeats();
    chordTakeLastBeat = chordTakeStart;
    updateMidiInputs(); // the listening track monitors for the take
}

void ProjectSession::updateChordRecording()
{
    if (!chordTake || !edit) return;
    // A chord-only take whose transport stopped by itself (device loss) still commits what it heard.
    if (chordTakeOnly && !edit->getTransport().isPlaying()) { stop(); return; }
    if (!isRecording()) return;
    const double beat = positionInBeats();
    // Nothing before the take's start is heard: the count-in (a looped take starts at the loop start,
    // so a pass that wraps never goes below it).
    if (beat < chordTakeStart - 1.0e-3) return;
    const auto snap = [this](double b) { return std::max(0.0, snapToGrid(b, viewZoom().arrangementPixelsPerBeat)); };
    // A loop pass starts again: the pass heard so far ends at the loop end.
    if (beat < chordTakeLastBeat - 1.0e-3)
    {
        const auto heard = chordTake->finish(snap(loopEnabled ? loopRangeInBeats().endBeats : chordTakeLastBeat));
        chordTakeEvents.insert(chordTakeEvents.end(), heard.begin(), heard.end());
        chordTake.emplace();
    }
    chordTakeLastBeat = beat;
    chordTake->hear(snap(beat), playedChord());
}

void ProjectSession::commitChordTake(bool insideTakeTransaction)
{
    if (!chordTake || !edit) { chordTake.reset(); return; }
    const double end = std::max(0.0, snapToGrid(chordTakeLastBeat, viewZoom().arrangementPixelsPerBeat));
    auto heard = std::exchange(chordTakeEvents, {});
    const auto last = chordTake->finish(end);
    heard.insert(heard.end(), last.begin(), last.end());
    chordTake.reset();
    updateMidiInputs();
    if (heard.empty()) return;
    // Later passes win where loop passes overlap: they are placed last.
    auto lane = chords();
    for (auto e : heard)
    {
        if (e.end <= e.start + chord::epsilon) continue;
        e.id = chord::firstFreeId(chordIds(lane));
        lane = chord::place(lane, { e });
    }
    if (!insideTakeTransaction) edit->getUndoManager().beginNewTransaction("Record chords");
    storeChords(chordList(true), lane, edit->getUndoManager());
    modified = true;
    refreshChordPlayback();
}
// ---- D06.2: from chords to notes ------------------------------------------------------------------

namespace
{
const char* const writeProperties[] { "composerChordInversion", "composerChordSpread", "composerChordTopNote",
    "composerChordVoiceLeading", "composerChordSeparateBass", "composerChordBassOctave", "composerChordDoubleRoot",
    "composerChordRhythm", "composerChordFeel", "composerChordGate", "composerChordVelocity", "composerChordTrackPerVoice" };
const juce::Identifier playViaProperty ("composerChordPlayVia");

// The notes of a part whose project start lies inside [from, to).
std::vector<te::MidiNote*> notesStartingIn(te::MidiClip& part, double partStart, double from, double to)
{
    std::vector<te::MidiNote*> found;
    for (auto* note : part.getSequence().getNotes())
        if (note != nullptr && chord::startsInside(partStart + note->getStartBeat().inBeats(), from, to)) found.push_back(note);
    return found;
}
}

// View state of the document, like the lane's: read with the defaults for a document without it,
// every value clamped.
void ProjectSession::readChordWriteState()
{
    const chord::WriteSettings d;
    const auto& state = edit->state;
    const auto number = [&state](const char* name, int fallback) { return static_cast<int>(state.getProperty(name, fallback)); };
    const auto flag = [&state](const char* name, bool fallback) { return static_cast<bool>(state.getProperty(name, fallback)); };
    chord::WriteSettings s;
    s.inversion = number(writeProperties[0], d.inversion);
    s.spread = static_cast<chord::Spread>(std::clamp(number(writeProperties[1], 0), 0, chord::spreadCount - 1));
    s.topNote = number(writeProperties[2], d.topNote);
    s.voiceLeading = flag(writeProperties[3], d.voiceLeading);
    s.separateBass = flag(writeProperties[4], d.separateBass);
    s.bassOctave = number(writeProperties[5], d.bassOctave);
    s.doubleRoot = flag(writeProperties[6], d.doubleRoot);
    s.rhythm = static_cast<chord::RhythmValue>(std::clamp(number(writeProperties[7], 0), 0, chord::rhythmValueCount - 1));
    s.feel = static_cast<chord::Feel>(std::clamp(number(writeProperties[8], 0), 0, chord::feelCount - 1));
    s.gate = number(writeProperties[9], d.gate);
    s.velocity = number(writeProperties[10], d.velocity);
    s.trackPerVoice = flag(writeProperties[11], d.trackPerVoice);
    chordWrite = chord::clamped(s);
    chordPlayViaID = te::EditItemID::fromVar(state[playViaProperty]);
}

void ProjectSession::writeChordWriteState(juce::ValueTree state)
{
    const auto& s = chordWrite;
    const juce::var values[] { s.inversion, static_cast<int>(s.spread), s.topNote, s.voiceLeading, s.separateBass, s.bassOctave,
                               s.doubleRoot, static_cast<int>(s.rhythm), static_cast<int>(s.feel), s.gate, s.velocity, s.trackPerVoice };
    for (size_t i = 0; i < std::size(values); ++i) state.setProperty(writeProperties[i], values[i], nullptr);
    // A target that no longer exists is saved as None.
    if (auto* target = chordPlayViaTrack()) state.setProperty(playViaProperty, target->itemID.toVar(), nullptr);
    else state.removeProperty(playViaProperty, nullptr);
}

void ProjectSession::setChordWriteSettings(const chord::WriteSettings& settings)
{
    const auto value = chord::clamped(settings);
    if (value == chordWrite) return;
    chordWrite = value;
    modified = true;
    refreshChordPlayback();
}

te::AudioTrack* ProjectSession::chordPlayViaTrack() const
{
    if (!edit || !chordPlayViaID.isValid()) return nullptr;
    for (auto* track : channelTracks(*edit))
        if (track->itemID == chordPlayViaID) return trackKind::isMidi(track->state) ? track : nullptr;
    return nullptr;
}

juce::ValueTree ProjectSession::chordPlayVia() const
{
    auto* target = chordPlayViaTrack();
    return target ? target->state : juce::ValueTree();
}

juce::Result ProjectSession::setChordPlayVia(const juce::ValueTree& track)
{
    if (!edit) return juce::Result::fail("No composition is open.");
    te::EditItemID id;
    if (track.isValid())
    {
        te::AudioTrack* target = nullptr;
        for (auto* candidate : channelTracks(*edit))
            if (candidate->state == track) target = candidate;
        if (!target || !trackKind::isMidi(target->state))
            return juce::Result::fail("Chords play through a MIDI track.");
        id = target->itemID;
    }
    if (id == chordPlayViaID) return juce::Result::ok();
    stopChordAudition();
    chordPlayViaID = id;
    modified = true;
    refreshChordPlayback();
    return juce::Result::ok();
}

// Voices the lane with the write settings and hands the notes to the target track's node; every
// other track gets nothing. The audio thread only ever reads the published snapshot.
void ProjectSession::refreshChordPlayback()
{
    if (!isFront()) return; // D111
    auto& registry = chordPlayback::Registry::instance();
    if (!edit) { registry.clear(); return; }
    auto* target = chordPlayViaTrack();
    std::shared_ptr<const chordPlayback::Snapshot> snapshot;
    if (target)
        if (const auto notes = chord::render(chords(), chordWrite); !notes.empty()) snapshot = chordPlayback::build(notes);
    for (auto* track : channelTracks(*edit))
        registry.publish(track->itemID.getRawID(), track == target ? snapshot : nullptr);
    registry.sweep();
    // D78: the same moments (a document, a play start, undo and redo) republish the transposition.
    refreshTransposition();
}

void ProjectSession::auditionChord(const chord::Chord& value)
{
    stopChordAudition();
    if (!edit || isPlaying()) return;
    auto* target = chordPlayViaTrack();
    if (!target) return;
    // The graph has to exist before a live note can travel through it, as for the keybed audition.
    auto& transport = edit->getTransport();
    if (transport.getCurrentPlaybackContext() == nullptr)
    {
        if (initialisePlayback().failed()) return;
        allocatePlayback();
    }
    const auto voiced = chord::voiceProgression({ { 0, 0.0, 1.0, value } }, chordWrite);
    if (voiced.empty()) return;
    for (const auto pitch : voiced.front().all)
    {
        target->injectLiveMidiMessage(juce::MidiMessage::noteOn(1, pitch, static_cast<juce::uint8>(chordWrite.velocity)), auditionSource);
        chordAuditioned.push_back(pitch);
    }
    chordAuditionTrack = target->state;
}

void ProjectSession::stopChordAudition()
{
    if (chordAuditioned.empty()) return;
    const auto pitches = std::exchange(chordAuditioned, {});
    const auto state = std::exchange(chordAuditionTrack, {});
    if (!edit) return;
    for (auto* track : channelTracks(*edit))
        if (track->state == state)
            for (const auto pitch : pitches) track->injectLiveMidiMessage(juce::MidiMessage::noteOff(1, pitch), auditionSource);
}

ProjectSession::ChordWriteTarget ProjectSession::chordWriteTarget(const juce::ValueTree& trackState, double from, double to,
                                                                 const juce::ValueTree& part) const
{
    ChordWriteTarget target;
    if (!edit) return target;
    for (auto* track : channelTracks(*edit))
    {
        if (track->state != trackState) continue;
        te::MidiClip* chosen = nullptr;
        double chosenStart = 0;
        for (auto* item : track->getClips())
        {
            auto* midi = dynamic_cast<te::MidiClip*>(item);
            if (!midi) continue;
            const auto start = partStartInBeats(*midi);
            const auto end = edit->tempoSequence.toBeats(midi->getPosition().time.getEnd()).inBeats();
            target.notes += static_cast<int>(notesStartingIn(*midi, start, from, to).size());
            const bool given = part.isValid() && midi->state == part;
            const bool touches = !part.isValid() && start < to - chord::epsilon && end > from + chord::epsilon;
            if (given || (touches && (!chosen || start < chosenStart)))
            {
                chosen = midi;
                chosenStart = start;
                target.extends = start > from + chord::epsilon || end < to - chord::epsilon;
            }
        }
        if (chosen) { target.part = chosen->state; target.partName = chosen->getName(); }
    }
    return target;
}

juce::Result ProjectSession::writeChords(const juce::ValueTree& trackState, const std::vector<chord::Event>& events,
                                         chord::Conflict conflict, const juce::ValueTree& part)
{
    if (!edit) return juce::Result::fail("No composition is open.");
    te::AudioTrack* track = nullptr;
    for (auto* candidate : channelTracks(*edit))
        if (trackState.isValid() && candidate->state == trackState) track = candidate;
    if (!track || !trackKind::isMidi(track->state))
        return juce::Result::fail("Select a MIDI track to write the chords to.");
    const auto ordered = chord::sorted(events);
    const auto notes = chord::render(ordered, chordWrite);
    if (notes.empty()) return juce::Result::fail("Select the chords to write first.");
    const auto [from, to] = chord::span(ordered);
    if (!std::isfinite(from) || !std::isfinite(to) || from < 0 || !beatIsReachable(to))
        return juce::Result::fail("The chords lie outside the project range.");
    const auto planned = chordWriteTarget(trackState, from, to, part);
    auto* target = planned.part.isValid() ? findPart(planned.part) : nullptr;
    if (part.isValid() && !target) return juce::Result::fail("Part no longer exists.");
    if (auto locked = target ? partLocked(target->state) : juce::Result::ok(); locked.failed()) return locked; // D154
    auto& history = edit->getUndoManager();
    std::optional<PartGrowth> growth;
    if (target)
    {
        const auto start = partStartInBeats(*target);
        // The part grows to cover the written range, on either side; its notes keep their place.
        growth = planPartGrowth(*target, from - start, to - start);
        if (!growth) return juce::Result::fail("Notes cannot start before the project start.");
        if (growth->grow)
        {
            auto p = directions::describe(*target);
            p.start = growth->start; p.end = growth->start + growth->length;
            p.changes = directions::shifted(p.changes, growth->shift, false, 0, 0);
            if (auto result = directions::preflight(*edit, { p }); result.failed()) return result;
        }
    }
    // A take in the editor takes the write like any note edit (D66).
    TakeFocus focus(*this, history, target);
    focus.begin("Write chords to track");
    if (conflict == chord::Conflict::replace)
        for (auto* item : track->getClips())
            if (auto* midi = dynamic_cast<te::MidiClip*>(item))
                for (auto* note : notesStartingIn(*midi, partStartInBeats(*midi), from, to))
                    midi->getSequence().removeNote(*note, &history);
    if (!target)
    {
        auto added = te::insertMIDIClip(*track, "Chords",
            edit->tempoSequence.toTime(te::BeatRange { te::BeatPosition::fromBeats(from), te::BeatPosition::fromBeats(to) }));
        if (!added) return juce::Result::fail("Could not create the part.");
        target = added.get();
        clip = added;
        setActiveTrack(track->state);
    }
    else if (growth->grow)
        applyNoteDrivenPartGrowth(*target, growth->start, growth->length, growth->shift, history);
    const auto origin = partStartInBeats(*target);
    auto& sequence = target->getSequence();
    for (const auto& note : notes)
        sequence.addNote(note.pitch, te::BeatPosition::fromBeats(note.start - origin), te::BeatDuration::fromBeats(note.length),
                         note.velocity, 0, &history);
    modified = true;
    return juce::Result::ok();
}
}

// ---- D06.3: the chord track from notes and the build-gesture setting -------------------------------

namespace composer
{
std::vector<chord::HeldNote> ProjectSession::heldNotesOfParts(const std::vector<juce::ValueTree>& selected) const
{
    std::vector<chord::HeldNote> result;
    for (const auto& identity : selected)
    {
        auto* part = findPart(identity);
        if (!part) continue;
        const auto start = partStartInBeats(*part);
        for (const auto& note : notes(identity))
            result.push_back({ start + note.value.start, start + note.value.start + note.value.duration, note.value.pitch });
    }
    return result;
}

std::vector<chord::Event> ProjectSession::chordsFromNotes(const std::vector<chord::HeldNote>& held, double pixelsPerBeat) const
{
    if (held.empty()) return {};
    double from = held.front().start, to = held.front().end;
    for (const auto& n : held) { from = std::min(from, n.start); to = std::max(to, n.end); }
    // Cells start on the grid line at or before the first note, so a chord lands on the grid.
    from = std::max(0.0, std::min(from, snapToGrid(from, pixelsPerBeat, grid::Rounding::down)));
    std::vector<double> boundaries { from };
    for (const auto line : gridLines(from, to, pixelsPerBeat))
        if (line > boundaries.back() + chord::epsilon && line < to - chord::epsilon) boundaries.push_back(line);
    boundaries.push_back(to);
    return chord::analyse(held, boundaries); // ids are given by replaceChords
}

juce::Result ProjectSession::replaceChords(double from, double to, std::vector<chord::Event> events, const juce::String& undoName)
{
    if (!edit) return juce::Result::fail("No composition is open.");
    if (!finite(from) || !finite(to) || from < 0 || to <= from + chord::epsilon) return juce::Result::fail("Select notes or parts with chords in them.");
    if (events.empty()) return juce::Result::fail("No chord was recognised in the selection.");
    // The range is cleared first: a chord reaching into it is cut back, one inside it is removed.
    auto lane = chord::place(chords(), { { -1, from, to, {} } });
    std::erase_if(lane, [](const chord::Event& e) { return e.id == -1; });
    auto used = chordIds(lane);
    for (auto& e : events)
    {
        if (!finite(e.start) || !finite(e.end) || e.start < 0 || e.end <= e.start + chord::epsilon)
            return juce::Result::fail("A chord needs a length.");
        e.id = chord::firstFreeId(used);
        used.push_back(e.id);
    }
    edit->getUndoManager().beginNewTransaction(undoName);
    storeChords(chordList(true), chord::place(lane, events), edit->getUndoManager());
    modified = true;
    refreshChordPlayback();
    return juce::Result::ok();
}

bool ProjectSession::chordGesturesUseCommand() const
{
    return engine->getPropertyStorage().getPropertiesFile().getBoolValue("chordGesturesUseCommand", false);
}

void ProjectSession::setChordGesturesUseCommand(bool useCommand)
{
    auto& properties = engine->getPropertyStorage().getPropertiesFile();
    properties.setValue("chordGesturesUseCommand", useCommand);
    properties.saveIfNeeded();
}
}

// ---- D68: split a chord into one track per note -----------------------------------------------------

namespace composer
{
// D154: the voices of the notes found, by Follow lines; notes that start within 25 ms at their tempo are one chord.
static chord::VoiceSplit followedVoices(const te::Edit& edit, const auto& found)
{
    std::vector<chord::HeldNote> held;
    for (const auto& n : found) held.push_back(n.held);
    if (held.empty()) return {};
    const auto first = std::min_element(held.begin(), held.end(), [](const auto& a, const auto& b) { return a.start < b.start; });
    const auto& tempo = edit.tempoSequence;
    return voice::followLines(held, voice::chordSeconds * tempo.getBeatsPerSecondAt(tempo.toTime(te::BeatPosition::fromBeats(first->start))));
}

juce::Result ProjectSession::voiceNotes(const std::vector<juce::ValueTree>& notes, std::vector<VoiceNote>& result) const
{
    result.clear();
    if (!edit) return juce::Result::fail("No composition is open.");
    if (isRecording()) return juce::Result::fail("Stop recording before splitting notes into tracks.");
    const te::Track* owner = nullptr;
    for (const auto& note : notes)
    {
        if (!note.isValid() || !note.hasType(te::IDs::NOTE)) continue;
        auto* part = findPart(partOfNote(note));
        if (!part) continue;
        if (owner && part->getTrack() != owner) return juce::Result::fail("Select notes of one track to split.");
        owner = part->getTrack();
        const double start = part->getContentStartBeat().inBeats() + static_cast<double>(note[te::IDs::b]);
        result.push_back({ note, part, { start, start + static_cast<double>(note[te::IDs::l]), static_cast<int>(note[te::IDs::p]) } });
    }
    if (result.empty()) return juce::Result::fail("Select notes or MIDI parts to split into tracks.");
    return juce::Result::ok();
}

juce::Result ProjectSession::voicesToSplit(const std::vector<juce::ValueTree>& notes, int& voices) const
{
    voices = 0;
    std::vector<VoiceNote> found;
    if (auto result = voiceNotes(notes, found); result.failed()) return result;
    voices = followedVoices(*edit, found).voices;
    if (voices < 2) return juce::Result::fail("Nothing to split: the notes are one voice.");
    return juce::Result::ok();
}

te::AudioTrack* ProjectSession::insertVoiceTrack(const juce::String& name, te::AudioTrack* after, te::AudioTrack* folderOf)
{
    auto* track = insertChannel(name, TrackRole::hybrid);
    if (!track) return nullptr;
    if (after) edit->moveTrack(track, te::TrackInsertPoint(*after, false));
    if (folderOf)
        if (const auto folder = folderOf->state[trackFolder::trackProperty].toString(); folder.isNotEmpty())
            track->state.setProperty(trackFolder::trackProperty, folder, &edit->getUndoManager());
    return track;
}

juce::Result ProjectSession::splitIntoVoiceTracks(const std::vector<juce::ValueTree>& notes, bool keepOriginals)
{
    int voices = 0;
    if (auto result = voicesToSplit(notes, voices); result.failed()) return result;
    std::vector<VoiceNote> found;
    voiceNotes(notes, found);
    const auto split = followedVoices(*edit, found);
    auto* owner = dynamic_cast<te::AudioTrack*>(found.front().part->getTrack());
    if (!owner) return juce::Result::fail("Track no longer exists.");
    // The source parts in timeline order, each once.
    std::vector<te::MidiClip*> parts;
    for (const auto& n : found)
        if (std::find(parts.begin(), parts.end(), n.part) == parts.end()) parts.push_back(n.part);
    std::sort(parts.begin(), parts.end(), [](te::MidiClip* a, te::MidiClip* b) { return a->getPosition().getStart() < b->getPosition().getStart(); });
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Split chord into tracks");
    auto* after = owner;
    for (int voice = 0; voice < split.voices; ++voice)
    {
        auto* track = insertVoiceTrack(owner->getName() + " Voice " + juce::String(voice + 1), after, owner);
        if (!track) { history.undoCurrentTransactionOnly(); return juce::Result::fail("Unable to create the track."); }
        after = track;
        for (auto* source : parts)
        {
            auto copy = te::insertMIDIClip(*track, source->getName(), source->getPosition().time);
            if (!copy) { history.undoCurrentTransactionOnly(); return juce::Result::fail("Could not create the part."); }
            const double origin = copy->getContentStartBeat().inBeats();
            auto sequence = copy->getSequence().state;
            for (size_t i = 0; i < found.size(); ++i)
            {
                if (found[i].part != source || split.voiceOf[i] != voice) continue;
                // The note keeps its per-note data; only its place in the new part changes.
                auto event = found[i].note.createCopy();
                event.setProperty(te::IDs::b, found[i].held.start - origin, nullptr);
                sequence.appendChild(event, &history);
            }
        }
    }
    if (!keepOriginals)
        for (auto& n : found)
            if (auto parent = n.note.getParent(); parent.isValid()) parent.removeChild(n.note, &history);
    reconcileRouting();
    modified = true;
    return juce::Result::ok();
}

int ProjectSession::chordVoiceCount(const std::vector<chord::Event>& events) const
{
    std::vector<chord::HeldNote> held;
    for (const auto& n : chord::render(chord::sorted(events), chordWrite)) held.push_back({ n.start, n.start + n.length, n.pitch });
    return chord::splitVoices(held).voices;
}

juce::Result ProjectSession::writeChordsToVoiceTracks(const juce::ValueTree& below, const std::vector<chord::Event>& events)
{
    if (!edit) return juce::Result::fail("No composition is open.");
    if (isRecording()) return juce::Result::fail("Stop recording before writing chords.");
    const auto ordered = chord::sorted(events);
    const auto notes = chord::render(ordered, chordWrite);
    if (notes.empty()) return juce::Result::fail("Select the chords to write first.");
    const auto [from, to] = chord::span(ordered);
    if (!std::isfinite(from) || !std::isfinite(to) || from < 0 || !beatIsReachable(to))
        return juce::Result::fail("The chords lie outside the project range.");
    std::vector<chord::HeldNote> held;
    for (const auto& n : notes) held.push_back({ n.start, n.start + n.length, n.pitch });
    const auto split = chord::splitVoices(held);
    te::AudioTrack* owner = nullptr;
    for (auto* candidate : channelTracks(*edit))
        if (below.isValid() && candidate->state == below) owner = candidate;
    const auto base = owner ? owner->getName() : juce::String("Chords");
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Write chords to tracks");
    auto* after = owner;
    te::AudioTrack* first = nullptr;
    const auto range = edit->tempoSequence.toTime(te::BeatRange { te::BeatPosition::fromBeats(from), te::BeatPosition::fromBeats(to) });
    for (int voice = 0; voice < split.voices; ++voice)
    {
        auto* track = insertVoiceTrack(base + " Voice " + juce::String(voice + 1), after, owner);
        if (!track) { history.undoCurrentTransactionOnly(); return juce::Result::fail("Unable to create the track."); }
        after = track;
        if (!first) first = track;
        auto part = te::insertMIDIClip(*track, "Chords", range);
        if (!part) { history.undoCurrentTransactionOnly(); return juce::Result::fail("Could not create the part."); }
        const double origin = part->getContentStartBeat().inBeats();
        auto& sequence = part->getSequence();
        for (size_t i = 0; i < notes.size(); ++i)
            if (split.voiceOf[i] == voice)
                sequence.addNote(notes[i].pitch, te::BeatPosition::fromBeats(notes[i].start - origin),
                                 te::BeatDuration::fromBeats(notes[i].length), notes[i].velocity, 0, &history);
    }
    reconcileRouting();
    if (first) setActiveTrack(first->state);
    modified = true;
    return juce::Result::ok();
}
}

// ---- D69: scale-constrained pitch quantisation ------------------------------------------------------

namespace composer
{
juce::Result ProjectSession::quantisePitchToScale(const std::vector<juce::ValueTree>& notes, int& moved, chord::ScaleDirection direction)
{
    MidiFunctionRequest request;
    request.function = MidiFunction::scaleQuantize;
    request.scaleDirection = direction;
    request.notes = notes;
    return runMidiFunction(request, moved);
}

int ProjectSession::notesOutsideScale(const std::vector<juce::ValueTree>& notes) const
{
    int outside = 0;
    for (const auto& state : notes)
    {
        if (!state.isValid() || !state.hasType(te::IDs::NOTE)) continue;
        auto* part = findPart(partOfNote(state));
        if (!part) continue;
        if (auto* note = part->getSequence().getNoteFor(state))
            if (!chord::inScale(scaleAt(part->getContentStartBeat().inBeats() + note->getStartBeat().inBeats()), note->getNoteNumber()))
                ++outside;
    }
    return outside;
}
}
