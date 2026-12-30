#pragma once
// D102 — the MIDI functions drawer: the session layer (one undo step, the live preview, part growth,
// humanized controllers) and, in `ui`, the drawer, its commands and the step input of D103.

namespace composer
{
struct MidiFunctionChecks
{
    using F = ProjectSession::MidiFunction;
    static bool near(double a, double b, double tolerance = 1.0e-6) { return std::abs(a - b) <= tolerance; }
    static std::vector<juce::ValueTree> addAll(ProjectSession& s, const std::vector<NoteValue>& values)
    {
        std::vector<juce::ValueTree> added;
        require(s.addNotes(values, added).wasOk() && added.size() == values.size(), "Add notes");
        return added;
    }
    static std::vector<NoteValue> values(const ProjectSession& s, const juce::ValueTree& part)
    {
        std::vector<NoteValue> v;
        for (const auto& n : s.notes(part)) v.push_back(n.value);
        std::sort(v.begin(), v.end(), [](const NoteValue& a, const NoteValue& b) { return a.start < b.start || (a.start == b.start && a.pitch < b.pitch); });
        return v;
    }
    static int depth(const ProjectSession& s) { return s.edit->getUndoManager().getUndoDescriptions().size(); }

    static void session(const juce::File& directory)
    {
        ProjectSession s(directory.getChildFile("MidiFunctions"));
        const auto part = s.parts()[0].identity;
        require(s.selectPart(part), "Select the part");
        const auto notes = addAll(s, { { 0.3, 1, 60, 80 }, { 1.1, 1, 62, 80 } });
        ProjectSession::MidiFunctionRequest q;
        q.notes = notes;
        int changed = 0;

        // Run: one named undo step.
        require(s.runMidiFunction(q, changed).wasOk() && changed == 2, "Quantize both notes");
        auto v = values(s, part);
        require(near(v[0].start, 0.25) && near(v[1].start, 1.0) && near(v[0].duration, 1), "Quantized to 1/16, lengths kept");
        require(s.edit->getUndoManager().getUndoDescription() == "Quantize", "One undo step named Quantize");
        require(s.runMidiFunction(q, changed).failed() && changed == 0, "Nothing to quantize is refused");
        require(s.undo() && near(values(s, part)[0].start, 0.3), "Undo restores");

        // Preview: recomputed from the originals, never cumulative; cancel leaves no history and the redo as it was.
        std::vector<juce::ValueTree> extra;
        require(s.addNotes({ { 8, 1, 70, 80 } }, extra).wasOk() && s.undo(), "A redo step to keep");
        const auto redo = s.edit->getUndoManager().getRedoDescription();
        const auto before = depth(s);
        require(s.previewMidiFunction(q, changed).wasOk() && near(values(s, part)[0].start, 0.25), "Preview at full strength");
        q.quantize.strength = 0.5;
        require(s.previewMidiFunction(q, changed).wasOk() && near(values(s, part)[0].start, 0.275), "Preview recomputes from the originals");
        require(depth(s) == before + 1 && s.midiPreview() == F::quantize, "The preview is one pending transaction");
        require(s.cancelMidiPreview() && near(values(s, part)[0].start, 0.3) && depth(s) == before
                    && s.edit->getUndoManager().getRedoDescription() == redo && !s.midiPreview(),
                "Cancel restores the originals with no history and keeps the redo");

        // Apply keeps one undo step.
        require(s.previewMidiFunction(q, changed).wasOk(), "Preview again");
        s.applyMidiPreview();
        require(!s.midiPreview() && depth(s) == before + 1 && s.edit->getUndoManager().getUndoDescription() == "Quantize",
                "Apply keeps one Quantize step");
        require(s.undo() && near(values(s, part)[0].start, 0.3), "Undo the applied preview");

        // A failing recompute keeps the originals and the preview pending.
        ProjectSession::MidiFunctionRequest t;
        t.function = F::transpose;
        t.notes = notes;
        t.transpose.semitones = 2;
        require(s.previewMidiFunction(t, changed).wasOk() && values(s, part)[0].pitch == 62, "Transpose preview");
        t.transpose.semitones = 80;
        require(s.previewMidiFunction(t, changed).failed() && values(s, part)[0].pitch == 60 && s.midiPreview() == F::transpose,
                "Out of range: originals kept, preview pending");
        t.transpose.semitones = 0;
        // Another function cancels the pending one first.
        require(s.previewMidiFunction(q, changed).wasOk() && s.midiPreview() == F::quantize && values(s, part)[0].pitch == 60
                    && near(values(s, part)[0].start, 0.275), "A different function replaces the preview");
        // Another edit took over the history: the preview is left in place, the foreign edit is never undone.
        auto n = s.notes(part);
        n[0].value.velocity = 33;
        require(s.editNotes({ n[0] }).wasOk(), "A foreign edit during the preview");
        require(!s.cancelMidiPreview() && !s.midiPreview(), "Cancel does not undo foreign work");
        bool foreign = false;
        for (const auto& x : s.notes(part)) foreign |= x.value.velocity == 33;
        require(foreign, "The foreign edit stays");
        require(s.undo() && s.undo(), "Undo the foreign edit and the overtaken preview");
        require(near(values(s, part)[0].start, 0.3) && values(s, part)[0].velocity == 80, "Back to the originals");

        // Transpose in scale follows the scale in force at each note; out of range refuses the whole.
        require(s.addScaleChange(1, { 2, chord::Mode::dorian }).wasOk(), "D Dorian from beat 1");
        t.transpose = { 2, 0, true };
        require(s.runMidiFunction(t, changed).wasOk(), "Transpose two degrees");
        v = values(s, part);
        require(v[0].pitch == 64 && v[1].pitch == 65, "C major then D Dorian");
        t.transpose = { 70, 0, false };
        require(s.runMidiFunction(t, changed).failed() && values(s, part)[0].pitch == 64, "Out of range refuses everything");
        require(s.undo(), "Undo the transposition");

        // Note operator: the repeats replace the note and are produced for the selection.
        ProjectSession::MidiFunctionRequest o;
        o.function = F::noteOperator;
        o.notes = { notes[0] };
        o.noteOperator.count = 4;
        std::vector<juce::ValueTree> produced;
        require(s.runMidiFunction(o, changed, &produced).wasOk() && produced.size() == 4 && s.notes(part).size() == 5,
                "Four repeats");
        v = values(s, part);
        require(near(v[1].start, 0.55) && near(v[1].duration, 0.25) && v[3].pitch == 60, "Equal repeats keep the pitch");
        require(s.undo() && s.notes(part).size() == 2, "One undo removes the repeats");

        // Part growth (D37): a fixed length past the part end grows it.
        const auto length = s.parts()[0].length;
        const auto late = addAll(s, { { length - 0.5, 0.25, 67, 80 } });
        ProjectSession::MidiFunctionRequest g;
        g.notes = late;
        g.quantize.length = midifn::LengthMode::fixed;
        g.quantize.fixedValue = grid::bar;
        require(s.runMidiFunction(g, changed).wasOk() && s.parts()[0].length >= length + 3.5 - 1.0e-6, "The part grows to the fixed length");
        require(s.undo() && near(s.parts()[0].length, length), "Undo restores the part");

        // Humanize: same seed, same offsets; velocity in range; chords together; controllers but never pitch bend.
        const auto chord = addAll(s, { { 4, 1, 60, 100 }, { 4, 1, 64, 100 }, { 4, 1, 67, 100 } });
        require(s.addControllerLane(part, 1).wasOk() && s.addControllerLane(part, controller::pitchBendType).wasOk(), "Two lanes");
        require(s.setControllerPoints(part, 1, { { 0, 64 }, { 4, 64 }, { 8, 64 } }).wasOk()
                    && s.setControllerPoints(part, controller::pitchBendType, { { 0, 8192 }, { 4, 8192 } }).wasOk(), "Points");
        ProjectSession::MidiFunctionRequest h;
        h.function = F::humanize;
        h.notes = chord;
        h.fromSelection = true;
        h.seed = 42;
        h.humanize.timingMs = 50;
        h.humanize.velocityAmount = 20;
        h.humanize.controllers = true;
        h.humanize.controllerAmount = 10;
        require(s.previewMidiFunction(h, changed).wasOk(), "Humanize preview");
        const auto first = values(s, part);
        require(s.previewMidiFunction(h, changed).wasOk() && values(s, part) == first, "Same seed, same result");
        std::vector<NoteValue> chordNow;
        for (const auto& x : first) if (x.start > 3 && x.start < 5) chordNow.push_back(x);
        require(chordNow.size() == 3 && near(chordNow[0].start, chordNow[1].start) && near(chordNow[1].start, chordNow[2].start)
                    && std::abs(chordNow[0].start - 4) <= 0.05 * 2 + 1.0e-6, "The chord moves together within 50 ms");
        for (const auto& x : chordNow) require(x.velocity >= 80 && x.velocity <= 120 && near(x.duration, 1), "Velocity within 20, length kept");
        const auto cc = s.controllerPoints(part, 1);
        require(cc[0].value == 64 && cc[2].value == 64 && cc[1].value >= 54 && cc[1].value <= 74, "Only the selection's range of CC1");
        const auto bend = s.controllerPoints(part, controller::pitchBendType);
        require(bend[0].value == 8192 && bend[1].value == 8192, "Pitch bend is never humanized");
        s.applyMidiPreview();
        require(s.edit->getUndoManager().getUndoDescription() == "Humanize", "Humanize is one step");
        h.seed = 43;
        require(s.runMidiFunction(h, changed).wasOk() && values(s, part) != first, "A new seed draws new offsets");

        // Strum (D102 addition): a chord staggered low to high, ends kept, one named step; lone notes refused.
        ProjectSession::MidiFunctionRequest st;
        st.function = F::strum;
        st.notes = chord;
        require(s.undo(), "Undo the second humanize");
        require(s.undo(), "Undo the first humanize");
        require(s.runMidiFunction(st, changed).wasOk() && changed == 2, "Strum the chord");
        std::vector<NoteValue> strummed;
        for (const auto& x : values(s, part)) if (x.start > 3.9 && x.start < 4.2) strummed.push_back(x);
        std::sort(strummed.begin(), strummed.end(), [](auto& a, auto& b) { return a.pitch < b.pitch; });
        require(strummed.size() == 3 && near(strummed[0].start, 4) && near(strummed[1].start, 4.06) && near(strummed[2].start, 4.12)
                    && near(strummed[2].start + strummed[2].duration, 5), "30 ms per note at 120 bpm, low to high, ends kept");
        require(s.edit->getUndoManager().getUndoDescription() == "Strum", "One Strum step");
        st.notes = { notes[1] };
        require(s.runMidiFunction(st, changed).failed(), "No chord to strum");

        // Legato (D47, now a drawer function): a preview reaches the next attack plus the overlap; cancel restores.
        ProjectSession::MidiFunctionRequest lg;
        lg.function = F::legato;
        lg.notes = { notes[0] };
        lg.legatoOverlapTicks = 120;
        const auto lgBefore = depth(s);
        require(s.previewMidiFunction(lg, changed).wasOk() && changed == 1, "Legato preview");
        bool reached = false;
        for (const auto& x : s.notes(part)) if (x.identity == notes[0]) reached = near(x.value.duration, 1.1 - 0.3 + 0.125);
        require(reached, "The first note reaches the next attack plus 120 ticks");
        require(s.cancelMidiPreview() && depth(s) == lgBefore, "Cancel leaves no history");

        // Scale quantize (D69 in the drawer, 2026-11-13): preview, cancel, the D69 undo name, Up.
        const auto outside = addAll(s, { { 8, 1, 61, 80 }, { 9, 1, 66, 80 } });
        require(s.notesOutsideScale(outside) == 2 && s.notesOutsideScale({ notes[0] }) == 0, "Two notes outside C major");
        ProjectSession::MidiFunctionRequest sq;
        sq.function = F::scaleQuantize;
        sq.notes = outside;
        const auto sqBefore = depth(s);
        require(s.previewMidiFunction(sq, changed).wasOk() && changed == 2 && s.notesOutsideScale(outside) == 0, "Scale quantize preview");
        require(s.cancelMidiPreview() && depth(s) == sqBefore && s.notesOutsideScale(outside) == 2, "Cancel restores the pitches");
        sq.scaleDirection = chord::ScaleDirection::up;
        require(s.runMidiFunction(sq, changed).wasOk() && changed == 2
                    && s.edit->getUndoManager().getUndoDescription() == "Quantise pitch to scale", "One step with the D69 name");
        std::vector<int> pitches;
        for (const auto& x : s.notes(part))
            if (std::find(outside.begin(), outside.end(), x.identity) != outside.end()) pitches.push_back(x.value.pitch);
        std::sort(pitches.begin(), pitches.end());
        require(pitches == std::vector<int> { 62, 67 }, "Up: C# to D, F# to G");
        require(s.runMidiFunction(sq, changed).failed() && changed == 0, "Every note already in the scale is refused");
        require(s.undo(), "Undo the scale quantize");

        // Refusals and settings.
        require(s.runMidiFunction({}, changed).failed(), "No notes are refused");
        s.setMidiFunctionSettings("{\"x\":1}");
        require(s.midiFunctionSettings() == "{\"x\":1}", "Settings are an application property");
        s.setMidiFunctionSettings({});
    }

