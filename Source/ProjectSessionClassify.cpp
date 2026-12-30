// D132: Classify Articulations: generated directions from how each part's notes are played, through the track's
// Articulation Split (added and loaded with a library when the track has none), all in one undo step. Write
// Dynamics: the Dynamics lane as velocity, CC1 or CC11, per articulation.
#include "ProjectSession.h"
#include "ProjectSessionHelpers.h"
#include "PartPerformance.h"

namespace composer
{
namespace performance
{
const directions::Target* splitOf(const std::vector<directions::Target>& targets, const juce::ValueTree& track)
{
    const auto found = std::find_if(targets.begin(), targets.end(), [&](const auto& t) { return t.track == track && !t.rows.empty(); });
    return found != targets.end() ? &*found : nullptr;
}
std::optional<articulationmap::Map> libraryOf(const ProjectSession& session, const directions::Target& target)
{
    const auto link = session.articulationLibraryLink(target.rack, target.node);
    return link ? link->embedded : std::nullopt;
}
std::vector<directions::Direction> generated(const directions::Target& target, const std::vector<classifier::Change>& changes)
{
    std::vector<directions::Direction> result;
    for (const auto& change : changes)
    {
        const juce::String name = articulationmap::nameOf(change.articulation);
        const auto row = target.links.count(name) ? target.links.at(name)
            : target.links.count("sustain") ? target.links.at("sustain") : target.initialRow;
        directions::Direction direction { {}, change.beat, target.rack, target.node, row };
        direction.abstract = name;
        direction.generated = true;
        result.push_back(std::move(direction));
    }
    return result;
}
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
using performance::splitOf;
using performance::dynamicsFingerprint;
using performance::dynamicsWrittenID;
namespace
{
std::optional<articulationmap::Map> libraryOf(const ProjectSession& session, const std::vector<directions::Target>& targets, te::MidiClip& part)
{
    const auto* target = splitOf(targets, part.getTrack()->state);
    return target != nullptr ? performance::libraryOf(session, *target) : std::nullopt;
}
bool hasController(te::MidiClip& part, int type)
{
    for (auto* event : part.getSequence().getControllerEvents()) if (event->getType() == type) return true;
    return false;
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
        const auto classified = classifier::classify(played);
        for (const auto& change : classified) found[static_cast<size_t>(change.articulation)] += change.notes;
        auto changes = performance::generated(*target, classified);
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
        const auto library = libraryOf(*this, targets, *part);
        std::vector<dynamicsWrite::InForce> changes;
        for (const auto& d : directions::describe(*part).changes)
            changes.push_back({ d.beat, articulationmap::articulationFromName(d.abstract).value_or(articulationmap::Articulation::sustain) });
        auto& sequence = part->getSequence();
        std::vector<double> attacks;
        for (auto* note : sequence.getNotes()) attacks.push_back(note->getStartBeat().inBeats());
        const auto written = dynamicsWrite::written(dynamics::read(part->state), changes, library ? &*library : nullptr, attacks, clipBeats(*part));
        for (int i = 0; i < sequence.getNotes().size(); ++i)
            if (const auto velocity = written.velocities[static_cast<size_t>(i)]) sequence.getNotes()[i]->setVelocity(*velocity, &undo);
        for (const auto& [type, points] : written.controllers)
        {
            std::vector<te::MidiControllerEvent*> stale;
            for (auto* event : sequence.getControllerEvents()) if (event->getType() == type) stale.push_back(event);
            for (auto* event : stale) sequence.removeControllerEvent(*event, &undo);
            for (const auto& point : points)
                sequence.addControllerEvent(te::BeatPosition::fromBeats(point.beat), type, controller::storedValue(type, point.value), &undo);
            lanes.emplace_back(part->state, type);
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
