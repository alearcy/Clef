#include "ProjectSession.h"
#include "Orchestra.h"
#include "AppClipboard.h"
#include "AudioMedia.h"
#include "TrackDisable.h"
#include "AudioRecordQueue.h"
#include "SessionRecovery.h"
#include "TrackFilter.h"
#include "ChordPlayback.h"
#include "ChordInput.h"
#include "RandomColours.h"
#include "ArticulationValidation.h"
#include "AudioInputRouting.h"
#include "InputTrimPlugin.h"
#include "MidiChaseState.h"
#include "CountIn.h"
#include "StereoWidthPlugin.h"
#include "PartGainPlugin.h"
#include "ChannelMutePlugin.h"
#include "ParameterAction.h"
#include "RackModulatorNodes.h"
#include <ComposerStyle.h>
#include "AudioInputPermission.h"
#include "PluginWindow.h"
#include "PluginQuarantine.h"
#include "DocumentXml.h"
#include "ProjectPackage.h"
#include "AudioFades.h"
#include <array>
#include <map>
#include <cmath>
#include <tuple>
#include <utility>
#include <stdexcept>
#include <unordered_set>
#include "ProjectSessionHelpers.h"

namespace te = tracktion;
namespace composer
{
juce::Result ProjectSession::addPart(int trackIndex, double start, double length)
{
    const auto tracks = channelTracks(*edit);
    if (trackIndex < 0 || trackIndex >= tracks.size() || !validPartRange(*edit, start, length))
        return juce::Result::fail("Invalid track, part start or length.");
    if (static_cast<bool>(tracks[trackIndex]->state["composerFrozen"])) return juce::Result::fail(frozenMessage); // D81
    if (!trackRole::acceptsClips(trackRole::read(tracks[trackIndex]->state)))
        return juce::Result::fail("Routing channels and the master cannot hold MIDI or audio parts.");
    if (trackKind::isAudio(tracks[trackIndex]->state)) return juce::Result::fail(trackKind::midiPartRefusal);
    edit->getUndoManager().beginNewTransaction("New MIDI part");
    auto added = te::insertMIDIClip(*tracks[trackIndex], "Part " + juce::String(static_cast<int>(parts().size()) + 1),
        edit->tempoSequence.toTime(te::BeatRange { te::BeatPosition::fromBeats(start), te::BeatPosition::fromBeats(start + length) }));
    if (!added) return juce::Result::fail("Could not create the part.");
    rangeSelected.reset();
    clip = added;
    setActiveTrack(clip->getTrack()->state);
    modified = true;
    return juce::Result::ok();
}
juce::Result ProjectSession::addParts(const std::vector<PartSpec>& specs)
{
    const auto tracks = channelTracks(*edit);
    if (specs.empty()) return juce::Result::ok();
    // Validate the whole stroke before touching the model, so a paint never leaves half a run.
    for (const auto& spec : specs)
    {
        if (spec.track < 0 || spec.track >= tracks.size() || !validPartRange(*edit, spec.start, spec.length))
            return juce::Result::fail("Invalid track, part start or length.");
        if (static_cast<bool>(tracks[spec.track]->state["composerFrozen"])) return juce::Result::fail(frozenMessage); // D81
        if (!trackRole::acceptsClips(trackRole::read(tracks[spec.track]->state)))
            return juce::Result::fail("Routing channels and the master cannot hold MIDI or audio parts.");
        if (trackKind::isAudio(tracks[spec.track]->state)) return juce::Result::fail(trackKind::midiPartRefusal);
    }
    edit->getUndoManager().beginNewTransaction("New MIDI parts");
    const auto count = static_cast<int>(parts().size());
    int index = 0;
    for (const auto& spec : specs)
    {
        auto added = te::insertMIDIClip(*tracks[spec.track], "Part " + juce::String(count + ++index),
            edit->tempoSequence.toTime(te::BeatRange { te::BeatPosition::fromBeats(spec.start),
                                                      te::BeatPosition::fromBeats(spec.start + spec.length) }));
        if (!added) return juce::Result::fail("Could not create the part.");
        rangeSelected.reset();
        clip = added;
        setActiveTrack(clip->getTrack()->state);
    }
    modified = true;
    return juce::Result::ok();
}
juce::Result ProjectSession::movePart(const juce::ValueTree& identity, int trackIndex, double start)
{
    if (auto locked = partLocked(identity); locked.failed()) return locked; // D81, D154
    if (orchestra::linkOf(identity).source) // its linked parts move with it
        if (auto* source = findAnyPart(identity))
        {
            const auto from = channelTracks(*edit).indexOf(dynamic_cast<te::AudioTrack*>(source->getTrack()));
            return moveParts({ identity }, trackIndex - from, start - edit->tempoSequence.toBeats(source->getPosition().getStart()).inBeats());
        }
    if (auto* audio = findAudioPart(identity))
    {
        // D05: an audio part moves like one member of a group move.
        const auto tracks = channelTracks(*edit);
        const auto from = tracks.indexOf(dynamic_cast<te::AudioTrack*>(audio->getTrack()));
        const auto beat = edit->tempoSequence.toBeats(audio->getPosition().getStart()).inBeats();
        return moveParts({ identity }, trackIndex - from, start - beat);
    }
    auto* target = findPart(identity);
    const auto tracks = channelTracks(*edit);
    if (!target || trackIndex < 0 || trackIndex >= tracks.size() || !validPartRange(*edit, start, clipBeats(*target)))
        return juce::Result::fail("Invalid track or part start.");
    if (static_cast<bool>(tracks[trackIndex]->state["composerFrozen"])) return juce::Result::fail(frozenMessage); // D81
    if (!trackRole::acceptsClips(trackRole::read(tracks[trackIndex]->state)))
        return juce::Result::fail("Routing channels and the master cannot hold MIDI or audio parts.");
    if (trackKind::isAudio(tracks[trackIndex]->state)) return juce::Result::fail(trackKind::midiPartRefusal);
    const auto range = edit->tempoSequence.toTime(te::BeatRange { te::BeatPosition::fromBeats(start),
        te::BeatPosition::fromBeats(start + clipBeats(*target)) });
    if (target->getPosition().time == range && target->getTrack() == tracks[trackIndex]) return juce::Result::ok();
    auto articulationMove = directions::describe(*target);
    articulationMove.start = start; articulationMove.end = start + clipBeats(*target); articulationMove.track = tracks[trackIndex]->state;
    if (auto result = directions::preflight(*edit, { articulationMove }); result.failed()) return result;
    edit->getUndoManager().beginNewTransaction("Move MIDI part");
    if (target->getTrack() != tracks[trackIndex] && !target->moveTo(*tracks[trackIndex]))
        return juce::Result::fail("Could not move the part.");
    target->setPosition({ range, target->getPosition().offset });
    if (target == clip.get()) setActiveTrack(tracks[trackIndex]->state);
    modified = true;
    return juce::Result::ok();
}
juce::Result ProjectSession::resizePart(const juce::ValueTree& identity, double length)
{
    if (auto locked = partLocked(identity); locked.failed()) return locked; // D81, D154
    if (auto* audio = findAudioPart(identity))
    {
        // D05: the end moves in time; it never passes the end of the file (nor grows while it is missing). D71: the
        // file's end in the part's stretched time.
        const auto position = audio->getPosition();
        const auto startBeat = edit->tempoSequence.toBeats(position.getStart()).inBeats();
        if (!validPartRange(*edit, startBeat, length)) return juce::Result::fail("Invalid part length.");
        auto end = edit->tempoSequence.toTime(te::BeatPosition::fromBeats(startBeat + length));
        const auto missing = mediaMissing(audio->state[te::IDs::source].toString());
        const auto fileEnd = missing ? position.getEnd() : position.getStart() - position.getOffset() + playedLength(*audio);
        end = std::min(end, std::max(fileEnd, missing ? position.getEnd() : position.getStart() + te::TimeDuration::fromSeconds(0.01)));
        end = std::max(end, position.getStart() + te::TimeDuration::fromSeconds(0.01));
        if (std::abs((end - position.getEnd()).inSeconds()) < 1.0e-9) return juce::Result::ok();
        edit->getUndoManager().beginNewTransaction("Resize audio part");
        audio->setPosition({ { position.getStart(), end }, position.getOffset() });
        reconcileCrossfades(); // D70
        modified = true;
        return juce::Result::ok();
    }
    auto* target = findPart(identity);
    if (!target) return juce::Result::fail("Part no longer exists.");
    const auto start = edit->tempoSequence.toBeats(target->getPosition().time.getStart()).inBeats();
    if (!validPartRange(*edit, start, length))
        return juce::Result::fail("Invalid part length.");
    const auto current = clipBeats(*target);
    if (std::abs(current - length) < 1.0e-6) return juce::Result::ok();
    // The part may grow at will, but shortening must never cut a note: leave the composer to move
    // or delete the tail first instead of silently truncating music.
    const auto lead = partLeadInBeats(*target);
    for (auto* note : target->getSequence().getNotes())
    {
        const auto localStart = note->getStartBeat().inBeats() - lead;
        if (localStart < -1.0e-6) continue;
        if (localStart + note->getLengthBeats().inBeats() > length + 1.0e-6)
            return juce::Result::fail("The part has notes beyond the new end.");
    }
    const auto loopRange = loopRangeInBeats();
    const auto loopCoversPart = loopEnabled
        && std::abs(loopRange.startBeats - start) < 1.0e-6
        && std::abs(loopRange.endBeats - (start + current)) < 1.0e-6;
    auto articulationResize = directions::describe(*target);
    articulationResize.end = start + length;
    const auto articulationOrigin = directions::origin(articulationResize, edit->tempoSequence);
    if (length < current && articulationResize.loopLength == 0)
        articulationResize.changes = directions::shifted(articulationResize.changes, 0, true,
            std::max(0.0, start - articulationOrigin), start + length - articulationOrigin);
    if (auto result = directions::preflight(*edit, { articulationResize }); result.failed()) return result;
    edit->getUndoManager().beginNewTransaction("Resize MIDI part");
    const auto range = edit->tempoSequence.toTime(te::BeatRange { te::BeatPosition::fromBeats(start),
        te::BeatPosition::fromBeats(start + length) });
    target->setPosition({ range, target->getPosition().offset });
    for (const auto& linked : orchestra::linkedParts(identity)) // D154
        if (auto* part = findPart(linked)) part->setPosition({ range, te::TimeDuration() });
    if (!articulationResize.changes.empty() || target->state.getChildWithName(directions::listType).isValid())
        directions::write(target->state, articulationResize.changes, &edit->getUndoManager());
    if (target == clip.get()) setActiveTrack(target->getTrack()->state);
    // A loop that covered the whole part follows it; a partial loop stays where the composer put it.
    if (loopCoversPart) applyLoopRange();
    modified = true;
    return juce::Result::ok();
}
bool ProjectSession::canPastePart() const { return host->clipboard->part.has_value(); }
juce::Result ProjectSession::adoptMediaFile(const juce::File& source, juce::String& reference)
{
    if (!source.existsAsFile()) return juce::Result::fail("The copied part's audio file is no longer available: " + source.getFileName());
    const auto folder = mediaRoot().getChildFile(projectPackage::audioFolder);
    if (const auto made = folder.createDirectory(); made.failed()) return made;
    auto target = folder.getChildFile(source.getFileName());
    // The same content under the same name is reused, as import reuses it.
    if (target.existsAsFile() && !target.hasIdenticalContentTo(source))
        target = folder.getChildFile(audioMedia::uniqueName(folder, source.getFileName()));
    if (!target.existsAsFile())
    {
        juce::TemporaryFile temporary(target);
        if (!source.copyFileTo(temporary.getFile()) || !temporary.overwriteTargetFileWithTemporary())
            return juce::Result::fail("The audio file could not be copied into this project.");
    }
    mediaPresence.clear();
    reference = projectPackage::reference(target.getFileName());
    return juce::Result::ok();
}
juce::Result ProjectSession::copyPart(const juce::ValueTree& identity)
{
    auto& clipboard = *host->clipboard;
    if (auto* audio = findAudioPart(identity))
    {
        clipboard.range.reset();
        clipboard.timeline.reset();
        clipboard.part = te::ClipCopy::fromClipboardState(araCopyState(*audio), false); // D87: with its ARA edits
        clipboard.partAudioFile = projectPackage::resolve(mediaRoot(), audio->state[te::IDs::source].toString());
        clipboard.partArticulations.reset();
        clipboard.partLength = clipBeats(*audio);
        return juce::Result::ok();
    }
    auto* source = findPart(identity);
    if (!source) return juce::Result::fail("Part no longer exists.");
    clipboard.range.reset();
    clipboard.timeline.reset();
    clipboard.part = te::ClipCopy::fromClip(*source);
    clipboard.partArticulations = directions::describe(*source);
    clipboard.partLength = clipBeats(*source);
    return juce::Result::ok();
}
juce::Result ProjectSession::pastePart(int trackIndex, double start)
{
    auto& clipboard = *host->clipboard;
    const auto tracks = channelTracks(*edit);
    if (!clipboard.part || trackIndex < 0 || trackIndex >= tracks.size()
        || !validPartRange(*edit, start, clipboard.partLength))
        return juce::Result::fail("Copy a part and choose a valid track and position.");
    if (static_cast<bool>(tracks[trackIndex]->state["composerFrozen"])) return juce::Result::fail(frozenMessage); // D81
    if (!trackRole::acceptsClips(trackRole::read(tracks[trackIndex]->state)))
        return juce::Result::fail("Routing channels and the master cannot hold MIDI or audio parts.");
    // D05: an audio part pastes with its length in seconds, onto audio and MIDI tracks alike.
    const bool audioCopy = clipboard.part->getState().hasType(te::IDs::AUDIOCLIP);
    if (!audioCopy && trackKind::isAudio(tracks[trackIndex]->state)) return juce::Result::fail(trackKind::midiPartRefusal);
    if (audioCopy && linkedTrack::linkOf(*tracks[trackIndex])) return juce::Result::fail(linkedAudioMessage); // D151
    if (audioCopy)
    {
        // D111: the copy names its file relative to its own project. Another project gets its own copy of the
        // media in its Audio/ folder; the source project is not touched.
        auto state = clipboard.part->getState().createCopy();
        const auto stored = state[te::IDs::source].toString();
        if (projectPackage::resolve(mediaRoot(), stored) != clipboard.partAudioFile)
        {
            juce::String reference;
            if (const auto result = adoptMediaFile(clipboard.partAudioFile, reference); result.failed()) return result;
            state.setProperty(te::IDs::source, reference, nullptr);
        }
        edit->getUndoManager().beginNewTransaction("Paste audio part");
        const auto copied = te::ClipCopy::fromClipboardState(state, clipboard.part->wasInLauncher()).withNewItemID(*edit);
        auto* added = te::insertClipCopy(*tracks[trackIndex], te::ClipCopy::fromClipboardState(copied.getState().createCopy(), copied.wasInLauncher()));
        if (!added) return juce::Result::fail("Unable to paste the part.");
        const auto seconds = te::TimeDuration::fromSeconds(static_cast<double>(clipboard.part->getState()[te::IDs::length]));
        const auto at = edit->tempoSequence.toTime(te::BeatPosition::fromBeats(start));
        added->setPosition({ { at, at + seconds }, added->getPosition().offset });
        added->state.removeProperty(audioTakes::groupID, &edit->getUndoManager()); // D76: a copy comps on its own
        reconcileCrossfades(); // D70
        reconcileAra(); // D87: a pasted ARA part is live at once
        partSelection = { added->state };
        clip = nullptr;
        setActiveTrack(added->getTrack()->state);
        modified = true;
        return juce::Result::ok();
    }
    if (clipboard.partArticulations)
    {
        auto p = *clipboard.partArticulations;
        p.identity = {}; p.track = tracks[trackIndex]->state; p.start = start; p.end = start + clipboard.partLength;
        if (auto result = directions::preflight(*edit, { p }); result.failed()) return result;
    }
    edit->getUndoManager().beginNewTransaction("Paste MIDI part");
    const auto copied = clipboard.part->withNewItemID(*edit);
    auto independent = copied.getState().createCopy();
    independent.removeProperty(te::IDs::linkID, nullptr); independent.removeProperty(te::IDs::groupID, nullptr);
    auto* added = dynamic_cast<te::MidiClip*>(te::insertClipCopy(*tracks[trackIndex], te::ClipCopy::fromClipboardState(independent, copied.wasInLauncher())));
    if (!added) return juce::Result::fail("Unable to paste the part.");
    added->setPosition({ edit->tempoSequence.toTime(te::BeatRange { te::BeatPosition::fromBeats(start),
        te::BeatPosition::fromBeats(start + clipboard.partLength) }), added->getPosition().offset });
    if (clipboard.partArticulations) directions::write(added->state, clipboard.partArticulations->changes, &edit->getUndoManager(), true);
    rangeSelected.reset();
    clip = added;
    setActiveTrack(clip->getTrack()->state);
    modified = true;
    return juce::Result::ok();
}
juce::Result ProjectSession::duplicatePart(const juce::ValueTree& identity)
{
    if (partFrozen(identity)) return juce::Result::fail(frozenMessage); // D81
    if (auto* audio = findAudioPart(identity))
    {
        // D05: the copy starts where the part ends, in time.
        const auto position = audio->getPosition();
        if (position.getEnd() + position.getLength() > te::Edit::getMaximumEditEnd()) return juce::Result::fail("The copy exceeds the project limit.");
        edit->getUndoManager().beginNewTransaction("Duplicate audio part");
        const auto copied = te::ClipCopy::fromClipboardState(araCopyState(*audio), false).withNewItemID(*edit); // D87: with its ARA edits
        auto* added = te::insertClipCopy(*audio->getClipTrack(), te::ClipCopy::fromClipboardState(copied.getState().createCopy(), copied.wasInLauncher()));
        if (!added) return juce::Result::fail("Could not duplicate the part.");
        added->setName(audio->getName() + " copy");
        added->setPosition({ { position.getEnd(), position.getEnd() + position.getLength() }, position.getOffset() });
        added->state.removeProperty(audioTakes::groupID, &edit->getUndoManager()); // D76: a copy comps on its own
        reconcileCrossfades(); // D70
        reconcileAra(); // D87: the copy of an ARA part is live at once
        partSelection = { added->state };
        clip = nullptr;
        setActiveTrack(added->getTrack()->state);
        modified = true;
        return juce::Result::ok();
    }
    auto* source = findPart(identity);
    if (!source) return juce::Result::fail("Part not found.");
    const auto start = edit->tempoSequence.toBeats(source->getPosition().time.getEnd()).inBeats();
    const auto length = clipBeats(*source);
    if (!validPartRange(*edit, start, length)) return juce::Result::fail("The copy exceeds the project limit.");
    auto articulationCopy = directions::describe(*source);
    articulationCopy.identity = {}; articulationCopy.start = start; articulationCopy.end = start + length;
    if (auto result = directions::preflight(*edit, { articulationCopy }); result.failed()) return result;
    edit->getUndoManager().beginNewTransaction("Duplicate MIDI part");
    const auto copied = te::ClipCopy::fromClip(*source).withNewItemID(*edit);
    auto independent = copied.getState().createCopy();
    independent.removeProperty(te::IDs::linkID, nullptr);
    independent.removeProperty(te::IDs::groupID, nullptr);
    auto* added = dynamic_cast<te::MidiClip*>(te::insertClipCopy(*source->getClipTrack(), te::ClipCopy::fromClipboardState(independent, copied.wasInLauncher())));
    if (!added) return juce::Result::fail("Could not duplicate the part.");
    added->setName(source->getName() + " copy");
    added->setPosition({ edit->tempoSequence.toTime(te::BeatRange { te::BeatPosition::fromBeats(start), te::BeatPosition::fromBeats(start + length) }), added->getPosition().offset });
    directions::write(added->state, articulationCopy.changes, &edit->getUndoManager(), true);
    rangeSelected.reset();
    clip = added;
    setActiveTrack(clip->getTrack()->state);
    modified = true;
    return juce::Result::ok();
}
juce::Result ProjectSession::copyParts(const std::vector<juce::ValueTree>& identities, int trackOffset, double beatOffset)
{
    if (identities.empty() || (trackOffset == 0 && std::abs(beatOffset) < 1.0e-9)) return juce::Result::ok();
    for (const auto& identity : identities)
    {
        if (partFrozen(identity)) return juce::Result::fail(frozenMessage); // D81
        if (findAnyPart(identity) == nullptr) return juce::Result::fail("Part no longer exists.");
    }
    auto& history = edit->getUndoManager();
    const bool own = !transactionHeld;
    if (own) { history.beginNewTransaction("Copy parts"); transactionHeld = true; }
    const auto fail = [&](const juce::Result& result)
    {
        if (own) { transactionHeld = false; history.undoCurrentTransactionOnly(); }
        return result;
    };
    // Each copy is made in place, then all of them move together, so every check of a move applies.
    std::vector<juce::ValueTree> copies;
    for (const auto& identity : identities)
    {
        te::Clip* added = nullptr;
        if (auto* audio = findAudioPart(identity))
        {
            const auto copied = te::ClipCopy::fromClipboardState(araCopyState(*audio), false).withNewItemID(*edit); // D87
            added = te::insertClipCopy(*audio->getClipTrack(), te::ClipCopy::fromClipboardState(copied.getState().createCopy(), copied.wasInLauncher()));
            if (added == nullptr) return fail(juce::Result::fail("Could not copy the part."));
            added->setPosition(audio->getPosition());
            added->state.removeProperty(audioTakes::groupID, &history); // D76: a copy comps on its own
        }
        else if (auto* source = findPart(identity))
        {
            const auto articulations = directions::describe(*source);
            auto independent = te::ClipCopy::fromClip(*source).withNewItemID(*edit).getState().createCopy();
            independent.removeProperty(te::IDs::linkID, nullptr);
            independent.removeProperty(te::IDs::groupID, nullptr);
            added = te::insertClipCopy(*source->getClipTrack(), te::ClipCopy::fromClipboardState(independent, false));
            if (added == nullptr) return fail(juce::Result::fail("Could not copy the part."));
            added->setPosition(source->getPosition());
            directions::write(added->state, articulations.changes, &history, true);
        }
        if (added != nullptr) copies.push_back(added->state);
    }
    if (const auto moved = moveParts(copies, trackOffset, beatOffset); moved.failed()) return fail(moved);
    reconcileAra(); // D87: a copied ARA part is live at once
    if (own) { transactionHeld = false; history.beginNewTransaction(); }
    selectParts(copies, copies.front());
    modified = true;
    return juce::Result::ok();
}
juce::Result ProjectSession::deletePart(const juce::ValueTree& identity)
{
    if (partFrozen(identity)) return juce::Result::fail(frozenMessage); // D81
    auto* target = findAnyPart(identity);
    if (!target) return juce::Result::fail("Part no longer exists.");
    edit->getUndoManager().beginNewTransaction(dynamic_cast<te::WaveAudioClip*>(target) ? "Delete audio part" : "Delete MIDI part");
    const bool audio = dynamic_cast<te::WaveAudioClip*>(target) != nullptr;
    orchestrationLoses(target->state); // D154
    target->removeFromParent();
    if (audio) reconcileCrossfades(); // D70: a crossfade with the deleted part ends
    restoreSelection();
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::deleteParts(const std::vector<juce::ValueTree>& identities)
{
    for (const auto& candidate : identities) if (partFrozen(candidate)) return juce::Result::fail(frozenMessage); // D81
    std::vector<te::Clip*> targets;
    targets.reserve(identities.size());
    for (const auto& identity : identities)
    {
        auto* found = findAnyPart(identity);
        if (!found) return juce::Result::fail("Part no longer exists.");
        if (std::find(targets.begin(), targets.end(), found) != targets.end())
            return juce::Result::fail("Part no longer exists.");
        targets.push_back(found);
    }
    if (targets.empty()) return juce::Result::ok();
    // One transaction per erase stroke: a single undo brings the whole stroke back.
    const bool anyAudio = std::any_of(targets.begin(), targets.end(), [](auto* t) { return dynamic_cast<te::WaveAudioClip*>(t) != nullptr; });
    const bool anyMidi = std::any_of(targets.begin(), targets.end(), [](auto* t) { return dynamic_cast<te::MidiClip*>(t) != nullptr; });
    edit->getUndoManager().beginNewTransaction(anyAudio && anyMidi ? "Delete parts" : anyAudio ? "Delete audio parts" : "Delete MIDI parts");
    for (auto* target : targets) orchestrationLoses(target->state); // D154
    for (auto* target : targets) target->removeFromParent();
    if (anyAudio) reconcileCrossfades(); // D70
    restoreSelection();
    modified = true;
    return juce::Result::ok();
}
juce::Result ProjectSession::renamePart(const juce::ValueTree& identity, const juce::String& name)
{
    if (partFrozen(identity)) return juce::Result::fail(frozenMessage); // D81
    auto* target = findAnyPart(identity);
    if (!target) return juce::Result::fail("Part no longer exists.");
    const auto trimmed = name.trim();
    if (trimmed.isEmpty()) return juce::Result::fail("Enter a part name.");
    // Identity, position, content and routing stay untouched: only the clip's name property changes.
    if (target->getName() == trimmed) return juce::Result::ok();
    edit->getUndoManager().beginNewTransaction("Rename part");
    target->setName(trimmed);
    modified = true;
    return juce::Result::ok();
}
juce::String ProjectSession::partName(const juce::ValueTree& identity) const
{
    if (auto* part = findAnyPart(identity)) return part->getName();
    return {};
}

double ProjectSession::lengthInBeats() const { return clip ? clipBeats(*clip) : 0; }
double ProjectSession::selectedPartStartInBeats() const
{
    return clip ? edit->tempoSequence.toBeats(clip->getPosition().time.getStart()).inBeats() : 0;
}

std::vector<NoteEdit> ProjectSession::notes() const
{
    // Asked by every editor lane on each paint and pointer move: read again only once the edit, the active part, the
    // part selection or the take in the editor changed.
    if (!juce::MessageManager::existsAndIsCurrentThread()) return readEditorNotes();
    EditorNotesKey key { editGeneration(), selectedPart(), partSelection,
                         takeInEditor ? takeInEditor->part : juce::ValueTree(), takeInEditor ? takeInEditor->take : -1 };
    if (!(key == editorNotesKey))
    {
        editorNotesRead = readEditorNotes();
        editorNotesKey = std::move(key);
    }
    return editorNotesRead;
}
std::vector<NoteEdit> ProjectSession::readEditorNotes() const
{
    // D46: every shown part of the selection in the editor frame; the active part comes last so it
    // paints on top and wins hit tests.
    std::vector<NoteEdit> result;
    const auto origin = editorOriginInBeats();
    auto parts = editorParts(false);
    std::stable_partition(parts.begin(), parts.end(), [this](te::MidiClip* part) { return part != clip.get(); });
    for (auto* part : parts)
    {
        auto list = notes(part->state);
        if (part == editedTakePart())
        {
            // D66: every note of the take in the editor, played or parked.
            const auto lead = partLeadInBeats(*part);
            list.clear();
            for (const auto& e : takes::eventsOf(*part, takeInEditor->take))
                if (e.tree.hasType(te::IDs::NOTE))
                {
                    const auto start = takes::beatOf(e.tree) - lead;
                    if (start < -1.0e-6) continue;
                    list.push_back({ e.tree, { start, static_cast<double>(e.tree[te::IDs::l]),
                                               static_cast<int>(e.tree[te::IDs::p]), static_cast<int>(e.tree[te::IDs::v]) } });
                }
        }
        for (auto note : list)
        {
            note.value.start += partStartInBeats(*part) - origin;
            result.push_back(note);
        }
    }
    return result;
}

std::vector<NoteEdit> ProjectSession::ghostNotes() const
{
    std::vector<NoteEdit> result;
    const auto origin = editorOriginInBeats();
    for (auto* part : editorParts(true))
        if (part != clip.get() && partVisibility(part->state) == PartVisibility::ghost)
            for (auto note : notes(part->state))
            {
                note.value.start += partStartInBeats(*part) - origin;
                result.push_back(note);
            }
    return result;
}

std::vector<NoteEdit> ProjectSession::notes(const juce::ValueTree& identity) const
{
    std::vector<NoteEdit> result;
    auto* part = findPart(identity);
    if (!part) return result;
    const auto lead = partLeadInBeats(*part);
    for (auto* note : part->getSequence().getNotes())
    {
        const auto start = note->getStartBeat().inBeats() - lead;
        if (start < -1.0e-6) continue;
        result.push_back({ note->state, { start, note->getLengthBeats().inBeats(),
                                         note->getNoteNumber(), note->getVelocity() } });
    }
    return result;
}

std::vector<NoteEdit> ProjectSession::notesForStart(const juce::ValueTree& identity, double startBeat) const
{
    std::vector<NoteEdit> result;
    auto* part = findPart(identity);
    if (!part) return result;
    const auto shift = part->getContentStartBeat().inBeats() - startBeat;
    for (auto* note : part->getSequence().getNotes())
        result.push_back({ note->state, { note->getStartBeat().inBeats() + shift, note->getLengthBeats().inBeats(),
                                         note->getNoteNumber(), note->getVelocity() } });
    return result;
}
namespace
{
const juce::Identifier lANES ("LANES"), lANE ("LANE");
const juce::Identifier lANENumber ("controllerType"), lANEHeight ("height"), lANECollapsed ("collapsed");
const juce::Identifier lANEVelocityHeight ("velocityHeight"), lANEName ("name");
}

std::vector<controller::Point> ProjectSession::controllerPoints (const juce::ValueTree& identity, int type) const
{
    std::vector<controller::Point> points;
    auto* part = findPart (identity);
    if (part == nullptr || ! controller::isEditable (type)) return points;
    // D66: the take in the editor, read through a detached list of copies.
    juce::ValueTree copies (te::IDs::SEQUENCE);
    if (part == editedTakePart())
        for (const auto& e : takes::eventsOf (*part, takeInEditor->take))
            if (e.tree.hasType (te::IDs::CONTROL)) copies.appendChild (e.tree.createCopy(), nullptr);
    std::optional<te::MidiList> take;
    if (part == editedTakePart()) take.emplace (copies, nullptr);
    const auto lead = partLeadInBeats (*part);
    for (auto* event : (take ? *take : part->getSequence()).getControllerEvents())
        if (event != nullptr && event->getType() == type)
        {
            const auto beat = event->getBeatPosition().inBeats() - lead;
            if (beat < -1.0e-6) continue;
            points.push_back ({ beat,
                                controller::editableValue (type, event->getControllerValue()),
                                controller::curveOf (*event) });
        }
    std::sort (points.begin(), points.end(), [] (const controller::Point& a, const controller::Point& b)
    { return a.beat < b.beat; });
    return points;
}

juce::Result ProjectSession::setControllerPoints (const juce::ValueTree& identity, int type,
                                                  std::vector<controller::Point> points,
                                                  const juce::String& transaction)
{
    if (auto locked = partLocked (identity); locked.failed()) return locked; // D154
    auto* part = findPart (identity);
    if (part == nullptr) return juce::Result::fail ("Select a part before editing its controllers.");
    if (! controller::isEditable (type)) return juce::Result::fail ("This controller has no lane.");
    const auto maximum = controller::maximumValue (type);
    std::sort (points.begin(), points.end(), [] (const controller::Point& a, const controller::Point& b)
    { return a.beat < b.beat; });
    const auto length = clipBeats (*part);
    for (size_t i = 0; i < points.size(); ++i)
    {
        if (! std::isfinite (points[i].beat) || points[i].beat < 0 || points[i].beat >= length)
            return juce::Result::fail ("Controller points must stay inside the part.");
        if (points[i].value < 0 || points[i].value > maximum)
            return juce::Result::fail ("Controller value is out of range.");
        if (i > 0 && points[i].beat - points[i - 1].beat < 1.0e-9)
            return juce::Result::fail ("Two controller points cannot share a beat.");
        if (! std::isfinite (points[i].curve))
            return juce::Result::fail ("Controller curvature is not a number.");
        // Switches never bend, and the last point has no segment to bend.
        points[i].curve = controller::isContinuous (type) && i + 1 < points.size()
            ? juce::jlimit (-curve::maximumBend, curve::maximumBend, points[i].curve) : 0.0;
    }
    // An identical batch is not a document change.
    if (points == controllerPoints (identity, type)) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    TakeFocus focus (*this, history, part);
    focus.begin (transaction);
    const auto lead = partLeadInBeats (*part);
    auto& sequence = part->getSequence();
    std::vector<te::MidiControllerEvent*> stale;
    for (auto* event : sequence.getControllerEvents())
        if (event != nullptr && event->getType() == type && event->getBeatPosition().inBeats() >= lead - 1.0e-6) stale.push_back (event);
    for (auto* event : stale) sequence.removeControllerEvent (*event, &history);
    for (const auto& point : points)
        if (auto* event = sequence.addControllerEvent (te::BeatPosition::fromBeats (point.beat + lead), type,
                                                       controller::storedValue (type, point.value), &history);
            event != nullptr && std::abs (point.curve) > 1.0e-9)
            event->state.setProperty (controller::curveProperty, point.curve, &history);
    if (! focus.active()) history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}

std::vector<ProjectSession::ControllerLaneView> ProjectSession::controllerLanes (const juce::ValueTree& identity) const
{
    std::vector<ControllerLaneView> lanes;
    auto* part = findPart (identity);
    if (part == nullptr) return lanes;
    for (auto lane : part->state.getChildWithName (lANES))
    {
        if (! lane.hasType (lANE)) continue;
        ControllerLaneView view;
        view.type = static_cast<int> (lane.getProperty (lANENumber, 1));
        if (! controller::isEditable (view.type)) continue;
        if (std::any_of (lanes.begin(), lanes.end(), [&] (const auto& other) { return other.type == view.type; }))
            continue;
        view.height = juce::jlimit (style::roll::laneMinimumHeight, style::roll::laneMaximumHeight,
                                    static_cast<int> (lane.getProperty (lANEHeight, style::roll::controllerLaneHeight)));
        view.collapsed = static_cast<bool> (lane.getProperty (lANECollapsed, false));
        view.name = lane.getProperty (lANEName, {}).toString().trim();
        lanes.push_back (view);
    }
    return lanes;
}
namespace
{
juce::ValueTree findLane (int type, juce::ValueTree lanes)
{
    for (auto lane : lanes)
        if (lane.hasType (lANE) && static_cast<int> (lane.getProperty (lANENumber, 1)) == type) return lane;
    return {};
}
}

juce::Result ProjectSession::addControllerLane (const juce::ValueTree& identity, int type)
{
    auto* part = findPart (identity);
    if (part == nullptr) return juce::Result::fail ("Select a part before adding a controller lane.");
    if (! controller::isEditable (type)) return juce::Result::fail ("This controller has no lane.");
    const auto existing = controllerLanes (identity);
    if (std::any_of (existing.begin(), existing.end(), [type] (const ControllerLaneView& lane)
                     { return lane.type == type; }))
        return juce::Result::ok();
    auto lanes = part->state.getChildWithName (lANES);
    if (! lanes.isValid())
    {
        lanes = juce::ValueTree (lANES);
        part->state.addChild (lanes, -1, nullptr);
    }
    juce::ValueTree lane (lANE);
    lane.setProperty (lANENumber, type, nullptr);
    lane.setProperty (lANEHeight, style::roll::controllerLaneHeight, nullptr);
    lane.setProperty (lANECollapsed, false, nullptr);
    lanes.addChild (lane, -1, nullptr);
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::removeControllerLane (const juce::ValueTree& identity, int type)
{
    auto* part = findPart (identity);
    if (part == nullptr) return juce::Result::fail ("Select a part before removing a controller lane.");
    auto lanes = part->state.getChildWithName (lANES);
    auto lane = findLane (type, lanes);
    if (! lane.isValid()) return juce::Result::ok();
    lanes.removeChild (lane, nullptr);
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::setControllerLaneHeight (const juce::ValueTree& identity, int type, int height)
{
    auto* part = findPart (identity);
    if (part == nullptr) return juce::Result::fail ("Select a part before resizing a controller lane.");
    if (height < style::roll::laneMinimumHeight || height > style::roll::laneMaximumHeight)
        return juce::Result::fail ("Lane height is outside the supported range.");
    auto lane = findLane (type, part->state.getChildWithName (lANES));
    if (! lane.isValid()) return juce::Result::fail ("This part has no such controller lane.");
    if (static_cast<int> (lane.getProperty (lANEHeight, style::roll::controllerLaneHeight)) == height) return juce::Result::ok();
    lane.setProperty (lANEHeight, height, nullptr);
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::setControllerLaneCollapsed (const juce::ValueTree& identity, int type, bool collapsed)
{
    auto* part = findPart (identity);
    if (part == nullptr) return juce::Result::fail ("Select a part before collapsing a controller lane.");
    auto lane = findLane (type, part->state.getChildWithName (lANES));
    if (! lane.isValid()) return juce::Result::fail ("This part has no such controller lane.");
    if (static_cast<bool> (lane.getProperty (lANECollapsed, false)) == collapsed) return juce::Result::ok();
    lane.setProperty (lANECollapsed, collapsed, nullptr);
    modified = true;
    return juce::Result::ok();
}

int ProjectSession::velocityLaneHeight (const juce::ValueTree& identity) const
{
    auto* part = findPart (identity);
    if (part == nullptr) return style::roll::velocityLaneHeight;
    const auto lanes = part->state.getChildWithName (lANES);
    return juce::jlimit (style::roll::laneMinimumHeight, style::roll::laneMaximumHeight,
                         static_cast<int> (lanes.getProperty (lANEVelocityHeight, style::roll::velocityLaneHeight)));
}

juce::Result ProjectSession::setVelocityLaneHeight (const juce::ValueTree& identity, int height)
{
    auto* part = findPart (identity);
    if (part == nullptr) return juce::Result::fail ("Select a part before resizing the velocity lane.");
    if (height < style::roll::laneMinimumHeight || height > style::roll::laneMaximumHeight)
        return juce::Result::fail ("Lane height is outside the supported range.");
    if (velocityLaneHeight (identity) == height) return juce::Result::ok();
    auto lanes = part->state.getChildWithName (lANES);
    if (! lanes.isValid())
    {
        lanes = juce::ValueTree (lANES);
        part->state.addChild (lanes, -1, nullptr);
    }
    lanes.setProperty (lANEVelocityHeight, height, nullptr);
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::renameControllerLane (const juce::ValueTree& identity, int type, const juce::String& name)
{
    auto* part = findPart (identity);
    if (part == nullptr) return juce::Result::fail ("Select a part before renaming its controller lanes.");
    auto lane = findLane (type, part->state.getChildWithName (lANES));
    if (! lane.isValid()) return juce::Result::fail ("This part has no such controller lane.");
    auto trimmed = name.trim();
    if (trimmed.length() > 48) trimmed = trimmed.substring (0, 48);
    for (auto character : trimmed)
        if (character < 0x20 || character == 0x7f)
            return juce::Result::fail ("A lane name cannot contain control characters.");
    if (lane.getProperty (lANEName, {}).toString() == trimmed) return juce::Result::ok();
    if (trimmed.isEmpty()) lane.removeProperty (lANEName, nullptr);
    else lane.setProperty (lANEName, trimmed, nullptr);
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::simplifyControllerLane (const juce::ValueTree& identity, int type)
{
    const auto points = controllerPoints (identity, type);
    if (points.size() < 3) return juce::Result::ok();
    // Two percent of the controller range, with one point per 1/32 beat at most.
    // A bent segment is kept whole: only the straight runs between bends are decimated.
    std::vector<controller::Point> simplified;
    size_t runStart = 0;
    const auto flush = [&] (size_t last)
    {
        const std::vector<controller::Point> run (points.begin() + (std::ptrdiff_t) runStart, points.begin() + (std::ptrdiff_t) last + 1);
        const auto kept = controller::simplify (run, type, controller::maximumValue (type) * 0.02, 1.0 / 32.0);
        simplified.insert (simplified.end(), kept.begin(), kept.end());
        runStart = last + 1;
    };
    for (size_t i = 0; i + 1 < points.size(); ++i)
        if (std::abs (points[i].curve) > 1.0e-9) flush (i);
    if (runStart < points.size()) flush (points.size() - 1);
    if (simplified.size() >= points.size()) return juce::Result::ok();
    return setControllerPoints (identity, type, simplified, "Simplify controller lane");
}

std::optional<int> ProjectSession::inheritedControllerValue (const juce::ValueTree& identity, int type) const
{
    auto* part = findPart (identity);
    if (part == nullptr || ! controller::isEditable (type)) return std::nullopt;
    auto* track = part->getAudioTrack();
    if (track == nullptr) return std::nullopt;
    const auto start = part->getPosition().time.getStart();
    std::vector<te::MidiClip*> earlier;
    for (auto* item : track->getClips())
        if (auto* midi = dynamic_cast<te::MidiClip*> (item))
            if (midi != part && midi->getPosition().time.getEnd() <= start) earlier.push_back (midi);
    if (earlier.empty()) return std::nullopt;
    const auto channel = part->getMidiChannel().getChannelNumber();
    const auto snapshot = chase::build (earlier);
    std::optional<int> value;
    chase::resolve (*snapshot, start.inSeconds(), [&] (const chase::Event& event)
    {
        if (event.channel != channel) return;
        if (event.kind == chase::Kind::controller && controller::isControllerNumber (type) && event.number == type)
            value = event.value;
        else if (event.kind == chase::Kind::pitchBend && controller::isPitchBend (type))
            value = event.value;
        else if (event.kind == chase::Kind::channelPressure && type == controller::channelPressureType)
            value = event.value;
    });
    return value;
}

juce::Result ProjectSession::validateNoteFields(const NoteValue& value)
{
    if (!std::isfinite(value.start) || !std::isfinite(value.duration) || value.duration <= 0)
        return juce::Result::fail("A note needs a positive length and must stay inside the part.");
    if (value.pitch < 0 || value.pitch > 127 || value.velocity < 1 || value.velocity > 127)
        return juce::Result::fail("Pitch: 0-127. Velocity: 1-127.");
    return juce::Result::ok();
}

void ProjectSession::applyNoteDrivenPartGrowth(te::MidiClip& part, double newStart, double newLength, double shift,
                                                juce::UndoManager& history)
{
    if (newLength <= 0.0) return;
    const auto articulationChanges = directions::describe(part).changes;
    const auto previousStart = partStartInBeats(part);
    const auto previousLength = clipBeats(part);
    const auto loopRange = loopRangeInBeats();
    const auto loopCoversPart = loopEnabled
        && std::abs(loopRange.startBeats - previousStart) < 1.0e-6
        && std::abs(loopRange.endBeats - (previousStart + previousLength)) < 1.0e-6;
    const auto range = edit->tempoSequence.toTime(te::BeatRange {
        te::BeatPosition::fromBeats(newStart),
        te::BeatPosition::fromBeats(newStart + newLength) });
    const auto contentStart = part.getContentStartBeat().inBeats();
    const auto previousPosition = part.getPosition();
    const bool hasOffset = previousPosition.getOffset() > te::TimeDuration();
    const bool withinLead = hasOffset && newStart >= contentStart - 1.0e-9;
    const auto newOffset = withinLead
        ? (std::abs(newStart - contentStart) < 1.0e-9 ? te::TimeDuration()
           : std::max(te::TimeDuration(), previousPosition.getOffset() + (range.getStart() - previousPosition.getStart())))
        : te::TimeDuration();
    const auto sequenceShift = withinLead ? 0.0 : (hasOffset ? std::max(0.0, contentStart - newStart) : shift);
    part.setPosition({ range, newOffset });
    if (std::abs(sequenceShift) > 1.0e-9)
    {
        part.getSequence().moveAllBeatPositions(te::BeatDuration::fromBeats(sequenceShift), &history);
        takes::shift(part.state, sequenceShift, &history); // D66: comp sections and parked takes keep their place
        if (!articulationChanges.empty()) directions::write(part.state, directions::shifted(articulationChanges, sequenceShift, false, 0, 0), &history);
    }
    moveRegionAutomation(part, contentStart - part.getContentStartBeat().inBeats(), false, history);
    if (loopCoversPart) applyLoopRange();
}

std::optional<ProjectSession::PartGrowth> ProjectSession::planPartGrowth(const te::MidiClip& part, double minimumStart,
                                                                          double maximumEnd) const
{
    const auto partStart = partStartInBeats(part);
    const auto length = clipBeats(part);
    PartGrowth growth;
    growth.shift = minimumStart < 0.0 ? -minimumStart : 0.0;
    if (minimumStart < 0.0 && partStart + minimumStart < -1.0e-9) return std::nullopt;
    growth.start = partStart + std::min(0.0, minimumStart);
    growth.length = std::max(length, maximumEnd) + growth.shift;
    growth.grow = growth.shift > 1.0e-9 || growth.length > length + 1.0e-9;
    return growth;
}

double ProjectSession::partStartInBeats(const te::MidiClip& part) const
{
    return edit->tempoSequence.toBeats(part.getPosition().time.getStart()).inBeats();
}

double ProjectSession::partLeadInBeats(const te::MidiClip& part) const
{
    return partStartInBeats(part) - part.getContentStartBeat().inBeats();
}

juce::Result ProjectSession::validate(const NoteValue& value, double clipLength)
{
    // A part's length comes back from seconds, so a note ending exactly on the part end may overshoot
    // it by a rounding error; a nanobeat is far below any tick.
    constexpr double rounding = 1.0e-9;
    if (!std::isfinite(value.start) || !std::isfinite(value.duration) || value.start < 0
        || value.start >= clipLength || value.duration <= 0 || value.duration > clipLength - value.start + rounding)
        return juce::Result::fail("A note needs a positive length and must stay inside the part.");
    if (value.pitch < 0 || value.pitch > 127 || value.velocity < 1 || value.velocity > 127)
        return juce::Result::fail("Pitch: 0-127. Velocity: 1-127.");
    return juce::Result::ok();
}

juce::Result ProjectSession::addNotes(const std::vector<NoteValue>& values, std::vector<juce::ValueTree>& added, const juce::String& undoName)
{
    if (auto locked = clip ? partLocked(clip->state) : juce::Result::ok(); locked.failed()) return locked; // D81, D154
    if (!clip) return juce::Result::fail("Select a MIDI part before editing notes.");
    if (values.empty())
        return juce::Result::ok();
    // D46: values arrive in the editor frame; new notes always go into the active part.
    auto& history = edit->getUndoManager();
    TakeFocus focus(*this, history, clip.get());
    const auto oldPartStart = selectedPartStartInBeats();
    const auto toLocal = editorOriginInBeats() - oldPartStart;
    const auto lead = partLeadInBeats(*clip);
    auto& sequence = clip->getSequence();
    double minimumStart = 0.0, maximumEnd = 0.0;
    for (auto* note : sequence.getNotes())
    {
        const auto localStart = note->getStartBeat().inBeats() - lead;
        if (localStart < -1.0e-6) continue;
        minimumStart = std::min(minimumStart, localStart);
        maximumEnd = std::max(maximumEnd, localStart + note->getLengthBeats().inBeats());
    }
    for (const auto& value : values)
    {
        if (auto result = validateNoteFields(value); result.failed())
            return result;
        minimumStart = std::min(minimumStart, value.start + toLocal);
        maximumEnd = std::max(maximumEnd, value.start + toLocal + value.duration);
    }
    const auto growth = planPartGrowth(*clip, minimumStart, maximumEnd);
    if (!growth) return juce::Result::fail("Notes cannot start before the project start.");
    if (growth->grow)
    {
        auto p = directions::describe(*clip);
        const auto contentStart = clip->getContentStartBeat().inBeats();
        const bool hasOffset = clip->getPosition().getOffset() > te::TimeDuration();
        const bool withinLead = hasOffset && growth->start >= contentStart - 1.0e-9;
        const auto newStartTime = edit->tempoSequence.toTime(te::BeatPosition::fromBeats(growth->start));
        p.start = growth->start; p.end = growth->start + growth->length;
        p.offsetSeconds = withinLead ? std::max(0.0, (clip->getPosition().getOffset() + (newStartTime - clip->getPosition().getStart())).inSeconds()) : 0.0;
        const auto seqShift = withinLead ? 0.0 : (hasOffset ? std::max(0.0, contentStart - growth->start) : growth->shift);
        if (seqShift > 1.0e-9) p.changes = directions::shifted(p.changes, seqShift, false, 0, 0);
        if (auto result = directions::preflight(*edit, { p }); result.failed()) return result;
    }
    focus.begin(undoName);
    if (growth->grow)
        applyNoteDrivenPartGrowth(*clip, growth->start, growth->length, growth->shift, history);
    const auto newContentStart = clip->getContentStartBeat().inBeats();
    added.clear();
    for (const auto& value : values)
        added.push_back(sequence.addNote(value.pitch, te::BeatPosition::fromBeats(oldPartStart + value.start + toLocal - newContentStart),
            te::BeatDuration::fromBeats(value.duration), value.velocity, 0, &history)->state);
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::editNotes(const std::vector<NoteEdit>& changes, const juce::String& undoName)
{
    return changeNotes(changes, undoName, nullptr);
}
juce::Result ProjectSession::duplicateNotes(const std::vector<NoteEdit>& copies, std::vector<juce::ValueTree>& added)
{
    std::vector<juce::ValueTree> made;
    const auto result = copies.empty() ? juce::Result::ok() : changeNotes(copies, "Duplicate notes", &made);
    if (result.wasOk()) added = std::move(made);
    return result;
}
// With `copies`, the changes become new notes beside their originals, which stay as they are.
juce::Result ProjectSession::changeNotes(const std::vector<NoteEdit>& changes, const juce::String& undoName, std::vector<juce::ValueTree>* copies)
{
    if (auto locked = clip ? partLocked(clip->state) : juce::Result::ok(); locked.failed()) return locked; // D81, D154
    if (!clip) return juce::Result::fail("Select a MIDI part before editing notes.");
    // D46: a change may touch notes of several selected parts; each stays in its own part and grows
    // on its own, all in one transaction. Values arrive in the editor frame.
    auto& history = edit->getUndoManager();
    TakeFocus focus(*this, history, clip.get());
    const auto origin = editorOriginInBeats();
    struct Target { te::MidiNote* note; NoteValue value; };
    std::map<te::MidiClip*, std::vector<Target>> byPart;
    std::unordered_set<te::MidiNote*> unique;
    bool differs = copies != nullptr;
    const auto selected = editorParts(true);
    for (const auto& change : changes)
    {
        if (auto result = validateNoteFields(change.value); result.failed())
            return result;
        te::MidiClip* owner = nullptr;
        te::MidiNote* note = nullptr;
        for (auto* part : selected)
            if ((note = part->getSequence().getNoteFor(change.identity)) != nullptr) { owner = part; break; }
        if (!note || !unique.insert(note).second)
            return juce::Result::fail("A note is missing or repeated in the selection.");
        if (auto locked = partLocked(owner->state); locked.failed()) return locked;
        auto local = change.value;
        local.start += origin - partStartInBeats(*owner);
        byPart[owner].push_back({ note, local });
        const auto lead = partLeadInBeats(*owner);
        differs |= NoteValue { note->getStartBeat().inBeats() - lead, note->getLengthBeats().inBeats(),
                               note->getNoteNumber(), note->getVelocity() } != local;
    }
    std::map<te::MidiClip*, PartGrowth> growths;
    std::map<te::MidiClip*, double> oldPartStarts;
    bool grow = false;
    for (auto& [part, targets] : byPart)
    {
        oldPartStarts[part] = partStartInBeats(*part);
        const auto lead = partLeadInBeats(*part);
        double minimumStart = 0.0, maximumEnd = 0.0;
        for (auto* note : part->getSequence().getNotes())
        {
            const auto localStart = note->getStartBeat().inBeats() - lead;
            auto value = NoteValue { localStart, note->getLengthBeats().inBeats(),
                                     note->getNoteNumber(), note->getVelocity() };
            bool targeted = false;
            for (const auto& target : targets)
                if (target.note == note && copies == nullptr) { value = target.value; targeted = true; }
            if (!targeted && localStart < -1.0e-6) continue;
            minimumStart = std::min(minimumStart, value.start);
            maximumEnd = std::max(maximumEnd, value.start + value.duration);
        }
        if (copies != nullptr)
            for (const auto& target : targets)
            {
                minimumStart = std::min(minimumStart, target.value.start);
                maximumEnd = std::max(maximumEnd, target.value.start + target.value.duration);
            }
        const auto growth = planPartGrowth(*part, minimumStart, maximumEnd);
        if (!growth) return juce::Result::fail("Notes cannot start before the project start.");
        growths[part] = *growth;
        grow |= growth->grow;
    }
    if (!differs && !grow)
        return juce::Result::ok();
    std::vector<directions::Part> articulationGrowth;
    for (const auto& [part, growth] : growths)
        if (growth.grow)
        {
            auto p = directions::describe(*part);
            const auto contentStart = part->getContentStartBeat().inBeats();
            const bool hasOffset = part->getPosition().getOffset() > te::TimeDuration();
            const bool withinLead = hasOffset && growth.start >= contentStart - 1.0e-9;
            const auto newStartTime = edit->tempoSequence.toTime(te::BeatPosition::fromBeats(growth.start));
            p.start = growth.start; p.end = growth.start + growth.length;
            p.offsetSeconds = withinLead ? std::max(0.0, (part->getPosition().getOffset() + (newStartTime - part->getPosition().getStart())).inSeconds()) : 0.0;
            const auto seqShift = withinLead ? 0.0 : (hasOffset ? std::max(0.0, contentStart - growth.start) : growth.shift);
            if (seqShift > 1.0e-9) p.changes = directions::shifted(p.changes, seqShift, false, 0, 0);
            articulationGrowth.push_back(std::move(p));
        }
    if (!articulationGrowth.empty())
        if (auto result = directions::preflight(*edit, articulationGrowth); result.failed()) return result;
    focus.begin(undoName);
    for (auto& [part, targets] : byPart)
    {
        const auto& growth = growths[part];
        if (growth.grow)
            applyNoteDrivenPartGrowth(*part, growth.start, growth.length, growth.shift, history);
        const auto newContentStart = part->getContentStartBeat().inBeats();
        const auto oldStart = oldPartStarts[part];
        for (const auto& target : targets)
        {
            const auto start = te::BeatPosition::fromBeats(oldStart + target.value.start - newContentStart);
            const auto length = te::BeatDuration::fromBeats(target.value.duration);
            if (copies != nullptr)
            {
                copies->push_back(part->getSequence().addNote(target.value.pitch, start, length, target.value.velocity, 0, &history)->state);
                continue;
            }
            target.note->setStartAndLength(start, length, &history);
            target.note->setNoteNumber(target.value.pitch, &history);
            target.note->setVelocity(target.value.velocity, &history);
        }
    }
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::deleteNotes(const std::vector<juce::ValueTree>& identities, const juce::String& undoName)
{
    if (auto locked = clip ? partLocked(clip->state) : juce::Result::ok(); locked.failed()) return locked; // D81, D154
    if (!clip) return juce::Result::fail("Select a MIDI part before editing notes.");
    auto& history = edit->getUndoManager();
    TakeFocus focus(*this, history, clip.get());
    std::vector<std::pair<te::MidiClip*, te::MidiNote*>> targets;
    std::unordered_set<te::MidiNote*> unique;
    const auto selected = editorParts(true);
    for (const auto& identity : identities)
    {
        te::MidiClip* owner = nullptr;
        te::MidiNote* note = nullptr;
        for (auto* part : selected)
            if ((note = part->getSequence().getNoteFor(identity)) != nullptr) { owner = part; break; }
        if (!note || !unique.insert(note).second)
            return juce::Result::fail("A note is missing or repeated in the selection.");
        if (auto locked = partLocked(owner->state); locked.failed()) return locked;
        targets.emplace_back(owner, note);
    }
    if (targets.empty())
        return juce::Result::ok();
    focus.begin(undoName);
    for (auto [part, note] : targets)
        part->getSequence().removeNote(*note, &history);
    modified = true;
    return juce::Result::ok();
}
namespace
{
constexpr double scissorTick = 1.0 / 960.0;
// Sorted cuts strictly inside (start, end), each at least one tick from the edges and from each other.
std::vector<double> cutsInside(std::vector<double> beats, double start, double end)
{
    std::sort(beats.begin(), beats.end());
    std::vector<double> kept;
    double previous = start;
    for (const auto beat : beats)
        if (beat - previous >= scissorTick - 1.0e-9 && end - beat >= scissorTick - 1.0e-9)
        {
            kept.push_back(beat);
            previous = beat;
        }
    return kept;
}
}

juce::Result ProjectSession::glueNotes(const std::vector<juce::ValueTree>& identities)
{
    if (auto locked = clip ? partLocked(clip->state) : juce::Result::ok(); locked.failed()) return locked; // D81, D154
    if (!clip) return juce::Result::fail("Select a MIDI part before editing notes.");
    const auto selected = editorParts(true);
    // Grouped by part and pitch, each group in start order.
    std::map<std::pair<te::MidiClip*, int>, std::vector<te::MidiNote*>> groups;
    for (const auto& identity : identities)
        for (auto* part : selected)
            if (auto* note = part->getSequence().getNoteFor(identity))
            {
                groups[{ part, note->getNoteNumber() }].push_back(note);
                break;
            }
    std::erase_if(groups, [](const auto& entry) { return entry.second.size() < 2; });
    if (groups.empty()) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    TakeFocus focus(*this, history, clip.get());
    focus.begin("Glue notes");
    for (auto& [key, notes] : groups)
    {
        std::sort(notes.begin(), notes.end(), [](auto* a, auto* b) { return a->getStartBeat() < b->getStartBeat(); });
        double end = 0;
        for (auto* note : notes) end = std::max(end, (note->getStartBeat() + note->getLengthBeats()).inBeats());
        auto* first = notes.front();
        const auto start = first->getStartBeat().inBeats();
        first->setStartAndLength(te::BeatPosition::fromBeats(start), te::BeatDuration::fromBeats(end - start), &history);
        for (size_t i = 1; i < notes.size(); ++i) key.first->getSequence().removeNote(*notes[i], &history);
    }
    modified = true;
    return juce::Result::ok();
}
juce::ValueTree ProjectSession::nextNoteOfPitch(const juce::ValueTree& identity) const
{
    for (auto* part : editorParts(true))
        if (auto* note = part->getSequence().getNoteFor(identity))
        {
            te::MidiNote* next = nullptr;
            for (auto* other : part->getSequence().getNotes())
                if (other != note && other->getNoteNumber() == note->getNoteNumber() && other->getStartBeat() > note->getStartBeat()
                    && (next == nullptr || other->getStartBeat() < next->getStartBeat()))
                    next = other;
            return next != nullptr ? next->state : juce::ValueTree();
        }
    return {};
}
juce::Result ProjectSession::copyNotes(const std::vector<juce::ValueTree>& identities)
{
    std::vector<NoteValue> values;
    for (const auto& note : notes())
        if (std::find(identities.begin(), identities.end(), note.identity) != identities.end()) values.push_back(note.value);
    if (values.empty()) return juce::Result::fail("Select notes to copy.");
    double first = values.front().start;
    for (const auto& value : values) first = std::min(first, value.start);
    auto& copied = host->clipboard->notes;
    copied.clear();
    for (const auto& value : values) copied.push_back({ value.start - first, value.duration, value.pitch, value.velocity });
    return juce::Result::ok();
}
bool ProjectSession::canPasteNotes() const { return !host->clipboard->notes.empty() && clip != nullptr; }
juce::Result ProjectSession::pasteNotes(double at, std::vector<juce::ValueTree>& added)
{
    const auto& copied = host->clipboard->notes;
    if (copied.empty()) return juce::Result::fail("Copy notes first.");
    std::vector<NoteValue> values;
    for (const auto& note : copied) values.push_back({ std::max(0.0, at) + note.start, note.duration, note.pitch, note.velocity });
    return addNotes(values, added, "Paste notes");
}
juce::Result ProjectSession::splitNotes(const std::vector<juce::ValueTree>& identities, const std::vector<double>& beats)
{
    if (auto locked = clip ? partLocked(clip->state) : juce::Result::ok(); locked.failed()) return locked; // D81, D154
    if (!clip) return juce::Result::fail("Select a MIDI part before editing notes.");
    auto& history = edit->getUndoManager();
    TakeFocus focus(*this, history, clip.get());
    const auto origin = editorOriginInBeats();
    const auto selected = editorParts(true);
    struct Job { te::MidiClip* part; te::MidiNote* note; std::vector<double> cuts; };
    std::vector<Job> jobs;
    for (const auto& identity : identities)
    {
        te::MidiClip* owner = nullptr;
        te::MidiNote* note = nullptr;
        for (auto* part : selected)
            if ((note = part->getSequence().getNoteFor(identity)) != nullptr) { owner = part; break; }
        if (!note) return juce::Result::fail("Note not found.");
        if (auto locked = partLocked(owner->state); locked.failed()) return locked;
        const auto shift = origin - partStartInBeats(*owner) + partLeadInBeats(*owner);
        const auto start = note->getStartBeat().inBeats();
        std::vector<double> local;
        for (const auto beat : beats) local.push_back(beat + shift);
        if (auto cuts = cutsInside(local, start, start + note->getLengthBeats().inBeats()); !cuts.empty())
            jobs.push_back({ owner, note, std::move(cuts) });
    }
    if (jobs.empty()) return juce::Result::ok();
    focus.begin("Split notes");
    for (const auto& job : jobs)
    {
        const auto start = job.note->getStartBeat().inBeats();
        const auto end = start + job.note->getLengthBeats().inBeats();
        const auto pitch = job.note->getNoteNumber(), velocity = job.note->getVelocity(), colour = job.note->getColour();
        job.note->setStartAndLength(te::BeatPosition::fromBeats(start), te::BeatDuration::fromBeats(job.cuts.front() - start), &history);
        for (size_t i = 0; i < job.cuts.size(); ++i)
        {
            const auto to = i + 1 < job.cuts.size() ? job.cuts[i + 1] : end;
            job.part->getSequence().addNote(pitch, te::BeatPosition::fromBeats(job.cuts[i]),
                te::BeatDuration::fromBeats(to - job.cuts[i]), velocity, colour, &history);
        }
    }
    modified = true;
    return juce::Result::ok();
}

bool ProjectSession::splitCrossesNotes(const std::vector<juce::ValueTree>& identities, const std::vector<double>& beats) const
{
    for (const auto& identity : identities)
        if (auto* part = findPart(identity))
        {
            const auto start = partStartInBeats(*part);
            const auto contentStart = part->getContentStartBeat().inBeats();
            for (const auto cut : cutsInside(beats, start, start + clipBeats(*part)))
                for (auto* note : part->getSequence().getNotes())
                {
                    const auto from = contentStart + note->getStartBeat().inBeats();
                    if (from < cut - 1.0e-6 && from + note->getLengthBeats().inBeats() > cut + 1.0e-6) return true;
                }
        }
    return false;
}

juce::Result ProjectSession::splitParts(const std::vector<juce::ValueTree>& identities, const std::vector<double>& beats, bool cutNotes)
{
    for (const auto& candidate : identities)
    {
        if (partFrozen(candidate)) return juce::Result::fail(frozenMessage); // D81
        // D154: an orchestrated part is only cut together with every part linked to it (a cut through the whole project).
        const auto link = orchestra::linkOf(candidate);
        const auto among = [&](const juce::ValueTree& part) { return std::find(identities.begin(), identities.end(), part) != identities.end(); };
        if (link.linked() && !among(orchestra::sourceOf(link.item))) return juce::Result::fail(orchestra::linkedMessage);
        if (const auto linked = link.source ? orchestra::linkedParts(candidate) : std::vector<juce::ValueTree>(); !std::all_of(linked.begin(), linked.end(), among))
            return juce::Result::fail(orchestra::sourceCutMessage);
    }
    struct Job { te::MidiClip* part; std::vector<double> cuts; };
    std::vector<Job> jobs;
    struct AudioJob { te::WaveAudioClip* part; std::vector<double> cuts; };
    std::vector<AudioJob> audioJobs;
    for (const auto& identity : identities)
    {
        if (auto* audio = findAudioPart(identity))
        {
            const auto range = edit->tempoSequence.toBeats(audio->getPosition().time);
            if (auto cuts = cutsInside(beats, range.getStart().inBeats(), range.getEnd().inBeats()); !cuts.empty())
                audioJobs.push_back({ audio, std::move(cuts) });
            continue;
        }
        auto* part = findPart(identity);
        if (!part) return juce::Result::fail("Part no longer exists.");
        const auto start = partStartInBeats(*part);
        if (auto cuts = cutsInside(beats, start, start + clipBeats(*part)); !cuts.empty())
            jobs.push_back({ part, std::move(cuts) });
    }
    if (jobs.empty() && audioJobs.empty()) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    std::vector<directions::Part> articulationPieces;
    for (const auto& job : jobs)
    {
        const auto original = directions::describe(*job.part);
        auto from = original.start;
        for (const auto cut : job.cuts)
        {
            articulationPieces.push_back(directions::slice(original, from, cut, edit->tempoSequence));
            from = cut;
        }
        articulationPieces.push_back(directions::slice(original, from, original.end, edit->tempoSequence));
    }
    if (auto result = directions::preflight(*edit, articulationPieces); result.failed()) return result;
    history.beginNewTransaction(jobs.empty() ? "Split audio parts" : audioJobs.empty() ? "Split MIDI parts" : "Split parts");
    // D05: Tracktion's split keeps each audio piece's offset into the file, so the pieces play as the whole did.
    for (const auto& job : audioJobs)
    {
        // D87: every piece of an ARA part keeps the plugin's edits; Tracktion restores them from this capture.
        if (auto* audio = dynamic_cast<te::AudioClipBase*>(job.part); audio != nullptr && audio->isUsingARA()) audio->captureARAStateToValueTree();
        te::Clip* piece = job.part;
        for (const auto cut : job.cuts)
        {
            piece = job.part->getClipTrack()->splitClip(*piece, edit->tempoSequence.toTime(te::BeatPosition::fromBeats(cut)));
            if (!piece) return juce::Result::fail("Could not split the part.");
        }
    }
    // D70: Tracktion gives the cut edges no fade; a crossfade at the outer edges stays with its piece.
    if (!audioJobs.empty()) reconcileCrossfades();
    for (const auto& job : jobs)
    {
        auto* track = job.part->getClipTrack();
        std::vector<te::MidiClip*> pieces { job.part };
        for (const auto cut : job.cuts)
        {
            auto* right = dynamic_cast<te::MidiClip*>(track->splitClip(*pieces.back(), edit->tempoSequence.toTime(te::BeatPosition::fromBeats(cut))));
            if (!right) return juce::Result::fail("Could not split the part.");
            pieces.push_back(right);
        }
        // Tracktion copies the whole sequence into every piece: keep each piece's own notes and
        // controllers, and give the later pieces offset 0 so note starts stay part-local.
        for (size_t i = 0; i < pieces.size(); ++i)
        {
            auto* piece = pieces[i];
            const bool first = i == 0, last = i + 1 == pieces.size();
            auto& sequence = piece->getSequence();
            const auto from = piece->getContentBeatAtTime(piece->getPosition().getStart()).inBeats();
            const auto to = piece->getContentBeatAtTime(piece->getPosition().getEnd()).inBeats();
            struct Whole { int pitch, velocity, colour; double start, length; };
            std::vector<Whole> whole;
            if (!cutNotes)
            {
                // A note belongs to the piece it starts in; a crossing one is restored whole afterwards.
                std::vector<te::MidiNote*> foreign;
                for (auto* note : sequence.getNotes())
                {
                    const auto start = note->getStartBeat().inBeats(), end = start + note->getLengthBeats().inBeats();
                    if (!first && start < from - 1.0e-6) foreign.push_back(note);
                    else if (!last && start < to - 1.0e-6 && end > to + 1.0e-6)
                        whole.push_back({ note->getNoteNumber(), note->getVelocity(), note->getColour(),
                                          start - (first ? 0.0 : from), end - start });
                }
                for (auto* note : foreign) sequence.removeNote(*note, &history);
            }
            const auto contentStart = piece->getContentStartBeat().inBeats();
            // D66: each piece keeps the parked takes that start inside it, moved as its notes are.
            takes::keepWithin(piece->state, from, to, &history);
            if (!first || !last) piece->trimBeyondEnds(!first, !last, &history);
            takes::shift(piece->state, contentStart - piece->getContentStartBeat().inBeats(), &history);
            moveRegionAutomation(*piece, contentStart - piece->getContentStartBeat().inBeats(), true, history);
            directions::rebase(*piece, contentStart, true, history, !first);
            for (const auto& item : whole)
                for (auto* note : sequence.getNotes())
                    if (note->getNoteNumber() == item.pitch && std::abs(note->getStartBeat().inBeats() - item.start) < 1.0e-6)
                    {
                        note->setStartAndLength(te::BeatPosition::fromBeats(item.start), te::BeatDuration::fromBeats(item.length), &history);
                        break;
                    }
        }
    }
    if (!audioJobs.empty()) reconcileAra(); // D87: the pieces of an ARA part are live at once
    restoreSelection();
    modified = true;
    return juce::Result::ok();
}

namespace
{
// A step is found again by the time of the transaction on top of it, and JUCE stamps transactions to the
// millisecond. Waiting for the next one on both sides keeps any other transaction from sharing a step's time.
void waitForNewMillisecond()
{
    const auto now = juce::Time::currentTimeMillis();
    while (juce::Time::currentTimeMillis() <= now) juce::Thread::sleep(1);
}
// The tracks Tracktion will reorder: those that gain or lose a part, or have one moved or resized.
struct ClipChanges : juce::ValueTree::Listener
{
    std::vector<juce::ValueTree> tracks;
    void note(const juce::ValueTree& track, const juce::ValueTree& clip)
    {
        if (tracktion::Clip::isClipState(clip) && std::find(tracks.begin(), tracks.end(), track) == tracks.end()) tracks.push_back(track);
    }
    void valueTreeChildAdded(juce::ValueTree& parent, juce::ValueTree& child) override { note(parent, child); }
    void valueTreeChildRemoved(juce::ValueTree& parent, juce::ValueTree& child, int) override { note(parent, child); }
    void valueTreePropertyChanged(juce::ValueTree& tree, const juce::Identifier& id) override
    {
        if (id == tracktion::IDs::start || id == tracktion::IDs::length) note(tree.getParent(), tree);
    }
};
}
bool ProjectSession::runUndoStep(const juce::String& name, const std::function<bool()>& change)
{
    endChannelGesture();
    endTrackStateGesture();
    auto* document = edit.get();
    auto* history = &document->getUndoManager();
    waitForNewMillisecond();
    history->beginNewTransaction(name);
    const int before = history->getUndoDescriptions().size();
    ClipChanges clips;
    auto state = document->state;
    state.addListener(&clips);
    const bool ok = change();
    state.removeListener(&clips);
    waitForNewMillisecond();
    if (edit.get() != document) return ok; // the change opened another document, with its own history
    // Sorted here, or Tracktion's later sort becomes a step of its own that Undo undoes and Tracktion redoes.
    ClipOrder order;
    for (auto& track : clips.tracks)
        if (track.getParent().isValid()) track.sort(order, history, true);
    history->beginNewTransaction();
    const int made = history->getUndoDescriptions().size() - before;
    if (made <= 0) return ok;
    if (!ok)
    {
        for (int i = 0; i < made; ++i) undoTransaction();
        return false;
    }
    undoSteps.push_back({ name, history->getTimeOfUndoTransaction(), {}, before + made, made });
    return true;
}
const ProjectSession::UndoStep* ProjectSession::undoStepOnTop(bool redo) const
{
    auto& history = edit->getUndoManager();
    if (redo ? !history.canRedo() : !history.canUndo()) return nullptr;
    const auto time = redo ? history.getTimeOfRedoTransaction() : history.getTimeOfUndoTransaction();
    const int depth = history.getUndoDescriptions().size();
    for (auto step = undoSteps.rbegin(); step != undoSteps.rend(); ++step)
        if (redo ? step->redoTop == time && step->depth - step->transactions == depth
                 : step->undoTop == time && step->depth == depth)
            return &*step;
    return nullptr;
}
bool ProjectSession::undo()
{
    edit->getUndoManager().beginNewTransaction();
    auto* step = const_cast<UndoStep*>(undoStepOnTop(false));
    const int count = step != nullptr ? step->transactions : 1;
    for (int i = 0; i < count; ++i)
        if (!undoTransaction()) return false;
    if (step != nullptr) step->redoTop = edit->getUndoManager().getTimeOfRedoTransaction();
    return true;
}
bool ProjectSession::redo()
{
    const auto* step = undoStepOnTop(true);
    const int count = step != nullptr ? step->transactions : 1;
    for (int i = 0; i < count; ++i)
        if (!redoTransaction()) return false;
    return true;
}
bool ProjectSession::undoTransaction()
{
    tapSequence.reset();
    tapInhibitor.reset();
    endChannelGesture();
    endTrackStateGesture();
    stop();
    endTakeSolos(); // D76: the history holds the comp, never a solo
    edit->getUndoManager().beginNewTransaction();
    std::set<const te::Plugin*> externalBefore;
    for (auto* p : te::getAllPlugins(*edit, true))
        if (dynamic_cast<te::ExternalPlugin*>(p) != nullptr) externalBefore.insert(p);
    {
        // D87: an undone step may take a part out of ARA; its proxy must not outlive it in the playback graph.
        const std::optional<AraGraphRelease> release = captureAraEdits() ? std::optional<AraGraphRelease>(std::in_place, *this) : std::nullopt;
        if (!edit->getUndoManager().undo()) return false;
        reconcileAra(); // restored ARA parts get their plugin and its edits back
    }
    for (auto* p : te::getAllPlugins(*edit, true))
        if (dynamic_cast<te::ExternalPlugin*>(p) != nullptr && externalBefore.count(p) == 0)
            pluginsNeedingFlush.addIfNotAlreadyThere(p->itemID);
    // Restored state can carry ordinal route numbers from another track order.
    reconcileRouting();
    reconnectRegionAutomation();
    restoreSelection();
    resumeWarpRenders(); // D73: a part's source follows its restored warp markers
    stop();
    // D90: restored loop locators reach the transport now, not only at the next play.
    if (loopEnabled) applyLoopRange();
    updateAudioInputs();
    reconcileFreezes(false); // D81: a restored freeze without its file plays live
    reconcileDisabled(); // D83: the plugins follow the restored flags
    reconcileOutputs(); // D150
    edit->restartPlayback();
    updateLowLatency();
    syncMacrosFromState();
    refreshChordPlayback();
    modified = true;
    return true;
}
bool ProjectSession::redoTransaction()
{
    tapSequence.reset();
    tapInhibitor.reset();
    endTrackStateGesture();
    cancelInstrumentLoad();
    stop();
    endTakeSolos();
    std::set<const te::Plugin*> externalBefore;
    for (auto* p : te::getAllPlugins(*edit, true))
        if (dynamic_cast<te::ExternalPlugin*>(p) != nullptr) externalBefore.insert(p);
    {
        const std::optional<AraGraphRelease> release = captureAraEdits() ? std::optional<AraGraphRelease>(std::in_place, *this) : std::nullopt;
        if (!edit->getUndoManager().redo()) return false;
        reconcileAra();
    }
    for (auto* p : te::getAllPlugins(*edit, true))
        if (dynamic_cast<te::ExternalPlugin*>(p) != nullptr && externalBefore.count(p) == 0)
            pluginsNeedingFlush.addIfNotAlreadyThere(p->itemID);
    reconcileRouting();
    reconnectRegionAutomation();
    restoreSelection();
    resumeWarpRenders(); // D73: a part's source follows its restored warp markers
    stop();
    // D90: restored loop locators reach the transport now, not only at the next play.
    if (loopEnabled) applyLoopRange();
    updateAudioInputs();
    reconcileFreezes(false); // D81: a restored freeze without its file plays live
    reconcileDisabled(); // D83: the plugins follow the restored flags
    reconcileOutputs(); // D150
    edit->restartPlayback();
    updateLowLatency();
    syncMacrosFromState();
    refreshChordPlayback();
    modified = true;
    return true;
}
bool ProjectSession::canUndo() const { return edit->getUndoManager().canUndo(); }
bool ProjectSession::canRedo() const { return edit->getUndoManager().canRedo(); }
juce::String ProjectSession::undoDescription() const
{
    const auto* step = undoStepOnTop(false);
    return step != nullptr ? step->name : edit->getUndoManager().getUndoDescription();
}
juce::String ProjectSession::redoDescription() const
{
    const auto* step = undoStepOnTop(true);
    return step != nullptr ? step->name : edit->getUndoManager().getRedoDescription();
}
}