    static juce::MouseEvent press(juce::Component& target)
    {
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), { 2.0f, 2.0f },
                                juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 1.0f, 0, 0, 0, 0,
                                &target, &target, now, { 2.0f, 2.0f }, now, 1, false);
    }

    static void ui(const juce::File& directory)
    {
        // Settings survive a JSON round trip; damaged values are clamped.
        MidiFunctionsDrawer::Settings custom;
        custom.quantize.strength = 0.8; custom.quantize.feel = grid::Feel::dotted; custom.quantizeFollowsSnap = false;
        custom.quantize.length = midifn::LengthMode::fixed; custom.quantize.fixedValue = 32; custom.quantize.fixedFeel = grid::Feel::triplet;
        custom.humanize.controllers = true; custom.humanize.timingMs = 25;
        custom.transpose = { -3, 1, true };
        custom.noteOperator.byGrid = true; custom.noteOperator.curve = -40; custom.noteOperator.gate = 0.5;
        custom.strum = { false, 75 };
        custom.open = { false, true, true, false, true }; custom.collapsed = true;
        require(MidiFunctionsDrawer::fromJson(MidiFunctionsDrawer::toJson(custom)) == custom, "Drawer settings round trip");
        const auto damaged = MidiFunctionsDrawer::fromJson("{\"qStrength\": 7, \"qValue\": 5, \"tSemi\": 900}");
        require(damaged.quantize.strength == 1.0 && damaged.quantize.value == 16 && damaged.transpose.semitones == 48, "Damaged values clamp");
        require(MidiFunctionsDrawer::fromJson("not json") == MidiFunctionsDrawer::Settings {}, "Unreadable settings give the defaults");

        MainComponent main(directory.getChildFile("MidiFunctionsUI"));
        main.setSize(1400, 900);
        auto& s = main.session;
        s.setMidiFunctionSettings({});
        main.functionsDrawer.setSettings({});
        const auto part = s.parts()[0].identity;
        require(s.selectPart(part), "Select the part");
        addAll(s, { { 0.3, 1, 60, 80 }, { 1.1, 1, 62, 80 } });
        main.editorOpen = true;
        main.refresh();
        main.resized();

        // Registry: every action is in Piano Roll, with a description and no default key.
        for (const int id : { (int) command::midiFunctions, (int) command::midiQuantize, (int) command::midiHumanize, (int) command::midiTranspose,
                              (int) command::midiNoteOperator, (int) command::midiStrum, (int) command::transposeUpSemitone, (int) command::transposeDownSemitone,
                              (int) command::transposeUpOctave, (int) command::transposeDownOctave, (int) command::transposeUpDegree,
                              (int) command::transposeDownDegree })
        {
            const auto* entry = main.commands.find(id);
            require(entry != nullptr && entry->category == "Piano Roll" && entry->description.isNotEmpty() && entry->defaults.isEmpty(),
                    "D102 actions are registered with no default key");
        }

        // D155: the note preview switch above the keybed is a registry action and an application setting.
        {
            s.setNotePreview(true);
            main.refresh();
            const auto* entry = main.commands.find(command::toggleNotePreview);
            require(entry && entry->category == "Piano Roll" && entry->defaults.isEmpty(), "D155: a registry action");
            auto& button = main.roll.notePreviewButton;
            const auto keys = main.roll.keybedBounds();
            require(button.isVisible() && button.getToggleState() && button.getRight() <= keys.getRight() && button.getX() >= keys.getX()
                        && button.getBottom() <= keys.getY(), "D155: the switch sits above the keybed, lit");
            const auto undoDepth = depth(main.session);
            button.onClick();
            require(!s.notePreview() && !button.getToggleState() && button.getTooltip().startsWith("Note preview: off"), "D155: the button turns it off");
            require(main.commands.invoke(command::articulationShow) && !main.roll.articulationsShown()
                        && button.isVisible() && button.getBottom() <= main.roll.keybedBounds().getY(), "D155: it stays with the articulations hidden");
            require(main.commands.invoke(command::articulationShow) && main.roll.articulationsShown(), "D155: articulations back");
            require(main.commands.invoke(command::toggleNotePreview) && s.notePreview() && button.getToggleState()
                        && depth(main.session) == undoDepth, "D155: the command turns it on, outside the history");
        }

        // Layout (D121): the drawer at the editor's left edge under the roll's header rows; the keybed after it.
        auto& drawer = main.functionsDrawer;
        require(drawer.isVisible() && drawer.getWidth() == MidiFunctionsDrawer::expandedWidth && drawer.getX() == main.roll.getX()
                    && drawer.getY() == main.roll.getY() + main.roll.rulerBottom()
                    && main.roll.leftInsetWidth() == drawer.getWidth() + 8, "Drawer left of the keybed");
        require(drawer.targetText == "All notes of 1 part" && drawer.targetAny, "Target readout: the selected part");

        // A parameter change previews; Apply on the drawer keeps one step.
        const auto before = depth(main.session);
        const auto strength = drawer.strengthControl().getValue();
        const auto strengthSetting = drawer.settings().quantize.strength;
        drawer.strengthControl().setValue(50, juce::sendNotificationSync);
        require(s.midiPreview() == F::quantize && drawer.preview() == F::quantize && drawer.applyButton(0).getToggleState()
                    && drawer.cancelButton(0).isVisible() && !drawer.applyButton(1).isEnabled(), "Changing Strength starts a Quantize preview");
        require(near(values(s, part)[0].start, 0.275), "The roll plays the preview");
        // Another command ends the preview without history.
        require(main.commands.invoke(command::toggleScaleRows), "Another command");
        require(!s.midiPreview() && near(values(s, part)[0].start, 0.3) && depth(main.session) == before, "Any other command cancels the preview");
        // Cancel puts the values back as they were when the preview began (composer, 2026-11-13).
        require(drawer.strengthControl().getValue() == strength && drawer.settings().quantize.strength == strengthSetting
                    && MidiFunctionsDrawer::fromJson(s.midiFunctionSettings()).quantize.strength == strengthSetting,
                "A cancelled preview restores Strength in the drawer and the saved setting");
        drawer.strengthControl().setValue(40, juce::sendNotificationSync);
        drawer.strengthControl().setValue(45, juce::sendNotificationSync);
        drawer.cancelButton(0).onClick(); // synchronous: no message loop, so no timer writes in between
        require(!s.midiPreview() && drawer.strengthControl().getValue() == strength, "Cancel returns past several changes to the start value");
        // A press outside the drawer and the transport ends it too; a press in the drawer keeps it.
        drawer.strengthControl().setValue(60, juce::sendNotificationSync);
        main.pressWatcher.onDown(press(drawer.strengthControl()));
        require(s.midiPreview() == F::quantize, "A press in the drawer keeps the preview");
        main.pressWatcher.onDown(press(main.arrangement));
        require(!s.midiPreview() && near(values(s, part)[0].start, 0.3) && drawer.strengthControl().getValue() == strength,
                "A press elsewhere cancels the preview and restores Strength");
        // Apply: the button invokes the command, which keeps the preview as one undo step.
        drawer.strengthControl().setValue(90, juce::sendNotificationSync); // restored to 100: move away first
        drawer.strengthControl().setValue(100, juce::sendNotificationSync);
        drawer.applyButton(0).triggerClick(); // asynchronous: wait for the click to be delivered
        for (int i = 0; i < 200 && s.midiPreview(); ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
        require(!s.midiPreview() && near(values(s, part)[0].start, 0.25) && depth(main.session) == before + 1
                    && main.session.edit->getUndoManager().getUndoDescription() == "Quantize", "The drawer Apply keeps one Quantize step");
        require(drawer.strengthControl().getValue() == 100 && near(drawer.settings().quantize.strength, 1.0), "Applied values stay");
        require(main.commands.invoke(command::undo) && near(values(s, part)[0].start, 0.3), "Undo restores");
        // With no preview, the command runs at once.
        require(main.commands.invoke(command::midiQuantize) && near(values(s, part)[0].start, 0.25), "Quantize command runs directly");
        require(main.commands.invoke(command::transposeUpOctave) && values(s, part)[0].pitch == 72, "Transpose up an octave");
        require(main.commands.invoke(command::transposeDownDegree) && values(s, part)[0].pitch == 71, "Down a scale degree");

        // A section header click shows its new state at once (found in the live check, 2026-11-13).
        // Scale quantize: its section and its readout over the drawer's notes (2026-11-13).
        require(drawer.toggleSection(6) && drawer.sectionShownOpen(6), "The Scale quantize section opens");
        main.refresh();
        require(drawer.scaleReadout.endsWith("outside the scale") && main.keepsFunctionPreview(command::quantisePitchToScale)
                    && main.functionCommand(F::scaleQuantize) == command::quantisePitchToScale,
                "Its readout counts the notes outside the scale; the D69 command is its Apply");
        drawer.toggleSection(6);
        main.refresh();
        require(drawer.scaleReadout.isEmpty(), "Closed, no readout is computed");
        require(drawer.toggleSection(3) && drawer.sectionShownOpen(3) && drawer.toggleSection(3) == false && !drawer.sectionShownOpen(3),
                "A section header's chevron follows its click");
        // Collapse: the rail, the roll widens, the setting persists.
        require(main.commands.invoke(command::midiFunctions) && drawer.getWidth() == MidiFunctionsDrawer::railWidth
                    && main.roll.leftInsetWidth() == drawer.getWidth() + 8, "Collapse to the rail");
        require(MidiFunctionsDrawer::fromJson(s.midiFunctionSettings()).collapsed, "Collapsed is an application setting");
        require(main.commands.invoke(command::midiFunctions) && drawer.getWidth() == MidiFunctionsDrawer::expandedWidth, "Expand again");
        s.setMidiFunctionSettings({});
    }

    static void steps(const juce::File& directory)
    {
        ProjectSession s(directory.getChildFile("StepInput"));
        const auto part = s.parts()[0].identity;
        require(s.selectPart(part), "Select the part");
        StepInput step(s);
        step.settings.value = 8;
        require(step.start(0).wasOk() && step.active() && near(step.cursor(), 0), "Step input starts at the playhead");
        // A chord: written when every key is up, one undo step, then the cursor advances.
        require(step.note({ true, 60, 90 }).wasOk() && step.note({ true, 64, 70 }).wasOk() && step.note({ true, 60, 127 }).wasOk(), "Keys down");
        require(step.note({ false, 60, 0 }).wasOk() && s.notes(part).empty(), "Nothing is written while a key is held");
        require(step.note({ false, 64, 0 }).wasOk(), "Last key up");
        auto v = values(s, part);
        require(v.size() == 2 && near(v[0].start, 0) && near(v[0].duration, 0.5) && v[0].velocity == 90 && v[1].pitch == 64
                    && v[1].velocity == 70 && near(step.cursor(), 0.5), "A chord step at the cursor, keyboard velocity, the repeat ignored");
        require(s.edit->getUndoManager().getUndoDescription() == "Step input", "One Step input undo step");
        require(step.note({ false, 72, 0 }).wasOk() && near(step.cursor(), 0.5), "A stray note-off does nothing");
        require(step.rest().wasOk() && near(step.cursor(), 1.0), "Rest advances");
        step.settings.feel = grid::Feel::dotted;
        step.settings.fixedVelocity = true; step.settings.velocity = 55;
        step.note({ true, 67, 100 }); step.note({ false, 67, 0 });
        v = values(s, part);
        require(v.size() == 3 && near(v[2].start, 1.0) && near(v[2].duration, 0.75) && v[2].velocity == 55 && near(step.cursor(), 1.75),
                "Dotted eighth with a fixed velocity");
        require(step.tie().wasOk() && near(values(s, part)[2].duration, 1.5) && near(step.cursor(), 2.5), "Tie lengthens the last step");
        require(step.back().wasOk() && values(s, part).size() == 2 && near(step.cursor(), 1.0), "Back removes the tied step");
        require(step.back().wasOk() && near(step.cursor(), 0.5) && values(s, part).size() == 2, "Back over the rest");
        require(step.back().wasOk() && s.notes(part).empty() && near(step.cursor(), 0), "Back over the chord");
        require(step.back().failed(), "Nothing more to take back");
        step.settings = {}; step.settings.value = 1; step.settings.feel = grid::Feel::triplet;
        require(near(step.stepLength(), 8.0 / 3.0), "Whole-note triplet");
        // Part growth (D37): a step past the end grows the part.
        const auto length = s.parts()[0].length;
        step.settings = {}; step.settings.value = 1;
        require(step.start(length - 1).wasOk(), "Start near the end");
        step.note({ true, 60, 80 }); step.note({ false, 60, 0 });
        require(s.parts()[0].length >= length + 3 - 1.0e-6, "The part grows to the step");
        step.stop();
        require(!step.active() && step.note({ true, 61, 80 }).wasOk() && step.rest().wasOk(), "Off: events do nothing");
        // Settings round trip.
        StepInput::Settings custom; custom.value = 32; custom.feel = grid::Feel::triplet; custom.fixedVelocity = true; custom.velocity = 12;
        require(StepInput::fromJson(StepInput::toJson(custom)) == custom && StepInput::fromJson("{\"value\": 5}") == StepInput::Settings {},
                "Step settings round trip; damaged values give the defaults");
        // Listening needs a MIDI input on the track.
        require(s.startStepListening().failed() && !s.stepListening(), "No input: listening is refused");
    }

    static void stepUI(const juce::File& directory)
    {
        MainComponent main(directory.getChildFile("StepInputUI"));
        main.setSize(1600, 900);
        auto& s = main.session;
        s.setStepInputSettings({});
        main.stepInput.settings = {};
        const auto part = s.parts()[0].identity;
        require(s.selectPart(part), "Select the part");
        main.editorOpen = true;
        main.refresh();
        main.resized();
        require(main.stepButton.isVisible() && !main.stepLengthBox.isVisible() && main.stepButton.getX() > main.lengthBox.getRight(),
                "STEP follows Length; its controls hide while off");
        const auto* entry = main.commands.find(command::stepInput);
        require(entry && entry->category == "Piano Roll" && entry->defaults.isEmpty(), "Step input is a registry action");
        require(!main.commands.invoke(command::stepRest), "Step keys are unavailable while off");
        // Without a track input it is refused.
        require(main.commands.invoke(command::stepInput) && !main.stepInput.active(), "No MIDI input: refused");
        s.clip->getTrack()->state.setProperty("composerMidiInput", "any-input", nullptr);
        require(main.commands.invoke(command::stepInput) && main.stepInput.active() && s.stepListening(), "Step input on");
        require(main.stepButton.getToggleState() && main.stepLengthBox.isVisible() && main.stepVelocityButton.isVisible()
                    && main.stepVelocityButton.getButtonText().startsWith("Velocity: Keyboard"), "The tool row shows the step controls");
        // Shared keys: while on, 3 is a 1/4 step, not the Paint tool; Right is a rest.
        require(main.commands.dispatch(juce::KeyPress('3')) && main.stepInput.settings.value == 4, "3 sets a quarter step");
        require(main.commands.dispatch(juce::KeyPress('.')) && main.stepInput.settings.feel == grid::Feel::dotted
                    && main.stepDotted.getToggleState(), "Dotted from its key and on its glyph");
        require(StepInput::fromJson(s.stepInputSettings()).feel == grid::Feel::dotted, "Step settings are an application setting");
        require(main.commands.dispatch(juce::KeyPress(juce::KeyPress::rightKey)) && near(s.positionInBeats(), 1.5), "Right is a rest");
        main.stepInput.note({ true, 60, 99 }); main.stepInput.note({ false, 60, 0 });
        require(s.notes(part).size() == 1 && near(s.positionInBeats(), 3.0), "A note at the cursor");
        require(main.commands.dispatch(juce::KeyPress(juce::KeyPress::backspaceKey)) && s.notes(part).empty() && near(s.positionInBeats(), 1.5),
                "Backspace steps back instead of deleting the selection");
        // Play turns it off.
        main.updateStepInput();
        require(main.stepInput.active(), "Still on while stopped");
        main.editorOpen = false;
        main.updateStepInput();
        require(!main.stepInput.active() && !s.stepListening(), "Closing the editor turns step input off");
        main.editorOpen = true;
        main.refresh();
        require(!main.commands.enabled(command::stepLength4) && !main.commands.enabled(command::stepBack),
                "Off: the step keys give way to the tools and Delete again");
        s.setStepInputSettings({});
    }

    static void run(const juce::File& directory)
    {
        session(directory);
        ui(directory);
        steps(directory);
        stepUI(directory);
    }
};
}
