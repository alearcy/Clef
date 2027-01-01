#include "TransposeLane.h"
#include "MainComponent.h"
#include "ArticulationLibrariesPage.h"
#include "TranscriptionViews.h"
#include "AudioSettingsPanel.h"
#include "SidechainHeader.h"
#include "ChordLane.h"

namespace composer
{
MainComponent::CommandContext MainComponent::commandContext() const
{
    if (commandContextOverride) return *commandContextOverride;
    if (commandPalette && commandPalette->isVisible()) return paletteContext;
    auto* focused = juce::Component::getCurrentlyFocusedComponent();
    if (dynamic_cast<juce::TextEditor*>(focused)) return CommandContext::text;
    if (focused && rackEditor.owns(focused)) return CommandContext::racks; // the tab or a detached rack window
    if (focused && roll.isVisible() && (&roll == focused || roll.isParentOf(focused))) return CommandContext::notes;
    // D154: the Orchestra covers the arrangement, so no key reaches the parts and tracks under it.
    if (centreView() == CentreView::orchestra || (focused && orchestraView->isParentOf(focused)) || focused == orchestraView.get()) return CommandContext::orchestra;
    if (arrangement.tempoKeysTarget()) return CommandContext::tempo;
    if (arrangement.markerKeysTarget()) return CommandContext::markers;
    if (arrangement.chordKeysTarget()) return CommandContext::chords;
    if (arrangement.noteKeysTarget()) return CommandContext::inlineNotes;
    return arrangement.partKeysTarget() ? CommandContext::parts : CommandContext::tracks;
}
bool MainComponent::dispatchCommandKey(const juce::KeyPress& key, CommandContext context)
{
    if (commandPalette && commandPalette->isVisible()) return false;
    if (session.learningTapTrigger() && key.getKeyCode() == juce::KeyPress::escapeKey)
    { session.learnTapTrigger(false); showStatus("MIDI tap learning cancelled"); return true; }
    const juce::ScopedValueSetter<std::optional<CommandContext>> scope(commandContextOverride, context);
    return commands.dispatch(key);
}
void MainComponent::initialiseCommands()
{
    const int cmd = juce::ModifierKeys::commandModifier, shift = juce::ModifierKeys::shiftModifier,
              alt = juce::ModifierKeys::altModifier, ctrl = juce::ModifierKeys::ctrlModifier;
    const auto key = [](int code, int modifiers = 0) { return juce::KeyPress(code, modifiers, 0); };
    const auto editable = [this] { return commandContext() != CommandContext::text; };
    const auto hasPart = [this, editable] { return editable() && session.selectedPart().isValid(); };
    // D05: the arrangement's part actions (copy, duplicate, delete, rename) also act on audio parts.
    const auto hasArrangementPart = [this, editable] { return editable() && session.activeArrangementPart().isValid(); };
    const auto hasTrack = [this, editable] { return editable() && session.selectedTrackIdentity().isValid(); };
    // D100: MIDI-track actions (instrument, MIDI input, MIDI parts) and audio-track actions (audio input);
    // FX returns, buses and the master are neither.
    const auto midiTrack = [this, hasTrack] { return hasTrack() && trackKind::isMidi(session.selectedTrackIdentity()); };
    const auto audioTrack = [this, hasTrack] { return hasTrack() && trackKind::isAudio(session.selectedTrackIdentity()); };
    const auto musicalTrack = [this, hasTrack] { return hasTrack() && session.canHoldParts(session.selectedTrackIdentity()); };
    const auto notes = [this, hasPart]
    {
        const auto context = commandContext();
        return hasPart() && ((editorOpen && context == CommandContext::notes) || context == CommandContext::inlineNotes);
    };
    // D112: a range of the arrangement that holds time, while the arrangement has the keys.
    const auto hasRange = [this, editable]
    {
        if (!editable() || commandContext() != CommandContext::parts) return false;
        const auto range = session.rangeSelection();
        return (range && !range->cursor()) || session.timelineSelection().has_value(); // D113: the timeline selection takes the same commands
    };
    const auto selection = [this, hasArrangementPart, notes, hasRange]
    {
        return notes() ? !roll.selectedNotes().empty() : hasRange() || (hasArrangementPart() && commandContext() == CommandContext::parts);
    };
    const auto arrange = [this](int id) { return [this, id] { arrangement.performCommand(id); }; };
    std::vector<Commands::Entry> entries;
    const auto add = [&](int id, juce::String name, juce::String category, juce::String description,
                         juce::Array<juce::KeyPress> defaults, std::function<void()> run,
                         std::function<bool()> enabled = {})
    { entries.push_back({id, std::move(name), std::move(category), std::move(description), std::move(defaults), std::move(run), std::move(enabled)}); };
    // D103: the step keys come first, so while step input is on they win over the commands that share
    // their keys (D48); off, they are unavailable and those commands run as usual.
    const auto stepOn = [this] { return stepInput.active(); };
    add(command::stepRest, "Step input: rest", "Piano Roll", "Advance the step cursor one step without a note", {key(juce::KeyPress::rightKey)},
        [this] { stepAction([this] { return stepInput.rest(); }); }, stepOn);
    add(command::stepTie, "Step input: tie", "Piano Roll", "Lengthen the last step's notes by one step and advance", {key(juce::KeyPress::rightKey, shift)},
        [this] { stepAction([this] { return stepInput.tie(); }); }, stepOn);
    add(command::stepBack, "Step input: back", "Piano Roll", "Remove the last step's notes (or rest) and move the cursor back to its start",
        {key(juce::KeyPress::backspaceKey)}, [this] { stepAction([this] { return stepInput.back(); }); }, stepOn);
    add(command::stepDotted, "Step input: dotted", "Piano Roll", "Toggle the dotted step length", {key('.')},
        [this] { auto s = stepInput.settings; s.feel = s.feel == grid::Feel::dotted ? grid::Feel::straight : grid::Feel::dotted; setStepSettings(s); resized(); }, stepOn);
    add(command::stepTriplet, "Step input: triplet", "Piano Roll", "Toggle the triplet step length", {key('T')},
        [this] { auto s = stepInput.settings; s.feel = s.feel == grid::Feel::triplet ? grid::Feel::straight : grid::Feel::triplet; setStepSettings(s); resized(); }, stepOn);
    for (int i = 0; i < 7; ++i)
    {
        const int value = 1 << i;
        add(command::stepLength1 + i, "Step input: length 1/" + juce::String(value), "Piano Roll", "Set the step length to 1/" + juce::String(value),
            {key('1' + i)}, [this, value] { auto s = stepInput.settings; s.value = value; setStepSettings(s); }, stepOn);
    }
    // D111: another project cannot be opened while this one records.
    const auto unrecorded = [this] { return !tabs || !session.isRecording(); };
    add(command::palette, "Search actions", "Application", "Quick command palette Spotlight search", {key('P', cmd | shift)}, [this] { showCommandPalette(); });
    add(command::keybindings, "Configure keyboard shortcuts", "Application", "Edit keybindings and reset defaults", {key('K', cmd | alt)}, [this] { showKeybindings(); });
    add(command::newDocument, juce::String::fromUTF8("New…"), "File", "Choose a template (the default is selected) and create a document", {key('N', cmd)}, [this] { this->newDocument(); }, unrecorded);
    add(command::newFromDefaultTemplate, "New from Default Template", "File", "Create a document from the default template, without the chooser", {},
        [this] { newFromDefaultTemplate(); }, [this, unrecorded] { return unrecorded() && loadingView == nullptr && !(chooserView && chooserView->isRecovery()); });
    add(command::saveAsTemplate, juce::String::fromUTF8("Save as Template…"), "File", "Save the open document as a project template", {},
        [this] { saveAsTemplate(); }, [this, editable] { return editable() && chooserView == nullptr && loadingView == nullptr; });
    add(command::editTemplate, juce::String::fromUTF8("Edit Template…"), "File", "Choose a template and open it for editing; Save writes it back", {},
        [this] { editTemplate(); }, [this, editable, unrecorded] { return unrecorded() && editable() && chooserView == nullptr && loadingView == nullptr; });
    const auto templatesShown = [this] { return chooserView && !chooserView->isRecovery() && chooserView->segment() == StartupChooser::Segment::templates; };
    add(command::setDefaultTemplate, "Templates: Set Selected as Default", "File", "Make the template selected in the chooser the default; Empty makes New start empty", {},
        [this] { if (const auto* row = chooserView->selectedTemplate()) handleTemplateAction(TemplateAction::setDefault, *row); },
        [this, templatesShown] { const auto* row = templatesShown() ? chooserView->selectedTemplate() : nullptr; return row != nullptr && row->kind != TemplateRow::Kind::category; });
    add(command::clearDefaultTemplate, "Templates: Clear Default", "File", "New starts empty again", {},
        [this] { setDefaultTemplate({}); }, [this] { return session.defaultTemplate() != juce::File(); });
    add(command::openDocument, "Open", "File", "Load a saved project", {key('O', cmd)}, [this] { this->openDocument(); }, unrecorded);
    add(command::save, "Save", "File", "Save project", {key('S', cmd)}, [this] { saveDocument(false); });
    add(command::saveAs, "Save as", "File", "Save project to another file", {key('S', cmd | shift)}, [this] { saveDocument(true); });
    add(command::closeDocument, "Close", "File", "Close the document and return to the startup chooser", {key('W', cmd)},
        [this] { this->closeDocument(); }, [this]
        {
            // D111: a tab showing a chooser closes too, unless it is the only tab with nothing behind it.
            const bool closable = chooserView == nullptr || (!chooserView->isRecovery()
                && (chooserView->purpose() != StartupChooser::Purpose::launch || (tabs && tabs->tabCount() > 1)));
            return closable && loadingView == nullptr && !session.isRecording();
        });
    const auto recoveryShown = [this]
    { return chooserView && chooserView->isRecovery() && !chooserView->hasDiscardQuestion(); };
    add(command::openRecoveryCopy, "Open recovery copy", "File", "Open the selected recovery as an unsaved session", {},
        [this] { openRecoveryCopy(); }, [this, recoveryShown] { return recoveryShown() && chooserView->canOpenSelected(); });
    add(command::discardRecoveryCopy, "Discard recovery copy", "File", "Remove the selected recovery copy after confirmation", {},
        [this] { discardRecoveryCopy(); }, [this, recoveryShown] { return recoveryShown() && chooserView->selectedFile() != juce::File(); });
    add(command::continueStartup, "Continue", "File", "Continue through normal startup and keep the recovery copies", {},
        [this] { continueStartup(recoveryInterrupted); }, recoveryShown);
    add(command::openRecentSession, "Open selected recent session", "File", "Open the session selected in the startup chooser", {},
        [this] { if (chooserView) chooserView->openSelected(); }, [this] { return chooserView != nullptr && !chooserView->isRecovery() && chooserView->segment() == StartupChooser::Segment::recent && chooserView->canOpenSelected(); });
    add(command::removeRecentSession, "Remove recent session from list", "File", "Remove the session selected in the startup chooser from the recent list; the file is kept", {},
        [this] { if (chooserView) chooserView->removeSelected(); }, [this] { return chooserView != nullptr && !chooserView->isRecovery() && chooserView->segment() == StartupChooser::Segment::recent && chooserView->selectedFile() != juce::File(); });
    add(command::clearRecentSessions, "Clear recent sessions", "File", "Empty the recent sessions list after a confirmation", {},
        [this] { clearRecentSessions(); }, [this] { return !session.recentDocuments().empty(); });
    add(command::undo, "Undo", "Edit", "Undo last project action", {key('Z', cmd)}, [this] { this->undo(); }, [this] { return session.canUndo(); });
    add(command::redo, "Redo", "Edit", "Redo project action", {key('Z', cmd | shift)}, [this] { this->redo(); }, [this] { return session.canRedo(); });
    add(command::playStop, "Play / Stop", "Transport", "Toggle playback", {key(juce::KeyPress::spaceKey)}, [this]
    {
        if (session.isPlaying()) stopButton.onClick(); else playButton.onClick();
    }, [this, editable] { return editable() && (session.isPlaying() || session.canPlay()); });
    add(command::stop, "Stop playback and recording", "Transport", "Stop transport and release held notes", {key(juce::KeyPress::spaceKey, shift)}, [this] { stopButton.onClick(); }, editable);
    add(command::start, "Go to project start", "Transport", "Move the playhead to the project start", {key(juce::KeyPress::homeKey)}, [this] { rewindButton.onClick(); }, editable);
    add(command::loopTransport, "Loop transport", "Transport", "Repeat the loop locators; without them, the selected part or the whole arrangement", {key('L')}, [this] { loopButton.onClick(); }, editable);
    add(command::tapTempo, "Tap tempo", "Transport", "Each tap is one beat of the meter's denominator; from the second tap the averaged tempo is written at the playhead", {key('T', shift)},
        [this] { if (showResult(session.tapTempo(juce::Time::getMillisecondCounterHiRes() * 0.001))) updateTransport(); }, editable);
    add(command::tapTempoLearn, "Tap tempo: learn MIDI trigger", "Transport", "The next note or CC from a MIDI input becomes the tap trigger; Escape cancels", {},
        [this]
        {
            const bool start = !session.learningTapTrigger();
            session.learnTapTrigger(start);
            showStatus(start ? "Play the note or move the controller that should tap the tempo | Escape cancels"
                             : "MIDI tap learning cancelled");
        });
    add(command::tapTempoClear, "Tap tempo: clear MIDI trigger", "Transport", "Remove the learned MIDI tap trigger", {},
        [this] { session.setTapTrigger(std::nullopt); showStatus("MIDI tap trigger removed"); },
        [this] { return session.tapTrigger().has_value(); });
    add(command::conductor, "Conductor", "Transport", "While on, taps during playback make the tempo follow and write it as ramps; the original tempo returns after the last tap", {},
        [this]
        {
            session.setConductorEnabled(!session.conductorEnabled());
            updateTransport();
            showStatus(session.conductorEnabled() ? "Conductor on: tap during playback to lead the tempo" : "Conductor off");
        }, editable);
    // D42 tempo track: the edits act on the tempo row; insertion and collapsing work from anywhere.
    add(command::insertTempoPoint, "Insert tempo point at playhead", "Tempo", "Add a tempo point at the playhead with the tempo there", {},
        [this] { arrangement.performCommand(command::insertTempoPoint); arrangement.focusTempo(); }, editable);
    add(command::editTempoPoint, juce::String::fromUTF8("Edit tempo point value…"), "Tempo", "Type the BPM of the selected tempo point; Enter commits, Escape cancels", {},
        arrange(command::editTempoPoint), [this] { return commandContext() == CommandContext::tempo && arrangement.tempoHasSelection(); });
    add(command::tempoPointRamp, "Tempo point: ramp to next", "Tempo", "Toggle the selected tempo points between a linear ramp to the next point and a step", {},
        arrange(command::tempoPointRamp), [this] { return commandContext() == CommandContext::tempo && arrangement.tempoHasSelection(); });
    add(command::collapseTempoTrack, "Collapse tempo track", "Tempo", "Collapse or expand the tempo row under the ruler", {},
        arrange(command::collapseTempoTrack), editable);
    // D45 markers: adding, navigation and the list work from anywhere; edits act on the selected markers.
    const auto markerSelection = [this, editable] { return editable() && arrangement.markerHasSelection(); };
    add(command::addMarkerAtPlayhead, "Add marker at playhead", "Markers", "Drop a point marker at the playhead on the focused marker track, also while playing or recording", {},
        [this] { arrangement.performCommand(command::addMarkerAtPlayhead); }, editable);
    add(command::previousMarker, "Go to previous marker", "Markers", "Move the playhead to the previous marker on any marker track", {},
        [this] { locateMarker(marker::previous(session.markers(), session.positionInBeats()), "No marker before the playhead"); }, editable);
    add(command::nextMarker, "Go to next marker", "Markers", "Move the playhead to the next marker on any marker track", {},
        [this] { locateMarker(marker::next(session.markers(), session.positionInBeats()), "No marker after the playhead"); }, editable);
    add(command::goToMarker, juce::String::fromUTF8("Go to marker…"), "Markers", "Type a marker id or part of its name to move the playhead there", {},
        [this] { showGoToMarker(); }, editable);
    for (int n = 1; n <= 9; ++n)
        add(command::goToMarker1 + n - 1, "Go to marker " + juce::String(n), "Markers", "Move the playhead to the marker with id " + juce::String(n), {},
            [this, n] { locateMarker(session.markerById(n), "There is no marker " + juce::String(n)); }, editable);
    add(command::addMarkerTrack, "Add marker track", "Markers", "Add a marker lane under the tempo row", {},
        [this] { arrangement.performCommand(command::addMarkerTrack); }, editable);
    add(command::showMarkerList, "Marker list", "Markers", "Open the table of every marker: edit id, name, position, anchor and colour", {},
        [this] { showMarkerList(); }, editable);
    add(command::renameMarker, "Rename marker", "Markers", "Edit the selected marker name inline; Enter commits, Escape cancels", {},
        arrange(command::renameMarker), markerSelection);
    add(command::toggleMarkerLock, "Lock marker to timecode", "Markers", "Keep the selected markers on their time when the tempo changes, or let them follow the bars again", {},
        arrange(command::toggleMarkerLock), markerSelection);
    add(command::setLoopToMarkerRange, "Set loop to marker range", "Markers", "Loop the selected range marker and turn looping on", {},
        arrange(command::setLoopToMarkerRange), markerSelection);
    // D45 follow-up: marker-track colour and order act on the focused marker track (else the first);
    // marker colours on the selected markers. Colours come from the same picker as track colours.
    const auto hasMarkerTrack = [this, editable] { return editable() && !session.markerLanes().empty(); };
    add(command::chooseMarkerTrackColour, "Choose marker track colour", "Markers", "Pick a colour for the focused marker track; its markers without their own colour use it", {},
        arrange(command::chooseMarkerTrackColour), hasMarkerTrack);
    add(command::resetMarkerTrackColour, "Reset marker track colour", "Markers", "Return the focused marker track to its default colour", {},
        arrange(command::resetMarkerTrackColour), hasMarkerTrack);
    add(command::moveMarkerTrackUp, "Move marker track up", "Markers", "Move the focused marker track one place up", {},
        arrange(command::moveMarkerTrackUp), hasMarkerTrack);
    add(command::moveMarkerTrackDown, "Move marker track down", "Markers", "Move the focused marker track one place down", {},
        arrange(command::moveMarkerTrackDown), hasMarkerTrack);
    add(command::chooseMarkerColour, "Choose marker colour", "Markers", "Pick a colour of their own for the selected markers", {},
        arrange(command::chooseMarkerColour), markerSelection);
    // D06.1 chords: adding works from anywhere; edits act on the chord lane's selection.
    const auto chordSelection = [this, editable] { return editable() && arrangement.chordHasSelection(); };
    add(command::addChordAtPlayhead, "Add chord at playhead", "Chords", "Add a one-bar chord at the playhead: the chord played on a MIDI input, else the tonic of the scale", {},
        arrange(command::addChordAtPlayhead), editable);
    add(command::editChord, juce::String::fromUTF8("Edit chord…"), "Chords", "Open the chord editor on the selected chord; Return commits, Escape cancels", {},
        arrange(command::editChord), [this, chordSelection] { return chordSelection() && arrangement.chordLane().selectedChords().size() == 1; });
    add(command::deleteChord, "Delete chord", "Chords", "Delete the selected chords from the chord track", {},
        arrange(command::deleteChord), chordSelection);
    add(command::addScaleChangeAtPlayhead, "Add scale change at playhead", "Chords", "Start a scale change at the playhead, carrying the scale in force; change its key and mode from its menu", {},
        arrange(command::addScaleChangeAtPlayhead), editable);
    add(command::toggleChordLaneArm, "Arm chord track", "Chords", "Record the chords played on any MIDI input onto the chord track", {},
        arrange(command::toggleChordLaneArm), [this, editable] { return editable() && !session.isRecording(); });
    add(command::collapseChordLane, "Collapse chord track", "Chords", "Collapse or expand the chord track under the marker tracks", {},
        arrange(command::collapseChordLane), [this, editable] { return editable() && session.chordLaneShown(); });
    add(command::showChordTrack, "Show chord track", "Chords", "Show or hide the chord track and its scale row under the marker tracks", {},
        arrange(command::showChordTrack), editable);
    // D06.2: from chords to notes, Play via and the inversion lock.
    const auto midiTrackSelected = [this] { return trackKind::isMidi(session.selectedTrackIdentity()); };
    add(command::writeChordsToTrack, juce::String::fromUTF8("Write chords to track…"), "Chords",
        "Write the selected chords (else those in the loop range) into the selected MIDI track, with a voicing and a rhythm", {},
        arrange(command::writeChordsToTrack), [this, editable] { return editable() && !arrangement.chordLane().chordsToWrite().empty(); });
    add(command::stampChord, "Stamp chord", "Chords",
        "Write the chord in force at the playhead into the open part, with the last voicing and rhythm", {},
        [this] { stampChord(); },
        [this, editable] { return editable() && session.selectedPart().isValid() && chord::at(session.chords(), session.positionInBeats()).has_value(); });
    add(command::playChordsViaSelectedTrack, "Play chords via selected track", "Chords",
        "Hear the chord track through the selected track's instrument, voiced with the last write settings", {},
        arrange(command::playChordsViaSelectedTrack), [editable, midiTrackSelected] { return editable() && midiTrackSelected(); });
    add(command::stopChordPlayback, "Stop chord playback (Play via None)", "Chords", "The chord track makes no sound again", {},
        arrange(command::stopChordPlayback), [this, editable] { return editable() && session.chordPlayVia().isValid(); });
    add(command::lockChordInversion, "Lock chord inversion", "Chords",
        "Keep the selected chords in the inversion set in Write chords to track; voice leading leads the next chord from them", {},
        arrange(command::lockChordInversion), chordSelection);
    // D78: the global transposition lane; edits act on its selection, the arrows on it else on the event in force.
    const auto transposeSelection = [this, editable] { return editable() && arrangement.transposeHasSelection(); };
    add(command::showTransposeTrack, "Show transposition track", "Transpose",
        "Show or hide the global Transpose lane under the chord track", {}, arrange(command::showTransposeTrack), editable);
    add(command::collapseTransposeLane, "Collapse transposition track", "Transpose", "Collapse or expand the Transpose lane", {},
        arrange(command::collapseTransposeLane), [this, editable] { return editable() && session.transposeLaneShown(); });
    add(command::addTranspositionAtPlayhead, "Add transposition event at playhead", "Transpose",
        "Start a transposition at the playhead, carrying the offset in force there; set it with Edit transposition", {},
        arrange(command::addTranspositionAtPlayhead), editable);
    add(command::editTransposition, juce::String::fromUTF8("Edit transposition…"), "Transpose",
        juce::String::fromUTF8("Set the selected event's offset with a slider, \xe2\x88\x92" "12 to +12 semitones"), {},
        arrange(command::editTransposition), [this, transposeSelection] { return transposeSelection() && arrangement.transposeLane().selectedEvents().size() == 1; });
    add(command::transpositionUp, "Transposition up a semitone", "Transpose",
        "Raise the selected transposition events, else the one in force at the playhead (one at bar 1 when there is none)", {},
        arrange(command::transpositionUp), editable);
    add(command::transpositionDown, "Transposition down a semitone", "Transpose",
        "Lower the selected transposition events, else the one in force at the playhead (one at bar 1 when there is none)", {},
        arrange(command::transpositionDown), editable);
    add(command::deleteTransposition, "Delete transposition event", "Transpose", "Delete the selected transposition events", {},
        arrange(command::deleteTransposition), transposeSelection);
    add(command::resetTransposition, juce::String::fromUTF8("Reset transposition…"), "Transpose",
        "Remove every transposition event, after asking; the project plays as written again", {},
        [this] { resetTransposition(); }, [this, editable] { return editable() && !session.transpositions().empty(); });
    add(command::toggleFollowTransposition, "Follow global transposition", "Tracks",
        "Turn off to play the selected tracks as written, whatever the Transpose lane says; on a folder it applies to its members", {},
        [this] { toggleFollowTransposition(); },
        [this] { return !session.isRecording() && (session.selectedFolder().isNotEmpty() || trackKind::isMidi(session.selectedTrackIdentity())
                                                   || trackKind::isAudio(session.selectedTrackIdentity())); });
    // D06.3: the piano roll's harmony view (saved with the document) and the chord track from notes.
    add(command::chordTrackFromSelection, "Chord track from selection", "Chords",
        "Write the chords heard in the selected notes (else the selected MIDI parts) on the chord track, one per change on the grid", {},
        [this] { chordTrackFromSelection(); },
        [this, editable] { return editable() && (!roll.selectedNotes().empty() || !session.selectedParts().empty()); });
    // D68: the voices of the selected notes (else of the selected MIDI parts) on new tracks, top first.
    add(command::splitChordIntoTracks, juce::String::fromUTF8("Split chord into tracks…"), "Chords",
        "Put each voice of the selected notes (else of the selected MIDI parts) on a new track below, top voice first", {},
        [this] { splitChordIntoTracks(); },
        [this, editable]
        {
            int voices = 0; // disabled while the notes are one voice
            return editable() && !session.isRecording() && session.voicesToSplit(splitSourceNotes(), voices).wasOk();
        });
    // D69: the selected notes (else the selected MIDI parts) onto the scale in force, ties downward.
    add(command::quantisePitchToScale, "Quantise pitch to scale", "Chords",
        "Move each out-of-scale note of the selected notes (else of the selected MIDI parts) to the nearest pitch of the scale in force, ties downward", {},
        [this] { quantisePitchToScale(); },
        [this, editable] { return editable() && !session.isRecording() && (!roll.selectedNotes().empty() || !session.selectedParts().empty()); });
    // D103: step input from a MIDI keyboard at the playhead, transport stopped.
    add(command::stepInput, "Step input", "Piano Roll", "Enter notes and chords from a MIDI keyboard at the playhead, one step at a time", {},
        [this] { toggleStepInput(); },
        [this, editable]
        {
            return stepInput.active() || (editable() && editorOpen && !session.racksShown()
                                          && session.selectedPart().isValid() && !session.isPlaying() && !session.isRecording());
        });
    // D102: the MIDI functions drawer. A function applies its pending preview, else runs at once.
    add(command::midiFunctions, "MIDI functions", "Piano Roll", "Expand or collapse the MIDI functions drawer at the left of the MIDI editor", {},
        [this]
        {
            auto settings = functionsDrawer.settings();
            settings.collapsed = !settings.collapsed;
            functionsDrawer.setSettings(settings);
            session.setMidiFunctionSettings(MidiFunctionsDrawer::toJson(settings));
            syncFunctionsDrawer();
            resized();
        },
        [this, editable] { return editable() && editorOpen && !session.racksShown(); });
    const auto functionAvailable = [this, editable]
    { return editable() && !session.isRecording() && ((editorOpen && !roll.selectedNotes().empty()) || !session.selectedParts().empty()); };
    add(command::midiQuantize, "Quantize", "Piano Roll",
        "Quantize the selected notes (else every note of the selected MIDI parts) with the drawer's grid, strength, swing, window and length; applies a pending preview", {},
        [this] { applyFunction(ProjectSession::MidiFunction::quantize); }, functionAvailable);
    add(command::midiHumanize, "Humanize", "Piano Roll",
        "Randomise timing, velocity and controllers of the selected notes (else of the selected MIDI parts) by the drawer's amounts; applies a pending preview", {},
        [this] { applyFunction(ProjectSession::MidiFunction::humanize); }, functionAvailable);
    add(command::midiTranspose, "Transpose", "Piano Roll",
        "Transpose the selected notes (else the selected MIDI parts) by the drawer's semitones (or scale degrees) and octaves; applies a pending preview", {},
        [this] { applyFunction(ProjectSession::MidiFunction::transpose); }, functionAvailable);
    add(command::midiNoteOperator, "Note operator", "Piano Roll",
        "Split each selected note (else every note of the selected MIDI parts) into repeats: a count with a curve, or a grid; applies a pending preview", {},
        [this] { applyFunction(ProjectSession::MidiFunction::noteOperator); }, functionAvailable);
    add(command::midiStrum, "Strum", "Piano Roll",
        "Stagger each chord of the selected notes (else of the selected MIDI parts) by the drawer's direction and milliseconds per note; ends stay; applies a pending preview", {},
        [this] { applyFunction(ProjectSession::MidiFunction::strum); }, functionAvailable);
    add(command::transposeUpSemitone, "Transpose up a semitone", "Piano Roll", "The selected notes (else the selected MIDI parts) up one semitone", {},
        [this] { transposeStep(1, 0, false); }, functionAvailable);
    add(command::transposeDownSemitone, "Transpose down a semitone", "Piano Roll", "The selected notes (else the selected MIDI parts) down one semitone", {},
        [this] { transposeStep(-1, 0, false); }, functionAvailable);
    add(command::transposeUpOctave, "Transpose up an octave", "Piano Roll", "The selected notes (else the selected MIDI parts) up one octave", {},
        [this] { transposeStep(0, 1, false); }, functionAvailable);
    add(command::transposeDownOctave, "Transpose down an octave", "Piano Roll", "The selected notes (else the selected MIDI parts) down one octave", {},
        [this] { transposeStep(0, -1, false); }, functionAvailable);
    add(command::transposeUpDegree, "Transpose up a scale degree", "Piano Roll",
        "The selected notes (else the selected MIDI parts) up one degree of the scale in force at each note", {},
        [this] { transposeStep(1, 0, true); }, functionAvailable);
    add(command::transposeDownDegree, "Transpose down a scale degree", "Piano Roll",
        "The selected notes (else the selected MIDI parts) down one degree of the scale in force at each note", {},
        [this] { transposeStep(-1, 0, true); }, functionAvailable);
    const auto rollView = [this](std::function<void()> change) { return [this, change] { change(); syncHarmonyControls(); }; };
    add(command::toggleNotePreview, "Toggle note preview", "Piano Roll",
        "Hear notes and keys as they are clicked, moved in pitch or drawn in the MIDI editor", {},
        rollView([this]
        {
            session.setNotePreview(!session.notePreview());
            showStatus(session.notePreview() ? "Note preview on" : "Note preview off");
        }));
    add(command::toggleScaleRows, "Toggle scale rows", "Chords",
        "Shade the piano-roll rows outside the scale in force and mark the in-scale keys on the keybed", {},
        rollView([this] { roll.toggleScaleRows(); }), editable);
    add(command::toggleRollTransposeRow, "Show transposition row in piano roll", "Transpose",
        "Show or hide the piano roll's Transpose row above the articulations: the offset and sounding key the open part plays at", {},
        rollView([this] { roll.toggleTransposeRow(); }), editable);
    add(command::foldOff, "Fold off", "Chords", "Show every pitch row in the piano roll", {},
        rollView([this] { roll.setFold(chord::Fold::off); }), editable);
    add(command::foldToScale, "Fold to scale", "Chords", "Show only the rows of the scale in force (and any row holding a note)", {},
        rollView([this] { roll.setFold(chord::Fold::scale); }), editable);
    add(command::foldToUsedNotes, "Fold to used notes", "Chords", "Show only the pitches the open parts hold", {},
        rollView([this] { roll.setFold(chord::Fold::used); }), editable);
    add(command::resetMarkerColour, "Use marker track colour", "Markers", "The selected markers take their marker track's colour again", {},
        arrange(command::resetMarkerColour), markerSelection);
    // D90 locators: loop, punch and project ranges from the selection or the playhead.
    const auto withSelection = [this, editable] { return editable() && selectionRange().has_value(); };
    const auto locate = [this](locator::Kind kind, std::optional<locator::Range> range, const juce::String& done)
    {
        if (showResult(session.setLocators(kind, range))) { refresh(); showStatus(done); }
    };
    const auto loopBase = [this] { return session.loopLocators().value_or(session.automaticLoop()); };
    const auto punchBase = [this] { return session.punchRange().value_or(session.projectRange()); };
    add(command::setLoopFromSelection, "Set loop from selection", "Locators", "The loop locators span the selected notes or part", {},
        [this, locate] { locate(locator::Kind::loop, selectionRange(), "Loop set from the selection"); }, withSelection);
    add(command::setLoopStartAtPlayhead, "Set loop start at playhead", "Locators", "Move the loop start to the playhead", {},
        [this, locate, loopBase] { locate(locator::Kind::loop, locator::Range { session.positionInBeats(), loopBase().end }, "Loop start set"); }, editable);
    add(command::setLoopEndAtPlayhead, "Set loop end at playhead", "Locators", "Move the loop end to the playhead", {},
        [this, locate, loopBase] { locate(locator::Kind::loop, locator::Range { loopBase().start, session.positionInBeats() }, "Loop end set"); }, editable);
    add(command::clearLoop, "Clear loop", "Locators", "Remove the loop locators; the loop follows the selected part again", {},
        [locate] { locate(locator::Kind::loop, std::nullopt, "Loop locators cleared: the loop follows the selection"); },
        [this, editable] { return editable() && session.loopLocators().has_value(); });
    add(command::togglePunch, "Toggle punch", "Locators", "Record only between punch in and punch out", {},
        [this] { punchButton.onClick(); }, editable);
    add(command::setPunchFromSelection, "Set punch from selection", "Locators", "Punch in and out span the selected notes or part", {},
        [this, locate] { locate(locator::Kind::punch, selectionRange(), "Punch set from the selection"); }, withSelection);
    add(command::setPunchInAtPlayhead, "Set punch in at playhead", "Locators", "Move punch in to the playhead", {},
        [this, locate, punchBase] { locate(locator::Kind::punch, locator::Range { session.positionInBeats(), punchBase().end }, "Punch in set"); }, editable);
    add(command::setPunchOutAtPlayhead, "Set punch out at playhead", "Locators", "Move punch out to the playhead", {},
        [this, locate, punchBase] { locate(locator::Kind::punch, locator::Range { punchBase().start, session.positionInBeats() }, "Punch out set"); }, editable);
    add(command::clearPunch, "Clear punch", "Locators", "Remove punch in and out", {},
        [locate] { locate(locator::Kind::punch, std::nullopt, "Punch range cleared"); },
        [this, editable] { return editable() && session.punchRange().has_value(); });
    add(command::setProjectStartAtPlayhead, "Set project start at playhead", "Locators", "Back to start and the render begin at the playhead", {},
        [this] { if (showResult(session.setProjectStart(session.positionInBeats()))) { refresh(); showStatus("Project start set"); } }, editable);
    add(command::setProjectEndAtPlayhead, "Set project end at playhead", "Locators", "Playback stops and the render ends at the playhead", {},
        [this] { if (showResult(session.setProjectEnd(session.positionInBeats()))) { refresh(); showStatus("Project end set"); } }, editable);
    add(command::projectEndFollowsContent, "Project end follows content", "Locators", "The project end moves with the end of the last part again", {},
        [this] { if (showResult(session.setProjectEnd(std::nullopt))) { refresh(); showStatus("The project end follows the content"); } },
        [this, editable] { return editable() && !session.projectEndFollowsContent(); });
    add(command::metronome, "Toggle metronome", "Transport", "Click track that follows the tempo with a bar-one accent; its level lives in Audio settings", {key('K')}, [this] { metronomeButton.onClick(); }, editable);
    // Count-in beside the metronome: the click alone before the start position.
    for (const auto& [id, bars, label] : { std::tuple { command::countInOff, ProjectSession::CountIn::off, "Count-in: Off" },
                                           std::tuple { command::countInOneBar, ProjectSession::CountIn::oneBar, "Count-in: 1 bar" },
                                           std::tuple { command::countInTwoBars, ProjectSession::CountIn::twoBars, "Count-in: 2 bars" } })
        add(id, label, "Transport", "The click alone before Record (and Play, when chosen) starts", {},
            [this, bars = bars] { showResult(session.setCountIn(bars)); updateTransport(); },
            [this] { return !session.isPlaying() && !session.isRecording(); });
    add(command::toggleFollowPlayhead, "Follow playhead", "View", juce::String::fromUTF8("Arrangement and piano roll scroll to keep the playhead in view (Settings › General)"), {},
        [this] { showResult(session.setFollowPlayhead(!session.followPlayhead())); showStatus(session.followPlayhead() ? "Follow playhead on" : "Follow playhead off"); });
    add(command::toggleContinuousScrolling, "Continuous scrolling", "View", juce::String::fromUTF8("Following keeps the playhead at the centre and scrolls the music, instead of jumping by pages (Settings › General)"), {},
        [this] { showResult(session.setContinuousScrolling(!session.continuousScrolling())); scrollFollow.restart(); showStatus(session.continuousScrolling() ? "Continuous scrolling on" : "Continuous scrolling off"); },
        [this] { return session.followPlayhead(); });
    // UI16: application-wide appearance themes (Settings › Appearance).
    for (const auto& [id, theme, label] : { std::tuple { command::themeComposerDark, style::Theme::dark, "Appearance: Composer Dark" },
                                            std::tuple { command::themeComposerLight, style::Theme::light, "Appearance: Composer Light" },
                                            std::tuple { command::themeComposerGrey, style::Theme::grey, "Appearance: Composer Grey" } })
        add(id, label, "View", juce::String::fromUTF8("Switch the application appearance (Settings › Appearance)"), {},
            [this, theme = theme] { applyAppearanceTheme(theme); });
    // D145: how large Clef draws itself; 100 % is the reset.
    for (const auto& [id, percent] : { std::pair { command::interfaceScale100, 100 }, std::pair { command::interfaceScale110, 110 },
                                       std::pair { command::interfaceScale125, 125 }, std::pair { command::interfaceScale150, 150 } })
        add(id, "Interface scale: " + interfaceScale::name(percent), "View", juce::String::fromUTF8("Enlarge text, controls and tracks in every Clef window (Settings › Appearance)"), {},
            [this, percent = percent] { applyInterfaceScale(percent); }, [this, percent = percent] { return interfaceScaleFits(percent); });
    for (const auto& [id, direction, label] : { std::tuple { command::interfaceScaleUp, 1, "Increase interface scale" },
                                                std::tuple { command::interfaceScaleDown, -1, "Decrease interface scale" } })
        add(id, label, "View", juce::String::fromUTF8("Move to the next interface scale: 100, 110, 125 or 150 % (Settings › Appearance)"), {},
            [this, direction = direction] { applyInterfaceScale(interfaceScale::step(interfaceScale::current(), direction)); },
            [this, direction = direction] { const int next = interfaceScale::step(interfaceScale::current(), direction); return next != 0 && interfaceScaleFits(next); });
    add(command::toggleOpenPluginOnLoad, "Open plugin window on load", "Track", juce::String::fromUTF8("A loaded instrument or effect opens its window at once (Settings › General)"), {},
        [this] { showResult(session.setOpenPluginOnLoad(!session.openPluginOnLoad()));
                 showStatus(session.openPluginOnLoad() ? "Plugin windows open on load" : "Plugin windows open on double-click only"); });
    add(command::countInOnPlay, "Count-in: also on Play", "Transport", "Count in before Play too, not only before Record; never while the loop is on", {},
        [this] { showResult(session.setCountInOnPlay(!session.countInOnPlay())); updateTransport(); },
        [this] { return !session.isPlaying() && !session.isRecording(); });
    // F03: the two play-start modes. The caret beside Play projects them; both stay assignable.
    // Their availability follows the document, not the focused field, so the caret's menu is not
    // dead while the composer is typing in the note inspector.
    const auto transportMode = [this] { return session.canPlay(); };
    add(command::playModeResume, "Play starts at the playhead", "Transport", "Resume where the playhead is: after a stop, playback continues from that point", {},
        [this] { session.setPlayStartMode(ProjectSession::PlayStartMode::resume); refresh(); showStatus("Play starts at the playhead"); }, transportMode);
    add(command::playModePrevious, "Play starts at the last start", "Transport", "Replay from the position the previous playback started at, until the playhead moves", {},
        [this] { session.setPlayStartMode(ProjectSession::PlayStartMode::previousStart); refresh(); showStatus("Play starts at the last start position"); }, transportMode);
    add(command::lowLatencyToggle, "Toggle low latency", "Audio", "Reduce the audio buffer; plugins and PDC remain active", {},
        [this] { if (showResult(session.setLowLatencyEnabled(!session.lowLatencyRequested()))) showStatus(session.lowLatencyStatus()); refreshAudioSettingsHints(); },
        [this, editable] { return editable() && !session.lowLatencyAutomatic() && !session.isRecording(); });
    add(command::lowLatencyManual, "Low latency: manual activation", "Settings", "Activate low latency with its command or Audio settings control", {},
        [this] { showResult(session.setLowLatencyAutomatic(false)); refreshAudioSettingsHints(); }, [this] { return !session.isRecording(); });
    add(command::lowLatencyAutomatic, "Low latency: while recording", "Settings", "Use the low-latency buffer from Record to Stop", {},
        [this] { showResult(session.setLowLatencyAutomatic(true)); refreshAudioSettingsHints(); }, [this] { return !session.isRecording(); });
    add(command::lowLatencyBuffer, "Choose low-latency buffer", "Settings", "Choose a supported device buffer in Audio settings", {},
        [this]
        {
            showSettings(settingsAudio);
            if (auto* panel = audioSettingsPanel()) panel->focusLatencyBuffer();
        }, [this] { return !session.isRecording(); });
    add(command::trackTimeOffset, "Edit track time offset", "Track", "Negative plays earlier; positive later. Saved with the track and undoable", {},
        [this]
        {
            setInspectorVisible(true);
            inspectorViewport.setViewPosition(0, std::max(0, strip.timeOffsetTop() - inspectorViewport.getHeight() / 2));
            strip.editTimeOffset();
        }, [this, hasTrack] { return hasTrack() && !session.isRecording(); });
    // D46: several parts in one editor. Part commands need an open editor holding more than one part.
    const auto multiPart = [this, editable] { return editable() && editorOpen && session.selectedParts().size() > 1; };
    const auto trackParts = [this]
    {
        std::vector<juce::ValueTree> result;
        const auto& tracks = session.selectedTrackIdentities();
        for (const auto& part : session.parts())
        {
            const auto track = session.trackIdentity(part.track);
            if (track == session.selectedTrackIdentity() || std::find(tracks.begin(), tracks.end(), track) != tracks.end())
                result.push_back(part.identity);
        }
        return result;
    };
    add(command::selectAllPartsOfTrack, "Select all parts of track", "Edit", "Select every part of the selected tracks; the MIDI editor opens them together", {},
        [this, trackParts]
        {
            if (session.selectParts(trackParts(), session.selectedPart())) { refresh(); showStatus("All parts of the track selected"); }
        }, [editable, trackParts] { return editable() && !trackParts().empty(); });
    add(command::deselectParts, "Deselect all parts", "Edit", "Leave no part selected; Escape or a click on the empty grid does the same", {},
        [this] { session.clearPartSelection(); refresh(); }, [this, editable] { return editable() && !session.selectedArrangementParts().empty(); });
    add(command::nextActivePart, "Next active part", "Piano Roll", "Make the next shown part of the MIDI editor active", {},
        [this] { roll.stepActivePart(1); }, multiPart);
    add(command::previousActivePart, "Previous active part", "Piano Roll", "Make the previous shown part of the MIDI editor active", {},
        [this] { roll.stepActivePart(-1); }, multiPart);
    add(command::cyclePartVisibility, "Cycle part visibility", "Piano Roll", "Shown, ghost, hidden: the part last touched in the part column, else the active part", {},
        [this] { roll.cyclePartVisibility(); }, multiPart);
    add(command::showAllParts, "Show all parts", "Piano Roll", "Show and make editable every part open in the MIDI editor", {},
        [this] { roll.showParts(false); }, multiPart);
    add(command::showOnlyActivePart, "Show only active part", "Piano Roll", "The other open parts become ghosts: visible reference, not editable", {},
        [this] { roll.showParts(true); }, multiPart);
    add(command::togglePartColumn, "Toggle part column", "View", "Show or hide the list of open parts beside the keybed", {},
        [this] { roll.togglePartColumn(); }, [this, editable] { return editable() && editorOpen; });
    const auto articulationReady = [this, notes] { return notes() && roll.articulationFocus(); };
    add(command::articulationShow, "Articulations: show or hide lanes", "Piano Roll", "Show the active part's articulation band", {},
        [this] { roll.articulationCommand(command::articulationShow); }, hasPart);
    add(command::articulationFold, "Articulations: fold or unfold rows", "Piano Roll", "Fold the Split group without changing directions", {},
        [this] { roll.articulationCommand(command::articulationFold); }, [this, hasPart] { return hasPart() && roll.articulationsShown(); });
    add(command::articulationFocus, "Articulations: focus lanes", "Piano Roll", "Show the lanes and focus the active part's articulation row", {},
        [this] { showView(CentreView::editor); roll.articulationCommand(command::articulationFocus); }, hasPart);
    const auto articulationAction = [&](int id, const char* name, const char* description, juce::Array<juce::KeyPress> keys)
    { add(id, name, "Piano Roll", description, keys, [this, id] { roll.articulationCommand(id); },
        [this, articulationReady] { return articulationReady() && roll.canEditArticulations(); }); };
    articulationAction(command::articulationInsert, "Articulations: insert direction", "Insert the focused row at the edit cursor", { key('N') });
    articulationAction(command::articulationNextRow, "Articulations: next row", "Focus the next articulation row", { key(juce::KeyPress::downKey) });
    articulationAction(command::articulationPreviousRow, "Articulations: previous row", "Focus the previous articulation row", { key(juce::KeyPress::upKey) });
    for (const auto id : { command::articulationNext, command::articulationPrevious })
        add(id, id == command::articulationNext ? "Articulations: next direction" : "Articulations: previous direction", "Piano Roll",
            "Select a direction in source order", { key(juce::KeyPress::tabKey, id == command::articulationPrevious ? shift : 0) },
            [this, id] { roll.articulationCommand(id); }, articulationReady);
    for (const auto id : { command::articulationMoveLeft, command::articulationMoveRight, command::articulationMoveUp, command::articulationMoveDown })
    {
        const bool horizontal = id == command::articulationMoveLeft || id == command::articulationMoveRight;
        const char* name = id == command::articulationMoveLeft ? "Articulations: move start left"
            : id == command::articulationMoveRight ? "Articulations: move start right"
            : id == command::articulationMoveUp ? "Articulations: move to previous row" : "Articulations: move to next row";
        const int code = id == command::articulationMoveLeft ? juce::KeyPress::leftKey
            : id == command::articulationMoveRight ? juce::KeyPress::rightKey
            : id == command::articulationMoveUp ? juce::KeyPress::upKey : juce::KeyPress::downKey;
        add(id, name, "Piano Roll", horizontal ? "Move selected starts by one grid step" : "Move selected directions to an adjacent row",
            { key(code, horizontal ? 0 : shift) }, [this, id] { roll.articulationCommand(id); },
            [this, articulationReady] { return articulationReady() && roll.hasArticulationSelection(); });
    }
    // D129
    for (int i = 0; i < composer::articulationmap::articulationCount; ++i)
    {
        const juce::String name = composer::articulationmap::articulationNames[static_cast<size_t>(i)];
        add(command::applyArticulationSustain + i, "Apply Articulation: " + name.substring(0, 1).toUpperCase() + name.substring(1), "Piano Roll",
            "Play the selected notes with this articulation, then return to the previous one", {},
            [this, name] { roll.applyArticulation(name); }, [this, notes] { return notes() && roll.canApplyArticulation(); });
    }
    add(command::articulationLinkRow, "Link Row to Articulation", "Mixer",
        "Choose which articulation the active row of the selected Articulation Split stands for", {},
        [this] { rackEditor.showArticulationLinkMenu(-1); },
        [this, editable] { return editable() && (rackEditor.isVisible() || rackEditor.hasWindows()) && rackEditor.canEditArticulationRow(0); });
    add(command::clearArticulationLibrary, "Articulation Library: None", "Mixer",
        "Detach the selected Articulation Split from its library; the rows stay as they are", {},
        [this] { rackEditor.clearArticulationLibrary(); },
        [this, editable] { return editable() && (rackEditor.isVisible() || rackEditor.hasWindows()) && rackEditor.canClearArticulationLibrary(); });
    add(command::updateArticulationLibrary, "Articulation Library: Update", "Mixer",
        "Reload the selected Articulation Split's rows from its library in Settings", {},
        [this] { rackEditor.updateArticulationLibrary(); },
        [this, editable] { return editable() && (rackEditor.isVisible() || rackEditor.hasWindows()) && rackEditor.canUpdateArticulationLibrary(); });
    add(command::measureArticulationLevels, juce::String::fromUTF8("Articulation Library: Measure Levels…"), "Mixer",
        "Render test notes through the selected Articulation Split and measure how loud each articulation plays", {},
        [this] { showMeasureLevels(); },
        [this, editable] { return editable() && (rackEditor.isVisible() || rackEditor.hasWindows()) && canMeasureLevels(); });
    roll.onArticulationCommand = [this](int id) { commands.invoke(id); };
    roll.articulationCommandHint = [this](int id)
    { const auto* entry = commands.find(id); const auto binding = commands.shortcut(id); return entry ? entry->name + (binding.isEmpty() ? juce::String() : juce::String::fromUTF8(" · ") + binding) : juce::String(); };
    // D28: controller lanes. The lane is view state of the part; the data is real MIDI in the clip.
    const auto hasLane = [this, hasPart] { return hasPart() && roll.controllerLaneType() >= 0; };
    add(command::addControllerLane, juce::String::fromUTF8("Add controller lane…"), "View", "Show a MIDI controller below the notes; lanes stack above velocity", {},
        [this] { showControllerLaneMenu(); }, hasPart);
    add(command::removeControllerLane, "Remove controller lane", "View", "Remove the focused controller lane from this part; its data stays in the part", {},
        [this] { showResult(session.removeControllerLane(session.selectedPart(), roll.controllerLaneType())); refresh(); }, hasLane);
    add(command::collapseControllerLane, "Collapse controller lane", "View", "Collapse or expand the focused controller lane", {},
        [this] { toggleControllerLaneCollapsed(); }, hasLane);
    add(command::simplifyControllerLane, "Simplify controller lane", "View", "Redraw the focused lane with fewer points while keeping its shape", {},
        [this] { showResult(session.simplifyControllerLane(session.selectedPart(), roll.controllerLaneType())); refresh(); }, hasLane);
    const auto hasCurve = [this, hasPart] { return hasPart() && roll.hasControllerCurveTarget(); };
    add(command::editControllerCurvature, juce::String::fromUTF8("Edit controller curvature\xe2\x80\xa6"), "Piano Roll",
        "Type the curvature of the focused controller segment, or of every selected one; 0 is straight", {},
        [this] { editControllerCurvature(); }, hasCurve);
    add(command::resetControllerCurvature, "Reset controller curvature", "Piano Roll",
        "Return the focused controller segment, or every selected one, to a straight ramp", {},
        [this] { showResult(roll.setControllerCurvature(0)); refresh(); }, hasCurve);
    add(command::renameControllerLane, "Rename controller lane", "View", "Edit the focused lane name inline; Enter commits, Escape cancels, Tab renames the next lane", {},
        [this] { roll.renameControllerLane(); }, hasLane);
    // D86: the score lane. No default keystrokes.
    const auto hasScore = [this, hasPart] { return hasPart() && roll.canUseScore(); };
    add(command::toggleScoreLane, "Show/hide score lane", "View", "Show the open parts as notation under the piano roll, or hide it", {},
        [this] { roll.toggleScore(); }, hasScore);
    add(command::toggleDynamicsLane, "Show/hide dynamics lane", "View", "Write the active part's notation dynamics in a lane of the piano roll, or hide it", {},
        [this] { roll.toggleDynamicsLane(); }, hasScore);
    add(command::toggleScoreTransposed, "Concert pitch / transposed score", "View", "Switch the score between concert pitch and each track's written part", {},
        [this] { roll.toggleScoreTransposed(); }, hasScore);
    add(command::scoreCleaner, "Cleaner score", "View", "Write the active track's score with simpler rhythms; playback and MIDI do not change", {},
        [this] { roll.changeScoreDetail(-0.1); }, hasScore);
    add(command::scoreMoreFaithful, "More faithful score", "View", "Write the active track's score closer to the performance; playback and MIDI do not change", {},
        [this] { roll.changeScoreDetail(0.1); }, hasScore);
    add(command::applyScoreTiming, "Apply written timing to MIDI", "Piano Roll", "Give the selected notes (else all open ones) the start and length the score shows", {},
        [this] { roll.applyScoreTiming(); }, hasScore);
    add(command::scoreSettings, juce::String::fromUTF8("Score settings\xe2\x80\xa6"), "View", "Display quantisation, clef, hand split and transposition of the active track", {},
        [this] { roll.editScoreSettings(); }, hasScore);
    add(command::insertScoreDynamic, "Insert notation dynamic at playhead", "Piano Roll", "Choose a dynamic for the active part's score; the sound does not change", {},
        [this] { roll.insertScoreDynamic(); }, hasScore);
    add(command::reverseScoreHairpin, "Reverse notation hairpin", "Piano Roll", "Turn the hairpin pressed last from crescendo to diminuendo, or back", {},
        [this] { roll.reverseScoreHairpin(); }, [this, hasScore] { return hasScore() && roll.hasScoreDynamic(true); });
    add(command::deleteScoreDynamic, "Delete notation dynamic", "Piano Roll", "Delete the dynamic or hairpin pressed last", {},
        [this] { roll.deleteScoreDynamic(); }, [this, hasScore] { return hasScore() && roll.hasScoreDynamic(false); });
    // D43: the document's meter. The command and the ruler context menu are the same menu, so the
    // meter is reachable from Commands search, from an assigned keystroke and from the bar itself.
    add(command::insertTimeSignature, juce::String::fromUTF8("Time signature…"), "Edit", "Set the meter of the bar under the playhead, or remove the change there", {},
        [this] { arrangement.showMeterMenuAtPlayhead(); }, editable);
    // D44: timeline rows are document view state; the last row on cannot be turned off.
    const int rowCommands[] { command::toggleRulerBars, command::toggleRulerTimecode, command::toggleRulerTime, command::toggleRulerSamples };
    for (size_t i = 0; i < std::size(rowCommands); ++i)
    {
        const auto format = timecode::formats[i];
        add(rowCommands[i], juce::String("Show ") + timecode::name(format) + " row", "View",
            juce::String("Show or hide the ") + timecode::name(format) + " row in both rulers", {},
            [this, format] { if (showResult(session.toggleRulerRow(format))) { refresh(); roll.resized(); } }, editable);
    }
    add(command::timecodeSettings, juce::String::fromUTF8("Timecode settings…"), "View", "Choose the frame rate and the timecode at project start", {},
        [this] { showTimecodeSettings(); }, editable);
    // D31: chase is an application setting, not musical state: it never dirties the document.
    add(command::chaseMidiState, "Chase MIDI state on locate", "Transport", "Restore controllers, pitch bend, channel pressure and aftertouch from the parts before the play position", {},
        [this] { showResult(session.setMidiChaseEnabled(!session.midiChaseEnabled())); refresh(); }, editable);
    add(command::record, "Record", "Transport", "Record the armed MIDI track and every armed audio track in one take, or the selected track if none is armed", {key('R')}, [this] { recordButton.onClick(); }, [this, editable] { return editable() && recordButton.isEnabled(); });
    // D65: Capture MIDI recovers the last phrase played on the record target without Record.
    add(command::captureMidi, "Capture MIDI", "Transport", "Add the last phrase played on the armed track, or selected track if none armed, without recording it", {},
        [this] { captureButton.onClick(); }, [this, editable] { return editable() && !session.isRecording() && session.pendingCapture().has_value(); });
    // D66: the global record mode (the transport chip's menu) and the selected track's own (its menus).
    for (const auto& [id, mode, text] : { std::tuple { command::recordModeMerge, takes::Mode::merge, "a take joins the material it overlaps" },
                                          std::tuple { command::recordModeReplace, takes::Mode::replace, "a take replaces what its range held" },
                                          std::tuple { command::recordModeNewTake, takes::Mode::newTake, "a take becomes a new take of the part under it" } })
        add(id, "Record mode: " + takes::name(mode), "Transport", juce::String("Tracks on Global: ") + text, {},
            [this, mode = mode] { if (showResult(session.setRecordMode(mode))) showStatus("Record mode: " + takes::name(mode)); refresh(); },
            [this, editable] { return editable() && !session.isRecording(); });
    for (const auto& [id, mode, text] : { std::tuple { command::trackRecordModeGlobal, std::optional<takes::Mode>(), "follow the transport's record mode" },
                                          std::tuple { command::trackRecordModeMerge, std::optional(takes::Mode::merge), "always Merge" },
                                          std::tuple { command::trackRecordModeReplace, std::optional(takes::Mode::replace), "always Replace" },
                                          std::tuple { command::trackRecordModeNewTake, std::optional(takes::Mode::newTake), "always New take" } })
        add(id, "Track record mode: " + (mode ? takes::name(*mode) : juce::String("Global")), "Track", juce::String("Selected track: ") + text, {},
            [this, mode = mode] { showResult(session.setTrackRecordMode(session.selectedTrackIdentity(), mode)); refresh(); },
            [this, midiTrack, audioTrack] { return (midiTrack() || audioTrack()) && !session.isRecording(); }); // D76: audio too
    // D66: take lanes and the take actions (on the take lane pressed last; Flatten also on selected parts).
    add(command::takeLanes, "Show take lanes", "Track", "Show or hide the selected track's take lanes", {},
        arrange(command::takeLanes), [this, hasTrack] { return hasTrack() && session.trackTakeCount(session.selectedTrackIdentity()) >= 2; });
    const auto takeReady = [this, editable] { return editable() && !session.isRecording() && arrangement.focusedTakeLane().has_value(); };
    // The selected parts on the selected track, or all of its MIDI parts when none of them is selected.
    const auto newTakeParts = [this]
    {
        const auto all = session.partsWithTake(session.selectedTrackIdentity(), -1);
        std::vector<juce::ValueTree> parts;
        for (const auto& part : session.selectedParts())
            if (std::find(all.begin(), all.end(), part) != all.end()) parts.push_back(part);
        return parts.empty() ? all : parts;
    };
    add(command::takeNew, "Takes: New take", "Track", "Add an empty take to the selected track's selected parts (or all its parts) without recording; it plays over the whole part", {},
        [this, newTakeParts] { showResult(session.newTake(newTakeParts())); refresh(); },
        [this, editable, newTakeParts] { return editable() && !session.isRecording() && !newTakeParts().empty(); });
    add(command::takeUseWhole, "Takes: Use whole take", "Track", "The take lane pressed last plays in all of its parts", {},
        arrange(command::takeUseWhole), takeReady);
    add(command::takeDelete, "Takes: Delete take", "Track", "Remove the take lane pressed last; its sections pass to the previous take", {},
        arrange(command::takeDelete), takeReady);
    add(command::takeToNewTrack, "Takes: Take to new track", "Track", "Copy the take lane pressed last to a new track below", {},
        arrange(command::takeToNewTrack), takeReady);
    add(command::takeRename, "Takes: Rename Take", "Track", "Rename the take lane pressed last; Tab moves to the next name", {},
        arrange(command::takeRename), takeReady);
    add(command::takeEdit, "Takes: Edit Take", "Track", "Show the take lane pressed last in the MIDI editor; the comp is unchanged", {},
        arrange(command::takeEdit), takeReady);
    add(command::takeFlatten, "Takes: Flatten comp", "Track", "What the comp plays becomes the part; the other takes are removed", {},
        arrange(command::takeFlatten), [this, editable, takeReady]
        {
            if (!editable() || session.isRecording()) return false;
            for (const auto& part : session.selectedParts()) if (session.partTakeCount(part) >= 2) return true;
            return takeReady();
        });
    // D76 audio takes.
    const auto audioTakeReady = [this, takeReady]
    {
        if (!takeReady()) return false;
        const auto lane = arrangement.focusedTakeLane();
        for (const auto& part : session.partsWithTake(lane->first, lane->second)) if (session.isAudioTakePart(part)) return true;
        return false;
    };
    add(command::takeSolo, "Takes: Solo Take", "Track", "Play the take lane pressed last over its whole parts instead of the comp; again to return to the comp. Not saved, no undo step", {},
        arrange(command::takeSolo), audioTakeReady);
    add(command::takeResetGain, "Takes: Reset Take Gain", "Track", "Return the take lane pressed last to 0 dB", {},
        arrange(command::takeResetGain), [this, audioTakeReady]
        {
            const auto lane = arrangement.focusedTakeLane();
            return audioTakeReady() && std::abs(session.takeGain(lane->first, lane->second)) > 1.0e-9;
        });
    const auto linkedParts = [this]
    {
        std::vector<juce::ValueTree> parts;
        for (const auto& part : session.selectedArrangementParts()) if (session.takeGroupSize(part) > 0) parts.push_back(part);
        return parts;
    };
    add(command::takeUnlink, "Takes: Unlink takes", "Track", "The selected parts stop sharing their comp with the tracks recorded with them", {},
        [this, linkedParts] { showResult(session.unlinkTakes(linkedParts())); refresh(); },
        [this, editable, linkedParts] { return editable() && !session.isRecording() && !linkedParts().empty(); });
    for (const auto& [id, equalGain, name] : { std::tuple { command::compCrossfadeEqualPower, false, "Comp Crossfade Shape: Equal Power" },
                                               std::tuple { command::compCrossfadeEqualGain, true, "Comp Crossfade Shape: Equal Gain" } })
        add(id, name, "Arrangement", "Give the comp cut pressed or pointed at last this crossfade shape", {},
            [this, equalGain = equalGain]
            {
                if (const auto cut = arrangement.focusedCompCut()) showResult(session.setCompCrossfadeShape(cut->first, cut->second, equalGain));
                refresh();
            },
            [this, editable] { return editable() && !session.isRecording() && arrangement.focusedCompCut().has_value(); });
    add(command::monitor, "Cycle Track MIDI Monitoring (Auto/On/Off)", "Track", "Auto follows the automatic monitoring mode; On always forwards the MIDI input to the instrument; Off never does (recording still monitors)", {key('M')}, [this]
    {
        session.cycleMonitorMode(); refresh();
    }, [this, midiTrack] { return midiTrack() && !session.isRecording(); });
    // D67: the application-wide condition under which Auto tracks monitor.
    add(command::cycleAutoMonitoring, "Cycle Automatic MIDI Monitoring Mode", "Settings", "Manual, On arm, On selection, On arm or selection: when tracks set to Auto monitor their MIDI input", {}, [this]
    {
        const auto next = static_cast<ProjectSession::AutoMonitoring>((static_cast<int>(session.autoMonitoring()) + 1) % 4);
        session.setAutoMonitoring(next);
        showStatus("Automatic MIDI monitoring: " + ProjectSession::autoMonitoringName(next));
        refresh();
    }, [this] { return !session.isRecording(); });
    add(command::trackMute, "Toggle Track Mute", "Track", "Toggle selected track mute", {},
        arrange(command::trackMute), hasTrack);
    // D49: inline note editing per track; mixed selections turn it on everywhere.
    const auto anyTrack = [this, editable](auto test)
    {
        return [this, editable, test]
        {
            const auto& tracks = session.selectedTrackIdentities();
            return editable() && std::any_of(tracks.begin(), tracks.end(), [this, test](const auto& t) { return (session.*test)(t); });
        };
    };
    add(command::inlineEditing, "Toggle inline MIDI editing", "Track", "Edit the notes of the selected tracks' parts directly in the arrangement", {},
        [this] { arrangement.toggleInlineEditing(false); }, anyTrack(&ProjectSession::canAcceptMidiParts));
    add(command::inlineVelocityLane, "Toggle inline velocity lane", "Track", "Show or hide the velocity strip of inline-edited parts on the selected tracks", {},
        [this] { arrangement.toggleInlineEditing(true); }, anyTrack(&ProjectSession::inlineEditing));
    add(command::trackSolo, "Toggle Track Solo", "Track", "Toggle selected track solo (additive)", {},
        arrange(command::trackSolo), hasTrack);
    add(command::chooseTrackColour, "Choose Track Colour", "Track", "Pick a colour for the selected track, reused by all its parts", {},
        [this] { arrangement.performCommand(command::chooseTrackColour); }, hasTrack);
    add(command::resetTrackColour, "Reset Track Colour", "Track", "Return the selected track to the established default colour", {},
        [this] { arrangement.performCommand(command::resetTrackColour); }, hasTrack);
    const auto hasIconTarget = [this, editable] { return editable() && !arrangement.selectedIconTargets().empty(); }; // D149
    add(command::chooseTrackIcon, juce::String::fromUTF8("Choose Track Icon…"), "Track", "Pick an icon for the selected tracks or folder: every orchestral instrument alone and as an ensemble, and many more", {},
        arrange(command::chooseTrackIcon), hasIconTarget);
    add(command::trackIconFromName, "Track Icon from Name", "Track", "Give the selected tracks or folder the icon their names ask for, in English or Italian, in one undo step", {},
        arrange(command::trackIconFromName), hasIconTarget);
    add(command::removeTrackIcon, "Remove Track Icon", "Track", "Take the icon off the selected tracks or folder; the MIDI, audio or folder glyph comes back", {},
        arrange(command::removeTrackIcon), hasIconTarget);
    // D150: the selected instrument track, or the one an output channel belongs to.
    add(command::instrumentOutputs, juce::String::fromUTF8("Instrument Outputs…"), "Track", "Choose which outputs of the selected track's instrument have their own channel; needs an instrument with more than one output", {},
        [this] { showInstrumentOutputs(); }, [this, hasTrack] { return hasTrack() && session.instrumentOutputs(session.selectedTrackIdentity()).refusal.isEmpty(); });
    const auto outputSelected = [this, hasTrack] { return hasTrack() && !session.isRecording() && !selectedOutputChannels().empty(); };
    add(command::removeOutputChannel, "Remove Output Channel", "Track", "Remove the selected output channels; their outputs of the instrument are silent again", {},
        [this] { showResult(session.removeOutputChannels(selectedOutputChannels())); refresh(); }, outputSelected);
    add(command::toggleOutputChannels, "Show or Hide Output Channels", "Track", "Open or close the output channels of the selected instrument, in the arrangement and in the mixer", {},
        [this] { toggleOutputChannels(); }, [this, hasTrack] { return hasTrack() && !session.outputChannels(instrumentWithOutputs()).empty(); });
    // D151: MIDI tracks that play another track's instrument.
    add(command::linkInstrument, juce::String::fromUTF8("Play Another Track's Instrument\xe2\x80\xa6"), "Track",
        "The selected MIDI track sends its notes to an instrument on another track, on a MIDI channel you choose; the sound comes out of that track", {},
        [this] { showLinkInstrument(); }, [this, hasTrack] { return hasTrack() && session.linkRefusal(session.selectedTrackIdentity()).isEmpty(); });
    add(command::addLinkedTracks, juce::String::fromUTF8("Add Linked MIDI Tracks\xe2\x80\xa6"), "Track",
        "Create MIDI tracks that play the selected track's instrument, each on a free MIDI channel; needs an instrument with a free channel", {},
        [this] { showAddLinkedTracks(); }, [this, hasTrack] { return hasTrack() && session.addLinkedRefusal(session.selectedTrackIdentity()).isEmpty(); });
    const auto linkedReady = [this, hasTrack] { return hasTrack() && session.isLinkedTrack(session.selectedTrackIdentity()) && session.linkRefusal(session.selectedTrackIdentity()).isEmpty(); };
    add(command::linkedChannel, juce::String::fromUTF8("Set Linked MIDI Channel\xe2\x80\xa6"), "Track",
        "Change the MIDI channel on which the selected linked track plays its instrument", {}, [this] { showLinkInstrument(nullptr, true); }, linkedReady);
    add(command::unlinkInstrument, "Unlink Instrument", "Track",
        "The selected track stops playing another track's instrument; its own effects, sends and output come back", {},
        [this] { showResult(session.unlinkInstrument(session.selectedTrackIdentity())); refresh(); }, linkedReady);
    add(command::randomTrackColours, "Random Track Colours", "Track", "Give each selected track a distinct random colour, in one undo step", {},
        [this] { showResult(session.randomiseTrackColours(session.selectedTrackIdentities())); refresh(); }, hasTrack);
    add(command::trackArm, "Toggle track record enable", "Track", "Arm a track to record without starting transport; audio tracks arm independently, a MIDI arm replaces the previous one", {},
        [this] { showResult(session.toggleRecordArm(session.selectedTrackIdentity())); refresh(); },
        [this, musicalTrack] { return musicalTrack() && !session.isRecording(); });
    add(command::trackInput, "Choose Track Input", "Track", "Choose the MIDI input of a MIDI track or the physical audio input of an audio track", {},
        [this] { showTrackRouting(true); }, [this, musicalTrack] { return musicalTrack() && !session.isRecording(); });
    add(command::trackAudioInput, "Choose Track Audio Input", "Track", "Choose None or an enabled physical mono/stereo input for the audio track", {},
        [this] { showAudioInputMenu(); }, [this, audioTrack] { return audioTrack() && !session.isRecording(); });
    add(command::trackAudioMonitor, "Toggle Track Audio Input Monitoring", "Track", "Monitor the audio track's physical input; use headphones to avoid feedback, and never monitor a return already heard through a plugin or the interface mixer", {},
        [this] { toggleAudioMonitoring(); }, [this, audioTrack] { return audioTrack() && !session.isRecording(); });
    add(command::audioInputGroups, "Configure Audio Input Groups", "Settings", "Split an enabled input into mono channels or combine adjacent channels into stereo", {},
        [this] { showAudioInputMenu(true); }, [this] { return !session.isRecording(); });
    // D151: a linked track only sends MIDI, so nothing of its audio path is offered.
    const auto audioTrackPath = [this, hasTrack] { return hasTrack() && !session.isLinkedTrack(session.selectedTrackIdentity()); };
    add(command::trackOutput, "Choose Track Output", "Track", "Choose an enabled audio-interface output channel group", {},
        [this] { showTrackRouting(false); }, audioTrackPath);
    add(command::trackColumnWider, "Widen track column", "View", "Show more track controls horizontally", {},
        [this] { arrangement.setTrackColumnWidth(arrangement.trackColumnWidth() + 24); }, editable);
    add(command::trackColumnNarrower, "Narrow track column", "View", "Reduce track header width", {},
        [this] { arrangement.setTrackColumnWidth(arrangement.trackColumnWidth() - 24); }, editable);
    add(command::trackColumnReset, "Reset track column width", "View", "Restore compact track headers", {},
        [this] { arrangement.setTrackColumnWidth(130); }, editable);
    add(command::settings, juce::String::fromUTF8("Settings…"), "Application", "Every application setting by category, with a search", {key(',', cmd)}, [this] { showSettings(); });
    // D127: articulation libraries. The page owns the work; each command opens Settings on it first.
    const auto librariesPage = [this](bool open) -> ArticulationLibrariesPage*
    {
        if (articulationLibrariesPage() == nullptr && open) showSettings(settingsArticulationLibraries);
        return articulationLibrariesPage();
    };
    add(command::openArticulationLibraries, juce::String::fromUTF8("Settings: Articulation Libraries…"), "Settings",
        "Open Settings on the sample-library articulation maps: import, view and edit them", {},
        [this] { showSettings(settingsArticulationLibraries); });
    add(command::importArticulationLibrary, juce::String::fromUTF8("Articulation Libraries: Import…"), "Settings",
        "Add an articulation library from a JSON file; it is validated before it is copied", {},
        [librariesPage] { if (auto* page = librariesPage(true)) page->importLibrary(); });
    add(command::newArticulationLibrary, juce::String::fromUTF8("Articulation Libraries: New…"), "Settings",
        "Start a library from a template with the six articulations", {},
        [librariesPage] { if (auto* page = librariesPage(true)) page->createNew(); });
    add(command::duplicateArticulationLibrary, "Articulation Libraries: Duplicate", "Settings", "Copy the selected library", {},
        [librariesPage] { if (auto* page = librariesPage(false)) page->duplicateSelected(); },
        [this] { auto* page = articulationLibrariesPage(); return page != nullptr && page->selectionIsValid(); });
    add(command::deleteArticulationLibrary, "Articulation Libraries: Delete", "Settings", "Move the selected library to the Trash", {},
        [librariesPage] { if (auto* page = librariesPage(false)) page->deleteSelected(); },
        [this] { auto* page = articulationLibrariesPage(); return page != nullptr && page->hasSelection(); });
    add(command::showArticulationLibrariesFolder, "Articulation Libraries: Show Folder", "Settings", "Show the folder of articulation libraries in Finder", {},
        [this] { articulationLibraryStore.directory().createDirectory(); articulationLibraryStore.directory().revealToUser(); });
    add(command::saveArticulationLibrary, "Articulation Libraries: Save", "Settings", "Write the edits of the selected library to its file", {},
        [librariesPage] { if (auto* page = librariesPage(false)) page->save(); },
        [this] { auto* page = articulationLibrariesPage(); return page != nullptr && page->canSave(); });
    add(command::revertArticulationLibrary, "Articulation Libraries: Revert", "Settings", "Discard the edits since the last save", {},
        [librariesPage] { if (auto* page = librariesPage(false)) page->revert(); },
        [this] { auto* page = articulationLibrariesPage(); return page != nullptr && page->dirty(); });
    add(command::audioSettings, "Audio settings", "Settings", "Audio device inputs, outputs, sample rate and buffer size", {key(',', cmd | alt)}, [this] { showAudioSettings(); });
    add(command::showAudioDiagnostics, "Show Audio Diagnostics", "Settings", "Dropouts, engine overruns and the heaviest plugins since the last reset", {key('D', cmd | alt)}, [this] { showAudioDiagnostics(); });
    add(command::resetAudioDiagnostics, "Reset Audio Diagnostics", "Settings", "Start the dropout and overrun counts again from zero", {}, [this] { resetAudioDiagnostics(); });
    add(command::calibrateRecordingLatency, "Calibrate Recording Latency", "Settings", "Measure the recording latency of each buffer size with a cable from an output to an input", {},
        [this] { showLatencyCalibration(); }, [this] { return canCalibrateRecordingLatency(); });
    add(command::resetRecordingLatency, "Reset Recording Latency", "Settings", "Remove the recording-latency corrections of the current device and sample rate", {},
        [this] { resetRecordingLatency(); },
        [this]
        {
            auto& c = session.engineHost().recordingLatency();
            return !session.isRecording() && calibration == nullptr && c.deviceName().isNotEmpty() && c.table().hasAny(c.deviceName(), c.sampleRate());
        });
    add(command::selectAllAudioInputs, "Select All Audio Inputs", "Settings", "Enable every input channel on the selected interface without enabling monitoring", {},
        [this] { selectAllAudioChannels(true); }, [this, editable] { return editable() && !session.isRecording(); });
    add(command::selectAllAudioOutputs, "Select All Audio Outputs", "Settings", "Enable every output channel on the selected interface", {},
        [this] { selectAllAudioChannels(false); }, [this, editable] { return editable() && !session.isRecording(); });
    add(command::instruments, "Choose track FX slot 1 (VI)", "Instrument", "Load a VST3 or Audio Unit instrument into the first serial plugin slot", {key('I', cmd)}, [this] { showInstrumentMenu(); }, midiTrack);
    add(command::discoverPlugins, "Discover plugins", "Instrument", "Scan VST3 and Audio Unit instruments", {key('I', cmd | alt)}, [this] { showPluginSettings(); });
    add(command::instrumentEditor, "Open instrument editor", "Instrument", "Show selected track plugin window, or its instrument rack in the FX Racks tab", {key('E', cmd | alt)}, [this] { openEffectEditor(-1); }, [this, midiTrack] { return midiTrack() && session.instrumentName() != "None"; });
    // D58: they act on the frontmost window of a plugin with a sidechain input.
    add(command::pluginSidechainSources, "Plugin: Sidechain sources...", "Instrument",
        "Choose the tracks that feed the frontmost plugin window's sidechain", {},
        [] { if (auto* header = SidechainHeader::front()) header->showSelector(); },
        [] { return SidechainHeader::front() != nullptr; });
    add(command::pluginSidechainToggle, "Plugin: Toggle sidechain", "Instrument",
        "Turn the frontmost plugin window's sidechain on or off, keeping its sources", {},
        [] { if (auto* header = SidechainHeader::front()) header->toggle(); },
        [] { auto* header = SidechainHeader::front(); return header != nullptr && header->canToggle(); });
    add(command::removeInstrument, "Remove track instrument", "Instrument", "Remove selected track plugin", {key(juce::KeyPress::backspaceKey, cmd | alt)}, [this] { showResult(session.removeInstrument()); refresh(); }, [this, midiTrack] { return midiTrack() && session.instrumentName() != "None"; });
    // D05: audio import and missing media.
    add(command::importAudio, juce::String::fromUTF8("Import Audio…"), "File",
        "Import audio files (WAV, AIFF, CAF, MP3, M4A, FLAC, Ogg) onto the selected track at the playhead; with no audio or MIDI track selected, each file gets a new audio track",
        {}, [this] { chooseAudioToImport(); }, [this, editable] { return editable() && !session.importing() && !session.isRecording(); });
    add(command::importMidiIntoProject, juce::String::fromUTF8("Import MIDI into Project…"), "File",
        "Add the parts of Standard MIDI Files to this project, on the selected MIDI track at the playhead; with no MIDI track selected, each part gets a new track",
        {}, [this] { chooseMidiToImport(); }, [this, editable] { return editable() && !session.isRecording(); });
    add(command::relinkMissingAudio, juce::String::fromUTF8("Relink Missing Audio…"), "File",
        "Locate a missing audio file; the other missing files are looked for by name in the same folder and copied into the project",
        {}, [this] { relinkMissingAudio(); }, [this, editable] { return editable() && !session.importing() && !session.missingAudio().empty(); });
    add(command::cancelAudioImport, "Cancel audio import", "File", "Stop the running audio import or relink and remove what it wrote", {},
        [this] { session.cancelAudioImport(); arrangement.updatePendingImport(); refresh(); showStatus("Audio import cancelled."); },
        [this] { return session.importing(); });
    add(command::renderDialog, juce::String::fromUTF8("Render\xe2\x80\xa6"), "File", "Render the master mix and stems to audio files", {key('R', cmd | alt)},
        [this] { openRenderDialog(); }, [this] { return !session.isRecording() && !rendering; });
    add(command::renderAgain, "Render Again", "File", "Render again with the last settings, without the dialog", {},
        [this] { renderAgain(); }, [this] { return !session.isRecording() && !rendering && session.lastRenderSettings().has_value(); });
    add(command::cancelRender, "Cancel Render", "File", "Stop the running render: finished files stay, the partial one is deleted", {},
        [this] { if (renderStatus) renderStatus->cancelled = true; }, [this] { return rendering; });
    // D81: freeze. The commands act on the selected tracks; the toggle is what the header and mixer button run.
    const auto anyTarget = [this](bool wantFrozen)
    {
        for (const auto& track : freezeTargets())
            if (session.trackFrozen(track) == wantFrozen && (wantFrozen || session.freezeRefusal(track).isEmpty())) return true;
        return false;
    };
    add(command::freezeTrack, "Freeze Track", "Track", "Freeze the selected tracks: each plays one audio file and its plugins before the freeze point are unloaded", {},
        [this] { std::vector<juce::ValueTree> live; for (const auto& t : freezeTargets()) if (!session.trackFrozen(t)) live.push_back(t); freezeTracks(live); },
        [this, anyTarget] { return !rendering && !session.isRecording() && anyTarget(false); });
    add(command::unfreezeTrack, "Unfreeze Track", "Track", "Unfreeze the selected tracks: their plugins load again and their parts can be edited", {},
        [this] { unfreezeTracks(freezeTargets()); }, [this, anyTarget] { return !rendering && !session.isRecording() && anyTarget(true); });
    add(command::toggleFreeze, "Toggle Freeze", "Track", "Freeze the selected tracks, or unfreeze them when they are frozen", {},
        [this] { toggleFreeze(); }, [this, anyTarget] { return !rendering && !session.isRecording() && (anyTarget(false) || anyTarget(true)); });
    add(command::refreezeStale, "Refreeze Stale Tracks", "Track", "Freeze again every frozen track whose freeze is out of date", {},
        [this] { freezeTracks(session.frozenTracks(true)); }, [this] { return !rendering && !session.isRecording() && !session.frozenTracks(true).empty(); });
    // D83: disable and enable. The toggle is what the header and mixer button run.
    add(command::disableTrack, "Disable Track", "Track", "Disable the selected tracks (or folder): they are silent and their plugins are unloaded, their parts stay editable", {},
        [this] { setTracksDisabled(true); }, [this] { return canSetDisabled(true); });
    add(command::enableTrack, "Enable Track", "Track", "Enable the selected tracks (or folder): their plugins load again and they play", {},
        [this] { setTracksDisabled(false); }, [this] { return canSetDisabled(false); });
    add(command::toggleTrackEnabled, "Toggle Track Enabled", "Track", "Disable the selected tracks, or enable them when they are disabled", {},
        [this] { setTracksDisabled(std::nullopt); }, [this] { return canSetDisabled(true) || canSetDisabled(false); });
    const auto movePoint = [this](int delta)
    {
        const auto track = session.selectedTrackIdentity();
        showResult(session.setFreezePoint(track, session.freezePoint(track) + delta));
        refresh();
    };
    const auto canMovePoint = [this](int delta)
    {
        const auto track = session.selectedTrackIdentity();
        if (!track.isValid() || session.role(track) != ProjectSession::TrackRole::hybrid || session.trackFrozen(track) || session.isLinkedTrack(track)) return false;
        const auto place = session.freezePoint(track) + delta;
        return place >= 0 && place <= session.effectNames(track).size();
    };
    // D82: bounce in place. Available with something to bounce; a target that cannot be bounced says why when run.
    const auto canBounce = [this, editable] { return editable() && !rendering && !session.isRecording() && bounceHasSource(); };
    add(command::bounceInPlace, juce::String::fromUTF8("Bounce in Place\xe2\x80\xa6"), "Arrangement",
        "Render the selected parts, or the selected tracks' parts, to audio: in place of each part or on a new track", {key('B', ctrl)},
        [this] { openBounceDialog(); }, canBounce);
    add(command::bounceAgain, "Bounce in Place Again", "Arrangement", "Bounce again with the last choices, without the dialog", {},
        [this] { bounceAgain(); }, [this, canBounce] { return canBounce() && session.lastBounceSettings().has_value(); });
    add(command::mergeMonoTracks, juce::String::fromUTF8("Merge Mono Tracks to Stereo\xe2\x80\xa6"), "Track",
        "Two selected mono audio tracks become one new stereo track; the originals are muted", {key('M', cmd | alt)},
        [this] { openMergeDialog(); }, [this, editable] { return editable() && !rendering && !session.isRecording() && canMergeSelection(); });
    add(command::trackInputSources, juce::String::fromUTF8("Track Input: Sources\xe2\x80\xa6"), "Track",
        "Feed the selected audio track from other tracks, each Post or Pre fader", {},
        [this] { showAudioInputMenu(); }, [this, audioTrack] { return audioTrack() && !session.isRecording(); });
    add(command::resampleSelected, juce::String::fromUTF8("Resample Selected Tracks\xe2\x80\xa6"), "Track",
        "Print the selected tracks as heard onto new audio tracks, offline or in real time", {},
        [this] { openResampleDialog(); }, [this, editable] { return editable() && !rendering && !session.isRecording() && canResampleSelection(); });
    add(command::freezePointEarlier, "Move Freeze Point Earlier", "Track", "The selected track's freeze point moves one insert up: one insert fewer is frozen", {},
        [movePoint] { movePoint(-1); }, [canMovePoint] { return canMovePoint(-1); });
    add(command::freezePointLater, "Move Freeze Point Later", "Track", "The selected track's freeze point moves one insert down: one insert more is frozen", {},
        [movePoint] { movePoint(1); }, [canMovePoint] { return canMovePoint(1); });
    add(command::importMidi, "Import MIDI", "File", "Import Standard MIDI File arrangement", {key('I', cmd | shift)}, [this] { midiDocument(false); }, unrecorded);
    add(command::exportMusicXml, "Export MusicXML", "File", "Export the chosen tracks as a MusicXML score for a notation program", {},
        [this] { openMusicXmlExport(); }, [this] { return !session.isRecording() && session.hasScoreExportNotes(); });
    const auto printable = [this] { return !session.isRecording() && session.hasScoreExportNotes(); };
    add(command::scoreLayout, juce::String::fromUTF8("Score Layout\xe2\x80\xa6"), "File",
        "Lay out the score and the parts on pages, in a window of their own", {}, [this] { openScoreLayout(); }, printable);
    add(command::scoreExportPdf, juce::String::fromUTF8("Export Score PDF\xe2\x80\xa6"), "File",
        "Write the full score and every part as PDF files", {}, [this] { openScoreLayout(); scoreLayoutWindow->view().exportPdf(); }, printable);
    add(command::scorePrint, juce::String::fromUTF8("Print Score\xe2\x80\xa6"), "File",
        "Print the score or part shown in Score Layout", {}, [this] { openScoreLayout(); scoreLayoutWindow->view().print(); }, printable);
    add(command::exportMidi, "Export MIDI", "File", "Export arrangement as Standard MIDI File", {key('X', cmd | shift)}, [this] { midiDocument(true); }, hasPart);
    add(command::importFromSession, juce::String::fromUTF8("Import from Clef Session\xe2\x80\xa6"), "File",
        "Bring tracks of another Clef project into this one, with or without their parts, automation, mixer settings, inserts and sends", {},
        [this] { chooseImportSession(); }, [this, editable] { return editable() && chooserView == nullptr && loadingView == nullptr; });
    add(command::importDawProject, juce::String::fromUTF8("Import DAWproject\xe2\x80\xa6"), "File",
        "Open a .dawproject file from another DAW as a new untitled project, with a report of what did not carry", {},
        [this] { dawProjectDocument(false); }, [this, editable, unrecorded] { return unrecorded() && editable() && chooserView == nullptr && loadingView == nullptr; });
    add(command::exportDawProject, juce::String::fromUTF8("Export DAWproject\xe2\x80\xa6"), "File",
        "Write the project as a .dawproject file for another DAW, with a report of what was converted or left out", {},
        [this] { dawProjectDocument(true); }, [this, editable] { return editable() && chooserView == nullptr && loadingView == nullptr; });
    add(command::addTrack, "New MIDI Track", "Track", "Create a MIDI track: an instrument slot, a MIDI input, MIDI parts and audio parts beside the instrument", {key('T', cmd | shift)}, arrange(command::addTrack), editable);
    add(command::addAudioTrack, "New Audio Track", "Track", "Create an audio track: a physical audio input and audio parts only", {}, arrange(command::addAudioTrack), editable);
    add(command::addFxTrack, "New FX Track", "Track", "Create an FX return channel that receives sends", {}, [this]
    { showResult(session.addFxTrack()); refresh(); }, editable);
    add(command::addBusTrack, "New Bus Track", "Track", "Create a subgroup bus that receives track outputs and sends", {}, [this]
    { showResult(session.addBusTrack()); refresh(); }, editable);
    // D101: the track band; the mixer's own search when the mixer (or something in it) has focus.
    add(command::findTrack, "Find Track", "Track", "Focus the track search: the mixer's when the mixer has focus, otherwise the arrangement's",
        {key('F', cmd)}, [this]
        {
            if (mixer.isShowing() && mixer.hasKeyboardFocus(true)) mixer.focusSearch();
            else arrangement.focusTrackSearch();
        });
    add(command::showAddTrackMenu, "Show Add Track Menu", "Track", "Open the track band's creation menu under its \"+\"", {},
        [this] { arrangement.showAddTrackMenu(); });
    // D93: compound creation, each one undo step.
    add(command::addMultipleTracks, "Add Multiple Tracks...", "Track", "Create several tracks of one type with name, colour, output, folder and instrument", {},
        [this] { showAddTracksDialog(); }, editable);
    add(command::routeSelectionToNewBus, "Route Selected to New Bus", "Track", "Create a bus and route the selected tracks' outputs to it", {},
        [this] { showResult(session.routeToNewBus(session.selectedTrackIdentities())); refresh(); },
        [audioTrackPath, this] { return audioTrackPath() && session.role(session.selectedTrackIdentity()) != ProjectSession::TrackRole::master; });
    add(command::sendSelectionToNewFx, "Send Selected to New FX Track", "Track", "Create an FX track with a post-fader 0 dB send from each selected track", {},
        [this] { showResult(session.sendToNewChannel(session.selectedTrackIdentities(), ProjectSession::TrackRole::fx)); refresh(); },
        [audioTrackPath, this] { return audioTrackPath() && trackRole::acceptsSends(session.role(session.selectedTrackIdentity())); });
    add(command::trackBusOutput, "Choose bus or master output", "Track", "Route the selected track into a subgroup bus or back to the master output", {},
        [this] { showBusOutputMenu(); }, audioTrackPath);
    // D29: the master's mono listen is a command like any other channel action, with a
    // user-assignable keystroke and no default binding.
    add(command::masterMono, "Toggle master mono", "Track", "Listen to the master in mono after the fader; the master meter shows the folded signal", {},
        [this] { showResult(session.setMasterMono(!session.masterMono())); refresh(); },
        [this] { return session.hasMasterTrack(); });
    add(command::trackSends, "Edit track sends", "Track", "Create, level, enable and place sends into FX returns", {},
        [this] { showSendsMenu(); }, [this, audioTrackPath] { return audioTrackPath() && trackRole::acceptsSends(session.role(session.selectedTrackIdentity())); });
    add(command::trackEffect, "Track audio effects", "Track", "Load, open or remove a VST3/AU audio effect on the selected channel", {},
        [this] { showEffectMenu(); }, audioTrackPath);
    add(command::trackInspector, "Toggle channel strip inspector", "View", "Show or hide the selected channel's full strip left of the sequencer", {key('Y', cmd | alt)}, [this] { setInspectorVisible(!inspectorVisible); }, editable);
    add(command::toggleStatusInfo, "View: Toggle Status Info", "View", "Show or hide the status info box under the channel strip", {}, [this] { setStatusInfoVisible(!statusInfoVisible); }, editable);
    add(command::nextStripDestination, "Show next destination in second strip", "View",
        "The second channel strip steps through the selected channel's output and sends", {},
        [this] { showNextDestination(); }, [this] { return inspectorVisible && !sendDestinationCycle().empty(); });
    add(command::renameTrack, "Rename selected track", "Track", "Change track name", {key(juce::KeyPress::F2Key)}, arrange(command::renameTrack), [this, hasTrack] { return hasTrack() && session.selectedTrackIdentities().size() == 1
                               && session.role(session.selectedTrackIdentity()) != ProjectSession::TrackRole::master; });
    for (int i = 0; i < static_cast<int>(trackHeight::presets.size()); ++i)
    {
        const int id = command::trackHeightIds[static_cast<size_t>(i)];
        add(id, "Track Height: " + juce::String(trackHeight::names[static_cast<size_t>(i)]), "Track", "Set the selected tracks' height", {},
            arrange(id), hasTrack);
    }
    add(command::trackHeightIncrease, "Increase Track Height", "Track", "Grow the selected tracks to the next preset height", {},
        arrange(command::trackHeightIncrease), [this, hasTrack]
        {
            // D66 addition: a take lane pressed last takes the height commands.
            if (const auto lane = arrangement.focusedTakeLane()) return session.takeLaneHeight(lane->first, lane->second) < trackHeight::maximum;
            return hasTrack() && session.trackHeight(session.selectedTrackIdentity()) < trackHeight::presets.back();
        });
    add(command::trackHeightDecrease, "Decrease Track Height", "Track", "Shrink the selected tracks to the previous preset height", {},
        arrange(command::trackHeightDecrease), [this, hasTrack]
        {
            if (const auto lane = arrangement.focusedTakeLane()) return session.takeLaneHeight(lane->first, lane->second) > trackHeight::minimum;
            return hasTrack() && session.trackHeight(session.selectedTrackIdentity()) > trackHeight::minimum;
        });
    // D11: like dragging the selection over the track headers. A selected part or note keeps its own keys.
    const auto extendsTracks = [this, hasTrack]
    {
        const auto context = commandContext();
        return hasTrack() && (context == CommandContext::tracks
            || (context == CommandContext::parts && !session.activeArrangementPart().isValid() && !session.rangeSelection()));
    };
    add(command::extendTrackSelectionUp, "Extend Track Selection Up", "Track", "Add the track above to the selected tracks, or leave the last one added below",
        {key(juce::KeyPress::upKey, shift)}, [this] { arrangement.extendTrackSelection(-1); }, extendsTracks);
    add(command::extendTrackSelectionDown, "Extend Track Selection Down", "Track", "Add the track below to the selected tracks, or leave the last one added above",
        {key(juce::KeyPress::downKey, shift)}, [this] { arrangement.extendTrackSelection(1); }, extendsTracks);
    add(command::newFolder, "Group tracks in folder", "Folder", "Create a named visual folder, grouping any selected channels", {},
        arrange(command::newFolder));
    add(command::moveFolderMembership, "Move tracks to folder", "Folder", "Move selected channels into a folder, or out of one", {},
        arrange(command::moveFolderMembership), [this]
        { return !session.selectedTrackIdentities().empty() || !session.folderTarget().isEmpty(); });
    add(command::toggleFolder, "Collapse or expand folder", "Folder", "Toggle folder membership visibility", {},
        arrange(command::toggleFolder), [this] { return !session.folderTarget().isEmpty(); });
    add(command::folderToBus, "Convert folder to bus", "Folder", "Create a subgroup bus and route the folder channels into it", {},
        arrange(command::folderToBus), [this]
        { const auto id = session.folderTarget(); return !id.isEmpty() && !session.folder(id).hasBus(); });
    add(command::folderToVisual, "Convert bus folder to visual", "Folder", "Restore the saved channel outputs and remove the folder bus", {},
        arrange(command::folderToVisual), [this]
        { const auto id = session.folderTarget(); return !id.isEmpty() && session.folder(id).hasBus(); });
    add(command::unfoldFolder, "Remove folder keep tracks", "Folder", "Remove the folder definition without deleting its channels", {},
        arrange(command::unfoldFolder), [this] { return !session.folderTarget().isEmpty(); });
    add(command::deleteFolder, "Delete folder and tracks", "Folder", "Delete the folder and every channel inside it after confirmation", {},
        arrange(command::deleteFolder), [this] { return !session.folderTarget().isEmpty(); });
    add(command::pinToTop, "Pin to top", "Track", "Pin the selected root tracks or root folder to a block that stays above the scrolling tracks; again to unpin", {},
        arrange(command::pinToTop), [this]
        {
            if (const auto folder = session.selectedFolder(); folder.isNotEmpty()) return session.folder(folder).parent.isEmpty();
            const auto tracks = session.selectedTrackIdentities();
            return !tracks.empty() && std::all_of(tracks.begin(), tracks.end(), [this](const auto& t)
                { return session.trackFolder(t).isEmpty() && !trackRole::isPinned(session.role(t)); });
        });
    add(command::hideSelectedTracks, "Hide selected tracks", "View", "Remove the selected channels from the arrangement rows; they keep playing", {},
        arrange(command::hideSelectedTracks), hasTrack);
    add(command::showAllTracks, "Show all tracks", "View", "Show every hidden channel again", {}, arrange(command::showAllTracks), [this]
    {
        for (int i = 0; i < session.trackNames().size(); ++i) if (session.trackHidden(session.trackIdentity(i))) return true;
        return false;
    });
    add(command::trackVisibility, "Track visibility list", "View", "Tick the channels shown in the arrangement and recall or save view presets", {},
        arrange(command::trackVisibility), editable);
    add(command::saveViewPreset, "Save view preset", "View", "Store the shown channels and folder states in one of ten named presets", {},
        arrange(command::saveViewPreset), editable);
    for (int slot = 1; slot <= ProjectSession::viewPresetCount; ++slot)
    {
        const int id = command::recallViewPreset1 + slot - 1;
        add(id, "Recall view preset " + juce::String(slot), "View", "Show the channels and folder states saved in view preset " + juce::String(slot), {},
            arrange(id), [this, slot]
            {
                const auto presets = session.viewPresets();
                return std::any_of(presets.begin(), presets.end(), [slot](const auto& p) { return p.slot == slot; });
            });
    }
    // D53: the arrangement track and its playlist.
    const auto hasBlock = [this, editable] { return editable() && arrangement.selectedArrangementBlock() != 0; };
    const auto hasPlaylist = [this, editable] { return editable() && !session.playlist().empty(); };
    add(command::showArrangementTrack, "Show arrangement track", "Arrangement", "Show or hide the song-form block lane under the markers", {},
        arrange(command::showArrangementTrack), editable);
    add(command::addArrangementBlock, "Add arrangement block", "Arrangement", "Add a four-bar block right after the last block", {},
        arrange(command::addArrangementBlock), editable);
    add(command::toggleArrangementWeld, "Weld or loosen arrangement blocks", "Arrangement",
        "Welded blocks carry their content when moved, duplicated, deleted or inserted; loose blocks move alone", {},
        arrange(command::toggleArrangementWeld), editable);
    add(command::renameArrangementBlock, "Rename arrangement block", "Arrangement", "Rename the selected block", {},
        arrange(command::renameArrangementBlock), hasBlock);
    add(command::duplicateArrangementBlock, "Duplicate arrangement block", "Arrangement", "Copy the selected block right after itself; welded, later content makes room", {},
        arrange(command::duplicateArrangementBlock), hasBlock);
    add(command::deleteArrangementBlock, "Delete arrangement block", "Arrangement", "Delete the selected block; welded, its parts go and later content closes the gap", {},
        arrange(command::deleteArrangementBlock), hasBlock);
    add(command::insertArrangementBlock, "Insert arrangement block", "Arrangement", "Insert a four-bar block at the playhead; welded, later content makes room", {},
        arrange(command::insertArrangementBlock), editable);
    add(command::appendBlockToPlaylist, "Add block to playlist", "Arrangement", "Append the selected block to the playlist", {},
        arrange(command::appendBlockToPlaylist), hasBlock);
    add(command::clearPlaylist, "Clear playlist", "Arrangement", "Remove every playlist entry", {}, arrange(command::clearPlaylist), hasPlaylist);
    add(command::togglePlaylistPanel, "Show playlist panel", "View", "Show or hide the playlist docked right of the arrangement", {},
        [this] { playlistVisible = !playlistVisible; monitorFxVisible = browserVisible = visibilityVisible = false; refresh(); }, [] { return true; });
    // D60: Monitor FX is machine state, so neither command depends on the document being editable.
    add(command::toggleMonitorFxPanel, "Show Monitor FX panel", "View", "Show or hide the listening-only effects per output pair, docked right", {},
        [this] { monitorFxVisible = !monitorFxVisible; playlistVisible = browserVisible = visibilityVisible = false; refresh(); }, [] { return true; });
    add(command::bypassMonitorFx, "Bypass Monitor", "Audio",
        "Switch Monitor off, so the master plays on its own route, or on again through every output pair's Monitor FX", {},
        [this] { session.monitorFx().setEnabled(!session.monitorFx().enabled()); }, [] { return true; });
    add(command::togglePlaylistPlayback, "Play playlist", "Arrangement", "Play the playlist from its first entry, jumping at each block end; again to stop", {},
        arrange(command::togglePlaylistPlayback), [this, hasPlaylist] { return hasPlaylist() || session.playlistPlayback(); });
    add(command::flattenPlaylist, "Flatten playlist", "Arrangement", "Write the playlist order into the timeline in one undo step", {},
        arrange(command::flattenPlaylist), hasPlaylist);
    add(command::addPart, "Add MIDI part", "Arrangement", "Create a part after the last part on selected track", {key('N', cmd | alt)}, arrange(command::addPart), midiTrack);
    // command::movePart is retired with the arrangement selector row: a part is moved by dragging it
    // in the timeline or through ProjectSession::movePart from a future inspector. Its persisted ID
    // stays reserved and it is never registered.
    // Copy follows the focus: parts in the arrangement, selected controller points in a lane.
    // D61.3: in a lane, the selected automation points come first (the roll's Region lane, the arrangement's lanes).
    const auto rollAutomation = [this] { return commandContext() == CommandContext::notes && roll.hasAutomationSelection(); };
    const auto laneAutomation = [this] { return commandContext() != CommandContext::notes && arrangement.hasAutomationSelection(); };
    add(command::copy, "Copy selection", "Edit", "Copy the selected part, notes, or the selected controller or automation points",
        {key('C', cmd)}, [this, rollAutomation]
    {
        if (roll.articulationFocus() && commandContext() == CommandContext::notes) roll.articulationCommand(command::copy);
        else if (rollAutomation()) roll.automationClipboard(command::copy);
        else if (commandContext() == CommandContext::notes && roll.hasControllerSelection()) roll.copyControllerSelection();
        else if (commandContext() == CommandContext::notes) roll.copySelection();
        else arrangement.performCommand(command::copy);
    }, [this, hasPart, rollAutomation, laneAutomation, hasRange] { if (commandContext() == CommandContext::notes && roll.articulationFocus()) return roll.hasArticulationSelection();
        if (commandContext() == CommandContext::chords) return arrangement.chordHasSelection();
        return hasRange() || rollAutomation() || laneAutomation()
        || (hasPart() && (commandContext() == CommandContext::parts
                          || (commandContext() == CommandContext::notes && (roll.hasControllerSelection() || !roll.selectedNotes().empty())))); });
    add(command::cutSelection, "Cut selection", "Edit", "Copy the selected notes, controller or automation points and remove them in one undo step",
        {key('X', cmd)}, [this, rollAutomation]
    {
        if (roll.articulationFocus() && commandContext() == CommandContext::notes) roll.articulationCommand(command::cutSelection);
        else if (rollAutomation()) roll.automationClipboard(command::cutSelection);
        else if (commandContext() == CommandContext::notes && roll.hasControllerSelection())
        {
            roll.copyControllerSelection();
            roll.deleteControllerSelection();
        }
        else if (commandContext() == CommandContext::notes) roll.cutSelection();
        else arrangement.performCommand(command::cutSelection);
    }, [this, rollAutomation, laneAutomation, hasRange] { if (commandContext() == CommandContext::notes && roll.articulationFocus()) return roll.hasArticulationSelection();
        if (commandContext() == CommandContext::chords) return arrangement.chordHasSelection();
        return hasRange() || rollAutomation() || laneAutomation()
        || (commandContext() == CommandContext::notes && (roll.hasControllerSelection() || !roll.selectedNotes().empty())); });
    add(command::openPart, "Open part in Piano Roll", "Arrangement", "Open the editor for the selected part: the piano roll, or an ARA part's plugin", {key(juce::KeyPress::returnKey)},
        [this] { if (araEditorPart().isValid()) openAraEditor(); else if (audioEditorPart().isValid()) showView(CentreView::editor); else arrangement.performCommand(command::openPart); },
        [this, hasPart, editable] { return (hasPart() || (editable() && (araEditorPart().isValid() || audioEditorPart().isValid()))) && commandContext() == CommandContext::parts; });
    add(command::duplicate, "Duplicate selection", "Edit", "Duplicate selected part, notes or controller points according to focus", {key('D', cmd)}, [this]
    {
        if (commandContext() == CommandContext::racks) rackEditor.duplicateSelection();
        else if (commandContext() == CommandContext::inlineNotes) roll.duplicateSelection();
        else if (commandContext() == CommandContext::notes)
        {
            if (roll.articulationFocus()) roll.articulationCommand(command::duplicate);
            else if (roll.hasAutomationSelection()) roll.automationClipboard(command::duplicate);
            else if (roll.hasControllerSelection()) roll.duplicateControllerSelection();
            else roll.duplicateSelection();
        }
        else arrangement.performCommand(command::duplicate);
    }, [this, selection, rollAutomation, laneAutomation] { if (commandContext() == CommandContext::racks) return rackEditor.canDuplicateSelection();
                           if (commandContext() == CommandContext::chords) return arrangement.chordHasSelection();
                           if (commandContext() == CommandContext::notes && roll.articulationFocus()) return roll.hasArticulationSelection();
                           return selection() || rollAutomation() || laneAutomation()
                               || (commandContext() == CommandContext::notes && roll.hasControllerSelection()); });
    add(command::deleteSelection, "Delete selection", "Edit", "Delete selected parts, tracks, notes or controller points according to focus", {key(juce::KeyPress::backspaceKey), key(juce::KeyPress::deleteKey)}, [this]
    {
        if (commandContext() == CommandContext::racks) rackEditor.deleteSelection();
        else if (commandContext() == CommandContext::inlineNotes) roll.deleteSelection();
        else if (commandContext() == CommandContext::notes)
        {
            if (roll.articulationFocus()) roll.articulationCommand(command::deleteSelection);
            else if (roll.hasAutomationSelection()) roll.deleteAutomationSelection();
            else if (roll.hasControllerSelection()) roll.deleteControllerSelection();
            else roll.deleteSelection();
        }
        else arrangement.performCommand(command::deleteSelection);
    }, [this, selection, hasTrack] { if (commandContext() == CommandContext::racks) return rackEditor.canDeleteSelection();
                                     if (commandContext() == CommandContext::notes && roll.articulationFocus()) return roll.hasArticulationSelection();
                                     return selection() || (commandContext() == CommandContext::notes
                                                                    && (roll.hasControllerSelection() || roll.hasAutomationSelection()))
                                             || (commandContext() == CommandContext::tracks && hasTrack())
                                             || (commandContext() == CommandContext::tempo && arrangement.tempoHasSelection())
                                             || (commandContext() == CommandContext::markers && arrangement.markerHasSelection())
                                             || (commandContext() == CommandContext::chords && arrangement.chordHasSelection()); });
    add(command::renamePart, "Rename selected part", "Arrangement", "Edit the selected part name inline; Enter commits, Escape cancels",
        {key(juce::KeyPress::F2Key, shift)}, arrange(command::renamePart), hasArrangementPart);
    add(command::paste, "Paste at playhead", "Edit", "Paste the copied part onto the selected track, copied notes at the playhead, or copied controller or automation points into the focused lane",
        {key('V', cmd)}, [this]
    {
        if (commandContext() == CommandContext::notes && roll.articulationFocus()) roll.articulationCommand(command::paste);
        else if (commandContext() == CommandContext::notes && roll.canPasteAutomation()) roll.automationClipboard(command::paste);
        else if (commandContext() == CommandContext::notes && roll.canPasteControllerPoints()) roll.pasteControllerPoints();
        else if (commandContext() == CommandContext::notes) roll.pasteAtPlayhead();
        else arrangement.performCommand(command::paste);
    }, [this, midiTrack] { if (commandContext() == CommandContext::notes && roll.articulationFocus()) return roll.canPasteArticulations();
        if (commandContext() == CommandContext::chords) return arrangement.chordCanPaste();
        return (midiTrack() && session.canPastePart() && commandContext() != CommandContext::notes)
                             // D112: a copied range pastes from any track downward.
                             || ((session.canPasteRange() || session.canPasteTimeline()) && (commandContext() == CommandContext::parts || commandContext() == CommandContext::tracks))
                             || (commandContext() != CommandContext::notes && arrangement.canPasteAutomation())
                             || (commandContext() == CommandContext::notes && (roll.canPasteAutomation() || roll.canPasteControllerPoints() || roll.canPasteNotes())); });
    add(command::selectAll, "Select all", "Piano Roll", "Select every note in the part, or every point of the focused controller lane", {key('A', cmd)}, [this]
    {
        if (commandContext() == CommandContext::notes && roll.articulationFocus()) roll.articulationCommand(command::selectAll);
        else if (commandContext() == CommandContext::notes && roll.controllerLaneFocused()) roll.selectAllControllerPoints();
        else if (commandContext() == CommandContext::notes || commandContext() == CommandContext::inlineNotes) roll.selectAll();
        else
        {
            // Sequencer: every part first (it moves the active track), then every track.
            std::vector<juce::ValueTree> every;
            for (const auto& part : session.parts()) every.push_back(part.identity);
            session.selectParts(every);
            const int count = session.musicalTrackCount();
            if (count > 0 && session.selectTrack(0, false)) session.selectTrack(count - 1, true);
            refresh();
        }
    }, [this, notes, editable]
    {
        const auto context = commandContext();
        return notes() || (editable() && (context == CommandContext::parts || context == CommandContext::tracks));
    });
    // D121: the arrangement's area switches between the Sequencer, the Editor and the FX Racks.
    add(command::toggleEditor, "Toggle Sequencer/Editor", "View", "Switch the arrangement's area between the Sequencer and the Editor", {key('E', cmd)}, [this]
    {
        // An ARA part's editor is the plugin: it opens in the plugin's window (D123).
        if (araEditorPart().isValid() && centreView() != CentreView::editor) { openAraEditor(); return; }
        showView(centreView() == CentreView::editor ? CentreView::sequencer : CentreView::editor);
    },
        [this] { return session.selectedPart().isValid() || araEditorPart().isValid() || audioEditorPart().isValid(); });
    add(command::closeEditor, "Show Sequencer", "View", "Show the arrangement timeline in the arrangement's area", {key('E', cmd | shift)},
        [this] { showView(CentreView::sequencer); }, [this] { return centreView() != CentreView::sequencer; });
    add(command::showPianoRoll, "Show Editor", "View", "Show the selected tracks' parts in the editor, in the arrangement's area", {},
        [this] { if (araEditorPart().isValid()) openAraEditor(); else showView(CentreView::editor); },
        [this] { return session.selectedPart().isValid() || araEditorPart().isValid() || audioEditorPart().isValid(); });
    // D56: the mixer bank and its sections; D121: the lower panel holds only the Mixer.
    add(command::showMixer, "Toggle mixer", "View", "Show or hide the mixer bank in the lower panel", {key(juce::KeyPress::F3Key)},
        [this] { setMixerOpen(!session.mixerShown()); }, [] { return true; });
    // D59: the FX Racks view and its graph actions; the shared Delete removes rack nodes or cables.
    add(command::showFxRacks, "Show FX Racks", "View", "Show or hide the selected track's racks and their graphs in the arrangement's area", {},
        [this] { showView(centreView() == CentreView::racks ? CentreView::sequencer : CentreView::racks); }, [] { return true; });
    // D154: the Orchestra view. No default keystrokes.
    add(command::orchestrate, juce::String::fromUTF8("Orchestrate…"), "Orchestra",
        "Share the voices of the selected audio or MIDI part among tracks, in the Orchestra view", {},
        [this] { showOrchestra(true); },
        [this, editable] { return editable() && canOrchestrate(); });
    add(command::showOrchestra, "Show Orchestra", "Orchestra", "Show or hide the Orchestra view in the arrangement's area", {},
        [this] { if (centreView() == CentreView::orchestra) showView(CentreView::sequencer); else showOrchestra(false); }, [this] { return orchestra.any(); });
    const auto orchestraEdit = [this](const std::function<juce::Result()>& change, const juce::String& done)
    { if (showResult(change()) && done.isNotEmpty()) showStatus(done); refresh(); };
    add(command::orchestraWrite, "Orchestra: Write to Tracks", "Orchestra", "Turn the linked parts into ordinary parts that can be edited", {},
        [this, orchestraEdit] { orchestraEdit([this] { return orchestra.write(); }, "Written. The parts are yours to edit."); },
        [this, editable] { return editable() && orchestra.any() && orchestra.picture().linked > 0; });
    add(command::orchestraLinkAgain, "Orchestra: Link Again", "Orchestra", "Make the written parts follow the source again", {},
        [this] { if (!orchestraView->isShowing()) showOrchestra(false); orchestraView->linkAgain(); },
        [this, editable] { return editable() && orchestra.any() && orchestra.picture().written > 0; });
    add(command::orchestraRemove, "Orchestra: Remove Orchestration", "Orchestra", "Delete the linked parts and unmute the source; written parts and new tracks stay", {},
        [this, orchestraEdit] { orchestraEdit([this] { return orchestra.remove(); }, "Orchestration removed."); }, [this, editable] { return editable() && orchestra.any(); });
    add(command::orchestraTranscribeAgain, "Orchestra: Transcribe Again", "Orchestra", "Hear the audio source again with Dettato, so that its controls work", {},
        [this] { transcribeOrchestraAgain(); }, [this, editable] { return editable() && canTranscribeOrchestraAgain(); });
    add(command::orchestraClearCorrections, "Orchestra: Clear Corrections", "Orchestra", "Give every note back the voice it was found in", {},
        [this, orchestraEdit] { orchestraEdit([this] { return orchestra.clearCorrections(); }, {}); },
        [this, editable] { return editable() && orchestra.any() && orchestra.picture().voices.byHand > 0; });
    for (int i = 0; i < 8; ++i)
        add(command::orchestraGiveVoice1 + i, "Orchestra: Give Voice " + juce::String(i + 1) + " to Selected Track", "Orchestra",
            "Give the voice to the selected track, or take it back; with notes selected in the Orchestra view, give them to the voice", {},
            [this, i, orchestraEdit] { orchestraEdit([this, i] { return orchestraView->giveVoice(i + 1); }, {}); },
            [this, i, editable] { return editable() && orchestraView->canGiveVoice(i + 1); });
    // D121: a hybrid track's MIDI | AUDIO choice in the Editor.
    add(command::showMidiParts, "Editor: Show MIDI parts", "View", "In the Editor, open the selected hybrid tracks' MIDI parts in the piano roll", {},
        [this] { showEditorParts(false); }, [this] { return centreView() == CentreView::editor && hybridSelected(); });
    add(command::showAudioParts, "Editor: Show audio parts", "View", "In the Editor, open the selected hybrid tracks' audio parts in the audio editor", {},
        [this] { showEditorParts(true); }, [this] { return centreView() == CentreView::editor && hybridSelected(); });
    add(command::newRack, "FX Racks: New rack on selected track", "Mixer", "Append an empty rack as the last insert of the selected track", {},
        [this] { showView(CentreView::racks); rackEditor.addRack(); }, [this, editable] { return editable() && rackEditor.canAddRack(); });
    add(command::rackBypassSelection, "FX Racks: Bypass selected nodes", "Mixer", "Bypass the selected rack nodes, or enable them when all are bypassed", {},
        [this] { rackEditor.bypassSelection(); }, [this] { return (rackEditor.isVisible() || rackEditor.hasWindows()) && rackEditor.canBypassSelection(); });
    add(command::rackAddNode, "FX Racks: Add node", "Mixer", "Add a plugin or a native node (Gain, M/S, Crossover, Mix) to the focused rack", {},
        [this] { rackEditor.showAddNodeMenu(); }, [this] { return (rackEditor.isVisible() || rackEditor.hasWindows()) && rackEditor.canAddNode(); });
    for (int row = 0; row < 16; ++row)
        add(command::articulationSkipFirst1 + row, "Articulation row " + juce::String(row + 1) + ": Skip first note", "Mixer",
            "Toggle Advance only for overlapping notes on this row of the selected Articulation Split", {},
            [this, row] { rackEditor.toggleArticulationFirst(row); },
            [this, row, editable] { return editable() && (rackEditor.isVisible() || rackEditor.hasWindows()) && rackEditor.canEditArticulationRow(row); });
    for (int row = 0; row < 16; ++row)
    {
        const auto available = [this, row, editable]
        { return editable() && (rackEditor.isVisible() || rackEditor.hasWindows()) && rackEditor.canEditArticulationRow(row); };
        add(command::articulationColour1 + row, "Articulation row " + juce::String(row + 1) + ": Choose colour", "Mixer",
            "Choose this articulation's colour for its piano-roll spans", {},
            [this, row] { rackEditor.chooseArticulationColour(row); }, available);
        add(command::articulationResetColour1 + row, "Articulation row " + juce::String(row + 1) + ": Use track colour", "Mixer",
            "Restore the owning track's colour for this articulation", {},
            [this, row] { rackEditor.resetArticulationColour(row); }, available);
    }
    add(command::articulationRandomColours, "Articulation: random row colours", "Mixer",
        "Give every row of the selected Articulation Split a distinct random colour, in one undo step", {},
        [this] { rackEditor.randomiseArticulationColours(); },
        [this, editable] { return editable() && (rackEditor.isVisible() || rackEditor.hasWindows()) && rackEditor.canEditArticulationRow(0); });
    // D59.2: the selected macro of the focused rack.
    const auto macroReady = [this] { return (rackEditor.isVisible() || rackEditor.hasWindows()) && rackEditor.hasSelectedMacro(); };
    add(command::rackMacroMap, "FX Racks: Map selected macro", "Mixer", "Enter or leave map mode: click or move the parameters the selected macro should drive", {},
        [this] { rackEditor.toggleMapMode(); }, [this, macroReady] { return macroReady() || rackEditor.mapModeOn(); });
    add(command::rackMacroLearn, "FX Racks: MIDI learn selected macro", "Mixer", "The next MIDI controller moved on any input drives the selected macro", {},
        [this] { rackEditor.learnSelectedMacro(); }, macroReady);
    add(command::rackMacroPin, "FX Racks: Pin selected macro in track", "Mixer", "Show or hide the selected macro in its track's macro lane and the mixer's macro column", {},
        [this] { rackEditor.pinSelectedMacro(); }, macroReady);
    add(command::rackMacroEdit, "FX Racks: Edit macro mappings", "Mixer", "Open the selected macro's mapping editor: targets, ranges, curves, type and MIDI", {},
        [this] { rackEditor.editSelectedMacro(); }, macroReady);
    add(command::rackMacroRename, "FX Racks: Rename selected macro", "Mixer", "Rename the selected macro", {},
        [this] { rackEditor.renameSelectedMacro(); }, macroReady);
    add(command::showPinnedMacros, "Tracks: Show macro lane", "Track", "Show or hide the lane of pinned macros under the selected track", {},
        [this] { const auto t = session.selectedTrackIdentity(); showResult(session.setPinnedMacrosShown(t, !session.pinnedMacrosShown(t))); refresh(); },
        [this] { return session.hasPinnedMacros(session.selectedTrackIdentity()); });
    // D61: automation. The lane commands act on the lane last pressed; the others on the selected channel.
    const auto focusedLane = [this] { return arrangement.focusedAutomationLane(); };
    add(command::automationAddParameter, juce::String::fromUTF8("Automation: add parameter\xe2\x80\xa6"), "Track",
        "Open the parameter picker for the selected channel and add a lane for the chosen parameter", {},
        [this] { arrangement.showAutomationPicker(session.selectedTrackIdentity()); },
        [this] { return session.selectedTrackIdentity().isValid() && !session.automationTargets(session.selectedTrackIdentity()).empty(); });
    add(command::automationAddLastTouched, "Automation: add last touched parameter", "Track",
        "Add a lane for the parameter last moved by hand, a plugin window included", {},
        [this]
        {
            if (const auto touched = session.lastTouchedParameter())
            {
                showResult(session.addAutomationLane(touched->first, touched->second));
                refresh();
            }
        },
        [this] { return session.lastTouchedParameter().has_value(); });
    add(command::automationShowLanes, "Tracks: Show automation lanes", "Track", "Show or hide the selected channel's automation lanes", {},
        [this] { const auto t = session.selectedTrackIdentity(); showResult(session.setAutomationLanesShown(t, !session.automationLanesShown(t))); refresh(); },
        [this] { return !session.automationLanes(session.selectedTrackIdentity()).empty(); });
    add(command::automationShowAutomated, "Tracks: Show automated lanes", "Track", "Open a lane for every parameter of the selected channel that has a curve", {},
        [this] { showResult(session.showAutomatedLanes(session.selectedTrackIdentity())); refresh(); },
        [this] { return session.automatedParameterCount(session.selectedTrackIdentity()) > 0; });
    add(command::automationHideLane, "Automation: hide lane", "Track", "Hide the focused automation lane; its curve keeps playing", {},
        [this, focusedLane] { if (const auto lane = focusedLane()) { showResult(session.hideAutomationLane(lane->first, lane->second)); refresh(); } },
        [focusedLane] { return focusedLane().has_value(); });
    add(command::automationDelete, "Automation: delete automation", "Track", "Remove every point of the focused lane's curve", {},
        [this, focusedLane] { if (const auto lane = focusedLane()) { showResult(session.deleteAutomation(lane->first, lane->second)); refresh(); } },
        [this, focusedLane] { const auto lane = focusedLane(); return lane && session.hasAutomation(lane->first, lane->second); });
    add(command::automationLaneRegion, "Automation: lane Region/Track", "Track",
        "Switch the focused lane between Region points, which live in parts, and Track points, which ignore them", {},
        [this, focusedLane]
        {
            if (const auto lane = focusedLane())
            {
                showResult(session.setAutomationLaneRegion(lane->first, lane->second, !session.automationLaneRegion(lane->first, lane->second)));
                refresh();
            }
        },
        [focusedLane] { return focusedLane().has_value(); });
    add(command::automationSimplify, "Automation: simplify curve", "Track",
        "Remove the points the focused lane's curve does not need (its Region points in Region mode), in one undo step", {},
        [this, focusedLane]
        {
            if (const auto lane = focusedLane())
            {
                showResult(session.simplifyAutomation(lane->first, lane->second, session.automationLaneRegion(lane->first, lane->second)));
                refresh();
            }
        },
        [this, focusedLane] { const auto lane = focusedLane(); return lane && session.hasAutomation(lane->first, lane->second); });
    add(command::automationAddRegionLane, juce::String::fromUTF8("Piano Roll: Automation (region)\xe2\x80\xa6"), "Piano Roll",
        "Choose a parameter for a Region lane of the shown part's track; its points live in the parts", {},
        [this] { const auto part = session.selectedPart(); if (part.isValid()) arrangement.showAutomationPicker(part.getParent(), &roll, true); },
        [this] { return session.selectedPart().isValid(); });
    add(command::automationResetLane, "Automation: reset lane", "Track",
        "Remove the focused lane's curve and return its parameter to the default value, in one undo step", {},
        [this, focusedLane] { if (const auto lane = focusedLane()) { showResult(session.resetAutomation(lane->first, lane->second)); refresh(); } },
        [focusedLane] { return focusedLane().has_value(); });
    add(command::automationLaneColour, juce::String::fromUTF8("Automation: lane colour\xe2\x80\xa6"), "Track",
        "Choose the colour of the focused lane's curve and points with the colour picker", {},
        [this, focusedLane] { if (const auto lane = focusedLane()) arrangement.chooseAutomationLaneColour(lane->first, lane->second); },
        [focusedLane] { return focusedLane().has_value(); });
    // The selected tracks, plus the focused lane's own track.
    const auto laneTracks = [this, focusedLane]
    {
        auto tracks = session.selectedTrackIdentities();
        if (const auto lane = focusedLane(); lane && std::find(tracks.begin(), tracks.end(), lane->first) == tracks.end())
            tracks.push_back(lane->first);
        return tracks;
    };
    add(command::automationRandomLaneColours, "Automation: random lane colours", "Track",
        "Give every open automation lane of the selected tracks a distinct random colour, in one undo step", {},
        [this, laneTracks] { showResult(session.randomiseAutomationLaneColours(laneTracks())); refresh(); },
        [this, editable, laneTracks]
        {
            if (!editable()) return false;
            for (const auto& track : laneTracks())
                if (!session.automationLanes(track).empty()) return true;
            return false;
        });
    add(command::automationResetLaneColour, "Automation: reset lane colour", "Track",
        "Give the focused lane's curve its track's colour again", {},
        [this, focusedLane] { if (const auto lane = focusedLane()) { showResult(session.setAutomationLaneColour(lane->first, lane->second, {})); refresh(); } },
        [this, focusedLane] { const auto lane = focusedLane(); return lane && !session.automationLaneColour(lane->first, lane->second).isTransparent(); });
    add(command::automationLaneRead, "Automation: lane read", "Track", "Read or ignore the focused lane's curve (R)", {},
        [this, focusedLane]
        {
            if (const auto lane = focusedLane())
            {
                showResult(session.setAutomationLaneRead(lane->first, lane->second, !session.automationLaneRead(lane->first, lane->second)));
                refresh();
            }
        },
        [this, focusedLane] { const auto lane = focusedLane(); return lane && session.hasAutomation(lane->first, lane->second); });
    add(command::automationRead, "Transport: Automation read", "Transport", "Read every automation curve, or ignore them all and keep the controls where they are put", {},
        [this] { session.setAutomationRead(!session.automationRead()); updateTransport(); refresh(); });
    // D62: the selected channels' automation mode; the chips' menu runs the same commands.
    const auto modeTargets = [this]
    {
        auto targets = session.selectedTrackIdentities();
        if (targets.empty() && session.selectedTrackIdentity().isValid()) targets.push_back(session.selectedTrackIdentity());
        return targets;
    };
    const auto modeReady = [this, modeTargets] { return !modeTargets().empty() && !session.isRecording(); };
    for (const auto& [id, mode, text] : { std::tuple { command::automationModeRead, tracktion::AutomationMode::read, "play their curves, write nothing" },
                                          std::tuple { command::automationModeTouch, tracktion::AutomationMode::touch, "write while a control is held, then glide back" },
                                          std::tuple { command::automationModeLatch, tracktion::AutomationMode::latch, "write from the first move until stop" },
                                          std::tuple { command::automationModeWrite, tracktion::AutomationMode::write, "rewrite every lane from play to stop, then Latch" } })
        add(id, "Automation mode: " + ProjectSession::automationModeName(mode), "Track",
            juce::String("Selected channels ") + text, {},
            [this, modeTargets, mode = mode] { showResult(session.setAutomationMode(modeTargets(), mode)); refresh(); }, modeReady);
    add(command::automationModeCycle, "Automation mode: cycle", "Track", "Selected channels: Read, Touch, Latch, Write, then Read again", {},
        [this, modeTargets]
        {
            if (showResult(session.cycleAutomationMode(modeTargets())))
                showStatus("Automation mode: " + ProjectSession::automationModeName(session.automationMode(modeTargets().front())));
            refresh();
        }, modeReady);
    add(command::automationModeAllRead, "Automation mode: all channels to Read", "Track", "Every channel back to Read: nothing writes", {},
        [this] { showResult(session.setAllAutomationRead()); refresh(); }, [this] { return !session.isRecording(); });
    add(command::automationSettings, "Settings: Automation...", "Application", "The Touch glide back to the curve", {},
        [this] { showAutomationSettings(); });
    add(command::toggleMacroColumn, "Mixer: Toggle macro column", "Mixer", "Open or close the pinned-macro column beside the selected track's strip", {},
        [this] { mixer.toggleMacroColumn(session.selectedTrackIdentity()); },
        [this] { return session.hasPinnedMacros(session.selectedTrackIdentity()); });
    add(command::rackMacroReset, "FX Racks: Reset selected macro", "Mixer", "Return the selected macro to its default value", {},
        [this] { rackEditor.resetSelectedMacro(); }, macroReady);
    // D59.4: the focused rack's A/B snapshots of its macros, and the morph between them.
    const auto rackReady = [this] { return (rackEditor.isVisible() || rackEditor.hasWindows()) && rackEditor.focusedRack().isNotEmpty(); };
    const auto morphReady = [this, rackReady]
    { const auto s = session.snapshots(rackEditor.focusedRack()); return rackReady() && (s.storedA || s.storedB); };
    for (const auto& [id, b] : { std::pair { command::rackStoreSnapshotA, false }, std::pair { command::rackStoreSnapshotB, true } })
        add(id, juce::String("FX Racks: Store snapshot ") + (b ? "B" : "A"), "Mixer",
            juce::String("Keep every macro of the focused rack as snapshot ") + (b ? "B" : "A") + ", the morph's " + (b ? "right" : "left") + " end", {},
            [this, b = b] { showResult(session.storeSnapshot(rackEditor.focusedRack(), b)); refresh(); }, rackReady);
    for (const auto& [id, b] : { std::pair { command::rackMorphToA, false }, std::pair { command::rackMorphToB, true } })
        add(id, juce::String("FX Racks: Morph to ") + (b ? "B" : "A"), "Mixer",
            juce::String("Move the focused rack's morph to snapshot ") + (b ? "B" : "A") + ", setting its macros there", {},
            [this, b = b] { showResult(session.setMorph(rackEditor.focusedRack(), b ? 1.0 : 0.0)); refresh(); }, morphReady);
    // D59.4 review 3: folding nodes and racks (view state, no undo step) and swapping the focused rack.
    add(command::rackFoldNodes, "FX Racks: Fold or unfold selected nodes", "Mixer",
        "Show the selected nodes as one line (power, name, pins), or open them again", {},
        [this] { rackEditor.foldSelection(); }, [this] { return (rackEditor.isVisible() || rackEditor.hasWindows()) && rackEditor.canBypassSelection(); });
    add(command::rackFoldAll, "FX Racks: Fold all", "Mixer", "Fold every node of the focused rack to one line", {},
        [this] { rackEditor.foldAll(true); }, rackReady);
    add(command::rackUnfoldAll, "FX Racks: Unfold all", "Mixer", "Open every node of the focused rack", {},
        [this] { rackEditor.foldAll(false); }, rackReady);
    add(command::rackFoldRack, "FX Racks: Fold or unfold rack", "Mixer", "Fold the focused rack to its spine in the FX Racks tab, or open it again", {},
        [this] { rackEditor.foldFocusedRack(); }, [this] { return rackEditor.isVisible() && rackEditor.focusedRack().isNotEmpty(); });
    for (const auto& [id, step] : { std::pair { command::rackFocusNext, 1 }, std::pair { command::rackFocusPrevious, -1 } })
        add(id, juce::String("FX Racks: Focus ") + (step > 0 ? "next" : "previous") + " rack", "Mixer",
            juce::String("Open the selected track's ") + (step > 0 ? "next" : "previous") + " rack in the FX Racks tab, folding the others to spines", {},
            [this, step = step] { showView(CentreView::racks); rackEditor.focusAdjacentRack(step); },
            [this] { return rackEditor.canFocusAdjacentRack(); });
    // D59.5: rack presets and the missing plugin's Replace…. D94: the rack browser is the Browser's Racks
    // segment; the old command keeps its ID and binding and opens it there.
    add(command::rackShowBrowser, "FX Racks: Show rack browser", "Mixer",
        "Show the Browser on its Racks segment: templates and rack presets", {},
        [this] { showBrowser(Browser::racks); }, editable);
    add(command::showBrowser, "Show browser", "View",
        "Show or hide the Browser docked right of the arrangement: track presets, rack presets and plugins", {},
        [this] { showBrowser(browser.segment()); }, [] { return true; });
    add(command::showVisibilityPanel, "Show visibility panel", "View",
        "Show or hide the track Visibility drawer docked right beside Assistant and Browser", {},
        [this] { toggleVisibilityPanel(); }, [] { return true; });
    add(command::browserTracks, "Browser: Tracks", "View", "Show the Browser on its track presets", {},
        [this] { showBrowser(Browser::tracks); }, [] { return true; });
    add(command::browserRacks, "Browser: Racks", "View", "Show the Browser on its rack templates and presets", {},
        [this] { showBrowser(Browser::racks); }, [] { return true; });
    add(command::browserPlugins, "Browser: Plugins", "View", "Show the Browser on the installed plugins", {},
        [this] { showBrowser(Browser::plugins); }, [] { return true; });
    add(command::browserAudio, "Browser: Audio", "View", "Show the Browser on the audio files of the folders you added", {},
        [this] { showBrowser(Browser::audio); }, [] { return true; });
    add(command::browserAddAudioFolder, juce::String::fromUTF8("Browser: Add audio folder…"), "View",
        "Add a folder to the Browser's Audio segment; folders are yours and stay in every project", {},
        [this] { addAudioFolder(); }, editable);
    add(command::browserRemoveAudioFolder, "Browser: Remove audio folder", "View",
        "Remove the selected top-level folder from the Audio segment; no file is touched", {},
        [this]
        {
            const auto folder = browser.audioFiles().targetFolder();
            if (showResult(session.removeAudioFolder(folder))) { browser.audioFiles().rescan(); showStatus("Removed " + folder.getFileName() + " from the Browser; no file was touched."); }
        },
        [this, editable] { return editable() && browser.audioFiles().targetFolder() != juce::File(); });
    add(command::browserRescanAudioFolder, "Browser: Rescan audio folder", "View", "Read the selected folder's audio files again", {},
        [this] { browser.audioFiles().rescan(); }, [this, editable] { return editable() && browser.audioFiles().targetFolder() != juce::File(); });
    add(command::browserShowAudioFolder, "Browser: Show audio folder in Finder", "View", "Reveal the selected folder in Finder", {},
        [this] { browser.audioFiles().targetFolder().revealToUser(); },
        [this, editable] { return editable() && browser.audioFiles().targetFolder().isDirectory(); });
    add(command::newFromTrackPreset, juce::String::fromUTF8("Tracks: New from Track Preset…"), "Tracks",
        "Choose a track preset by category and create it below the selection, as a double-click in the Browser does", {},
        [this] { arrangement.showTrackPresetMenu(); }, editable);
    add(command::saveTrackPreset, juce::String::fromUTF8("Tracks: Save track as preset…"), "Tracks",
        "Save the selected track, or the selected folder with its tracks, to a category of the track library", {},
        [this] { saveTrackPreset(); }, [this, editable] { return editable() && canSaveTrackPreset(); });
    add(command::rackSavePreset, juce::String::fromUTF8("FX Racks: Save rack as preset…"), "Mixer",
        "Save the focused rack, with its plugins' state, macros and modulators, to a category of the rack library", {},
        [this] { rackEditor.savePreset(); }, [this] { return (rackEditor.isVisible() || rackEditor.hasWindows()) && rackEditor.canSavePreset(); });
    add(command::rackDelete, "FX Racks: Delete rack", "Mixer",
        "Delete the focused rack with its plugins; Delete does the same in the FX Racks tab when nothing in the rack is selected", {},
        [this] { rackEditor.deleteRack(); }, [this] { return (rackEditor.isVisible() || rackEditor.hasWindows()) && rackEditor.canDeleteRack(); });
    add(command::rackReplaceMissing, juce::String::fromUTF8("FX Racks: Replace missing plugin…"), "Mixer",
        "Choose an installed plugin to take the selected missing plugin's place and cables", {},
        [this] { rackEditor.replaceMissing(); }, [this] { return (rackEditor.isVisible() || rackEditor.hasWindows()) && rackEditor.canReplaceMissing(); });
    // D88: quarantine. The target is the slot or rack node whose menu was opened last, the Settings
    // list's selection, else the selected track's Plugin slot or its first quarantined insert.
    add(command::pluginQuarantine, "Plugins: Quarantine plugin", "Mixer",
        "Stop loading the focused slot's plugin in every project on this computer; its slots keep their settings", {},
        [this] { quarantineFocusedPlugin(); }, [this] { return quarantineTarget(false).isNotEmpty(); });
    add(command::pluginRetryQuarantined, "Plugins: Retry quarantined plugin", "Mixer",
        "Load the quarantined plugin once under the load guard; it is released only if it loads", {},
        [this] { retryQuarantinedPlugin(); }, [this] { return quarantineTarget(true).isNotEmpty(); });
    add(command::pluginReleaseQuarantined, "Plugins: Release plugin from quarantine", "Mixer",
        "Trust the quarantined plugin again without a test and reload its slots", {},
        [this] { releaseQuarantinedPlugin(); }, [this] { return quarantineTarget(true).isNotEmpty(); });
    add(command::showQuarantinedPlugins, juce::String::fromUTF8("Plugins: Show quarantined plugins…"), "Mixer",
        "Open Settings on the list of plugins this computer refuses to load", {},
        [this] { showSettings(settingsPlugins); });
    add(command::rescanAllPlugins, juce::String::fromUTF8("Plugins: Rescan AU & VST3…"), "Mixer",
        "Open Plugins settings and scan both Audio Unit and VST3 plugin folders", {},
        [this] { rescanAllPlugins(); });
    // D59.3a: the instrument rack in the Plugin slot.
    add(command::newInstrumentRack, "FX Racks: New instrument rack", "Instrument",
        "Put an empty instrument rack in the selected track's Plugin slot: MIDI nodes and several instruments in one graph", {},
        [this] { putInstrumentRack(false); },
        [this, midiTrack] { return midiTrack() && session.instrumentName() == "None" && !session.isLoadingInstrument(); });
    add(command::wrapInstrumentRack, "FX Racks: Wrap instrument in rack", "Instrument",
        "Move the selected track's instrument into a new instrument rack, keeping its sound and state", {},
        [this] { putInstrumentRack(true); },
        [this, midiTrack] { return midiTrack() && session.instrumentName() != "None" && !session.isLoadingInstrument()
                                && session.instrumentRack(session.selectedTrackIdentity()).isEmpty(); });
    const std::tuple<int, int, const char*> sections[] {
        { command::mixerSectionInput, ProjectSession::mixerInput, "input" },
        { command::mixerSectionTrim, ProjectSession::mixerTrim, "trim" },
        { command::mixerSectionInserts, ProjectSession::mixerInserts, "plugin and inserts" },
        { command::mixerSectionSends, ProjectSession::mixerSends, "sends" },
        { command::mixerSectionRecord, ProjectSession::mixerRecord, "track (arm and monitor)" },
        { command::mixerSectionOutput, ProjectSession::mixerOutput, "output" } };
    for (const auto& [id, section, label] : sections)
        add(id, "Mixer: show " + juce::String(label), "Mixer", "Show or hide the " + juce::String(label) + " section on every mixer strip", {},
            [this, section = section] { session.setMixerSections(session.mixerSections() ^ section); refresh(); }, editable);
    // Each surface answers its own tool keys: the arrangement keys never fire while the piano roll
    // has focus, and the roll keys never fire from the arrangement.
    const auto arrangementTools = [this, editable] { return editable() && commandContext() != CommandContext::notes; };
    const auto rollTools = [this, hasPart] { return hasPart() && editorOpen && commandContext() == CommandContext::notes; };
    add(command::arrangementRange, "Arrangement: Range tool", "Arrangement", "Drag a time range over parts and gaps; click places a cursor", {key('X')}, arrange(command::arrangementRange), arrangementTools);
    // D112: Tab and the two edits that remove time act on the arrangement's range.
    const auto rangeKeys = [this, editable]
    { return editable() && (commandContext() == CommandContext::parts || commandContext() == CommandContext::tracks) && session.rangeSelection().has_value(); };
    add(command::tabTargetNext, "Tab target: next mode", "Arrangement", "Switch what Tab looks for: zero crossing, or transient or part edge", {}, arrange(command::tabTargetNext), editable);
    add(command::tabForward, "Move cursor to next target", "Arrangement", "Move the arrangement cursor forward to the next Tab target", {key(juce::KeyPress::tabKey)}, arrange(command::tabForward), rangeKeys);
    add(command::tabBack, "Move cursor to previous target", "Arrangement", "Move the arrangement cursor back to the previous Tab target", {key(juce::KeyPress::tabKey, shift)}, arrange(command::tabBack), rangeKeys);
    add(command::tabExtendForward, "Extend range to next target", "Arrangement", "Move the end of the range forward to the next Tab target", {key(juce::KeyPress::tabKey, alt)}, arrange(command::tabExtendForward), rangeKeys);
    add(command::tabExtendBack, "Extend range to previous target", "Arrangement", "Move the start of the range back to the previous Tab target", {key(juce::KeyPress::tabKey, alt | shift)}, arrange(command::tabExtendBack), rangeKeys);
    add(command::rangeDeleteCloseGap, "Delete and close gap", "Edit", "Remove the range's time from its tracks: their later material moves earlier",
        {key(juce::KeyPress::backspaceKey, alt), key(juce::KeyPress::deleteKey, alt)}, arrange(command::rangeDeleteCloseGap), hasRange);
    add(command::rangeCutCloseGap, "Cut and close gap", "Edit", "Copy the range, then remove its time from its tracks", {key('X', cmd | alt)}, arrange(command::rangeCutCloseGap), hasRange);
    add(command::arrangementSelect, "Arrangement: Select tool", "Arrangement", "Select and move parts", {key('V')}, arrange(command::arrangementSelect), arrangementTools);
    add(command::arrangementDraw, "Arrangement: Draw tool", "Arrangement", "Draw one new MIDI part per click", {key('B')}, arrange(command::arrangementDraw), arrangementTools);
    add(command::arrangementPaint, "Arrangement: Paint tool", "Arrangement", "Paint consecutive MIDI parts while dragging", {key('P')}, arrange(command::arrangementPaint), arrangementTools);
    add(command::arrangementErase, "Arrangement: Erase tool", "Arrangement", "Erase the parts under the pointer in one undoable stroke", {key('E')}, arrange(command::arrangementErase), arrangementTools);
    add(command::noteSelect, "Piano Roll: Select tool", "Piano Roll", "Select, move and resize notes", {key('1')}, [this]
    { roll.setTool(PianoRoll::Tool::select); updateToolStates(); }, rollTools);
    add(command::noteDraw, "Piano Roll: Draw tool", "Piano Roll", "Draw one MIDI note per gesture", {key('2')}, [this]
    { roll.setTool(PianoRoll::Tool::draw); updateToolStates(); }, rollTools);
    add(command::notePaint, "Piano Roll: Paint tool", "Piano Roll", "Paint repeated MIDI notes while dragging", {key('3')}, [this]
    { roll.setTool(PianoRoll::Tool::paint); updateToolStates(); }, rollTools);
    add(command::noteErase, "Piano Roll: Erase tool", "Piano Roll", "Erase notes under the pointer in one undoable stroke", {key('4')}, [this]
    { roll.setTool(PianoRoll::Tool::erase); updateToolStates(); }, rollTools);
    add(command::arrangementGlue, "Arrangement: Glue tool", "Arrangement", "Drag through parts; each track's crossed parts become one", {key('J')}, arrange(command::arrangementGlue), arrangementTools);
    add(command::arrangementCut, "Arrangement: Scissors tool", "Arrangement", "Cut parts at the pointer; drag to cut at every grid line (Alt: no snap)", {key('C')}, arrange(command::arrangementCut), arrangementTools);
    add(command::noteGlue, "Piano Roll: Glue tool", "Piano Roll", "Click a note to join it to the next note of its pitch; on a selection, glue the selection",
        {key('J')}, [this] { roll.setTool(PianoRoll::Tool::glue); updateToolStates(); }, rollTools);
    add(command::noteCut, "Piano Roll: Scissors tool", "Piano Roll", "Cut notes at the pointer; drag to cut at every grid line (Alt: no snap)", {key('C')}, [this]
    { roll.setTool(PianoRoll::Tool::cut); updateToolStates(); }, rollTools);
    add(command::arrangementShape, "Arrangement: Shape tool", "Arrangement",
        "Draw the chosen shape on an automation lane: drag sets length and amplitude, the grid the period (Alt: no snap)",
        {key('S')}, arrange(command::arrangementShape), arrangementTools);
    add(command::noteShape, "Piano Roll: Shape tool", "Piano Roll",
        "Draw the chosen shape on a Region automation lane: drag sets length and amplitude, the grid the period (Alt: no snap)",
        {key('S')}, [this] { roll.setTool(PianoRoll::Tool::shape); updateToolStates(); }, rollTools);
    for (int shape = 0; shape < static_cast<int>(automationLane::shapeNames.size()); ++shape)
        add(command::shapeLine + shape, juce::String("Shape: ") + automationLane::shapeNames[static_cast<size_t>(shape)], "Edit",
            juce::String("Make the Shape tool draw ") + juce::String(automationLane::shapeNames[static_cast<size_t>(shape)]).toLowerCase(), {},
            [this, shape]
            {
                automationLane::currentShape() = static_cast<automationLane::Shape>(shape);
                arrangement.updateShape();
                rollShapeMenu.update();
            });
    // Review 2026-11-05: the Shape period follows the grid or takes a value of its own.
    const auto setPeriod = [this](std::function<void(automationLane::ShapePeriod&)> change)
    {
        change(automationLane::currentShapePeriod());
        arrangement.updateShape();
        rollShapeMenu.update();
    };
    add(command::shapePeriodGrid, "Shape period: grid", "Edit", "The Shape tool repeats its shape once per grid step", {},
        [setPeriod] { setPeriod([](auto& p) { p.value = -1; }); });
    for (int i = 0; i < static_cast<int>(automationLane::shapePeriodValues.size()); ++i)
    {
        const auto value = automationLane::shapePeriodValues[static_cast<size_t>(i)];
        const auto name = value == grid::bar ? juce::String("1 bar") : grid::name(value, grid::Feel::straight);
        add(command::shapePeriodBar + i, "Shape period: " + name, "Edit", "The Shape tool repeats its shape every " + name, {},
            [setPeriod, value] { setPeriod([value](auto& p) { p.value = value; }); });
    }
    add(command::shapePeriodTriplet, "Shape period: triplet", "Edit", "Switch the Shape tool's own period between straight and triplet", {},
        [setPeriod] { setPeriod([](auto& p) { p.triplet = !p.triplet; }); },
        [] { return automationLane::currentShapePeriod().value > 0; });
    // D79: the selected parts of each track become one (audio, and MIDI with audio, are rendered).
    add(command::glueNotes, "Glue Notes", "Piano Roll", "Join the selected notes of each pitch in a part into one note", {key('J', cmd)},
        [this] { roll.glueSelection(); },
        [this, hasPart] { return hasPart() && editorOpen && commandContext() == CommandContext::notes && roll.selectedNotes().size() > 1; });
    add(command::glueParts, "Glue Parts", "Arrangement", "Glue the selected parts of each track into one part (audio and hybrid are rendered)", {key('J', cmd)},
        [this] { glueParts(session.selectedArrangementParts()); },
        [this, editable] { return editable() && commandContext() != CommandContext::notes && !session.isRecording()
                                  && !session.glueGroups(session.selectedArrangementParts()).empty(); });
    add(command::splitAtPlayhead, "Split at playhead", "Edit", "Cut the selected parts or notes at the playhead; with no selection, everything it crosses", {key('T', cmd)}, [this]
    { if (commandContext() == CommandContext::notes) roll.splitAtPlayhead(); else arrangement.splitAtPlayhead(); }, [this, editable]
    { return editable() && (commandContext() == CommandContext::notes ? editorOpen && session.selectedPart().isValid() : true); });
    // F05: the Window menu. Zoom toggles between the usable screen area and the previous bounds.
    add(command::minimiseWindow, "Minimise window", "Window", "Minimise the project window to the Dock", {key('M', cmd)}, [this]
    { if (auto* peer = getPeer()) peer->setMinimised(true); });
    add(command::zoomWindow, "Zoom window", "Window", "Fill the usable screen area; again returns to the previous size", {}, [this] { zoomWindow(); });
    add(command::showAbout, "About Clef", "Window", "The version, the licence and the credits", {}, [this] { showAboutDialog(false); });
    add(command::showLicenses, juce::String::fromUTF8("Licenses"), "Window", "The licence of Clef and of every library it is built from", {}, [this] { showAboutDialog(true); });
    add(command::checkForUpdates, juce::String::fromUTF8("Check for Updates\xe2\x80\xa6"), "Application", "Check GitHub for a newer release of Clef", {}, [this] { checkForUpdates(); });
    // D48: zoom and fit act on the focused surface; both surfaces share the default keys.
    add(command::zoomIn, "Zoom piano roll in", "View", "Increase horizontal note scale", {key('=', cmd), key('+', cmd)}, [this] { roll.zoom(1.25); }, rollTools);
    add(command::zoomOut, "Zoom piano roll out", "View", "Decrease horizontal note scale", {key('-', cmd)}, [this] { roll.zoom(1.0 / 1.25); }, rollTools);
    add(command::fitRollWidth, "Fit piano roll width", "View", "The edited part fills the width; again returns to the previous view", {key('W')}, [this] { roll.fitWidth(); }, rollTools);
    add(command::fitRollHeight, "Fit piano roll height", "View", "The pitch range of the selected notes, else of all notes, fills the height; again returns to the previous view", {key('H')}, [this] { roll.fitHeight(); }, rollTools);
    add(command::arrangementZoomIn, "Zoom arrangement in", "View", "Increase horizontal arrangement scale", {key('=', cmd), key('+', cmd)}, [this] { arrangement.zoom(1.25); }, arrangementTools);
    add(command::arrangementZoomOut, "Zoom arrangement out", "View", "Decrease horizontal arrangement scale", {key('-', cmd)}, [this] { arrangement.zoom(1.0 / 1.25); }, arrangementTools);
    add(command::fitArrangementWidth, "Fit arrangement width", "View", "All content fills the width; again returns to the previous view", {key('W')}, [this] { arrangement.fitWidth(); }, arrangementTools);
    add(command::fitArrangementHeight, "Fit arrangement height", "View", "The selected tracks, else all visible tracks, share the visible height; again returns to the previous view", {key('H')},
        [this] { arrangement.fitHeight(); }, [this, arrangementTools] { return arrangementTools() && arrangement.canFitHeight(); });
    // D91: vertical zoom; ⌘⇧= may arrive as ⌘⇧+ and ⌘⇧− as ⌘⇧_ depending on the layout.
    const juce::Array<juce::KeyPress> verticalIn { key('=', cmd | shift), key('+', cmd | shift) }, verticalOut { key('-', cmd | shift), key('_', cmd | shift) };
    add(command::rollZoomInVertically, "Zoom piano roll vertically in", "View", "Taller pitch rows", verticalIn, [this] { roll.zoomRows(true); }, rollTools);
    add(command::rollZoomOutVertically, "Zoom piano roll vertically out", "View", "Shorter pitch rows", verticalOut, [this] { roll.zoomRows(false); }, rollTools);
    add(command::arrangementZoomInVertically, "Zoom arrangement vertically in", "View", "Every track one step taller, proportions kept", verticalIn, [this] { arrangement.zoomTracks(true); }, arrangementTools);
    add(command::arrangementZoomOutVertically, "Zoom arrangement vertically out", "View", "Every track one step shorter, proportions kept", verticalOut, [this] { arrangement.zoomTracks(false); }, arrangementTools);
    // D05 refinement: the waveform zoom, one drawing scale for every audio part; never a gain, never an undo step.
    add(command::waveformZoom, juce::String::fromUTF8("Waveform Zoom…"), "View",
        "Open the arrangement's waveform zoom: one drawing scale for every audio part; the sound is unchanged", {},
        [this] { arrangement.showWaveformZoom(); }, arrangementTools);
    add(command::waveformZoomIn, "Waveform Zoom In", "View", juce::String::fromUTF8("Draw every audio part's waveform one step larger, up to ×16; the sound is unchanged"), {},
        [this] { arrangement.setWaveformZoom(session.waveformZoomStep(true)); },
        [this, arrangementTools] { return arrangementTools() && session.waveformZoom() < ProjectSession::maxWaveformZoom; });
    add(command::waveformZoomOut, "Waveform Zoom Out", "View", juce::String::fromUTF8("Draw every audio part's waveform one step smaller, down to ×1"), {},
        [this] { arrangement.setWaveformZoom(session.waveformZoomStep(false)); },
        [this, arrangementTools] { return arrangementTools() && session.waveformZoom() > ProjectSession::minWaveformZoom; });
    add(command::waveformZoomReset, "Reset Waveform Zoom", "View", juce::String::fromUTF8("Draw every audio part's waveform at its real size (×1)"), {},
        [this] { arrangement.setWaveformZoom(ProjectSession::minWaveformZoom); },
        [this, arrangementTools] { return arrangementTools() && session.waveformZoom() > ProjectSession::minWaveformZoom; });
    // D70: fades and crossfades act on the selected audio parts; the shapes on those that have that fade.
    const auto fades = [this](juce::Result result) { showResult(result); refresh(); };
    const auto audioEditable = [this, editable] { return editable() && !session.isRecording(); };
    add(command::fadeInToPlayhead, "Fade In to Playhead", "Arrangement", "Fade the selected audio parts, or those of several selected tracks, in from their start to the playhead", {},
        [this, fades] { fades(session.fadeToPlayhead(true)); }, [this, audioEditable] { return audioEditable() && session.canFadeToPlayhead(true); });
    add(command::fadeOutFromPlayhead, "Fade Out from Playhead", "Arrangement", "Fade the selected audio parts, or those of several selected tracks, out from the playhead to their end", {},
        [this, fades] { fades(session.fadeToPlayhead(false)); }, [this, audioEditable] { return audioEditable() && session.canFadeToPlayhead(false); });
    add(command::removeFades, "Remove Fades", "Arrangement", "Remove the fades and crossfades of the selected audio parts; an overlap then sums", {},
        [this, fades] { fades(session.removeAudioFades(session.selectedArrangementParts())); },
        [this, audioEditable] { return audioEditable() && session.canRemoveAudioFades(session.selectedArrangementParts()); });
    add(command::resetStretch, "Reset Stretch", "Arrangement", "Play the selected stretched audio parts at their original speed again (100 %), start fixed", {},
        [this, fades] { fades(session.resetStretch(session.selectedArrangementParts())); },
        [this, audioEditable] { return audioEditable() && session.canResetStretch(session.selectedArrangementParts()); });
    // D75: stretch modes. A part follows its track and a track the project until given a mode (Auto).
    {
        const auto modeName = [](std::optional<stretch::Mode> mode) { return mode ? stretch::nameOf(*mode) : juce::String("Auto"); };
        const auto partModes = std::array { std::optional<stretch::Mode>(), std::optional(stretch::Mode::polyphonic), std::optional(stretch::Mode::rhythmic),
                                            std::optional(stretch::Mode::light), std::optional(stretch::Mode::tape) };
        for (size_t i = 0; i < partModes.size(); ++i)
        {
            const auto mode = partModes[i];
            add(command::stretchModeAuto + static_cast<int>(i), "Stretch Mode: " + modeName(mode), "Arrangement",
                mode ? stretch::tooltipOf(*mode) : juce::String("The selected audio parts follow their track's stretch mode"), {},
                [this, mode] { showResult(session.setPartStretchMode(session.selectedArrangementParts(), mode)); refresh(); },
                [this, audioEditable] { return audioEditable() && session.stretchModeRefusal(session.selectedArrangementParts()).isEmpty(); });
        }
        const auto chosenTracks = [this]
        {
            auto tracks = session.selectedTrackIdentities();
            if (tracks.empty() && session.selectedTrackIdentity().isValid()) tracks.push_back(session.selectedTrackIdentity());
            return tracks;
        };
        const auto report = [this](const juce::String& subject, stretch::Mode mode, const ProjectSession::StretchModeChange& change)
        {
            auto text = subject + "stretch mode " + stretch::nameOf(mode);
            if (change.following == 0) text << juce::String::fromUTF8(" · no stretched part follows it");
            else if (change.preparing == 0) text << juce::String::fromUTF8(" · ") << change.following << (change.following == 1 ? " part follows it" : " parts follow it");
            else text << juce::String::fromUTF8(" · ") << change.preparing << (change.preparing == 1 ? " part" : " parts") << " preparing";
            if (change.ownMode > 0) text << ", " << change.ownMode << (change.ownMode == 1 ? " keeps its" : " keep their") << " own mode";
            showStatus(text);
        };
        for (size_t i = 0; i < partModes.size(); ++i)
        {
            const auto mode = partModes[i];
            add(command::trackStretchModeAuto + static_cast<int>(i), "Track Stretch Mode: " + modeName(mode), "Track",
                mode ? "The selected tracks' audio parts in Auto play as " + stretch::nameOf(*mode) : juce::String("The selected tracks follow the project's stretch mode"), {},
                [this, mode, chosenTracks, report]
                {
                    const auto tracks = chosenTracks();
                    ProjectSession::StretchModeChange change;
                    if (showResult(session.setTrackStretchMode(tracks, mode, &change)) && !tracks.empty())
                        report((tracks.size() == 1 ? session.trackName(tracks.front()) : juce::String(static_cast<int>(tracks.size())) + " tracks") + ": ",
                               mode ? *mode : session.projectStretchMode(), change);
                   
                    refresh();
                },
                [this, editable, chosenTracks] { return editable() && !session.isRecording() && !chosenTracks().empty(); });
        }
        for (const auto mode : stretch::modes)
            add(command::projectStretchModePolyphonic + static_cast<int>(mode), "Project Stretch Mode: " + stretch::nameOf(mode), "Arrangement",
                "Audio parts and tracks in Auto play as " + stretch::nameOf(mode), {},
                [this, mode, report]
                {
                    ProjectSession::StretchModeChange change;
                    if (showResult(session.setProjectStretchMode(mode, &change))) report("Project ", mode, change);
                   
                    refresh();
                },
                [this, editable] { return editable() && !session.isRecording(); });
    }
    // D73: audio quantise. Quantize Audio opens the audio editor, or applies its drawer's values when it shows.
    add(command::quantizeAudio, "Quantize audio", "Arrangement", "Quantize the selected audio parts' transients to the grid (Warp or Slice), from the guide part",
        {key('Q', alt)},
        [this] { afterAraRender("Quantize", "Quantize audio works on the audio file.", "opens the audio editor", [this]
                 { if (audioEditorShown()) audioPanel.quantize(); else showView(CentreView::editor); }); },
        [this, audioEditable]
        {
            // D87: an ARA part is rendered first (the question), then edited as plain audio.
            if (!audioEditable() || session.selectedPart().isValid() || !session.isAudioPart(session.activeArrangementPart())) return false;
            return audioEditorPart().isValid() ? session.audioQuantiseRefusal(audioEditorParts()).isEmpty() : session.canRenderAra(session.selectedArrangementParts());
        });
    add(command::resetWarp, "Reset warp", "Arrangement", "Remove every warp marker of the selected audio parts: they play their original file again", {},
        [this, fades] { audioPanel.cancelPreview(); fades(session.resetWarp(session.selectedArrangementParts())); },
        [this, audioEditable] { return audioEditable() && session.canResetWarp(session.selectedArrangementParts()); });
    // D73 feedback 6: a marker is a transient, so both add the same point (each keeps its own binding).
    add(command::addWarpMarkerAtPlayhead, "Add audio marker at playhead", "Arrangement", "Add a marker (a transient) to the focused audio part where the playhead is",
        {key('M', alt | shift)},
        [this] { audioPanel.addMarkerAtPlayhead(); refresh(); },
        [this, audioEditable] { return audioEditable() && audioEditorShown() && audioPanel.canAddAtPlayhead(); });
    add(command::addTransientAtPlayhead, "Add transient at playhead", "Arrangement", "Add a transient (a marker) to the focused audio part where the playhead is",
        {key('T', alt | shift)},
        [this] { audioPanel.addMarkerAtPlayhead(); refresh(); },
        [this, audioEditable] { return audioEditable() && audioEditorShown() && audioPanel.canAddAtPlayhead(); });
    add(command::findAudioMarkers, "Find markers", "Arrangement", "Detect the transients of the audio parts in the audio editor again (hand edits kept)", {},
        [this] { audioPanel.findMarkers(); refresh(); },
        [this, audioEditable] { return audioEditable() && audioEditorShown() && audioPanel.canQuantize(); });
    add(command::sliceAtAudioMarkers, "Slice at markers", "Arrangement", "Cut the audio parts in the audio editor at every marker; nothing moves", {},
        [this] { audioPanel.sliceAtMarkers(); refresh(); },
        [this, audioEditable] { return audioEditable() && audioEditorShown() && audioPanel.canSliceAtMarkers(); });
    add(command::deleteAudioMarkers, "Delete selected markers", "Arrangement", "Delete the transients or warp markers selected in the audio editor", {},
        [this] { audioPanel.deleteSelection(); refresh(); },
        [this, audioEditable] { return audioEditable() && audioEditorShown() && audioPanel.hasSelection(); });
    // D73: toggles the guide flag of the selected plain audio parts (on for all unless all are guides already).
    const auto guideCandidates = [this]
    {
        std::vector<juce::ValueTree> result;
        for (const auto& part : session.selectedArrangementParts())
            if (session.isAudioPart(part) && !session.isAraPart(part)) result.push_back(part);
        return result;
    };
    add(command::setGuidePart, "Guide part", "Arrangement", "Toggle whether the selected audio parts give the transients a quantize group follows", {},
        [this, guideCandidates]
        {
            const auto chosen = guideCandidates();
            const bool all = std::all_of(chosen.begin(), chosen.end(), [this](const juce::ValueTree& p) { return session.isGuidePart(p); });
            if (const auto result = session.setGuideParts(chosen, !all); result.failed()) showStatus(result.getErrorMessage());
            refresh();
        },
        [this, audioEditable, guideCandidates] { return audioEditable() && !guideCandidates().empty(); });
    // D72: non-destructive processing of the selected audio parts; the call-outs measure before they apply.
    const auto processable = [this, audioEditable] { return audioEditable() && session.canProcessAudioParts(session.selectedArrangementParts()); };
    add(command::reverseAudio, "Reverse", "Arrangement", "Play each selected audio part's visible region backwards; again plays it forwards", {},
        [this, fades] { afterAraRender("Reverse", "Reverse works on the audio file.", "reverses it", [this, fades] { fades(session.reverseAudioParts(session.selectedArrangementParts())); }); }, processable);
    add(command::normaliseAudio, juce::String::fromUTF8("Normalise…"), "Arrangement",
        "Set the gain of the selected audio parts so their peak or loudness reaches a target; the files are unchanged", {},
        [this] { afterAraRender("Normalise", "Normalise measures the audio file.", "opens Normalise", [this] { arrangement.showNormalise(); }); },
        [this, processable] { return processable() && !arrangement.audioProcessOpen(); });
    // D132: on the parts the piano roll shows. No default keystrokes.
    add(command::classifyArticulations, juce::String::fromUTF8("Classify Articulations…"), "Piano Roll",
        "Write articulations from how the notes are played: overlaps legato, short runs spiccato, short detached notes staccato", {},
        [this] { showClassify(); }, [this] { return canClassify(); });
    add(command::writeDynamics, "Write Dynamics", "Piano Roll",
        "Turn the Dynamics lane into velocity, CC1 or CC11, as each articulation of the track's library needs", {},
        [this] { showWriteDynamics(); }, [this] { return canWriteDynamics(); });
    // D146: no default keystroke.
    add(command::separateStems, juce::String::fromUTF8("Separate Stems…"), "Arrangement",
        "Split the selected audio parts into vocals, drums, bass, guitar, piano and other, on new tracks below them", {},
        [this] { showSeparateStems(); }, [this] { return canSeparateStems(); });
    // D131: audio-to-MIDI. No default keystrokes.
    add(command::transcribeToMidi, juce::String::fromUTF8("Transcribe to MIDI…"), "Arrangement",
        "Write the notes of the selected audio parts on new MIDI tracks below them", {},
        [this] { showTranscribe(); }, [this] { return canTranscribe(); });
    add(command::adjustTranscription, juce::String::fromUTF8("Adjust Transcription…"), "Arrangement",
        "Change the notes of a transcription made since the project opened, from its kept analysis; after reopening, transcribe again to adjust", {},
        [this] { showAdjustTranscription(); }, [this] { return canAdjustTranscription(); });
    add(command::cancelTranscription, "Cancel Transcription or Stem Separation", "Arrangement", "Stop the one that is running; nothing is added", {},
        [this] { cancelAudioJob(); }, [this] { return audioJobRunning(); });
    add(command::openTranscriptionSettings, juce::String::fromUTF8("Settings: Transcription…"), "Settings",
        "Open Settings on audio-to-MIDI", {}, [this] { showSettings(settingsTranscription); });
    add(command::removeTranscriptionModel, "Transcription: Remove Old Models", "Settings",
        "Move the MuScriptor models Clef no longer uses to the Trash", {},
        [this] { if (TranscriptionSettingsPage::removeOldModels(oldTranscriptionModels())) refreshTranscriptionSettings(); },
        [this] { return TranscriptionSettingsPage::oldModelBytes(oldTranscriptionModels()) > 0; });
    add(command::resetPartGain, "Reset Part Gain", "Arrangement", "Return the selected audio parts to 0 dB", {},
        [this, fades] { fades(session.resetAudioPartGain(session.selectedArrangementParts())); },
        [this, audioEditable] { return audioEditable() && session.canResetAudioPartGain(session.selectedArrangementParts()); });
    // D77: gain-trim curves. No default keystrokes.
    add(command::showGainLines, "Show Gain Lines", "Arrangement", "Draw and edit each audio part's gain curve over its waveform; again hides the lines", {},
        [this]
        {
            arrangement.setShowGainLines(!session.showGainLines());
            if (session.showGainLines())
                showStatus(juce::String::fromUTF8("Arrangement gain lines shown · Draw adds a point, Shift-click selects several, Delete removes them; drag a line without points to change the part gain"));
            refresh();
        });
    add(command::showEditorGainLines, "Show Gain Lines in Audio Editor", "Arrangement",
        "Draw and edit the gain curves in the audio editor's lanes only; again hides them there", {},
        [this]
        {
            session.setShowEditorGainLines(!session.showEditorGainLines());
            if (session.showEditorGainLines())
                showStatus(juce::String::fromUTF8("Audio editor gain lines shown · Cmd-click adds a point, drag to select several, Delete removes them"));
            refresh();
        });
    add(command::partGain, juce::String::fromUTF8("Part Gain…"), "Arrangement", "Set the gain of the selected audio parts, moving them all by the same amount", {},
        [this] { arrangement.showPartGain(); },
        [this, audioEditable]
        {
            if (!audioEditable() || arrangement.audioProcessOpen()) return false;
            const auto parts = session.selectedArrangementParts();
            return std::any_of(parts.begin(), parts.end(), [this](const auto& p) { return session.canEditGainCurve(p) && !session.isAudioTakePart(p); });
        });
    add(command::resetGainCurve, "Reset Gain Curve", "Arrangement", "Remove every gain point of the selected audio parts; their part gain stays", {},
        [this, fades] { fades(session.resetGainCurves(session.selectedArrangementParts())); },
        [this, audioEditable] { return audioEditable() && session.canResetGainCurve(session.selectedArrangementParts()); });
    add(command::stripSilence, juce::String::fromUTF8("Strip Silence…"), "Arrangement",
        "Split the selected audio parts into their sounding pieces and remove the silence between them", {},
        [this] { afterAraRender("Strip Silence", "Strip Silence measures the audio file.", "opens Strip Silence", [this] { arrangement.showStripSilence(); }); },
        [this, processable] { return processable() && !arrangement.audioProcessOpen(); });
    // D87: ARA 2 on the selected audio parts. No default keystroke.
    add(command::araEdit, "Edit with ARA Plugin", "Arrangement",
        "Edit the selected audio parts in an ARA plugin such as Melodyne, in the editor panel", {},
        [this] { editWithAra({}); },
        [this, audioEditable]
        {
            if (!audioEditable()) return false;
            const auto parts = session.selectedArrangementParts();
            for (const auto& plugin : session.araPlugins()) if (session.canEditWithAra(parts, plugin.id)) return true;
            return false;
        });
    add(command::araRender, "Render ARA to Audio", "Arrangement",
        "Write the ARA plugin's edits of the selected parts into new audio files in the project; the parts leave ARA", {},
        [this] { renderAraParts(session.selectedArrangementParts()); },
        [this, audioEditable] { return audioEditable() && session.canRenderAra(session.selectedArrangementParts()); });
    add(command::araRemove, "Remove ARA", "Arrangement",
        "Return the selected parts to their original audio and discard the ARA plugin's edits", {},
        [this, fades] { araPanel.release(); fades(session.removeAra(session.selectedArrangementParts())); },
        [this, audioEditable] { return audioEditable() && session.canRemoveAra(session.selectedArrangementParts()); });
    // D123: the selected audio track's ARA slot and Follow track ARA. No default keystroke.
    const auto araTrack = [this] { return session.selectedTrackIdentity(); };
    add(command::araTrackSet, juce::String::fromUTF8("Set Track ARA Plugin…"), "Track",
        "Put an ARA plugin in the selected audio track's ARA slot: every part of the track, and every part added later, is edited in it", {},
        [this] { setTrackAraPlugin({}); },
        [this, araTrack]
        {
            for (const auto& plugin : session.araPlugins()) if (session.canSetTrackAra(araTrack(), plugin.id)) return true;
            return false;
        });
    add(command::araTrackRender, "Render Track ARA to Audio", "Track",
        "Write the ARA edits of the parts that follow the selected track's ARA slot into new audio files; the slot stays", {},
        [this] { renderTrackAra(); }, [this, araTrack] { return session.canRenderTrackAra(araTrack()); });
    add(command::araTrackRemove, juce::String::fromUTF8("Remove Track ARA…"), "Track",
        "Empty the selected track's ARA slot: its parts are rendered or return to their original audio", {},
        [this] { removeTrackAra(); }, [this, araTrack] { return session.canRemoveTrackAra(araTrack()); });
    add(command::araOpenEditor, "Open ARA Editor", "Arrangement",
        "Open the selected ARA part's plugin in its own window", {},
        [this] { openAraEditor(); }, [this] { return araEditorPart().isValid(); });
    add(command::araFollowTrack, "Follow Track ARA", "Arrangement",
        "Give the selected parts their track's ARA plugin; parts with their own plugin lose its edits", {},
        [this] { followTrackAra(); },
        [this, audioEditable] { return audioEditable() && session.canFollowTrackAra(session.selectedArrangementParts()); });
    // D106: a recording's covered pieces are muted parts; this unmutes (or mutes) the selection in one step.
    add(command::mutePart, "Mute Part", "Arrangement",
        "Mute the selected parts, or unmute them when all are muted; a muted part stays in place and plays nothing", {},
        [this]
        {
            const auto parts = session.selectedArrangementParts();
            const bool all = std::all_of(parts.begin(), parts.end(), [this](const auto& p) { return session.partMuted(p); });
            showResult(session.setPartsMuted(parts, !all));
            refresh();
        },
        [this] { return !session.isRecording() && !session.selectedArrangementParts().empty(); });
    add(command::crossfadeSelectedParts, "Crossfade Selected Parts", "Arrangement",
        "Crossfade selected audio parts that touch or overlap on a track; touching parts overlap by 20 ms", {},
        [this, fades] { fades(session.crossfadeAudioParts(session.selectedArrangementParts())); },
        [this, audioEditable] { const auto parts = session.selectedArrangementParts();
            return audioEditable() && std::count_if(parts.begin(), parts.end(), [this](const auto& p) { return session.isAudioPart(p); }) >= 2; });
    using Fade = ProjectSession::FadeEdge;
    for (const auto& [id, edge, shape, name] : { std::tuple { command::fadeInLinear, Fade::in, tracktion::AudioFadeCurve::linear, "Fade In Shape: Linear" },
                                                 std::tuple { command::fadeInConvex, Fade::in, tracktion::AudioFadeCurve::convex, "Fade In Shape: Convex" },
                                                 std::tuple { command::fadeInConcave, Fade::in, tracktion::AudioFadeCurve::concave, "Fade In Shape: Concave" },
                                                 std::tuple { command::fadeInSCurve, Fade::in, tracktion::AudioFadeCurve::sCurve, "Fade In Shape: S-curve" },
                                                 std::tuple { command::fadeOutLinear, Fade::out, tracktion::AudioFadeCurve::linear, "Fade Out Shape: Linear" },
                                                 std::tuple { command::fadeOutConvex, Fade::out, tracktion::AudioFadeCurve::convex, "Fade Out Shape: Convex" },
                                                 std::tuple { command::fadeOutConcave, Fade::out, tracktion::AudioFadeCurve::concave, "Fade Out Shape: Concave" },
                                                 std::tuple { command::fadeOutSCurve, Fade::out, tracktion::AudioFadeCurve::sCurve, "Fade Out Shape: S-curve" },
                                                 std::tuple { command::crossfadeEqualPower, Fade::crossfade, tracktion::AudioFadeCurve::convex, "Crossfade Shape: Equal Power" },
                                                 std::tuple { command::crossfadeEqualGain, Fade::crossfade, tracktion::AudioFadeCurve::linear, "Crossfade Shape: Equal Gain" } })
        add(id, name, "Arrangement", juce::String("Give the selected audio parts' ")
                + (edge == Fade::in ? "fade in" : edge == Fade::out ? "fade out" : "crossfades") + " this shape", {},
            [this, fades, edge = edge, shape = shape] { fades(session.setAudioFadeShape(session.selectedArrangementParts(), edge, shape)); },
            [this, audioEditable, edge = edge] { return audioEditable() && session.hasAudioFade(session.selectedArrangementParts(), edge); });
    // An application setting, as Chase: never in the document or its undo history.
    add(command::antiClickFades, "Anti-click Fades", "Settings", "Add a 5 ms fade to every audio part edge that has no fade, in playback and render", {},
        [this] { showResult(session.setAntiClickFades(!session.antiClickFades())); refresh(); });
    add(command::legato, "Legato", "Piano Roll", "Extend each selected note to the next attack of its part plus the overlap ticks; same pitches never overlap; applies a pending preview", {},
        [this] { applyFunction(ProjectSession::MidiFunction::legato); },
        [this, hasPart]
        {
            // A Legato preview on whole parts (no selection) is applied by this command too.
            return session.midiPreview() == ProjectSession::MidiFunction::legato
                || (hasPart() && (editorOpen || commandContext() == CommandContext::inlineNotes) && !roll.selectedNotes().empty());
        });
    add(command::editVelocity, juce::String::fromUTF8("Edit velocity value…"), "Piano Roll", juce::String::fromUTF8("Type the velocity of the selected notes (1–127) over the dot; Enter applies, Escape cancels"), {},
        [this]
        {
            if (commandContext() == CommandContext::inlineNotes) { if (!arrangement.editVelocity()) showStatus("Show the inline velocity lane to type a velocity", true); }
            else roll.editVelocity();
        },
        [this, notes] { return notes() && !roll.selectedNotes().empty(); });
    // D39: the project grid, shared by the piano roll and the arrangement.
    const auto feelToggle = [this](grid::Feel feel)
    { return [this, feel] { changeGrid([feel](grid::Setting& s) { s.feel = s.feel == feel ? grid::Feel::straight : feel; }); }; };
    const auto stepGrid = [this](int direction)
    {
        return [this, direction]
        {
            const auto current = session.gridSetting().mode == grid::Mode::free ? 16 : roll.gridValue();
            const auto* found = std::find(std::begin(grid::values), std::end(grid::values), current);
            const auto index = std::clamp(static_cast<int>(found - std::begin(grid::values)) + direction,
                                          0, static_cast<int>(std::size(grid::values)) - 1);
            changeGrid([index](grid::Setting& s) { s.mode = grid::Mode::fixed; s.value = grid::values[index]; });
        };
    };
    add(command::gridAuto, "Grid: Auto", "Grid", "Toggle a grid value that follows the zoom", {key('G')}, [this]
    {
        const auto value = roll.gridValue();
        changeGrid([value](grid::Setting& s)
        {
            if (s.mode == grid::Mode::automatic) { s.mode = grid::Mode::fixed; s.value = value; }
            else s.mode = grid::Mode::automatic;
        });
    }, editable);
    add(command::gridFiner, "Grid: finer", "Grid", "Halve the grid value", {key('[')}, stepGrid(1), editable);
    add(command::gridCoarser, "Grid: coarser", "Grid", "Double the grid value, up to one bar", {key(']')}, stepGrid(-1), editable);
    add(command::gridTriplet, "Grid: triplet", "Grid", "Toggle triplet grid values", {key('T')}, feelToggle(grid::Feel::triplet), editable);
    add(command::gridDotted, "Grid: dotted", "Grid", "Toggle dotted grid values", {key('.')}, feelToggle(grid::Feel::dotted), editable);
    add(command::gridFree, "Grid: free", "Grid", "Turn snapping off", {}, [this]
    { changeGrid([](grid::Setting& s) { s.mode = grid::Mode::free; }); }, editable);
    add(command::addNote, "Add MIDI note", "Piano Roll", "Insert a note at the visible grid start", {key('N')}, [this] { roll.addNote(); }, notes);

    commands.onError = [this](auto message) { showStatus(message, true); };
    // D110: the New… and Edit Template… panels cover a working document, so they hold the registry like a recovery chooser.
    const auto modalPanel = [this] { return chooserView && chooserView->purpose() != StartupChooser::Purpose::launch; };
    commands.suspended = [this, modalPanel] { return loadingView != nullptr || (chooserView && chooserView->isRecovery()) || modalPanel() || araRendering || glueRendering || rendering; }; // D87, D79, D80: or a render is running
    commands.runsWhileSuspended = [this, modalPanel](int id)
    {
        if (rendering) return id == command::cancelRender;
        if (chooserView && chooserView->isRecovery() && !chooserView->hasDiscardQuestion())
            return id == command::openRecoveryCopy || id == command::discardRecoveryCopy
                || id == command::continueStartup || id == command::palette || id == command::keybindings;
        if (modalPanel())
            return id == command::newDocument || id == command::setDefaultTemplate || id == command::clearDefaultTemplate
                || id == command::closeDocument || (id >= command::nextProjectTab && id <= command::newProjectTab)
                || id == command::palette || id == command::keybindings;
        return false;
    };
    commands.onMappingsChanged = [this] { updateCommandHints(); installMacMenu(); };
    addAssistantCommands(entries); // D89
    addTabCommands(entries); // D111
    commands.initialise(std::move(entries));
    installMacMenu();
    arrangement.onCommandKey = [this](const auto& k, bool part)
    {
        return dispatchCommandKey(k, arrangement.tempoKeysTarget() ? CommandContext::tempo
                                     : arrangement.markerKeysTarget() ? CommandContext::markers
                                     : arrangement.chordKeysTarget() ? CommandContext::chords
                                     : arrangement.noteKeysTarget() ? CommandContext::inlineNotes
                                     : part ? CommandContext::parts : CommandContext::tracks);
    };
    arrangement.commandShortcut = [this](int id) { return commands.shortcut(id); };
    arrangement.commandEnabled = [this](int id) { return commands.enabled(id); };
    arrangement.selectionIsGuide = [this]
    {
        bool any = false;
        for (const auto& part : session.selectedArrangementParts())
            if (session.isAudioPart(part) && !session.isAraPart(part)) { if (!session.isGuidePart(part)) return false; any = true; }
        return any;
    };
    strip.commandShortcut = secondStrip.commandShortcut = mixer.commandShortcut = arrangement.commandShortcut; // D61 automation menus
    arrangement.onTrackCommand = [this](int id, const juce::ValueTree& target)
    {
        for (int i = 0; i < session.trackNames().size(); ++i)
            if (session.trackIdentity(i) == target)
            {
                // Keep a multi-channel selection: a context-menu action on one of the
                // selected channels must still apply to every selected channel.
                const auto& selected = session.selectedTrackIdentities();
                if (std::find(selected.begin(), selected.end(), target) == selected.end())
                    session.selectTrack(i);
                session.selectFolder({});
                const juce::ScopedValueSetter<std::optional<CommandContext>> scope(commandContextOverride, CommandContext::tracks);
                const juce::ScopedValueSetter<bool> groupScope(arrangement.groupTracksForNewFolder, id == command::newFolder);
                commands.invoke(id);
                return;
            }
    };
    strip.onTrackCommand = mixer.onTrackCommand = arrangement.onTrackCommand;
    roll.onCommandKey = [this](const auto& k) { return dispatchCommandKey(k, CommandContext::notes); };
    // Retain editing focus when opening command search from the transport bar.
    commandsButton.setMouseClickGrabsKeyboardFocus(false);
    commandsButton.onClick = [this] { showCommandPalette(); };
    commandPalette = std::make_unique<CommandPalette>(commands);
    addChildComponent(*commandPalette);
    commandPalette->onDismiss = [this] { dismissCommandPalette(); };
    // D61.3: "Automation: add {owner › parameter}" for the selected channel, as results of Automation: add parameter….
    commandPalette->offers = [this](const juce::String& query)
    {
        std::vector<CommandPalette::Offer> offers;
        const auto words = juce::StringArray::fromTokens(query.toLowerCase(), " \t", "");
        // D87: "Edit with Melodyne": one result per ARA plugin that can take the selected parts.
        for (const auto& plugin : session.araPlugins())
        {
            const auto name = "Edit with " + plugin.name;
            const auto haystack = (name + " ara").toLowerCase();
            bool match = session.canEditWithAra(session.selectedArrangementParts(), plugin.id);
            for (const auto& word : words) match &= haystack.contains(word);
            if (match) offers.push_back({ name, command::araEdit, [this, id = plugin.id] { editWithAra(id); }, true });
        }
        // D123: "Set Track ARA Plugin: Melodyne", one result per plugin the selected audio track can take.
        for (const auto& plugin : session.araPlugins())
        {
            const auto name = "Set Track ARA Plugin: " + plugin.name;
            bool match = session.canSetTrackAra(session.selectedTrackIdentity(), plugin.id);
            for (const auto& word : words) match &= (name + " ara").toLowerCase().contains(word);
            if (match) offers.push_back({ name, command::araTrackSet, [this, id = plugin.id] { setTrackAraPlugin(id); }, true });
        }
        const auto track = session.selectedTrackIdentity();
        if (!track.isValid()) return offers;
        juce::StringArray open;
        for (const auto& lane : session.automationLanes(track)) open.add(lane.key);
        for (const auto& target : session.automationTargets(track))
        {
            const auto label = target.group == "Channel" ? target.name : target.group + juce::String::fromUTF8(" \xe2\x80\xba ") + target.name;
            const auto name = open.contains(target.key) ? "Automation: show " + label + " lane" : "Automation: add " + label;
            const auto haystack = (name + " " + target.group).toLowerCase();
            bool match = true;
            for (const auto& word : words) match &= haystack.contains(word);
            if (!match) continue;
            const auto key = target.key;
            offers.push_back({ name, command::automationAddParameter, [this, track, key] { arrangement.openAutomationLane(track, key); } });
            if (offers.size() >= 50) break;
        }
        return offers;
    };
    commandPalette->onChooseOffer = [this](std::function<void()> run)
    {
        const auto context = paletteContext;
        dismissCommandPalette();
        const juce::ScopedValueSetter<std::optional<CommandContext>> scope(commandContextOverride, context);
        if (run) run();
    };
    commandPalette->onChoose = [this](int id)
    {
        const auto context = paletteContext;
        dismissCommandPalette();
        const juce::ScopedValueSetter<std::optional<CommandContext>> scope(commandContextOverride, context);
        commands.invoke(id);
    };
    updateCommandHints();
}
void MainComponent::showCommandPalette()
{
    if (commandPalette->isVisible()) { dismissCommandPalette(); return; }
    roll.cancelGesture();
    araPanel.setCovered(true); // D87: a plugin's native view would sit above the palette
    paletteContext = commandContext();
    palettePreviousFocus = juce::Component::getCurrentlyFocusedComponent();
    if (paletteContext == CommandContext::text)
    {
        paletteContext = arrangement.partKeysTarget() ? CommandContext::parts : CommandContext::tracks;
    }
    commandPalette->setBounds(getLocalBounds());
    commandPalette->setVisible(true);
    commandPalette->toFront(false);
    commandPalette->begin(paletteContext == CommandContext::notes ? "Piano Roll"
        : paletteContext == CommandContext::orchestra ? "Orchestra"
        : paletteContext == CommandContext::tracks ? "Tracks" : "Parts");
}
void MainComponent::dismissCommandPalette()
{
    commandPalette->setVisible(false);
    araPanel.setCovered(false);
    if (palettePreviousFocus && palettePreviousFocus->isShowing()) palettePreviousFocus->grabKeyboardFocus();
    else arrangement.focusTimeline();
    palettePreviousFocus = nullptr;
}
void MainComponent::showKeybindings() { showSettings(settingsKeys); }
void MainComponent::updateCommandHints()
{
    if (chooserView && chooserView->isRecovery())
        chooserView->setRecoveryKeys(commands.shortcut(command::openRecoveryCopy),
                                     commands.shortcut(command::discardRecoveryCopy),
                                     commands.shortcut(command::continueStartup));
    const auto hint = [this](juce::Button& button, int id)
    { button.setTooltip(withShortcut(commands.find(id)->name, commands.shortcut(id), "  (")); };
    hint(commandsButton, command::palette);
    hint(playButton, command::playStop); hint(stopButton, command::stop); hint(rewindButton, command::start);
    hint(recordButton, command::record); updateCaptureButton(); hint(punchButton, command::togglePunch); hint(loopButton, command::loopTransport);
    hint(metronomeButton, command::metronome);
    hint(automationReadButton, command::automationRead);
    hint(tapButton, command::tapTempo);
    hint(conductorButton, command::conductor);
    updateMonitorFx();
    browser.updateHints();
    visibilityPanel.updateHints();
    rackEditor.refresh();
    browserButton.setTooltip(withShortcut("Show browser", commands.shortcut(command::showBrowser), "  ("));
    visibilityButton.setTooltip(withShortcut("Show visibility panel", commands.shortcut(command::showVisibilityPanel), "  ("));
    // The caret has no binding of its own: it names both play-start modes with their live bindings.
    {
        juce::StringArray modes;
        for (const auto id : { command::playModeResume, command::playModePrevious })
            if (const auto* entry = commands.find(id))
            {
                const auto shortcut = commands.shortcut(id);
                modes.add(withShortcut(entry->name, shortcut));
            }
        playModeButton.setTooltip("Play start mode  |  " + modes.joinIntoString("  |  "));
    }
    refreshAudioSettingsHints();
    strip.setTimeOffsetHint(commands.shortcut(command::trackTimeOffset));
    sequencerButton.setTooltip(withShortcut("Sequencer", commands.shortcut(command::closeEditor)));
    hint(assistantButton, command::toggleAssistant);
    hint(editorButton, command::toggleEditor); hint(closeEditorButton, command::closeEditor);
    hint(mixerButton, command::showMixer); hint(racksButton, command::showFxRacks);
    hint(orchestraButton, command::showOrchestra);
    hint(hybridMidiButton, command::showMidiParts); hint(hybridAudioButton, command::showAudioParts); hint(inspectorButton, command::trackInspector);
    hint(infoButton, command::toggleStatusInfo);
    hint(rollSelectButton, command::noteSelect); hint(rollDrawButton, command::noteDraw);
    hint(rollPaintButton, command::notePaint); hint(rollEraseButton, command::noteErase); hint(rollCutButton, command::noteCut);
    hint(rollShapeButton, command::noteShape); hint(rollGlueButton, command::noteGlue);
    hint(rollFitWidthButton, command::fitRollWidth); hint(rollFitHeightButton, command::fitRollHeight);
    {
        juce::StringArray grid;
        for (const auto id : { command::gridAuto, command::gridFiner, command::gridCoarser, command::gridFree })
            if (const auto* entry = commands.find(id))
                grid.add(withShortcut(entry->name, commands.shortcut(id)));
        for (auto* box : { &snapBox, &arrangement.gridBox })
            box->setTooltip("Snap grid  |  " + grid.joinIntoString("  |  "));
        for (auto* box : { &feelBox, &arrangement.gridFeelBox })
            box->setTooltip("Grid feel  |  " + withShortcut("Triplet", commands.shortcut(command::gridTriplet))
                + "  |  " + withShortcut("Dotted", commands.shortcut(command::gridDotted)));
    }
    const auto spoken = [this](const char* name, int id) { return withShortcut({}, commands.shortcut(id), juce::String(name) + ": ", ". "); };
    roll.setKeyboardHelp(spoken("Add note", command::addNote) + spoken("Select all", command::selectAll)
        + spoken("Duplicate", command::duplicate) + spoken("Delete", command::deleteSelection)
        + "Tab cycles notes. Arrows move notes. Escape cancels a gesture.");
    arrangement.updateCommandHints();
    mixer.setSearchHint(commands.shortcut(command::findTrack));
}
}
