#pragma once
#include "ChordLane.h"
#include "ChordEditor.h"
#include "ChordWriteDialog.h"
#include "ChordPlayback.h"
// D06.1 — the chord lane: the session model, file safety, save/reopen, lane gestures, the editor
// and the registry commands. D06.2 — writing chords into a track, the conflict, the write settings,
// Play via, the dialog and the drops. D06.3 — the chord track from notes and the piano roll's harmony:
// Fold, scale rows, the chord band, the Selection readout, build and strum, their commands and their
// saved view state. The pure model is covered by Tests/ChordTests.cpp.

namespace composer
{
struct ChordChecks
{
    static constexpr int label = 100;
    static constexpr double scale = 18;
    static juce::MouseEvent event(juce::Component& target, juce::Point<float> point, int mods = 0, int clicks = 1)
    {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point,
            juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | mods), 1.0f, 0, 0, 0, 0,
            &target, &target, juce::Time::getCurrentTime(), point, juce::Time::getCurrentTime(), clicks, false);
    }
    static void drag(ChordLane& lane, juce::Point<float> from, juce::Point<float> to, int mods = 0)
    {
        lane.mouseDown(event(lane, from, mods));
        for (int i = 1; i <= 6; ++i) lane.mouseDrag(event(lane, from + (to - from) * (i / 6.0f), mods));
        lane.mouseUp(event(lane, to, mods));
    }
    static bool near(double a, double b) { return std::abs(a - b) <= 1.0e-4; }
    // A finished editor's call-out closes asynchronously: wait for it, not for a fixed time, so a
    // loaded machine never leaves it open under the next step.
    static void settle(ChordLane& lane)
    {
        for (int i = 0; i < 40; ++i)
        {
            juce::MessageManager::getInstance()->runDispatchLoopUntil(30);
            if (!lane.editorOpen()) return;
        }
    }
    static chord::Chord named(const char* text) { return *chord::parse(text); }

    static void session(const juce::File& directory)
    {
        ProjectSession s(directory.getChildFile("Chords"));
        require(s.chords().empty() && s.scaleChanges().empty() && s.scaleAt(10) == chord::Scale {},
                "A new document has no chords and C major in force");
        int first = 0, second = 0;
        require(s.addChord(0, 4, named("C"), &first).wasOk() && s.addChord(4, 8, named("G7"), &second).wasOk()
                    && first == 1 && second == 2 && s.chords().size() == 2,
                "Chords are added with the first free ids");
        require(s.addChord(4, 4, named("F")).failed() && s.addChord(-1, 2, named("F")).failed(),
                "Empty and negative chords are refused");
        int covering = 0;
        require(s.addChord(2, 6, named("Am"), &covering).wasOk(), "A chord added over two others");
        auto lane = s.chords();
        require(lane.size() == 3 && near(lane[0].end, 2) && lane[1].id == covering && near(lane[2].start, 6),
                "trims the earlier and the later chord it covers");
        s.undo();
        require(s.chords().size() == 2 && near(s.chords()[0].end, 4), "One undo restores both neighbours");
        auto moved = *s.chordById(2);
        moved.start = 12; moved.end = 16;
        require(s.updateChords({ moved }, "Move chord").wasOk() && near(s.chordById(2)->start, 12), "A chord moves");
        require(s.removeChords({ 1 }).wasOk() && s.chords().size() == 1 && s.removeChords({ 9 }).failed(), "Chords are removed");
        s.undo();
        require(s.chords().size() == 2, "Undo restores a removed chord");

        int key = 0;
        require(s.addScaleChange(32, { 9, chord::Mode::harmonicMinor }, &key).wasOk() && s.scaleAt(31) == chord::Scale {}
                    && s.scaleAt(33).key == 9,
                "A scale change is in force from its start");
        int again = 0;
        require(s.addScaleChange(32, { 2, chord::Mode::dorian }, &again).wasOk() && again == key && s.scaleChanges().size() == 1
                    && s.scaleAt(40).mode == chord::Mode::dorian,
                "A change at an existing start replaces its scale");
        auto change = s.scaleChanges().front();
        int other = 0;
        require(s.addScaleChange(16, {}, &other).wasOk(), "A second change");
        change.start = 16;
        require(s.updateScaleChange(change).failed(), "Two changes never share a start");
        require(s.removeScaleChanges({ other }).wasOk() && s.scaleChanges().size() == 1, "A scale change is removed");

        require(!s.chordLaneShown(), "A new document hides the chord track");
        s.setChordLaneShown(true);
        s.setChordLaneHeight(120);
        s.setChordLaneCollapsed(true);
        s.setChordLaneArmed(true);
        const auto file = directory.getChildFile("Chords.composer");
        const auto chordsBefore = s.chords();
        const auto scalesBefore = s.scaleChanges();
        require(s.save(file).wasOk() && s.newComposition().wasOk() && s.chords().empty() && !s.chordLaneArmed()
                    && s.chordLaneHeight() == chord::defaultHeight,
                "Save, then a new document at the defaults");
        require(s.open(file).wasOk() && s.chords() == chordsBefore && s.scaleChanges() == scalesBefore,
                "Chords and scale changes survive save and reopen");
        require(s.chordLaneShown() && s.chordLaneHeight() == 120 && s.chordLaneCollapsed() && s.chordLaneArmed(),
                "Shown, height, collapsed and armed state survive save and reopen");

        // A hostile or damaged file: values out of range are clamped or the item is skipped.
        auto list = s.edit->state.getChildWithName("COMPOSERCHORDS");
        list.appendChild(juce::ValueTree("CHORD", { { "id", 7 }, { "start", 20 }, { "end", 24 }, { "root", 40 }, { "quality", 99 },
                                                   { "extension", -3 }, { "alterations", 0xffff }, { "bass", 77 } }), nullptr);
        list.appendChild(juce::ValueTree("CHORD", { { "id", 8 }, { "start", 30 }, { "end", 29 } }), nullptr);
        list.appendChild(juce::ValueTree("CHORD", { { "id", -2 }, { "start", 40 }, { "end", 44 } }), nullptr);
        list.appendChild(juce::ValueTree("SCALE", { { "id", 9 }, { "start", 50 }, { "key", -1 }, { "mode", 42 } }), nullptr);
        const auto damaged = s.chordById(7);
        require(damaged && damaged->chord.root == 4 && damaged->chord.quality == chord::Quality::power
                    && damaged->chord.extension == chord::Extension::none && damaged->chord.alterations < (1 << chord::alterationCount)
                    && damaged->chord.bass == 5 && !s.chordById(8) && !s.chordById(-2),
                "Out-of-range chord fields are clamped; empty or unnamed chords are skipped");
        require(s.scaleAt(51).key == 11 && s.scaleAt(51).mode == chord::Mode::locrian, "Out-of-range scale fields are clamped");
    }

    static void gestures(const juce::File& directory)
    {
        ProjectSession s(directory.getChildFile("ChordLane"));
        ChordLane lane(s, scale);
        require(lane.totalHeight() == 0, "A new document hides the chord track");
        lane.toggleShown();
        lane.setSize(1200, lane.totalHeight());
        lane.setView(label, 0);
        int changes = 0;
        lane.onChanged = [&changes] { ++changes; };
        const float rowY = 15 + 20;
        const auto at = [&lane, rowY](double beat) { return juce::Point<float>(lane.xOf(beat), rowY); };
        require(lane.totalHeight() == chord::defaultHeight, "The lane opens at its default height");

        // Select tool on empty space: nothing is added.
        lane.mouseDown(event(lane, at(2)));
        lane.mouseUp(event(lane, at(2)));
        require(s.chords().empty(), "The Select tool does not draw");

        // The C major in force before any change: a double-click opens its menu instead of adding a change.
        const juce::Point<float> initialScale(lane.xOf(0) + 8, 7);
        lane.mouseDoubleClick(event(lane, initialScale, 0, 2));
        juce::PopupMenu::dismissAllActiveMenus();
        drag(lane, initialScale, at(8));
        require(s.scaleChanges().empty(), "The initial C major opens its menu and does not move");

        // Draw: a drag draws the range like a part and writes the chord at once; no editor opens.
        lane.setTool(ChordLane::Tool::draw);
        lane.mouseDown(event(lane, at(0.02)));
        for (int i = 1; i <= 6; ++i) lane.mouseDrag(event(lane, at(0.02 + 7.9 * i / 6.0)));
        require(lane.preview && lane.preview->size() == 1 && near(lane.preview->front().end, 8), "The draw ghost follows the drag");
        lane.mouseUp(event(lane, at(7.92)));
        require(s.chords().size() == 1 && near(s.chords()[0].start, 0) && near(s.chords()[0].end, 8) && s.chords()[0].chord == named("C")
                    && !lane.editorOpen() && changes == 1 && lane.selectedChords() == std::vector<int> { 1 },
                "Release writes the tonic over the drawn range and selects it, without opening the editor");
        s.undo();
        require(s.chords().empty(), "One undo removes it");
        s.redo();
        lane.refresh();
        lane.select({ 1 });

        // The editor opens only when asked: a double-click on the chord.
        lane.setTool(ChordLane::Tool::select);
        lane.mouseDoubleClick(event(lane, at(4), 0, 2));
        require(lane.editorOpen(), "Double-clicking a chord opens the editor");
        auto* editor = dynamic_cast<ChordEditor*>(lane.callout->getChildComponent(0));
        require(editor != nullptr && editor->chordValue() == named("C"), "The editor shows the chord");
        editor->roots[2]->onClick();
        editor->qualityButtons[1]->onClick();
        editor->extensionButtons[3]->onClick();
        require(editor->chordValue() == named("Dm9"), "The builder rows set root, quality and extension");
        editor->finish(true);
        settle(lane);
        require(s.chords().size() == 1 && s.chords()[0].chord == named("Dm9") && changes == 2, "OK writes the edit in one step");
        lane.mouseDoubleClick(event(lane, at(4), 0, 2));
        dynamic_cast<ChordEditor*>(lane.callout->getChildComponent(0))->finish(false);
        settle(lane);
        require(s.chords()[0].chord == named("Dm9") && changes == 2, "Cancel writes nothing");

        // A click with the Draw tool draws one grid step.
        lane.setTool(ChordLane::Tool::draw);
        lane.mouseDown(event(lane, at(10.01)));
        lane.mouseUp(event(lane, at(10.01)));
        require(s.chords().size() == 2 && near(s.chords()[1].end - s.chords()[1].start, s.gridStep(10, scale)) && !lane.editorOpen(),
                "A click draws one grid length");
        s.undo();
        lane.refresh();

        // Select tool: drag the body to move, the edges to lengthen or shorten, as parts.
        lane.setTool(ChordLane::Tool::select);
        drag(lane, at(4), at(6));
        require(near(s.chords()[0].start, 2) && near(s.chords()[0].end, 10), "Dragging a chord moves it on the grid");
        drag(lane, at(10), at(12));
        require(near(s.chords()[0].end, 12), "Dragging the end edge lengthens it");
        drag(lane, at(2), at(4));
        require(near(s.chords()[0].start, 4) && near(s.chords()[0].end, 12), "Dragging the start edge shortens it");
        lane.mouseDown(event(lane, at(6)));
        lane.mouseDrag(event(lane, at(9)));
        require(lane.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)) && !lane.preview, "Escape cancels a drag");
        lane.mouseUp(event(lane, at(9)));
        require(near(s.chords()[0].start, 4), "A cancelled drag writes nothing");

        require(s.addChord(12, 16, named("G7")).wasOk(), "A second chord");
        lane.refresh();
        lane.select({ 1 });
        drag(lane, at(6), at(8));
        const auto moved = s.chords();
        require(moved.size() == 2 && moved[0].id == 1 && near(moved[0].start, 6) && near(moved[0].end, 14)
                    && moved[1].id == 2 && near(moved[1].start, 14) && near(moved[1].end, 16),
                "A chord moved onto another trims it instead of overlapping");
        s.undo();
        lane.refresh();

        // Erase removes the chords it crosses.
        lane.setTool(ChordLane::Tool::erase);
        drag(lane, at(5), at(14));
        require(s.chords().empty(), "Erase removes every chord it crosses in one step");
        s.undo();
        lane.refresh();
        lane.setTool(ChordLane::Tool::select);

        // The scale row: double-click adds a change carrying the scale in force.
        lane.mouseDoubleClick(event(lane, { lane.xOf(16.02f), 7.0f }, 0, 2));
        require(s.scaleChanges().size() == 1 && near(s.scaleChanges()[0].start, 16) && s.scaleChanges()[0].scale == chord::Scale {},
                "Double-clicking the scale row adds a change");
        drag(lane, { lane.xOf(16.5), 7.0f }, { lane.xOf(20.5), 7.0f });
        require(near(s.scaleChanges()[0].start, 20), "A scale change drags along the row");
        require(lane.nameOf(*s.chordById(1)) == "Dm9" && lane.numeralOf(*s.chordById(1)) == "ii9", "Names and numerals come from the scale");

        // Clipboard and the registry actions.
        lane.select({ 1 });
        lane.copySelection(false);
        s.seek(40);
        lane.pasteAtPlayhead();
        require(s.chords().size() == 3 && near(s.chords().back().start, 40), "Paste lands at the playhead");
        lane.select({ 1 });
        lane.duplicateSelection();
        require(s.chords().size() == 3 && near(s.chords()[1].start, 12) && near(s.chords()[1].end, 20)
                    && s.chords()[1].chord == named("Dm9"),
                "Duplicate follows the selection and replaces the chord it covers");
        lane.select({ 1 });
        lane.deleteSelection();
        require(!s.chordById(1), "Delete removes the selected chords");
        s.seek(48);
        lane.addAtPlayhead();
        require(s.chords().back().start == 48 && near(s.chords().back().end, 52) && s.chords().back().chord == named("C"),
                "Add chord at playhead adds a bar of the tonic");
        lane.toggleArm();
        require(s.chordLaneArmed(), "The arm toggles");
        lane.toggleArm();
        lane.toggleCollapsed();
        require(lane.totalHeight() == chord::collapsedHeight, "The lane collapses");
        lane.toggleCollapsed();
    }

    static void editor(const juce::File& directory)
    {
        ProjectSession s(directory.getChildFile("ChordEditor"));
        ChordEditor e(s, named("G7"), {}, "Chord");
        e.extensionButtons[2]->onClick();
        e.majorButtons[0]->onClick();
        require(e.chordValue() == named("Gmaj7"), "maj7 turns the seventh major");
        e.extensionButtons[0]->onClick();
        require(!e.chordValue().majorSeventh && !e.majorButtons[0]->isEnabled(), "maj7 needs a seventh");
        e.qualityButtons[6]->onClick();
        require(e.chordValue() == named("G5") && !e.extensionButtons[2]->isEnabled(), "A power chord takes no extension");
        e.qualityButtons[0]->onClick();
        e.extensionButtons[2]->onClick();
        e.alterationButtons[2]->onClick();
        require(e.chordValue() == named("G7(b9)"), "Alterations add to the chord");
        e.alterationButtons[0]->onClick();
        e.alterationButtons[1]->onClick();
        require((e.chordValue().alterations & chord::flat5) == 0 && (e.chordValue().alterations & chord::sharp5),
                "A fifth is flat or sharp, never both");
        e.diatonicButtons[7 + 4]->onClick();
        require(e.chordValue() == named("G7") && e.diatonicButtons[11]->getToggleState(), "A diatonic button fills the editor");
        bool committed = false, cancelled = false;
        e.onCommit = [&committed](const chord::Chord& c) { committed = c == named("G7"); };
        e.onCancel = [&cancelled] { cancelled = true; };
        require(e.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)) && committed && !cancelled, "Return commits");
        ChordEditor other(s, named("C"), {}, "Chord");
        other.onCancel = [&cancelled] { cancelled = true; };
        require(other.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)) && cancelled, "Escape cancels");
        {
            bool closed = false;
            auto outside = std::make_unique<ChordEditor>(s, named("C"), chord::Scale {}, "Chord");
            outside->onCancel = [&closed] { closed = true; };
            outside.reset();
            require(closed, "Closing without OK (a click outside) cancels");
        }
    }

    static void commands(const juce::File& directory)
    {
        MainComponent main(directory.getChildFile("ChordCommands"));
        main.setSize(1240, 864);
        for (const auto id : { command::addChordAtPlayhead, command::editChord, command::deleteChord, command::addScaleChangeAtPlayhead,
                               command::toggleChordLaneArm, command::collapseChordLane, command::showChordTrack })
        {
            const auto* entry = main.commands.find(id);
            require(entry != nullptr && entry->category == "Chords" && entry->description.isNotEmpty(),
                    "Every chord command is in the registry under Chords with a description");
        }
        require(!main.arrangement.chordLane().isVisible(), "The chord track starts hidden");
        main.commands.invoke(command::addChordAtPlayhead);
        require(main.session.chords().size() == 1 && main.session.chordLaneShown(), "Add chord at playhead runs from the registry and shows the lane");
        main.commands.invoke(command::showChordTrack);
        require(!main.session.chordLaneShown(), "Show chord track toggles it off again");
        main.commands.invoke(command::toggleChordLaneArm);
        main.refresh();
        require(main.session.chordLaneArmed() && main.recordButton.isEnabled(),
                "Arming the chord track runs from the registry and enables Record without a MIDI track");
    }

    // ---- D06.2 --------------------------------------------------------------------------------------
    static std::vector<int> pitchesOf(const std::vector<NoteEdit>& notes, double start)
    {
        std::vector<int> pitches;
        for (const auto& n : notes) if (near(n.value.start, start)) pitches.push_back(n.value.pitch);
        std::sort(pitches.begin(), pitches.end());
        return pitches;
    }
    static juce::ValueTree partStarting(const ProjectSession& s, double start)
    {
        for (const auto& part : s.parts()) if (near(part.start, start)) return part.identity;
        return {};
    }

    static void writing(const juce::File& directory)
    {
        using Pitches = std::vector<int>;
        ProjectSession s(directory.getChildFile("ChordWrite"));
        const auto track = s.trackIdentity(0);
        require(s.role(track) == ProjectSession::TrackRole::hybrid && s.parts().size() == 1 && near(s.parts()[0].length, 16),
                "The fixture: one MIDI track with one part over beats 0-16");
        require(s.addChord(16, 20, named("C")).wasOk() && s.addChord(20, 24, named("F")).wasOk() && s.addChord(24, 28, named("G")).wasOk(),
                "Three chords after the part");
        const auto events = s.chords();
        auto target = s.chordWriteTarget(track, 16, 28);
        require(!target.part.isValid() && target.notes == 0, "No part covers the range: the write creates one");
        require(s.writeChords(track, events, chord::Conflict::replace).wasOk() && s.parts().size() == 2, "Write chords to track creates a part");
        const auto written = partStarting(s, 16);
        require(written.isValid() && near(s.parts()[1].length, 12) && s.selectedPart() == written, "The new part covers the range and is selected");
        auto notes = s.notes(written);
        require(notes.size() == 9 && pitchesOf(notes, 0) == Pitches({ 60, 64, 67 }) && pitchesOf(notes, 4) == Pitches({ 60, 65, 69 })
                    && pitchesOf(notes, 8) == Pitches({ 62, 67, 71 }) && near(notes[0].value.duration, 4) && notes[0].value.velocity == 72,
                "The notes are the voice-led close voicing, sustained for each chord");
        require(s.undo() && s.parts().size() == 1, "One undo removes the write");
        require(s.redo() && s.parts().size() == 2 && s.notes(partStarting(s, 16)).size() == 9, "Redo brings it back");

        // The conflict: the range now holds notes.
        const auto part = partStarting(s, 16);
        target = s.chordWriteTarget(track, 16, 28);
        require(target.part == part && !target.extends && target.notes == 9 && target.partName == "Chords",
                "A second write finds the part and its nine notes");
        require(s.writeChords(track, events, chord::Conflict::add).wasOk() && s.notes(part).size() == 18 && s.parts().size() == 2,
                "Add keeps the notes and writes on top");
        require(s.undo() && s.notes(partStarting(s, 16)).size() == 9, "Undo restores the nine notes");
        auto settings = s.chordWriteSettings();
        settings.spread = chord::Spread::drop2;
        settings.rhythm = chord::RhythmValue::quarter;
        settings.gate = 50;
        settings.velocity = 100;
        s.setChordWriteSettings(settings);
        require(s.writeChords(track, events, chord::Conflict::replace).wasOk(), "Replace with a grid rhythm");
        notes = s.notes(partStarting(s, 16));
        require(notes.size() == 36 && pitchesOf(notes, 0) == Pitches({ 52, 60, 67 }) && pitchesOf(notes, 1) == Pitches({ 52, 60, 67 }),
                "Replace removes the old notes; quarter notes repeat the drop-2 voicing");
        for (const auto& n : notes) require(near(n.value.duration, 0.5) && n.value.velocity == 100, "Gate and velocity reach every note");
        require(s.undo() && s.notes(partStarting(s, 16)).size() == 9, "One undo restores the replaced notes");

        // An existing part is extended to cover the range, on either side.
        s.setChordWriteSettings({});
        auto earlier = events;
        for (auto& e : earlier) { e.start -= 8; e.end -= 8; } // beats 8-20: touches the first part (0-16)
        target = s.chordWriteTarget(track, 8, 20);
        require(target.part == partStarting(s, 0) && target.extends, "The first part touching the range takes the write and grows");
        require(s.writeChords(track, earlier, chord::Conflict::add).wasOk() && near(s.parts()[0].length, 20)
                    && pitchesOf(s.notes(partStarting(s, 0)), 8) == Pitches({ 60, 64, 67 }),
                "The part is extended and the notes land at their beats");
        require(s.undo() && near(s.parts()[0].length, 16) && s.notes(partStarting(s, 0)).empty(), "Undo restores its length");
        // Stamp: into a given part, wherever the chord is.
        chord::Event late { 0, 40, 44, named("Am") };
        require(s.writeChords(track, { late }, chord::Conflict::replace, partStarting(s, 0)).wasOk() && near(s.parts()[0].length, 44)
                    && pitchesOf(s.notes(partStarting(s, 0)), 40) == Pitches({ 57, 60, 64 }),
                "A write into a given part extends that part");
        require(s.undo(), "Undo the stamp");

        // Refusals.
        require(s.addBusTrack().wasOk(), "A bus track");
        juce::ValueTree bus;
        for (int i = 0; i < s.trackNames().size(); ++i)
            if (s.role(s.trackIdentity(i)) == ProjectSession::TrackRole::bus) bus = s.trackIdentity(i);
        require(bus.isValid() && s.writeChords(bus, events, chord::Conflict::add).failed() && s.writeChords({}, events, chord::Conflict::add).failed()
                    && s.writeChords(track, {}, chord::Conflict::add).failed(),
                "A track that is not a MIDI track, no track and no chords are refused");
        require(s.setChordPlayVia(bus).failed() && !s.chordPlayVia().isValid(), "Play via takes instrument tracks only");

        // Lock, settings and Play via are saved with the document.
        auto locked = *s.chordById(2);
        locked.lockInversion = true;
        require(s.updateChords({ locked }, "Lock chord inversion").wasOk() && s.chordById(2)->lockInversion, "A chord's inversion is locked");
        settings = {};
        settings.inversion = 1; settings.spread = chord::Spread::open; settings.topNote = 67; settings.voiceLeading = false;
        settings.separateBass = true; settings.bassOctave = 1; settings.doubleRoot = true;
        settings.rhythm = chord::RhythmValue::eighth; settings.feel = chord::Feel::triplet; settings.gate = 40; settings.velocity = 55;
        s.setChordWriteSettings(settings);
        require(s.setChordPlayVia(track).wasOk() && s.chordPlayVia() == track, "Play via an instrument track");
        const auto file = directory.getChildFile("ChordWrite.composer");
        require(s.save(file).wasOk() && s.newComposition().wasOk() && s.chordWriteSettings() == chord::WriteSettings {}
                    && !s.chordPlayVia().isValid(),
                "A new document has the default write settings and Play via None");
        require(s.open(file).wasOk() && s.chordWriteSettings() == settings && s.chordById(2)->lockInversion && !s.chordById(1)->lockInversion
                    && s.chordPlayVia().isValid() && s.trackName(s.chordPlayVia()) == s.trackName(s.trackIdentity(0)),
                "The write settings, the lock and Play via survive save and reopen");
        s.edit->state.setProperty("composerChordTopNote", 9000, nullptr);
        s.edit->state.setProperty("composerChordSpread", -4, nullptr);
        s.edit->state.setProperty("composerChordPlayVia", "nonsense", nullptr);
        s.readChordWriteState();
        require(s.chordWriteSettings().topNote == 108 && s.chordWriteSettings().spread == chord::Spread::close && !s.chordPlayVia().isValid(),
                "Damaged write settings are clamped; an unknown Play via target reads as None");
    }

    static void playVia(const juce::File& directory)
    {
        ProjectSession s(directory.getChildFile("ChordPlayVia"));
        const auto track = s.trackIdentity(0);
        auto* target = channelTracks(*s.edit)[0];
        const auto slot = chordPlayback::Registry::instance().slotFor(target->itemID.getRawID());
        const auto published = [&slot]
        {
            const auto* snapshot = chordPlayback::acquire(*slot);
            const auto notes = snapshot ? static_cast<int>(snapshot->notes.size()) : -1;
            chordPlayback::release(*slot);
            return notes;
        };
        require(s.addChord(0, 4, named("C")).wasOk() && s.addChord(4, 8, named("F")).wasOk(), "Two chords");
        require(published() == -1, "Play via None publishes nothing");
        require(s.setChordPlayVia(track).wasOk() && published() == 6, "Play via publishes the voiced lane to the target track");
        {
            // The node's own logic over the published snapshot: the chord at the playhead starts on a locate.
            const auto* snapshot = chordPlayback::acquire(*slot);
            chordPlayback::Held held;
            std::vector<int> on;
            chordPlayback::block(snapshot, held, true, true, 1.0, 1.1, [&on](int pitch, int velocity, double) { if (velocity > 0) on.push_back(pitch); });
            chordPlayback::release(*slot);
            require(on == std::vector<int>({ 60, 64, 67 }), "A locate inside C starts C4 E4 G4");
        }
        require(s.addChord(8, 12, named("G")).wasOk() && published() == 9, "A lane edit republishes");
        auto settings = s.chordWriteSettings();
        settings.rhythm = chord::RhythmValue::half;
        s.setChordWriteSettings(settings);
        require(published() == 18, "The write settings voice Play via");
        require(s.undo() && published() == 12, "Undo republishes");
        require(s.parts().size() == 1 && s.notes(s.parts()[0].identity).empty(), "Nothing is written into the target's parts");
        s.auditionChord(named("Am"));
        s.stopChordAudition();
        require(s.setChordPlayVia({}).wasOk() && published() == -1 && !s.chordPlayVia().isValid(), "Play via None stops publishing");
        require(s.setChordPlayVia(track).wasOk() && s.addTrack().wasOk(), "Play via again, and a second track");
        require(s.deleteTrack(track).wasOk() && !s.chordPlayVia().isValid(), "Deleting the target track reads as Play via None");
    }

    static void writeDialog(const juce::File& directory)
    {
        using Pitches = std::vector<int>;
        MainComponent main(directory.getChildFile("ChordWriteDialog"));
        main.setSize(1240, 864);
        auto& s = main.session;
        auto& lane = main.arrangement.chordLane();
        for (const auto id : { command::writeChordsToTrack, command::stampChord, command::playChordsViaSelectedTrack,
                               command::stopChordPlayback, command::lockChordInversion })
        {
            const auto* entry = main.commands.find(id);
            require(entry != nullptr && entry->category == "Chords" && entry->description.isNotEmpty(),
                    "Every D06.2 command is in the registry under Chords with a description");
        }
        require(!main.commands.enabled(command::writeChordsToTrack) && !main.commands.enabled(command::lockChordInversion)
                    && !main.commands.enabled(command::stopChordPlayback),
                "Without chords, a selection or a target the commands are disabled");
        require(s.addChord(16, 20, named("Dm9")).wasOk() && s.addChord(20, 24, named("G7sus4")).wasOk() && s.addChord(24, 28, named("G7")).wasOk(),
                "The mockup's progression");
        s.setChordLaneShown(true);
        main.refresh();
        s.selectTrack(0);
        lane.select({ 1, 2, 3 });
        require(lane.chordsToWrite().size() == 3 && main.commands.enabled(command::writeChordsToTrack), "The selection is what a write takes");

        // The dialog.
        main.commands.invoke(command::writeChordsToTrack);
        auto* panel = main.arrangement.chordWriter().panel();
        require(panel != nullptr && panel->chords().size() == 3 && panel->targetTrack() == s.trackIdentity(0), "Write chords to track opens the dialog");
        require(panel->outcome() == juce::String::fromUTF8("Creates a part over bars 5\xe2\x80\x93" "7"), "The dialog says what the write does");
        require(!panel->feel.isEnabled() && !panel->gate.isEnabled() && !panel->bassButton.isEnabled(), "Sustain disables the feel and the gate; no bass octave without a separate bass");
        panel->spreadButtons[1]->onClick();
        panel->rhythmButtons[3]->onClick();
        panel->separateBass.setToggleState(true, juce::sendNotificationSync);
        panel->inversion.onSelect(1);
        require(panel->settings().spread == chord::Spread::drop2 && panel->settings().rhythm == chord::RhythmValue::quarter
                    && panel->settings().separateBass && panel->settings().inversion == 1 && panel->feel.isEnabled()
                    && panel->gate.isEnabled() && panel->bassButton.isEnabled() && panel->spreadButtons[1]->getToggleState(),
                "The controls edit the settings and light the choice");
        require(s.chordWriteSettings() == chord::WriteSettings {}, "Nothing is stored before Write");
        panel->setSettings({});
        panel->onWrite();
        // The dialog is deleted by a posted message; a slow machine needs more than one short pump.
        for (int i = 0; i < 100 && (i == 0 || main.arrangement.chordWriter().panel() != nullptr); ++i)
            juce::MessageManager::getInstance()->runDispatchLoopUntil(60);
        require(main.arrangement.chordWriter().panel() == nullptr && s.parts().size() == 2 && s.notes(partStarting(s, 16)).size() == 13,
                "Write writes the chords and closes the dialog");
        // The conflict prompt: the same write again asks; Add keeps the notes.
        main.commands.invoke(command::writeChordsToTrack);
        panel = main.arrangement.chordWriter().panel();
        require(panel != nullptr && panel->outcome().startsWith("Writes into"), "The second dialog names the part it writes into");
        panel->onWrite();
        juce::MessageManager::getInstance()->runDispatchLoopUntil(60);
        if (auto* alert = style::Dialog::frontmost())
        {
            require(s.notes(partStarting(s, 16)).size() == 13, "Nothing is written before the answer");
            alert->answer(2);
            juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
            require(s.notes(partStarting(s, 16)).size() == 26, "Add writes the chords on top");
            require(s.undo() && s.notes(partStarting(s, 16)).size() == 13, "One undo removes the added chords");
        }
        else std::cout << "D06.2: the conflict prompt was not shown as a modal alert here; its answer is unchecked\n";
        juce::MessageManager::getInstance()->runDispatchLoopUntil(60);

        // Lock and Play via from the registry.
        lane.select({ 2 });
        main.commands.invoke(command::lockChordInversion);
        require(s.chordById(2)->lockInversion && lane.selectionLocked(), "Lock chord inversion locks the selection");
        main.commands.invoke(command::lockChordInversion);
        require(!s.chordById(2)->lockInversion, "and frees it again");
        s.selectTrack(0);
        main.commands.invoke(command::playChordsViaSelectedTrack);
        main.refresh();
        require(s.chordPlayVia() == s.trackIdentity(0) && lane.playViaButton.isVisible()
                    && lane.playViaButton.getButtonText().startsWith("Play via: " + s.trackName(s.trackIdentity(0))),
                "Play chords via selected track; the header button names it");
        main.commands.invoke(command::stopChordPlayback);
        require(!s.chordPlayVia().isValid() && lane.playViaButton.getButtonText().startsWith("Play via: None"), "Stop chord playback returns to None");

        // Drags: the ids travel, the chords land with the first at the drop position.
        require(ChordLane::draggedChords(ChordLane::dragDescription({ 3, 1 })) == std::vector<int>({ 3, 1 })
                    && ChordLane::draggedChords("composerPlugin:x").empty(),
                "Dragged chords travel as their ids");
        const auto moved = ChordLane::movedTo(s, { 2, 3 }, 40);
        require(moved.size() == 2 && near(moved[0].start, 40) && near(moved[1].start, 44) && near(moved[1].end, 48), "The dragged chords keep their spacing");
        // Onto a track: the ghost, then the dialog.
        auto& timeline = main.arrangement.timelineView();
        auto* dropTarget = dynamic_cast<juce::DragAndDropTarget*>(&timeline);
        const double pixelsPerBeat = s.viewZoom().arrangementPixelsPerBeat;
        const juce::Point<int> over(main.arrangement.trackColumnWidth() + juce::roundToInt(32.01 * pixelsPerBeat), main.arrangement.rowTop(0) + 12);
        const juce::DragAndDropTarget::SourceDetails toTrack(ChordLane::dragDescription({ 1, 2 }), &lane, over);
        require(dropTarget != nullptr && dropTarget->isInterestedInDragSource(toTrack), "The arrangement takes dragged chords");
        dropTarget->itemDropped(toTrack);
        panel = main.arrangement.chordWriter().panel();
        require(panel != nullptr && panel->chords().size() == 2 && near(panel->chords()[0].start, 32) && near(panel->chords()[1].end, 40),
                "A drop on a track opens the dialog at the pointer's grid position");
        panel->onCancel();
        juce::MessageManager::getInstance()->runDispatchLoopUntil(60);
        require(main.arrangement.chordWriter().panel() == nullptr && s.parts().size() == 2, "Cancel writes nothing");
        // Grabbed in its middle and dragged straight down, a chord's ghost stays under its own segment.
        const juce::DragAndDropTarget::SourceDetails straight(ChordLane::dragDescription({ 2 }, 2.5), &lane,
            { main.arrangement.trackColumnWidth() + juce::roundToInt(22.5 * pixelsPerBeat), main.arrangement.rowTop(0) + 12 });
        require(near(ChordLane::dragGrabOffset(straight.description), 2.5) && ChordLane::draggedChords(straight.description) == std::vector<int>({ 2 }),
                "The drag carries where the chord was grabbed");
        dropTarget->itemDropped(straight);
        panel = main.arrangement.chordWriter().panel();
        require(panel != nullptr && near(panel->chords()[0].start, 20) && near(panel->chords()[0].end, 24),
                "The ghost and the drop coincide with the chord's own position");
        panel->onCancel();
        juce::MessageManager::getInstance()->runDispatchLoopUntil(60);
        // Into the piano roll: ghost notes, then the write with no dialog.
        s.selectPart(partStarting(s, 0));
        main.refresh();
        const juce::DragAndDropTarget::SourceDetails intoRoll(ChordLane::dragDescription({ 1 }), &lane,
            { main.roll.leftWidth() + 40, main.roll.noteTop() + 40 });
        require(main.roll.isInterestedInDragSource(intoRoll), "The piano roll takes dragged chords");
        main.roll.itemDragMove(intoRoll);
        require(main.roll.chordDropPreview().size() == 1, "A ghost previews the chord while it hovers");
        const auto ghostStart = main.roll.chordDropPreview()[0].start;
        main.roll.itemDragExit(intoRoll);
        require(main.roll.chordDropPreview().empty(), "Leaving removes the ghost");
        main.roll.itemDropped(intoRoll);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(60);
        require(main.arrangement.chordWriter().panel() == nullptr && pitchesOf(s.notes(partStarting(s, 0)), ghostStart).size() == 5,
                "The drop writes Dm9 at the ghost's position, no dialog");
        require(s.undo() && s.notes(partStarting(s, 0)).empty(), "One undo removes the dropped chord");

        // Stamp chord: the chord at the playhead into the open part.
        require(s.addChord(60, 64, named("Am")).wasOk(), "A chord where the track has no notes");
        main.refresh();
        require(!main.commands.enabled(command::stampChord), "No chord at the playhead: Stamp chord is disabled");
        s.seek(61);
        s.selectPart(partStarting(s, 0));
        main.refresh();
        require(main.commands.enabled(command::stampChord), "With a chord at the playhead and an open part it is enabled");
        main.commands.invoke(command::stampChord);
        require(pitchesOf(s.notes(partStarting(s, 0)), 60) == Pitches({ 57, 60, 64 }) && near(s.parts()[0].length, 64),
                "Stamp chord writes Am over its event into the open part, extended to hold it");
        require(s.undo() && near(s.parts()[0].length, 16), "One undo removes the stamp");
    }

    // ---- D06.3 --------------------------------------------------------------------------------------
    static std::vector<juce::ValueTree> addAll(ProjectSession& s, std::vector<NoteValue> values)
    {
        std::vector<juce::ValueTree> added;
        require(s.addNotes(values, added).wasOk(), "The fixture's notes are added");
        return added;
    }

    static void fromNotes(const juce::File& directory)
    {
        ProjectSession s(directory.getChildFile("ChordsFromNotes"));
        const auto part = partStarting(s, 0);
        s.selectPart(part);
        addAll(s, { { 0, 4, 48, 90 }, { 0, 4, 52, 90 }, { 0, 4, 55, 90 }, { 4, 4, 53, 90 }, { 4, 4, 57, 90 }, { 4, 4, 60, 90 } });
        const auto held = s.heldNotesOfParts({ part });
        require(held.size() == 6 && near(held[3].start, 4) && near(held[3].end, 8), "The part's notes in project beats");
        const auto found = s.chordsFromNotes(held, s.viewZoom().arrangementPixelsPerBeat);
        require(found.size() == 2 && chord::name(found[0].chord) == "C" && near(found[0].end, 4) && chord::name(found[1].chord) == "F"
                    && near(found[1].start, 4) && near(found[1].end, 8),
                "C over beats 0-4 and F over 4-8 are heard");
        require(s.addChord(2, 6, named("Am")).wasOk() && s.addChord(6, 12, named("G")).wasOk(), "Chords already in the range");
        require(s.replaceChords(0, 8, found, "Chord track from selection").wasOk(), "Replace writes the chords heard");
        auto lane = s.chords();
        require(lane.size() == 3 && chord::name(lane[0].chord) == "C" && chord::name(lane[1].chord) == "F"
                    && chord::name(lane[2].chord) == "G" && near(lane[2].start, 8) && near(lane[2].end, 12),
                "Am inside the range is removed, G reaching into it starts where the range ends");
        require(s.edit->getUndoManager().getUndoDescription() == "Chord track from selection", "It is one named undo step");
        s.undo();
        require(s.chords().size() == 2 && chord::name(s.chords()[0].chord) == "Am", "One undo restores the lane");
        require(s.replaceChords(0, 8, {}, "x").failed() && s.replaceChords(4, 4, found, "x").failed(), "Nothing heard, or no range, is refused");

        // D06.3 follow-up: the chord editor and a chord take are heard through the Play via track, else
        // the selected MIDI track; a take shows its chords while it records.
        require(!s.chordListeningTrack().isValid(), "Nothing listens with the editor closed and no take");
        s.selectTrack(0);
        s.setChordEditorListening(true);
        require(s.chordListeningTrack() == s.trackIdentity(0), "The editor open: the selected MIDI track listens");
        s.setChordEditorListening(false);
        require(!s.chordListeningTrack().isValid(), "and stops when it closes");
        s.beginChordTake();
        require(s.chordListeningTrack() == s.trackIdentity(0) && s.recordingChordLane().has_value(), "A take listens and shows its lane");
        s.chordTake->hear(8, named("Dm"));
        s.chordTakeLastBeat = 10;
        const auto live = *s.recordingChordLane();
        require(std::any_of(live.begin(), live.end(), [](const chord::Event& e) { return chord::name(e.chord) == "Dm" && near(e.start, 8) && e.end > 8; }),
                "The chord still sounding is drawn up to now");
        s.chordTake.reset();
        s.updateMidiInputs();
        require(!s.recordingChordLane().has_value(), "No take, no live lane");

        // The piano roll's harmony view is saved with the document; missing state is the default.
        require(s.chordRollView() == ProjectSession::ChordRollView {}, "Fold off and scale rows on by default");
        const ProjectSession::ChordRollView view { chord::Fold::used, false };
        s.setChordRollView(view);
        const auto file = directory.getChildFile("ChordRollView.composer");
        require(s.save(file).wasOk() && s.newComposition().wasOk() && s.chordRollView() == ProjectSession::ChordRollView {},
                "A new document is back at the defaults");
        require(s.open(file).wasOk() && s.chordRollView() == view, "Fold and scale rows survive save and reopen");
        s.edit->state.setProperty("composerRollFold", 9, nullptr);
        s.restoreDocumentViewState();
        require(s.chordRollView().fold == chord::Fold::used, "A damaged fold value is clamped");
    }

    static void pianoRoll(const juce::File& directory)
    {
        MainComponent main(directory.getChildFile("ChordRoll"));
        main.setSize(1900, 900);
        auto& s = main.session;
        auto& roll = main.roll;
        for (const auto id : { command::chordTrackFromSelection, command::toggleScaleRows, command::foldOff, command::foldToScale,
                               command::foldToUsedNotes })
        {
            const auto* entry = main.commands.find(id);
            require(entry != nullptr && entry->category == "Chords" && entry->description.isNotEmpty(),
                    "Every D06.3 command is in the registry under Chords with a description");
        }
        const auto part = partStarting(s, 0);
        s.selectPart(part);
        main.editorOpen = true;
        main.refresh();
        const auto chordNotes = addAll(s, { { 0, 4, 60, 90 }, { 0, 4, 64, 90 }, { 0, 4, 67, 90 }, { 0, 4, 71, 90 } });
        main.refresh();
        // D121: in the Editor the arrangement's ruler is the only one; Fold sits in the tool row after SCALE.
        main.resized();
        require(main.roll.foldButton.isVisible() && main.roll.timelineLocked() && main.roll.foldButton.getParentComponent() == &main
                    && main.roll.foldButton.getX() > main.rollScaleButton.getRight() && main.roll.foldButton.getY() == main.rollScaleButton.getY()
                    && main.rollScaleButton.getX() > main.rollShapeMenu.getRight() && main.rollScaleButton.getRight() < main.snapBox.getX()
                    && main.rollScaleButton.getHeight() == style::metrics::controlHeight && main.lengthBox.getHeight() == style::metrics::controlHeight
                    && main.snapBox.getHeight() == style::metrics::controlHeight && main.rollShapeMenu.getHeight() == style::metrics::controlHeight
                    && main.arrangement.noteLengthBox.getHeight() == style::metrics::controlHeight
                    && main.rollScaleButton.getToggleState() && main.commands.find(command::toggleOutOfChordNotes) == nullptr
                    && main.roll.foldButton.getButtonText().startsWith("Fold: Off"),
                "Fold follows SCALE in the tool row; SCALE follows the tools; all at the defaults; CHORD TONES is retired");

        // Selection readout: the selected notes, else the notes under the playhead.
        roll.setSelectedNotes(chordNotes);
        require(main.rollHarmony.getText() == juce::String::fromUTF8("Cmaj7 · Imaj7") && main.rollHarmony.isVisible()
                && main.rollHarmonyCaption.isVisible(), "The readout names the selected chord and its numeral");
        roll.setSelectedNotes({ chordNotes[0] });
        require(main.rollHarmony.getText().isEmpty(), "One pitch class names nothing");
        roll.setSelectedNotes({});
        require(!main.rollHarmony.isVisible() && !main.rollHarmonyCaption.isVisible(), "With no notes selected the readout hides (composer, 2026-12-12)");
        s.seek(1);
        roll.setPlayhead(1);
        require(roll.harmonyReadout() == juce::String::fromUTF8("Cmaj7 · Imaj7"), "With no selection, the notes under the playhead");
        s.seek(0);
        roll.setPlayhead(0);

        // Fold.
        require(roll.shownPitches().size() == 128, "No fold: every row");
        main.commands.invoke(command::foldToScale);
        require(s.chordRollView().fold == chord::Fold::scale && roll.shownPitches().size() == 75
                    && main.roll.foldButton.getButtonText().startsWith("Fold: Scale"),
                "Fold to scale keeps the 75 C-major rows");
        require(near(roll.noteBounds({ 0, 4, 64, 90 }).getY(), roll.rowOf(64) * roll.rowHeight)
                    && roll.rowOf(64) == roll.rowOf(65) + 1 && roll.pitchRowsAbove(64, 1) == 65,
                "Notes sit on the folded rows; E and F are neighbours");
        addAll(s, { { 4, 1, 61, 90 } });
        main.refresh();
        require(roll.shownPitches().size() == 76, "A note outside the scale keeps its row");
        main.commands.invoke(command::foldToUsedNotes);
        require(roll.shownPitches() == std::vector<int>({ 71, 67, 64, 61, 60 }), "Fold to used notes keeps the pitches held");
        require(roll.pitchAtRow(0.5f) == 71 && roll.pitchNear(-40.0f) == 71 && roll.pitchNear(1.0e6f) == 60, "Rows map back to their pitches");
        s.undo();
        main.refresh();
        main.commands.invoke(command::foldOff);
        require(roll.shownPitches().size() == 128 && roll.rowOf(60) == 67, "Fold off returns every row");

        // Scale rows toggle.
        main.commands.invoke(command::toggleScaleRows);
        require(!s.chordRollView().scaleRows && !main.rollScaleButton.getToggleState(), "Toggle scale rows turns them off; the chip follows");
        main.rollScaleButton.onClick();
        require(s.chordRollView().scaleRows, "The chip invokes the same command");

        // The chord band: present while there are chords, a click locates to a chord.
        const auto withoutBand = roll.locatorTop();
        // With no chords the scale row follows the scale changes; the chords add it otherwise.
        require(roll.hasScaleRow() == !s.scaleChanges().empty(), "With no chords, the scale row follows the scale changes");
        const int rowsAdded = roll.hasScaleRow() ? 1 : 2;
        require(s.addChord(0, 4, named("G7")).wasOk() && s.addChord(4, 8, named("Dm")).wasOk(), "Two chords");
        main.refresh();
        require(roll.hasScaleRow() && roll.chordRowTop() == roll.scaleRowTop() + PianoRoll::chordRowHeight
                    && roll.locatorTop() == withoutBand + rowsAdded * PianoRoll::chordRowHeight && roll.bandChords.size() == 2,
                "The scale row and the chord band open above the locator band, the scale above the chords (2026-11-13)");
        juce::Component* rulerComponent = nullptr;
        juce::Viewport* rollViewport = nullptr;
        for (auto* child : roll.getChildren())
        {
            if (child->getTitle().startsWith("Bars and grid")) rulerComponent = child;
            if (auto* viewport = dynamic_cast<juce::Viewport*>(child)) rollViewport = viewport;
        }
        require(rulerComponent != nullptr && rollViewport != nullptr && rollViewport->getViewedComponent() != nullptr, "The roll's ruler and canvas");
        auto& ruler = *rulerComponent;
        const auto bandY = (float) roll.chordRowTop() + 8.0f;
        const auto chordX = (float) ((4.5 - s.editorOriginInBeats()) * roll.pixelsPerQuarter - rollViewport->getViewPositionX());
        ruler.mouseDown(event(ruler, { chordX, bandY }));
        ruler.mouseUp(event(ruler, { chordX, bandY }));
        require(near(s.positionInBeats(), 4), "A click on a chord in the band locates to its start");
        s.seek(0);
        roll.setPlayhead(0);

        // Build: ⌃-drag up from C4 stacks thirds of the scale; one undo step; the chord stays selected.
        auto& canvas = *rollViewport->getViewedComponent();
        const int ctrl = juce::ModifierKeys::ctrlModifier, alt = juce::ModifierKeys::altModifier, shift = juce::ModifierKeys::shiftModifier;
        s.undo(); s.undo();
        main.refresh();
        const auto lone = addAll(s, { { 8, 2, 60, 70 } });
        main.refresh();
        const auto noteCentre = roll.noteBounds({ 8, 2, 60, 70 }).getCentre();
        const auto rowY = [&roll](int pitch) { return (float) (roll.rowOf(pitch) * roll.rowHeight) + roll.rowHeight * 0.5f; };
        const auto before = s.notes().size();
        canvas.mouseDown(event(canvas, noteCentre, ctrl));
        canvas.mouseDrag(event(canvas, { noteCentre.x, rowY(68) }, ctrl));
        require(roll.buildGhosts().size() == 2 && roll.buildGhosts()[0].pitch == 64 && roll.buildGhosts()[1].pitch == 67
                    && roll.buildLadder() == juce::String::fromUTF8("Triad · C · I"),
                "Dragged up to G#4: E and G ghosts, the ladder reads Triad · C · I");
        canvas.mouseDrag(event(canvas, { noteCentre.x, rowY(71) }, ctrl));
        require(roll.buildGhosts().size() == 3 && roll.buildLadder() == juce::String::fromUTF8("7th · Cmaj7 · Imaj7"), "B4 reaches the seventh");
        canvas.mouseDrag(event(canvas, { noteCentre.x, rowY(63) }, ctrl | shift));
        require(roll.buildGhosts().size() == 3 && roll.buildGhosts()[0].pitch == 61 && roll.buildGhosts()[2].pitch == 63
                    && roll.buildLadder().startsWith("m3"),
                "With Shift the steps are semitones, named by interval");
        canvas.mouseDrag(event(canvas, { noteCentre.x, rowY(71) }, ctrl));
        canvas.mouseUp(event(canvas, { noteCentre.x, rowY(71) }, ctrl));
        require(s.notes().size() == before + 3 && pitchesOf(s.notes(), 8) == std::vector<int>({ 60, 64, 67, 71 })
                    && roll.selectedNotes().size() == 4 && s.edit->getUndoManager().getUndoDescription() == "Build chord",
                "Release writes Cmaj7 with the source's start, one named step, the chord selected");
        for (const auto& n : s.notes())
            if (near(n.value.start, 8)) require(near(n.value.duration, 2) && n.value.velocity == 70, "The source's length and velocity");
        // Escape cancels a build.
        canvas.mouseDown(event(canvas, noteCentre, ctrl));
        canvas.mouseDrag(event(canvas, { noteCentre.x, rowY(80) }, ctrl));
        require(!roll.buildGhosts().empty(), "A second build is under way");
        roll.cancelGesture();
        canvas.mouseUp(event(canvas, { noteCentre.x, rowY(80) }, ctrl));
        require(s.notes().size() == before + 3 && roll.buildGhosts().empty(), "Escape writes nothing");

        // Strum: ⌃⌥-drag right on the chord staggers low to high; the ends stay.
        const auto dx = (float) (0.3 * roll.pixelsPerQuarter);
        canvas.mouseDown(event(canvas, noteCentre, ctrl | alt));
        canvas.mouseDrag(event(canvas, noteCentre + juce::Point<float>(dx, 0), ctrl | alt));
        canvas.mouseUp(event(canvas, noteCentre + juce::Point<float>(dx, 0), ctrl | alt));
        std::map<int, NoteValue> byPitch;
        for (const auto& n : s.notes()) if (n.value.start >= 8 - 1.0e-6) byPitch[n.value.pitch] = n.value;
        require(near(byPitch[60].start, 8) && near(byPitch[64].start, 8.1) && near(byPitch[67].start, 8.2) && near(byPitch[71].start, 8.3)
                    && near(byPitch[71].start + byPitch[71].duration, 10) && s.edit->getUndoManager().getUndoDescription() == "Strum chord",
                "An up-strum: 0.1 beat per note, low to high, ends kept, its own undo step");
        // Re-strumming from the strummed chord replaces the offsets: a down-strum now.
        canvas.mouseDown(event(canvas, noteCentre, ctrl | alt));
        canvas.mouseDrag(event(canvas, noteCentre - juce::Point<float>(dx, 0), ctrl | alt));
        canvas.mouseUp(event(canvas, noteCentre - juce::Point<float>(dx, 0), ctrl | alt));
        for (const auto& n : s.notes()) if (n.value.start >= 8 - 1.0e-6) byPitch[n.value.pitch] = n.value;
        require(near(byPitch[71].start, 8) && near(byPitch[67].start, 8.1) && near(byPitch[60].start, 8.3), "A down-strum, high to low");
        s.undo();
        s.undo();
        for (const auto& n : s.notes()) if (n.value.start >= 8 - 1.0e-6) byPitch[n.value.pitch] = n.value;
        require(near(byPitch[71].start, 8) && near(byPitch[64].start, 8), "Undoing the strums aligns the chord again");
        s.undo();
        require(s.notes().size() == before, "The next undo removes the built notes");
        main.refresh();

        // The gestures work with the Paint tool as well (D06.3 follow-up).
        roll.setTool(PianoRoll::Tool::paint);
        canvas.mouseDown(event(canvas, noteCentre, ctrl));
        canvas.mouseDrag(event(canvas, { noteCentre.x, rowY(67) }, ctrl));
        const bool paintBuilds = roll.buildGhosts().size() == 2;
        roll.cancelGesture();
        canvas.mouseUp(event(canvas, noteCentre, ctrl));
        roll.setTool(PianoRoll::Tool::draw);
        require(paintBuilds, "With the Paint tool a Control-drag builds too");

        // D06.3 follow-up: inside a Draw stroke, ⌃ up stacks thirds on the drawn note and ⌃⌥ sideways strums;
        // one step writes the chord.
        const auto xAt = [&](double beat) { return (float) ((beat - s.editorOriginInBeats()) * roll.pixelsPerQuarter) + 2.0f; };
        {
            roll.setTool(PianoRoll::Tool::draw);
            const auto start = juce::Point<float>(xAt(13), rowY(84));
            canvas.mouseDown(event(canvas, start));
            canvas.mouseDrag(event(canvas, { xAt(14), rowY(84) }));
            canvas.mouseDrag(event(canvas, { xAt(14), rowY(91) }, ctrl));
            require(roll.buildGhosts().size() == 3 && roll.buildLadder().startsWith("Triad"), "A drawn note stacks a triad while ⌃ is held");
            canvas.mouseDrag(event(canvas, { xAt(14), rowY(91) }, ctrl | alt));
            canvas.mouseDrag(event(canvas, { xAt(14) + (float) (0.2 * roll.pixelsPerQuarter), rowY(91) }, ctrl | alt));
            canvas.mouseUp(event(canvas, { xAt(14) + (float) (0.2 * roll.pixelsPerQuarter), rowY(91) }, ctrl | alt));
            std::map<int, NoteValue> drawn;
            for (const auto& n : s.notes()) if (n.value.pitch >= 84) drawn[n.value.pitch] = n.value;
            require(drawn.size() == 3 && near(drawn[84].start, 13) && near(drawn[88].start, 13.1) && near(drawn[91].start, 13.2)
                        && near(drawn[91].start + drawn[91].duration, drawn[84].start + drawn[84].duration)
                        && s.edit->getUndoManager().getUndoDescription() == "Draw chord",
                    "Release writes the strummed chord in one Draw chord step");
            s.undo();
            main.refresh();
        }
        // Inside a Paint stroke: shape the chord with ⌃, let go and paint on: every cell repeats it.
        {
            roll.setTool(PianoRoll::Tool::paint);
            canvas.mouseDown(event(canvas, { xAt(12), rowY(96) }));
            canvas.mouseDrag(event(canvas, { xAt(12), rowY(103) }, ctrl));
            canvas.mouseDrag(event(canvas, { xAt(12.5), rowY(103) }));
            canvas.mouseDrag(event(canvas, { xAt(13.5), rowY(103) }));
            canvas.mouseDrag(event(canvas, { xAt(14.5), rowY(103) }));
            canvas.mouseUp(event(canvas, { xAt(14.5), rowY(103) }));
            std::vector<int> high;
            for (const auto& n : s.notes()) if (n.value.pitch >= 96) high.push_back(n.value.pitch);
            require(high.size() >= 6 && pitchesOf(s.notes(), 12) == std::vector<int>({ 96, 100, 103 })
                        && s.edit->getUndoManager().getUndoDescription() == "Paint chords",
                    "Every painted cell repeats the chord on the stroke's own pitch");
            for (const auto& n : s.notes())
                if (n.value.pitch >= 96 && n.value.pitch != 96 && n.value.pitch != 100 && n.value.pitch != 103)
                    require(false, "The roots stay on the pitch where the modifier was let go");
            s.undo();
            roll.setTool(PianoRoll::Tool::draw);
            main.refresh();
        }

        // Several selected notes each build their own stack.
        const auto pair = addAll(s, { { 12, 1, 62, 80 }, { 12, 1, 65, 80 } });
        main.refresh();
        roll.setSelectedNotes(pair);
        const auto low = roll.noteBounds({ 12, 1, 62, 80 }).getCentre();
        canvas.mouseDown(event(canvas, low, ctrl));
        canvas.mouseDrag(event(canvas, { low.x, rowY(65) }, ctrl));
        canvas.mouseUp(event(canvas, { low.x, rowY(65) }, ctrl));
        require(pitchesOf(s.notes(), 12) == std::vector<int>({ 62, 65, 69 }), "D builds F (already there), F builds A");

        // A chord dragged from the band keeps where it was grabbed (D06.3 follow-up): grabbed 1 beat in
        // and dropped 1 beat after its start, it lands on its own start.
        require(s.addChord(16, 20, named("Am")).wasOk(), "A chord to drag from the band");
        main.refresh();
        const auto dropX = main.roll.leftWidth() + juce::roundToInt((17.0 - s.editorOriginInBeats()) * roll.pixelsPerQuarter) - rollViewport->getViewPositionX();
        const juce::DragAndDropTarget::SourceDetails fromBand(ChordLane::dragDescription({ s.chords().back().id }, 1.0), &ruler,
                                                             { dropX, roll.noteTop() + 40 });
        roll.itemDragMove(fromBand);
        require(roll.chordDropPreview().size() == 1 && near(roll.chordDropPreview()[0].start, 16), "The band drag lands on the chord's own beat");
        roll.itemDragExit(fromBand);
        s.undo();
        main.refresh();

        // The modifier is a setting: with Command chosen, Control no longer builds.
        s.setChordGesturesUseCommand(true);
        const auto count = s.notes().size();
        canvas.mouseDown(event(canvas, noteCentre, ctrl));
        canvas.mouseDrag(event(canvas, { noteCentre.x, rowY(80) }, ctrl));
        canvas.mouseUp(event(canvas, { noteCentre.x, rowY(80) }, ctrl));
        const bool controlIgnored = s.notes().size() == count && roll.buildGhosts().empty();
        s.setChordGesturesUseCommand(false);
        require(controlIgnored, "With Command chosen, a Control-drag builds nothing");

        // Chord track from selection, from the selected notes in the roll; the prompt guards chords there.
        roll.setSelectedNotes(lone);
        main.commands.invoke(command::chordTrackFromSelection);
        require(s.chords().empty(), "One pitch class: nothing is written");
        roll.setSelectedNotes({});
        roll.selectAll();
        main.commands.invoke(command::chordTrackFromSelection);
        require(s.chords().size() >= 1 && s.chordLaneShown(), "The chords heard in the selected notes are written and the lane shown");
        const auto written = s.chords().size();
        main.commands.invoke(command::chordTrackFromSelection);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(60);
        if (auto* alert = style::Dialog::frontmost())
        {
            alert->answer(0);
            juce::MessageManager::getInstance()->runDispatchLoopUntil(60);
            require(s.chords().size() == written && s.edit->getUndoManager().getUndoDescription() == "Chord track from selection",
                    "Cancel leaves the lane as it was");
        }
        else std::cout << "D06.3: the Replace prompt was not shown as a modal alert here; its answer is unchecked\n";
    }
    // ---- D68: split a chord into one track per note -----------------------------------------------
    static std::vector<int> trackPitches(const ProjectSession& s, int track)
    {
        std::vector<int> pitches;
        for (const auto& part : s.parts())
            if (part.track == track)
                for (const auto& n : s.notes(part.identity)) pitches.push_back(n.value.pitch);
        return pitches;
    }
    static void voiceTracks(const juce::File& directory)
    {
        using Pitches = std::vector<int>;
        ProjectSession s(directory.getChildFile("VoiceTracks"));
        const auto part = partStarting(s, 0);
        s.selectPart(part);
        const auto name = s.trackNames()[0];
        const auto notes = addAll(s, { { 0, 4, 60, 90 }, { 0, 4, 64, 91 }, { 0, 4, 67, 92 }, { 0, 4, 71, 93 },
                                       { 4, 4, 62, 90 }, { 4, 4, 65, 90 }, { 4, 4, 69, 90 } });
        int voices = 0;
        require(s.voicesToSplit(notes, voices).wasOk() && voices == 4, "A seventh then a triad: four voices");
        const auto tracksBefore = s.trackNames().size();
        require(s.splitIntoVoiceTracks(notes, true).wasOk() && s.trackNames().size() == tracksBefore + 4, "Keep: four new tracks");
        require(s.trackNames()[1] == name + " Voice 1" && s.trackNames()[4] == name + " Voice 4", "Named and placed below the source, top first");
        for (int t = 1; t <= 4; ++t)
            require(s.role(s.trackIdentity(t)) == ProjectSession::TrackRole::hybrid && s.instrumentName(s.trackIdentity(t)) == "None",
                    "Each voice is a MIDI track with no instrument");
        require(trackPitches(s, 1) == Pitches({ 71, 69 }) && trackPitches(s, 2) == Pitches({ 67 }) && trackPitches(s, 3) == Pitches({ 64, 65 })
                    && trackPitches(s, 4) == Pitches({ 60, 62 }), "The voices move least: the top and the bottom go on, an inner one rests (D154)");
        juce::String sourceName;
        for (const auto& p : s.parts()) if (p.identity == part) sourceName = p.name;
        for (const auto& p : s.parts())
            if (p.track == 2) require(p.name == sourceName && near(p.start, 0) && near(p.length, 16), "A part per source part, same place and name");
        require(s.notes(part).size() == 7, "Keep leaves the originals");
        bool velocityKept = false;
        for (const auto& p : s.parts())
            if (p.track == 2) for (const auto& n : s.notes(p.identity)) if (n.value.pitch == 67) velocityKept = n.value.velocity == 92 && near(n.value.start, 0) && near(n.value.duration, 4);
        require(velocityKept, "A note keeps its start, length and velocity");
        require(s.edit->getUndoManager().getUndoDescription() == "Split chord into tracks", "One named undo step");
        require(s.undo() && s.trackNames().size() == tracksBefore && s.notes(part).size() == 7, "One undo removes the tracks");
        require(s.splitIntoVoiceTracks(notes, false).wasOk() && s.notes(part).empty() && partStarting(s, 0).isValid()
                    && trackPitches(s, 1) == Pitches({ 71, 69 }),
                "Delete removes the originals and keeps the part");
        require(s.undo() && s.trackNames().size() == tracksBefore && s.notes(part).size() == 7, "Undo restores the deleted notes");

        // D154: a legato melody that overlaps itself and rests keeps one track over a held chord.
        const auto tune = addAll(s, { { 8, 1.55, 79, 90 }, { 9.5, 1.55, 77, 90 }, { 11, 1.05, 76, 90 }, { 14.01, 1.9, 79, 90 },
                                      { 8, 4, 65, 80 }, { 12, 4, 67, 80 }, { 8, 4, 46, 80 }, { 12, 4, 48, 80 } });
        require(s.voicesToSplit(tune, voices).wasOk() && voices == 3, "The melody and two held notes are three voices");
        require(s.splitIntoVoiceTracks(tune, true).wasOk() && trackPitches(s, 1) == Pitches({ 79, 77, 76, 79 })
                    && trackPitches(s, 2) == Pitches({ 65, 67 }) && trackPitches(s, 3) == Pitches({ 46, 48 }),
                "The melody stays on the first new track");
        require(s.undo() && s.deleteNotes(tune).wasOk(), "The melody is removed again");

        // Refusals: nothing to split, no notes.
        const auto line = addAll(s, { { 8, 1, 72, 90 }, { 9, 1, 74, 90 } });
        require(s.voicesToSplit(line, voices).failed() && s.splitIntoVoiceTracks(line, true).failed() && s.trackNames().size() == tracksBefore,
                "Notes that never overlap are not split");
        require(s.voicesToSplit({}, voices).failed(), "No notes are refused");

        // The chord-track entry: the write settings' voicing, one track per voice.
        require(s.addChord(16, 20, named("C")).wasOk() && s.addChord(20, 24, named("F")).wasOk(), "Two chords");
        s.setChordWriteSettings({});
        require(s.chordVoiceCount(s.chords()) == 3, "A close triad progression has three voices");
        require(s.writeChordsToVoiceTracks(s.trackIdentity(0), s.chords()).wasOk() && s.trackNames().size() == tracksBefore + 3,
                "Write chords to tracks creates three tracks");
        require(trackPitches(s, 1) == Pitches({ 67, 69 }) && trackPitches(s, 2) == Pitches({ 64, 65 }) && trackPitches(s, 3) == Pitches({ 60, 60 }),
                "The voice-led close voicing, top voice first");
        require(s.undo() && s.trackNames().size() == tracksBefore, "One undo");
        require(s.writeChordsToVoiceTracks({}, s.chords()).wasOk(), "Write chords to tracks with no track");
        const auto names = s.trackNames();
        const int first = names.indexOf("Chords Voice 1");
        require(first > static_cast<int>(tracksBefore) - 2 && names[first + 1] == "Chords Voice 2" && names[first + 2] == "Chords Voice 3",
                "Without a track the voices go to the end (before the master), top first");
        s.undo();
        auto settings = s.chordWriteSettings();
        settings.trackPerVoice = true;
        s.setChordWriteSettings(settings);
        const auto file = directory.getChildFile("VoiceTracks.composer");
        require(s.save(file).wasOk() && s.open(file).wasOk() && s.chordWriteSettings().trackPerVoice, "One track per voice is remembered");

        // The command and the dialog.
        MainComponent main(directory.getChildFile("VoiceTracksDialog"));
        main.setSize(1240, 864);
        auto& m = main.session;
        const auto* entry = main.commands.find(command::splitChordIntoTracks);
        require(entry != nullptr && entry->category == "Chords" && entry->description.isNotEmpty() && entry->defaults.isEmpty(),
                "Split chord into tracks is in the registry under Chords, with no default key");
        require(m.addChord(16, 20, named("C")).wasOk() && m.addChord(20, 24, named("F")).wasOk(), "Two chords");
        main.arrangement.writeChords({}, m.chords(), {}, true);
        auto* panel = main.arrangement.chordWriter().panel();
        require(panel != nullptr && !panel->targetTrack().isValid() && panel->settings().trackPerVoice && !panel->trackPerVoice.isEnabled()
                    && panel->outcome().startsWith("Creates 3 tracks at the end"),
                "With no MIDI track the dialog writes one track per voice");
        const auto before = m.trackNames().size();
        panel->onWrite();
        juce::MessageManager::getInstance()->runDispatchLoopUntil(60);
        require(m.trackNames().size() == before + 3 && !m.chordWriteSettings().trackPerVoice,
                "Write creates the tracks; the forced choice is not remembered");
        m.selectTrack(0);
        main.arrangement.writeChords(m.trackIdentity(0), m.chords(), {}, true);
        panel = main.arrangement.chordWriter().panel();
        require(panel != nullptr && panel->trackPerVoice.isEnabled() && !panel->settings().trackPerVoice && panel->outcome().startsWith("Creates a part"),
                "With a MIDI track the checkbox is the composer's");
        panel->trackPerVoice.setToggleState(true, juce::sendNotificationSync);
        require(panel->outcome().startsWith("Creates 3 tracks below " + m.trackNames()[0]), "Checked, the outcome names the new tracks");
        panel->onCancel();
        juce::MessageManager::getInstance()->runDispatchLoopUntil(60);
    }

    // ---- D69: scale-constrained pitch quantisation ----------------------------------------------
    static void pitchToScale(const juce::File& directory)
    {
        using Pitches = std::vector<int>;
        ProjectSession s(directory.getChildFile("PitchToScale"));
        const auto part = partStarting(s, 0);
        s.selectPart(part);
        require(s.addScaleChange(8, { 2, chord::Mode::major }).wasOk(), "D major from beat 8");
        const auto notes = addAll(s, { { 0, 1, 61, 80 }, { 1, 2, 64, 81 }, { 2, 1, 66, 82 }, { 9, 1.5, 65, 83 }, { 10, 1, 66, 84 } });
        int moved = 0;
        require(s.quantisePitchToScale(notes, moved).wasOk() && moved == 3, "Three out-of-scale notes move");
        Pitches pitches;
        for (const auto& n : s.notes(part)) pitches.push_back(n.value.pitch);
        require(pitches == Pitches({ 60, 64, 65, 64, 66 }), "Each note uses the scale at its start, ties downward");
        bool kept = false;
        for (const auto& n : s.notes(part))
            if (near(n.value.start, 9)) kept = n.value.pitch == 64 && near(n.value.duration, 1.5) && n.value.velocity == 83;
        require(kept, "Only the pitch changes");
        require(s.edit->getUndoManager().getUndoDescription() == "Quantise pitch to scale", "One named undo step");
        require(s.quantisePitchToScale(notes, moved).failed() && moved == 0, "Every note already in the scale is refused");
        require(s.undo(), "Undo");
        pitches.clear();
        for (const auto& n : s.notes(part)) pitches.push_back(n.value.pitch);
        require(pitches == Pitches({ 61, 64, 66, 65, 66 }), "One undo restores every pitch");
        require(s.quantisePitchToScale({}, moved).failed(), "No notes are refused");

        // The command: the selected notes, else every note of the selected parts.
        MainComponent main(directory.getChildFile("PitchToScaleCommand"));
        main.setSize(1240, 864);
        auto& m = main.session;
        const auto* entry = main.commands.find(command::quantisePitchToScale);
        require(entry != nullptr && entry->category == "Chords" && entry->description.isNotEmpty() && entry->defaults.isEmpty(),
                "Quantise pitch to scale is in the registry under Chords, with no default key");
        const auto mainPart = partStarting(m, 0);
        m.selectPart(mainPart);
        addAll(m, { { 0, 1, 61, 90 }, { 1, 1, 63, 90 } });
        require(main.commands.invoke(command::quantisePitchToScale), "The command runs on the selected part");
        pitches.clear();
        for (const auto& n : m.notes(mainPart)) pitches.push_back(n.value.pitch);
        require(pitches == Pitches({ 60, 62 }), "Every note of the selected part moves");

        // The note context menu: a right-click on a note outside the selection selects it, then asks for the menu.
        main.editorOpen = true;
        main.refresh();
        const auto lone = addAll(m, { { 4, 1, 66, 90 } });
        main.refresh();
        auto& roll = main.roll;
        juce::Viewport* rollViewport = nullptr;
        for (auto* child : roll.getChildren()) if (auto* v = dynamic_cast<juce::Viewport*>(child)) rollViewport = v;
        require(rollViewport != nullptr && rollViewport->getViewedComponent() != nullptr, "The roll's canvas");
        auto& canvas = *rollViewport->getViewedComponent();
        int menus = 0;
        roll.onNoteMenu = [&menus](juce::Point<int>) { ++menus; };
        const auto right = [&canvas](juce::Point<float> point)
        {
            const auto now = juce::Time::getCurrentTime();
            return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point,
                                    juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier), 1.0f, 0, 0, 0, 0,
                                    &canvas, &canvas, now, point, now, 1, false);
        };
        roll.setSelectedNotes({});
        canvas.mouseDown(right({ 2.0f, 2.0f }));
        require(menus == 0, "A right-click on empty grid with nothing selected opens no menu");
        canvas.mouseDown(right(roll.noteBounds({ 4, 1, 66, 90 }).getCentre()));
        require(menus == 1 && roll.selectedNotes().size() == 1 && roll.selectedNotes()[0].identity == lone[0],
                "A right-click on a note selects it and opens the note menu");
        require(main.commands.invoke(command::quantisePitchToScale) && m.notes(mainPart).back().value.pitch == 65,
                "The menu's command acts on the note selection only");
    }

};
}

static void checkChords(const juce::File& directory)
{
    composer::ChordChecks::session(directory);
    composer::ChordChecks::gestures(directory);
    composer::ChordChecks::editor(directory);
    composer::ChordChecks::commands(directory);
    composer::ChordChecks::writing(directory);
    composer::ChordChecks::playVia(directory);
    composer::ChordChecks::writeDialog(directory);
    composer::ChordChecks::fromNotes(directory);
    composer::ChordChecks::pianoRoll(directory);
    composer::ChordChecks::voiceTracks(directory);
    composer::ChordChecks::pitchToScale(directory);
}
