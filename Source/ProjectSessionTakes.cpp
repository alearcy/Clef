#include "ProjectSession.h"

// D66 MIDI takes: record modes, comp edits and what Stop does with a Replace or New take recording.
// Message thread only. The model lives in MidiTakes.h; Tracktion keeps the clips and the history.
namespace composer
{
namespace te = tracktion;

namespace
{
double contentStart(const te::MidiClip& clip) { return clip.getContentStartBeat().inBeats(); }
std::pair<double, double> beatRange(const te::MidiClip& clip)
{
    const auto range = clip.edit.tempoSequence.toBeats(clip.getPosition().time);
    return { range.getStart().inBeats(), range.getEnd().inBeats() };
}
std::vector<te::MidiClip*> midiParts(te::AudioTrack& track)
{
    std::vector<te::MidiClip*> result;
    for (auto* item : track.getClips())
        if (auto* midi = dynamic_cast<te::MidiClip*>(item)) result.push_back(midi);
    std::sort(result.begin(), result.end(), [](auto* a, auto* b) { return beatRange(*a).first < beatRange(*b).first; });
    return result;
}
// Detached copies of a pass's events with their beat made absolute (project beats).
using Pass = std::vector<juce::ValueTree>;
Pass absoluteCopies(const juce::ValueTree& sequence, double origin)
{
    Pass result;
    for (const auto& e : sequence)
        if (takes::isEvent(e))
        {
            auto copy = e.createCopy();
            copy.setProperty(te::IDs::b, origin + takes::beatOf(e), nullptr);
            result.push_back(copy);
        }
    return result;
}
// The same events in a part's sequence beats.
std::vector<juce::ValueTree> local(const Pass& pass, double origin)
{
    std::vector<juce::ValueTree> result;
    for (const auto& e : pass)
    {
        auto copy = e.createCopy();
        copy.setProperty(te::IDs::b, takes::beatOf(e) - origin, nullptr);
        result.push_back(copy);
    }
    return result;
}
}

// ---- Record mode ---------------------------------------------------------------------------------
takes::Mode ProjectSession::recordMode() const
{
    return edit ? takes::parse(edit->state[takes::modeID].toString()).value_or(takes::Mode::merge) : takes::Mode::merge;
}
juce::Result ProjectSession::setRecordMode(takes::Mode mode)
{
    if (!edit) return juce::Result::fail("No document is open.");
    if (isRecording()) return juce::Result::fail("Stop recording before changing the record mode.");
    if (recordMode() == mode) return juce::Result::ok();
    edit->getUndoManager().beginNewTransaction("Record mode: " + takes::name(mode));
    edit->state.setProperty(takes::modeID, takes::toString(mode), &edit->getUndoManager());
    modified = true;
    return juce::Result::ok();
}
std::optional<takes::Mode> ProjectSession::trackRecordMode(const juce::ValueTree& identity) const
{
    auto* track = resolveTrack(identity);
    return track ? takes::parse(track->state[takes::modeID].toString()) : std::nullopt;
}
juce::Result ProjectSession::setTrackRecordMode(const juce::ValueTree& identity, std::optional<takes::Mode> mode)
{
    auto* track = resolveTrack(identity);
    if (!track) return juce::Result::fail("Track no longer exists.");
    // D76: audio tracks follow the record modes too.
    if (!trackKind::isMidi(track->state) && !trackKind::isAudio(track->state)) return juce::Result::fail("Only MIDI and audio tracks record.");
    if (isRecording()) return juce::Result::fail("Stop recording before changing the record mode.");
    if (trackRecordMode(identity) == mode) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction(track->getName() + " record mode: " + (mode ? takes::name(*mode) : juce::String("Global")));
    if (mode) track->state.setProperty(takes::modeID, takes::toString(*mode), &history);
    else track->state.removeProperty(takes::modeID, &history);
    modified = true;
    return juce::Result::ok();
}
takes::Mode ProjectSession::effectiveRecordMode(const juce::ValueTree& track) const
{
    return trackRecordMode(track).value_or(recordMode());
}

// ---- Queries -------------------------------------------------------------------------------------
int ProjectSession::partTakeCount(const juce::ValueTree& part) const
{
    if (auto* host = findAudioHost(part)) return static_cast<int>(audioTakes::read(host->state).takes.size()); // D76
    auto* midi = findPart(part);
    return midi ? takes::count(midi->state) : 0;
}
int ProjectSession::trackTakeCount(const juce::ValueTree& identity) const
{
    int most = 0;
    if (auto* track = resolveTrack(identity))
    {
        for (auto* midi : midiParts(*track)) most = std::max(most, takes::count(midi->state));
        for (auto* host : audioHosts(*track)) most = std::max(most, static_cast<int>(audioTakes::read(host->state).takes.size()));
    }
    return most;
}
bool ProjectSession::takeLanesShown(const juce::ValueTree& identity) const
{
    auto* track = resolveTrack(identity);
    return track && static_cast<bool>(track->state[takes::lanesID]) && trackTakeCount(identity) >= 2;
}
void ProjectSession::setTakeLanesShown(const juce::ValueTree& identity, bool shown)
{
    auto* track = resolveTrack(identity);
    if (!track || static_cast<bool>(track->state[takes::lanesID]) == shown) return;
    // View state: saved with the document, never an undo step.
    track->state.setProperty(takes::lanesID, shown, nullptr);
    modified = true;
}
std::vector<ProjectSession::TakeNote> ProjectSession::takeNotes(const juce::ValueTree& part, int take) const
{
    std::vector<TakeNote> result;
    auto* midi = findPart(part);
    if (!midi) return result;
    const double origin = contentStart(*midi);
    for (const auto& e : takes::eventsOf(*midi, take))
        if (e.tree.hasType(te::IDs::NOTE))
            result.push_back({ origin + takes::beatOf(e.tree), static_cast<double>(e.tree[te::IDs::l]),
                               static_cast<int>(e.tree[te::IDs::p]), e.playing });
    return result;
}
std::vector<std::pair<double, double>> ProjectSession::takeRanges(const juce::ValueTree& part, int take) const
{
    if (auto* host = findAudioHost(part))
    {
        // D76: content seconds to project beats.
        const auto position = host->getPosition();
        const double origin = contentOrigin(*host), from = position.getOffset().inSeconds();
        const auto solo = soloTake(host->getTrack()->state);
        auto comp = audioTakes::read(host->state).comp;
        if (solo) comp = { { audioTakes::origin, *solo } };
        std::vector<std::pair<double, double>> result;
        for (const auto& [a, b] : audioTakes::ranges(comp, take, from, from + position.getLength().inSeconds()))
            result.emplace_back(edit->tempoSequence.toBeats(te::TimePosition::fromSeconds(origin + a)).inBeats(),
                                edit->tempoSequence.toBeats(te::TimePosition::fromSeconds(origin + b)).inBeats());
        return result;
    }
    auto* midi = findPart(part);
    if (!midi) return {};
    const double origin = contentStart(*midi);
    const auto [from, to] = beatRange(*midi);
    auto result = takes::ranges(takes::comp(midi->state), take, from - origin, to - origin);
    for (auto& range : result) { range.first += origin; range.second += origin; }
    return result;
}
std::vector<juce::ValueTree> ProjectSession::partsWithTake(const juce::ValueTree& identity, int take) const
{
    std::vector<juce::ValueTree> result;
    if (auto* track = resolveTrack(identity))
    {
        for (auto* midi : midiParts(*track))
            if (takes::count(midi->state) > take) result.push_back(midi->state);
        for (auto* host : audioHosts(*track))
            if (static_cast<int>(audioTakes::read(host->state).takes.size()) > take) result.push_back(host->state);
    }
    return result;
}

// ---- Comp edits ----------------------------------------------------------------------------------
juce::Result ProjectSession::compTake(const juce::ValueTree& identity, int take, double from, double to)
{
    auto* track = resolveTrack(identity);
    if (!track) return juce::Result::fail("Track no longer exists.");
    if (isRecording()) return juce::Result::fail("Stop recording before comping.");
    if (!(to > from)) return juce::Result::ok();
    std::vector<te::MidiClip*> targets;
    for (auto* midi : midiParts(*track))
        if (const auto [start, end] = beatRange(*midi); takes::count(midi->state) > take && end > from && start < to) targets.push_back(midi);
    // D76: the audio parts of the track comp in the same step.
    if (targets.empty()) return compAudioTake(*track, take, from, to, false);
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Comp take");
    (void) compAudioTake(*track, take, from, to, true);
    for (auto* midi : targets)
    {
        const double origin = contentStart(*midi);
        const auto [start, end] = beatRange(*midi);
        takes::recomp(*midi, takes::with(takes::comp(midi->state), std::max(from, start) - origin, std::min(to, end) - origin, take), &history);
    }
    modified = true;
    return juce::Result::ok();
}
std::vector<double> ProjectSession::compBoundaries(const juce::ValueTree& identity) const
{
    std::vector<double> result;
    if (auto* host = findAudioHost(identity))
    {
        for (const auto& cut : compCrossfades(identity)) result.push_back(cut.beat); // D76
        return result;
    }
    auto* midi = findPart(identity);
    if (!midi || takes::count(midi->state) < 2) return result;
    const double origin = contentStart(*midi);
    const auto [start, end] = beatRange(*midi);
    for (const auto& section : takes::comp(midi->state))
        if (const double beat = origin + section.start; beat > start + takes::epsilon && beat < end - takes::epsilon) result.push_back(beat);
    return result;
}
juce::Result ProjectSession::moveCompBoundary(const juce::ValueTree& identity, double from, double to)
{
    if (auto* host = findAudioHost(identity))
    {
        // D76: the cut moves with its crossfade; the group follows.
        if (isRecording()) return juce::Result::fail("Stop recording before comping.");
        const double origin = contentOrigin(*host);
        const auto position = host->getPosition();
        const double start = position.getOffset().inSeconds(), end = start + position.getLength().inSeconds();
        const double a = secondsAtBeat(from) - origin, b = secondsAtBeat(to) - origin;
        auto state = audioTakes::read(host->state);
        auto& next = state.comp;
        for (size_t i = 1; i < next.size(); ++i)
        {
            if (std::abs(next[i].start - a) > 1.0e-6) continue;
            const double low = std::max(start, next[i - 1].start), high = std::min(end, i + 1 < next.size() ? next[i + 1].start : end);
            if (!(b > low + 1.0e-9 && b < high - 1.0e-9)) return juce::Result::fail("A comp cut stays between its neighbours.");
            if (std::abs(b - a) <= 1.0e-9) return juce::Result::ok();
            endTakeSolos();
            next[i].start = b;
            auto& history = edit->getUndoManager();
            history.beginNewTransaction("Move comp cut");
            writeHost(*host, state, history);
            reconcileAudioTakes(&history);
            modified = true;
            return juce::Result::ok();
        }
        return juce::Result::fail("No comp cut there.");
    }
    auto* midi = findPart(identity);
    if (!midi) return juce::Result::fail("Part no longer exists.");
    if (isRecording()) return juce::Result::fail("Stop recording before comping.");
    const double origin = contentStart(*midi);
    const auto [start, end] = beatRange(*midi);
    auto next = takes::comp(midi->state);
    for (size_t i = 1; i < next.size(); ++i)
    {
        if (std::abs(origin + next[i].start - from) > 1.0e-6) continue;
        const double low = std::max(start, origin + next[i - 1].start), high = std::min(end, i + 1 < next.size() ? origin + next[i + 1].start : end);
        if (!(to > low + takes::epsilon && to < high - takes::epsilon)) return juce::Result::fail("A comp cut stays between its neighbours.");
        if (std::abs(to - from) <= takes::epsilon) return juce::Result::ok();
        next[i].start = to - origin;
        edit->getUndoManager().beginNewTransaction("Move comp cut");
        takes::recomp(*midi, next, &edit->getUndoManager());
        modified = true;
        return juce::Result::ok();
    }
    return juce::Result::fail("No comp cut there.");
}
juce::Result ProjectSession::useWholeTake(const std::vector<juce::ValueTree>& parts, int take)
{
    if (isRecording()) return juce::Result::fail("Stop recording before comping.");
    auto& history = edit->getUndoManager();
    bool begun = false;
    for (const auto& identity : parts)
        if (auto* midi = findPart(identity); midi && takes::count(midi->state) > take)
        {
            if (!begun) history.beginNewTransaction("Use whole take");
            begun = true;
            takes::recomp(*midi, { { takes::origin, take } }, &history);
        }
    for (const auto& identity : parts)
        if (auto* host = findAudioHost(identity))
            if (auto state = audioTakes::read(host->state); static_cast<int>(state.takes.size()) > take)
            {
                if (!begun) { endTakeSolos(); history.beginNewTransaction("Use whole take"); }
                begun = true;
                state.comp = { { audioTakes::origin, take } };
                writeHost(*host, state, history);
            }
    if (begun) reconcileAudioTakes(&history);
    if (!begun) return juce::Result::fail("No part holds Take " + juce::String(take + 1) + ".");
    modified = true;
    return juce::Result::ok();
}
juce::Result ProjectSession::deleteTake(const std::vector<juce::ValueTree>& parts, int take)
{
    if (isRecording()) return juce::Result::fail("Stop recording before deleting a take.");
    auto& history = edit->getUndoManager();
    // A track whose every part holding the take loses it drops that lane's name and height with it.
    std::vector<std::pair<te::AudioTrack*, bool>> tracks;
    for (const auto& identity : parts)
        if (auto* midi = findPart(identity))
            if (auto* track = dynamic_cast<te::AudioTrack*>(midi->getTrack());
                track && std::none_of(tracks.begin(), tracks.end(), [track](const auto& t) { return t.first == track; }))
            {
                const auto holders = partsWithTake(track->state, take);
                tracks.emplace_back(track, std::all_of(holders.begin(), holders.end(), [&parts](const auto& holder)
                    { return std::find(parts.begin(), parts.end(), holder) != parts.end(); }));
            }
    bool begun = false;
    for (const auto& identity : parts)
        if (auto* midi = findPart(identity); midi && takes::count(midi->state) > take)
        {
            if (!begun) history.beginNewTransaction("Delete take");
            begun = true;
            takes::remove(*midi, take, &history);
        }
    // D76: an audio part's take (and its group's); one take left flattens it into ordinary parts.
    std::vector<te::WaveAudioClip*> hosts;
    for (const auto& identity : parts)
        if (auto* host = findAudioHost(identity))
            for (auto* member : groupOf(*host))
                if (std::find(hosts.begin(), hosts.end(), member) == hosts.end()) hosts.push_back(member);
    for (auto* host : hosts)
        if (auto state = audioTakes::read(host->state); static_cast<int>(state.takes.size()) > take)
        {
            if (!begun) { endTakeSolos(); history.beginNewTransaction("Delete take"); }
            begun = true;
            state = audioTakes::without(state, take);
            writeHost(*host, state, history, false);
            if (state.takes.size() < 2) (void) flattenAudioHost(*host, history);
        }
    if (begun) reconcileAudioTakes(&history);
    if (!begun) return juce::Result::fail("No part holds Take " + juce::String(take + 1) + ".");
    for (const auto& [track, whole] : tracks) shiftTakeLanes(*track, whole ? take : -1, history);
    modified = true;
    return juce::Result::ok();
}
juce::Result ProjectSession::newTake(const std::vector<juce::ValueTree>& parts)
{
    if (isRecording()) return juce::Result::fail("Stop recording before adding a take.");
    auto& history = edit->getUndoManager();
    bool begun = false;
    for (const auto& identity : parts)
        if (auto* midi = findPart(identity))
        {
            if (!begun) history.beginNewTransaction("New take");
            begun = true;
            // An empty take plays across the whole part; what played before stays as the earlier takes.
            const double origin = contentStart(*midi);
            const auto [from, to] = beatRange(*midi);
            takes::addTake(*midi, {}, from - origin, to - origin, &history);
            if (auto* track = midi->getTrack()) track->state.setProperty(takes::lanesID, true, nullptr);
        }
    if (!begun) return juce::Result::fail("Select a MIDI part to add a take to.");
    modified = true;
    return juce::Result::ok();
}
juce::Result ProjectSession::flattenComp(const std::vector<juce::ValueTree>& parts)
{
    if (isRecording()) return juce::Result::fail("Stop recording before flattening.");
    auto& history = edit->getUndoManager();
    bool begun = false;
    for (const auto& identity : parts)
        if (auto* midi = findPart(identity); midi && takes::count(midi->state) > 0)
        {
            if (!begun) history.beginNewTransaction("Flatten comp");
            begun = true;
            takes::flatten(*midi, &history);
            if (auto* track = dynamic_cast<te::AudioTrack*>(midi->getTrack())) shiftTakeLanes(*track, -1, history);
        }
    // D76: an audio part's comp (and its group's) becomes ordinary parts with D70 crossfades.
    std::vector<te::WaveAudioClip*> hosts;
    for (const auto& identity : parts)
        if (auto* host = findAudioHost(identity))
            for (auto* member : groupOf(*host))
                if (std::find(hosts.begin(), hosts.end(), member) == hosts.end()) hosts.push_back(member);
    for (auto* host : hosts)
    {
        if (!begun) { endTakeSolos(); history.beginNewTransaction("Flatten comp"); }
        begun = true;
        auto* track = dynamic_cast<te::AudioTrack*>(host->getTrack());
        (void) flattenAudioHost(*host, history);
        if (track) shiftTakeLanes(*track, -1, history);
    }
    if (!begun) return juce::Result::fail("No selected part has takes.");
    modified = true;
    return juce::Result::ok();
}
juce::Result ProjectSession::takeToNewTrack(const std::vector<juce::ValueTree>& parts, int take)
{
    if (isRecording()) return juce::Result::fail("Stop recording before copying a take.");
    std::vector<te::MidiClip*> sources;
    for (const auto& identity : parts)
        if (auto* midi = findPart(identity); midi && takes::count(midi->state) > take) sources.push_back(midi);
    if (sources.empty()) return audioTakeToNewTrack(parts, take);
    auto* owner = dynamic_cast<te::AudioTrack*>(sources.front()->getTrack());
    if (!owner) return juce::Result::fail("Track no longer exists.");
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Take to new track");
    auto* track = insertChannel(owner->getName() + " " + takeLaneName(owner->state, take), TrackRole::hybrid);
    if (!track) { history.undoCurrentTransactionOnly(); return juce::Result::fail("Unable to create the track."); }
    // Below its owner, in the owner's folder (Quick track creation adds a plain hybrid track).
    edit->moveTrack(track, te::TrackInsertPoint(*owner, false));
    if (const auto folder = owner->state[trackFolder::trackProperty].toString(); folder.isNotEmpty())
        track->state.setProperty(trackFolder::trackProperty, folder, &history);
    reconcileRouting();
    for (auto* source : sources)
    {
        auto copy = te::insertMIDIClip(*track, source->getName(), source->getPosition().time);
        if (!copy) continue;
        const double shift = contentStart(*source) - contentStart(*copy);
        auto sequence = copy->getSequence().state;
        for (const auto& e : takes::eventsOf(*source, take))
        {
            auto event = e.tree.createCopy();
            event.setProperty(te::IDs::b, takes::beatOf(e.tree) + shift, nullptr);
            sequence.appendChild(event, &history);
        }
    }
    setActiveTrack(track->state);
    modified = true;
    return juce::Result::ok();
}

// ---- Take lanes: names and heights ---------------------------------------------------------------
namespace
{
juce::ValueTree laneState(const juce::ValueTree& track, int take)
{
    const auto list = track.getChildWithName(takes::laneListID);
    return take >= 0 && take < list.getNumChildren() ? list.getChild(take) : juce::ValueTree();
}
// The lane's state, creating the list and the lanes before it (in the same undo step).
juce::ValueTree ensureLane(juce::ValueTree track, int take, juce::UndoManager& history)
{
    auto list = track.getChildWithName(takes::laneListID);
    if (!list.isValid()) { list = juce::ValueTree(takes::laneListID); track.appendChild(list, &history); }
    while (list.getNumChildren() <= take) list.appendChild(juce::ValueTree(takes::laneID), &history);
    return list.getChild(take);
}
}
juce::String ProjectSession::takeLaneName(const juce::ValueTree& identity, int take) const
{
    auto* track = resolveTrack(identity);
    const auto name = track ? laneState(track->state, take)[takes::laneNameID].toString() : juce::String();
    return name.isNotEmpty() ? name : "Take " + juce::String(take + 1);
}
juce::Result ProjectSession::renameTakeLane(const juce::ValueTree& identity, int take, const juce::String& requested)
{
    auto* track = resolveTrack(identity);
    if (!track) return juce::Result::fail("Track no longer exists.");
    if (take < 0 || take >= trackTakeCount(identity)) return juce::Result::fail("This track has no Take " + juce::String(take + 1) + ".");
    auto name = requested.trim();
    if (name == "Take " + juce::String(take + 1)) name.clear();
    if (laneState(track->state, take)[takes::laneNameID].toString() == name) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Rename take");
    auto lane = ensureLane(track->state, take, history);
    if (name.isEmpty()) lane.removeProperty(takes::laneNameID, &history);
    else lane.setProperty(takes::laneNameID, name, &history);
    modified = true;
    return juce::Result::ok();
}
int ProjectSession::takeLaneHeight(const juce::ValueTree& identity, int take) const
{
    auto* track = resolveTrack(identity);
    const auto value = track ? laneState(track->state, take)[takes::laneHeightID] : juce::var();
    // XML restores the attribute as a string; anything unreadable or out of range is the default.
    const int height = value.isVoid() ? 0 : value.toString().getIntValue();
    return height >= trackHeight::minimum && height <= trackHeight::maximum ? height : takeLaneDefaultHeight;
}
juce::Result ProjectSession::setTakeLaneHeight(const juce::ValueTree& identity, int take, int height)
{
    auto* track = resolveTrack(identity);
    if (!track) return juce::Result::fail("Track no longer exists.");
    if (take < 0 || take >= trackTakeCount(identity)) return juce::Result::fail("This track has no Take " + juce::String(take + 1) + ".");
    if (height < trackHeight::minimum || height > trackHeight::maximum) return juce::Result::fail("Take lane height is outside the supported range.");
    if (takeLaneHeight(identity, take) == height) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Resize take lane");
    auto lane = ensureLane(track->state, take, history);
    if (height == takeLaneDefaultHeight) lane.removeProperty(takes::laneHeightID, &history);
    else lane.setProperty(takes::laneHeightID, height, &history);
    modified = true;
    return juce::Result::ok();
}
void ProjectSession::shiftTakeLanes(te::AudioTrack& track, int removed, juce::UndoManager& history)
{
    auto list = track.state.getChildWithName(takes::laneListID);
    if (!list.isValid()) return;
    if (trackTakeCount(track.state) < 2) { track.state.removeChild(list, &history); return; }
    if (removed >= 0 && removed < list.getNumChildren()) list.removeChild(removed, &history);
}

// ---- Editing a take ------------------------------------------------------------------------------
juce::Result ProjectSession::editTake(const juce::ValueTree& identity, int take)
{
    if (isAudioTakePart(identity)) return juce::Result::fail("Audio takes are edited on their take lanes."); // D76
    auto* midi = findPart(identity);
    if (!midi) return juce::Result::fail("Part no longer exists.");
    if (take < 0 || take >= takes::count(midi->state)) return juce::Result::fail("This part has no Take " + juce::String(take + 1) + ".");
    selectPart(identity);
    takeInEditor = EditedTake { identity, take };
    return juce::Result::ok();
}
te::MidiClip* ProjectSession::editedTakePart() const
{
    if (!takeInEditor || !clip || clip->state != takeInEditor->part || takes::count(clip->state) <= takeInEditor->take) return nullptr;
    return clip.get();
}
std::optional<int> ProjectSession::editedTake() const
{
    return editedTakePart() ? std::optional<int>(takeInEditor->take) : std::nullopt;
}
bool ProjectSession::notePlays(const juce::ValueTree& note) const { return !note.getParent().hasType(takes::takeID); }

ProjectSession::TakeFocus::TakeFocus(ProjectSession& owner, juce::UndoManager& undo, te::MidiClip* target)
    : session(owner), history(undo)
{
    if (target == nullptr || target != session.editedTakePart()) return;
    part = target;
    history.beginNewTransaction("Edit take");
    saved = takes::comp(part->state);
    start = session.partStartInBeats(*part);
    takes::recomp(*part, { { takes::origin, session.takeInEditor->take } }, &history);
    baseline = history.getNumActionsInCurrentTransaction();
}
void ProjectSession::TakeFocus::begin(const juce::String& name)
{
    if (part) history.setCurrentTransactionName(name);
    else history.beginNewTransaction(name);
}
ProjectSession::TakeFocus::~TakeFocus()
{
    if (!part) return;
    if (history.getNumActionsInCurrentTransaction() <= baseline) { history.undoCurrentTransactionOnly(); return; }
    // D37 growth moved the content right by the part's leftward growth; the comp's boundaries follow it.
    const double shift = start - session.partStartInBeats(*part);
    auto restored = saved;
    for (auto& section : restored)
        if (section.start > takes::origin + 1.0) section.start += shift;
    takes::recomp(*part, restored, &history);
}

// ---- Recording -----------------------------------------------------------------------------------
void ProjectSession::restoreTakeInput()
{
    if (!takeInput) return;
    takeInput->mergeRecordings = takeInputMerge;
    takeInput->replaceExistingClips = takeInputReplace;
    takeInput.reset();
}

void ProjectSession::unmuteTakeParts()
{
    for (const auto& state : takeMuted)
        if (auto* midi = findPart(state)) midi->state.setProperty(te::IDs::mute, false, nullptr);
    takeMuted.clear();
}

// The part grows to hold [from, to) project beats, its notes, takes and directions keeping their place.
void ProjectSession::coverRange(te::MidiClip& part, double from, double to)
{
    const auto [start, end] = beatRange(part);
    const double newStart = std::min(start, std::max(0.0, from)), newEnd = std::max(end, to);
    if (newStart >= start - 1.0e-9 && newEnd <= end + 1.0e-9) return;
    applyNoteDrivenPartGrowth(part, newStart, newEnd - newStart, start - newStart, edit->getUndoManager());
}

// One part from several on a track (sorted by start): each keeps its takes by index and its comp over its own
// range; the later parts' directions move into the first.
te::MidiClip* ProjectSession::joinParts(std::vector<te::MidiClip*> parts)
{
    if (parts.empty()) return nullptr;
    auto* target = parts.front();
    auto* history = &edit->getUndoManager();
    for (size_t i = 1; i < parts.size(); ++i)
    {
        auto* other = parts[i];
        const auto [otherStart, otherEnd] = beatRange(*other);
        coverRange(*target, otherStart, otherEnd);
        const double targetOrigin = contentStart(*target), otherOrigin = contentStart(*other);
        const double delta = otherOrigin - targetOrigin;
        const double from = otherStart - otherOrigin, to = otherEnd - otherOrigin;
        const int takesNeeded = std::max({ 1, takes::count(target->state), takes::count(other->state) });
        takes::ensureRoot(*target, history);
        while (takes::count(target->state) < takesNeeded) takes::root(target->state).appendChild(juce::ValueTree(takes::takeID), history);
        const auto otherComp = takes::comp(other->state);
        auto next = takes::comp(target->state);
        for (size_t s = 0; s < otherComp.size(); ++s)
        {
            const double a = std::max(from, otherComp[s].start), b = std::min(to, s + 1 < otherComp.size() ? otherComp[s + 1].start : to);
            if (b > a) next = takes::with(next, a + delta, b + delta, otherComp[s].take);
        }
        const auto park = [&](const juce::ValueTree& e, int take)
        {
            const double beat = takes::beatOf(e);
            if (beat < from - takes::epsilon || beat >= to - takes::epsilon) return;
            auto copy = e.createCopy();
            copy.setProperty(te::IDs::b, beat + delta, nullptr);
            takes::park(target->state, take).appendChild(copy, history);
        };
        for (const auto& e : other->getSequence().state)
            if (takes::isEvent(e)) park(e, takes::at(otherComp, takes::beatOf(e)));
        for (int take = 0; take < takes::count(other->state); ++take)
            for (const auto& e : takes::park(other->state, take)) park(e, take);
        // Where the parts overlap the comp now plays the other part's take: what the target played there is copied into
        // it, so both still sound. The original stays in its own take.
        std::vector<juce::ValueTree> covered;
        const auto current = takes::comp(target->state);
        for (const auto& e : target->getSequence().state)
            if (takes::isEvent(e) && takes::at(next, takes::beatOf(e)) != takes::at(current, takes::beatOf(e))) covered.push_back(e.createCopy());
        takes::recomp(*target, next, history);
        for (const auto& e : covered) target->getSequence().state.appendChild(e, history);
        if (const auto moved = directions::describe(*other).changes; !moved.empty())
        {
            auto combined = directions::describe(*target).changes;
            for (const auto& d : directions::shifted(moved, delta, false, 0, 0)) combined.push_back(d);
            std::sort(combined.begin(), combined.end(), [](const auto& a, const auto& b) { return a.beat < b.beat; });
            directions::write(target->state, combined, history);
        }
        if (const auto moved = dynamics::read(other->state); !moved.empty()) // D86
        {
            auto combined = dynamics::read(target->state);
            for (auto mark : moved) { mark.beat += delta; combined.push_back(mark); }
            dynamics::write(target->state, combined, history);
        }
        mergeRegionAutomation(*other, *target, delta, from, to, *history); // D79: region curves join too
        other->removeFromParent();
    }
    if (takes::count(target->state) == 1) takes::flatten(*target, history);
    return target;
}

// Stop of a Replace or New take recording: Tracktion recorded into new parts (one take per loop pass);
// their passes go where the mode says, inside the take's own undo step.
void ProjectSession::applyRecordMode(te::AudioTrack& track, takes::Mode mode, const std::vector<juce::ValueTree>& clipsBefore,
                                     std::optional<locator::Range> punch)
{
    auto& history = edit->getUndoManager();
    std::vector<Pass> passes;
    double from = std::numeric_limits<double>::max(), to = std::numeric_limits<double>::lowest();
    for (auto* midi : midiParts(track))
    {
        if (std::find(clipsBefore.begin(), clipsBefore.end(), midi->state) != clipsBefore.end()) continue;
        const auto [start, end] = beatRange(*midi);
        from = std::min(from, start);
        to = std::max(to, end);
        for (int i = 0; i < std::max(1, midi->getNumTakes(false)); ++i)
            if (auto* list = midi->getTakeSequence(i)) passes.push_back(absoluteCopies(list->state, contentStart(*midi)));
        if (clip.get() == midi) clip = nullptr;
        midi->removeFromParent();
    }
    if (punch) { from = std::max(from, punch->start); to = std::min(to, punch->end); }
    if (!(to > from)) return;
    // Inside the range only (punch): notes by their attack, held over the end until it; controllers inside.
    for (auto& pass : passes)
    {
        Pass kept;
        for (auto& e : pass)
        {
            const double beat = takes::beatOf(e);
            if (beat < from - takes::epsilon || beat >= to - takes::epsilon) continue;
            if (e.hasType(te::IDs::NOTE) && beat + static_cast<double>(e[te::IDs::l]) > to)
                e.setProperty(te::IDs::l, to - beat, nullptr);
            kept.push_back(e);
        }
        pass = std::move(kept);
    }
    passes.erase(std::remove_if(passes.begin(), passes.end(), [](const Pass& p) { return p.empty(); }), passes.end());
    if (passes.empty()) return;
    const auto overlapping = [&]
    {
        std::vector<te::MidiClip*> result;
        for (auto* midi : midiParts(track))
            if (const auto [start, end] = beatRange(*midi); end > from + takes::epsilon && start < to - takes::epsilon) result.push_back(midi);
        return result;
    };
    const auto newPart = [&]() -> te::MidiClip*
    {
        auto made = te::insertMIDIClip(track, "Part " + juce::String(static_cast<int>(parts().size()) + 1),
            edit->tempoSequence.toTime(te::BeatRange { te::BeatPosition::fromBeats(from), te::BeatPosition::fromBeats(to) }));
        return made.get();
    };
    const auto append = [&](te::MidiClip& part, const Pass& pass)
    {
        auto sequence = part.getSequence().state;
        for (auto& e : local(pass, contentStart(part))) sequence.appendChild(e, &history);
    };
    if (mode == takes::Mode::replace)
    {
        // What the track held inside the range leaves it (from the takes the comp plays there); the last pass
        // then merges as a Merge recording does: into the first overlapping part, grown, else a new part.
        for (auto* midi : midiParts(track))
        {
            const double origin = contentStart(*midi);
            auto sequence = midi->getSequence().state;
            for (int i = sequence.getNumChildren(); --i >= 0;)
                if (const auto e = sequence.getChild(i); takes::isEvent(e))
                    if (const double beat = origin + takes::beatOf(e); beat >= from - takes::epsilon && beat < to - takes::epsilon)
                        sequence.removeChild(i, &history);
        }
        const auto found = overlapping();
        auto* target = found.empty() ? newPart() : found.front();
        if (!target) return;
        coverRange(*target, from, to);
        append(*target, passes.back());
        return;
    }
    // New take: the touched parts join, grow over the range and get one take per pass, the last one playing.
    auto found = overlapping();
    te::MidiClip* target = nullptr;
    size_t next = 0;
    if (found.empty())
    {
        target = newPart();
        if (!target) return;
        append(*target, passes.front());
        next = 1;
    }
    else
    {
        target = joinParts(found);
        coverRange(*target, from, to);
    }
    for (; next < passes.size(); ++next)
    {
        const double origin = contentStart(*target);
        takes::addTake(*target, local(passes[next], origin), from - origin, to - origin, &history);
    }
}
}
