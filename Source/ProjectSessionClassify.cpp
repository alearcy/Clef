// D132: Classify Articulations: generated directions from how each part's notes are played, through the track's
// Articulation Split (added and loaded with a library when the track has none), all in one undo step. Write
// Dynamics: the Dynamics lane as velocity, CC1 or CC11, per articulation.
#include "ProjectSession.h"
#include "ProjectSessionHelpers.h"
#include "ArticulationClassifier.h"
#include "DynamicsWriting.h"

namespace composer
{
namespace
{
const directions::Target* splitOf(const std::vector<directions::Target>& targets, const juce::ValueTree& track)
{
    const auto found = std::find_if(targets.begin(), targets.end(), [&](const auto& t) { return t.track == track && !t.rows.empty(); });
    return found != targets.end() ? &*found : nullptr;
}

std::optional<articulationmap::Map> libraryOf(const ProjectSession& session, const std::vector<directions::Target>& targets, te::MidiClip& part)
{
    if (const auto* target = splitOf(targets, part.getTrack()->state))
        if (const auto link = session.articulationLibraryLink(target->rack, target->node); link && link->embedded) return link->embedded;
    return std::nullopt;
}

bool hasController(te::MidiClip& part, int type)
{
    for (auto* event : part.getSequence().getControllerEvents()) if (event->getType() == type) return true;
    return false;
}

const juce::Identifier dynamicsWrittenID { "composerDynamicsWritten" };

// What Write Dynamics leaves in a part: the notes' velocities and the CC1, CC7 and CC11 points, as one fingerprint.
juce::String dynamicsFingerprint(te::MidiClip& part)
{
    juce::MemoryOutputStream out;
    for (auto* note : part.getSequence().getNotes())
        out << note->getStartBeat().inBeats() << ':' << note->getNoteNumber() << ':' << note->getVelocity() << ';';
    for (auto* event : part.getSequence().getControllerEvents())
        if (event->getType() == 1 || event->getType() == 7 || event->getType() == 11)
            out << event->getType() << '@' << event->getBeatPosition().inBeats() << '=' << event->getControllerValue() << ';';
    return juce::String::toHexString(static_cast<juce::int64>(juce::DefaultHashFunctions::generateHash(out.toString(), std::numeric_limits<int>::max())));
}
}

ProjectSession::ClassifyPlan ProjectSession::classifyPlan(const std::vector<juce::ValueTree>& parts) const
{
    ClassifyPlan plan;
    if (!edit) return plan;
    const auto targets = directions::targets(*edit);
    for (const auto& identity : parts)
    {
        auto* part = findPart(identity);
        if (part == nullptr) continue;
        ++plan.midiParts;
        const auto track = part->getTrack()->state;
        if (splitOf(targets, track) == nullptr
            && std::find(plan.needSplit.begin(), plan.needSplit.end(), track) == plan.needSplit.end())
            plan.needSplit.push_back(track);
        const auto changes = directions::describe(*part).changes;
        if (std::any_of(changes.begin(), changes.end(), [](const auto& d) { return !d.generated; })) ++plan.handMadeParts;
    }
    return plan;
}

juce::Result ProjectSession::classifyArticulations(const std::vector<juce::ValueTree>& parts, const articulationmap::Map* library,
                                                   std::array<int, articulationmap::articulationCount>* counts)
{
    if (!edit) return juce::Result::fail("No composition is open.");
    if (isRecording()) return juce::Result::fail("Stop recording before classifying articulations.");
    const auto plan = classifyPlan(parts);
    if (plan.midiParts == 0) return juce::Result::fail("Select MIDI parts first.");
    if (!plan.needSplit.empty() && library == nullptr) return juce::Result::fail("Choose a library for the tracks without an Articulation Split.");
    stop();
    auto& undo = edit->getUndoManager();
    undo.beginNewTransaction("Classify Articulations");
    transactionHeld = true;
    const auto fail = [&](const juce::Result& result)
    {
        transactionHeld = false;
        undo.undoCurrentTransactionOnly();
        return result;
    };
    for (const auto& track : plan.needSplit)
        if (auto result = addArticulationSplit(track, *library); result.failed()) return fail(result);
    std::array<int, articulationmap::articulationCount> found {};
    for (const auto& identity : parts)
    {
        auto* part = findPart(identity);
        if (part == nullptr) continue;
        const auto proposal = directions::describe(*part);
        const auto targets = directions::targets(*edit);
        const auto* target = splitOf(targets, proposal.track);
        if (target == nullptr) return fail(juce::Result::fail("No Articulation Split on this track."));
        if (target->links.empty()) return fail(juce::Result::fail("No row of the Articulation Split is linked to an articulation."));
        const auto base = directions::origin(proposal, edit->tempoSequence);
        const auto from = proposal.loopLength > 0 ? proposal.loopStart : std::max(0.0, proposal.start - base);
        const auto end = proposal.loopLength > 0 ? proposal.loopStart + proposal.loopLength : proposal.end - base;
        const auto lead = proposal.start - base;
        std::vector<classifier::Note> played;
        for (const auto& note : notes(identity))
        {
            const auto beat = note.value.start + lead;
            if (beat >= from - directions::epsilon && beat < end - directions::epsilon)
                played.push_back({ beat, note.value.duration, note.value.pitch });
        }
        std::vector<juce::String> removed;
        for (const auto& d : proposal.changes)
            if (directions::resolve(d, *target)) removed.push_back(d.id);
        std::vector<directions::Direction> changes;
        for (const auto& change : classifier::classify(played))
        {
            const juce::String name = articulationmap::nameOf(change.articulation);
            const auto row = target->links.count(name) ? target->links.at(name)
                : target->links.count("sustain") ? target->links.at("sustain") : target->initialRow;
            directions::Direction direction { {}, change.beat, target->rack, target->node, row };
            direction.abstract = name;
            direction.generated = true;
            changes.push_back(std::move(direction));
            found[static_cast<size_t>(change.articulation)] += change.notes;
        }
        if (changes.empty() && removed.empty()) continue;
        if (auto result = editArticulationDirections(identity, std::move(changes), removed); result.failed()) return fail(result);
    }
    transactionHeld = false;
    undo.beginNewTransaction();
    modified = true;
    if (counts) *counts = found;
    return juce::Result::ok();
}

int ProjectSession::dynamicsEditedParts(const std::vector<juce::ValueTree>& parts) const
{
    int edited = 0;
    const auto targets = edit ? directions::targets(*edit) : std::vector<directions::Target> {};
    for (const auto& identity : parts)
        if (auto* part = findPart(identity))
        {
            const auto written = part->state[dynamicsWrittenID].toString();
            if (written.isNotEmpty() ? written != dynamicsFingerprint(*part)
                                     : (hasController(*part, 7) && [&] { const auto library = libraryOf(*this, targets, *part); return library && dynamicsWrite::levelsDiffer(*library); }()))
                ++edited; // CC7 already in the part that Write Dynamics did not put there counts as the composer's
        }
    return edited;
}

juce::Result ProjectSession::writeDynamics(const std::vector<juce::ValueTree>& parts)
{
    using articulationmap::Dynamics;
    if (!edit) return juce::Result::fail("No composition is open.");
    if (isRecording()) return juce::Result::fail("Stop recording before writing dynamics.");
    std::vector<te::MidiClip*> clips;
    for (const auto& identity : parts)
        if (auto* part = findPart(identity)) clips.push_back(part);
    if (clips.empty()) return juce::Result::fail("Select MIDI parts first.");
    for (auto* part : clips)
        if (auto locked = partLocked(part->state); locked.failed()) return locked;
    stop();
    auto& undo = edit->getUndoManager();
    undo.beginNewTransaction("Write Dynamics");
    const auto targets = directions::targets(*edit);
    std::vector<std::pair<juce::ValueTree, int>> lanes;
    for (auto* part : clips)
    {
        // What drives each articulation: the track's library, else the defaults.
        const auto library = libraryOf(*this, targets, *part);
        const auto driverOf = [&](const juce::String& abstract)
        {
            const auto articulation = articulationmap::articulationFromName(abstract).value_or(articulationmap::Articulation::sustain);
            const auto* def = library ? library->find(articulation) : nullptr;
            return def != nullptr ? def->dynamics() : articulationmap::defaultDynamics(articulation);
        };
        const auto changes = directions::describe(*part).changes;
        const auto driverAt = [&](double beat)
        {
            juce::String abstract;
            for (const auto& d : changes) if (d.beat <= beat + directions::epsilon) abstract = d.abstract;
            return driverOf(abstract);
        };
        const auto marks = dynamics::read(part->state);
        std::set<Dynamics> drivers { driverAt(-1.0) };
        for (const auto& d : changes) drivers.insert(driverOf(d.abstract));
        for (auto* note : part->getSequence().getNotes())
        {
            const auto start = note->getStartBeat().inBeats();
            if (driverAt(start) != Dynamics::velocity) continue;
            note->setVelocity(juce::jlimit(1, 127, static_cast<int>(std::lround(dynamicsWrite::levelAt(marks, start)))), &undo);
        }
        // A controller follows the level over the whole part, so it never jumps when its articulation returns.
        auto& sequence = part->getSequence();
        for (const auto driver : drivers)
        {
            if (driver == Dynamics::velocity) continue;
            const int type = driver == Dynamics::cc1 ? 1 : 11;
            std::vector<te::MidiControllerEvent*> stale;
            for (auto* event : sequence.getControllerEvents()) if (event->getType() == type) stale.push_back(event);
            for (auto* event : stale) sequence.removeControllerEvent(*event, &undo);
            for (const auto& point : dynamicsWrite::curve(marks, clipBeats(*part)))
                sequence.addControllerEvent(te::BeatPosition::fromBeats(point.beat), type, controller::storedValue(type, point.value), &undo);
            lanes.emplace_back(part->state, type);
        }
        // D133: CC7 steps with the articulation in force, so each one sounds as loud as its dynamic says.
        if (library && dynamicsWrite::levelsDiffer(*library))
        {
            std::vector<te::MidiControllerEvent*> stale;
            for (auto* event : sequence.getControllerEvents()) if (event->getType() == 7) stale.push_back(event);
            for (auto* event : stale) sequence.removeControllerEvent(*event, &undo);
            const auto valueOf = [&](const juce::String& abstract)
            {
                return dynamicsWrite::levelValue(*library, articulationmap::articulationFromName(abstract).value_or(articulationmap::Articulation::sustain));
            };
            int last = -1;
            const auto put = [&](double beat, int value)
            {
                if (value == last) return;
                // A step, as the lane draws it: the old value holds up to a hair before the new one (like the dynamics curve).
                if (last >= 0 && beat > dynamicsWrite::stepEdge)
                    sequence.addControllerEvent(te::BeatPosition::fromBeats(beat - dynamicsWrite::stepEdge), 7, controller::storedValue(7, last), &undo);
                sequence.addControllerEvent(te::BeatPosition::fromBeats(beat), 7, controller::storedValue(7, value), &undo);
                last = value;
            };
            put(0.0, valueOf({}));
            for (const auto& d : changes) put(std::max(0.0, d.beat), valueOf(d.abstract));
            lanes.emplace_back(part->state, 7);
        }
        part->state.setProperty(dynamicsWrittenID, dynamicsFingerprint(*part), &undo);
    }
    undo.beginNewTransaction();
    modified = true;
    refreshMidiChase();
    for (const auto& [part, type] : lanes) addControllerLane(part, type); // view state, outside the history
    return juce::Result::ok();
}
}
