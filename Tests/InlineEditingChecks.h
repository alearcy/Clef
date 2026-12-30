#pragma once
// D49 — inline MIDI editing in the arrangement: fitted axis, per-track view state, note gestures as
// one undo step each, the velocity lane and the note selection shared with the MIDI editor.

namespace composer
{
struct InlineEditingChecks
{
    static bool near(double a, double b) { return std::abs(a - b) <= 1.0e-6; }
    static juce::MouseEvent event(juce::Component& target, juce::Point<float> point, int mods = 0)
    {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point,
            juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | mods), 1.0f, 0, 0, 0, 0,
            &target, &target, juce::Time::getCurrentTime(), point, juce::Time::getCurrentTime(), 1, false);
    }
    static void drag(juce::Component& target, juce::Point<float> from, juce::Point<float> to, int mods = 0)
    {
        target.mouseDown(event(target, from, mods));
        for (int i = 1; i <= 6; ++i) target.mouseDrag(event(target, from + (to - from) * (i / 6.0f), mods));
        target.mouseUp(event(target, to, mods));
    }
    static std::optional<NoteValue> noteAt(const ProjectSession& s, const juce::ValueTree& part, double start, int pitch)
    {
        for (const auto& n : s.notes(part))
            if (near(n.value.start, start) && n.value.pitch == pitch) return n.value;
        return {};
    }

    static void geometry()
    {
        using namespace inlineNotes;
        require(fit({}) == Axis { 54, 65 }, "An empty part shows one octave around C4");
        const auto one = fit({ { {}, { 0, 1, 60, 80 } } });
        require(one.high - one.low + 1 == 12 && one.low < 60 && one.high > 60, "One note is centred in an octave");
        const auto wide = fit({ { {}, { 0, 1, 40, 80 } }, { {}, { 0, 1, 80, 80 } } });
        require(wide == Axis { 39, 81 }, "A wide range keeps one semitone of margin");
        auto axis = Axis { 55, 66 };
        require(reach(axis, 75) == 67 && axis.high == 67 && reach(axis, 60) == 60 && axis == Axis { 55, 67 },
                "A pitch past the frozen axis grows it one semitone at a time");
        require(scrolled({ 55, 66 }, 4) == Axis { 59, 70 } && scrolled({ 110, 121 }, 20) == Axis { 116, 127 },
                "Scrolling moves the axis and stops at the MIDI range");
        const auto l = layout({ 0, 0, 160, 100 }, 16, { 55, 66 }, 24);
        require(!l.velocity.isEmpty() && near(l.velocity.getHeight(), 24) && l.notes.getBottom() <= l.velocity.getY() && near(l.row(), std::floor(l.row())), "The velocity lane takes the bottom; note rows are whole pixels");
        require(l.pitchAt(l.note({ 4, 1, 60, 80 }).getCentreY()) == 60 && near(l.beatAt(l.xOf(4)), 4), "Mapping round-trips");
    }

    static void persistence(const juce::File& directory)
    {
        const auto file = directory.getChildFile("Inline.composer");
        {
            ProjectSession s(directory.getChildFile("InlineState"));
            require(s.newComposition().wasOk() && s.addFxTrack().wasOk(), "Inline fixture");
            const auto track = s.trackIdentity(0), fx = s.fxTracks().front();
            require(!s.inlineEditing(track) && !s.inlineVelocityLane(track), "Inline editing starts off");
            s.setInlineVelocityLane({ track }, true);
            require(!s.inlineVelocityLane(track), "The velocity lane needs inline editing");
            s.setInlineEditing({ track, fx }, true);
            s.setInlineVelocityLane({ track }, true);
            s.setInlineVelocityHeight(track, 40);
            require(s.inlineEditing(track) && s.inlineVelocityLane(track) && !s.inlineEditing(fx), "Only MIDI-capable tracks switch");
            require(s.trackHeight(track) == trackHeight::presets[4], "Entering inline editing grows tracks below Jumbo to Jumbo");
            s.setInlineEditing({ track }, false);
            require(!s.inlineEditing(track) && s.trackHeight(track) == trackHeight::normal,
                "Exiting inline editing restores the smaller previous height");
            s.setInlineEditing({ track }, true);
            s.setInlineVelocityLane({ track }, true);
            require(s.trackHeight(track) == trackHeight::presets[4], "Re-entering inline editing restores Jumbo");
            require(s.setTrackHeight(track, trackHeight::presets[3]).wasOk() && s.inlineEditing(track),
                "Shrinking to Big keeps inline editing open");
            require(s.setTrackHeight(track, trackHeight::normal).wasOk() && !s.inlineEditing(track),
                "Shrinking below Big closes inline editing");
            s.setInlineEditing({ track }, true);
            s.setInlineVelocityLane({ track }, true);
            require(s.save(file).wasOk(), "Save inline state");
        }
        ProjectSession reopened(directory.getChildFile("InlineReopen"));
        require(reopened.open(file).wasOk() && reopened.inlineEditing(reopened.trackIdentity(0))
                    && reopened.inlineVelocityLane(reopened.trackIdentity(0))
                    && reopened.inlineVelocityHeight(reopened.trackIdentity(0)) == 40, "Inline state reopens with the document");
    }

    static void gestures(const juce::File& directory)
    {
        MainComponent main(directory.getChildFile("InlineGestures"));
        main.setSize(1240, 864);
        auto& s = main.session;
        const auto part = s.parts()[0].identity;
        const auto track = s.trackIdentity(0);
        require(s.selectPart(part), "Select the fixture part");
        std::vector<juce::ValueTree> added;
        require(s.addNotes({ { 0, 1, 60, 80 }, { 2, 1, 64, 80 } }, added).wasOk(), "Two fixture notes");
        require(s.setTrackHeight(track, 200).wasOk() && s.selectTrack(0), "Tall first track");
        main.refresh();
        require(main.commands.invoke(command::inlineEditing) && s.inlineEditing(track), "The command turns inline editing on");

        juce::Component* timeline = nullptr;
        for (auto* child : main.arrangement.getChildren())
            if (auto* viewport = dynamic_cast<juce::Viewport*>(child)) timeline = viewport->getViewedComponent();
        require(timeline != nullptr, "Arrangement timeline");
        const auto scale = s.viewZoom().arrangementPixelsPerBeat;
        int pitchOffset = 0;
        const auto layoutNow = [&]
        {
            const auto row = main.arrangement.rowOfTrackIndex(0);
            const float column = static_cast<float>(main.arrangement.trackColumnWidth());
            const float top = static_cast<float>(main.arrangement.rowTop(row) + 3), height = main.arrangement.rowHeight(row) - 6.0f;
            const auto offset = std::min(17.0f, height - 3);
            const juce::Rectangle<float> body(column, top + offset, static_cast<float>(16 * scale), height - offset - 4);
            return inlineNotes::layout(body, 16, inlineNotes::scrolled(inlineNotes::fit(s.notes(part)), pitchOffset),
                                       s.inlineVelocityLane(track) ? s.inlineVelocityHeight(track) : 0);
        };
        const auto at = [&](double beat, int pitch)
        { const auto l = layoutNow(); return juce::Point<float>(l.xOf(beat), l.note({ beat, 1, pitch, 80 }).getCentreY()); };
        const auto selected = [&] { return main.roll.selectedNotes(); };

        drag(*timeline, at(0.5, 60), at(0.5, 60));
        require(selected().size() == 1 && selected().front().value.pitch == 60 && main.arrangement.noteKeysTarget(),
                "Clicking an inline note selects it in the shared selection");
        {
            // Composer, 2026-11-13: a selected inline note is filled white, never oxblood.
            const auto rect = layoutNow().note({ 0, 1, 60, 80 }).toNearestInt();
            const auto image = timeline->createComponentSnapshot(rect);
            const auto middle = image.getPixelAt(rect.getWidth() / 2, rect.getHeight() / 2);
            require(std::abs(middle.getRed() - style::colours::capLight.getRed()) < 8 && std::abs(middle.getGreen() - style::colours::capLight.getGreen()) < 8
                        && std::abs(middle.getBlue() - style::colours::capLight.getBlue()) < 8,
                    "A selected inline note is filled white");
        }
        drag(*timeline, at(0.5, 60), at(1.5, 62));
        require(noteAt(s, part, 1, 62).has_value() && !noteAt(s, part, 0, 60), "Dragging moves the note in time and pitch");
        require(s.undo() && noteAt(s, part, 0, 60).has_value(), "The move is one undo step");
        main.refresh();

        const auto right = at(1, 60) - juce::Point<float>(2, 0);
        drag(*timeline, right, right + juce::Point<float>(static_cast<float>(scale), 0));
        require(noteAt(s, part, 0, 60) && near(noteAt(s, part, 0, 60)->duration, 2), "The right edge resizes the note");

        main.arrangement.setTool(Arrangement::Tool::draw);
        drag(*timeline, at(8.1, 62), at(8.1, 62));
        require(noteAt(s, part, 8, 62).has_value() && selected().size() == 1 && selected().front().value.pitch == 62,
                "Draw creates a note on the grid cell and selects it");

        drag(*timeline, at(10.1, 63), at(12.9, 63));
        require(noteAt(s, part, 10, 63) && near(noteAt(s, part, 10, 63)->duration, 3), "Dragging before release sets the drawn length");
        require(near(main.roll.noteLengthFor(false), 3), "The drawn length becomes the next Draw proposal");
        require(s.undo(), "Undo the dragged note");
        main.roll.setNoteLength(0.5);
        require(main.arrangement.noteLengthBox.isVisible() && main.arrangement.noteLengthBox.getText() == "1/8",
                "The arrangement shows the shared Durata while a track edits inline");
        main.arrangement.noteLengthBox.setSelectedId(4, juce::sendNotificationSync);
        require(near(main.roll.noteLengthFor(true), 2) && near(main.roll.noteLengthFor(false), 2), "Choosing a Durata inline seeds both tools");
        main.roll.setNoteLength(1);
        main.refresh();

        main.arrangement.setTool(Arrangement::Tool::erase);
        drag(*timeline, at(8.5, 62), at(8.6, 62));
        require(!noteAt(s, part, 8, 62), "Erase removes the notes it crosses");

        main.arrangement.setTool(Arrangement::Tool::paint);
        const auto before = s.notes(part).size();
        drag(*timeline, at(4.1, 61), at(6.9, 61));
        require(s.notes(part).size() == before + 3 && noteAt(s, part, 4, 61) && noteAt(s, part, 6, 61), "Paint lays notes end to end");
        require(s.undo() && s.notes(part).size() == before, "A paint stroke is one undo step");
        main.refresh();

        main.arrangement.setTool(Arrangement::Tool::select);
        const auto l = layoutNow();
        drag(*timeline, { l.xOf(1.5), l.notes.getY() + 1 }, { l.xOf(3.5), l.notes.getBottom() - 1 });
        require(selected().size() == 2, "A lasso inside the part selects the notes it touches");
        require(main.commands.invoke(command::deleteSelection) && s.notes(part).empty(),
                "Delete acts on the inline selection");
        require(s.undo(), "Undo the delete");
        main.refresh();

        {
            // D156: with Select, Cmd copies a dragged inline note and draws on the empty part.
            const auto cmd = juce::ModifierKeys::commandModifier;
            main.roll.setSelectedNotes({});
            drag(*timeline, at(0.5, 60), at(0.5, 60), cmd);
            require(selected().size() == 1 && s.notes(part).size() == 2, "D156: Cmd-click toggles an inline note");
            drag(*timeline, at(0.5, 60), at(5.5, 62), cmd);
            require(s.notes(part).size() == 3 && noteAt(s, part, 0, 60) && noteAt(s, part, 5, 62) && selected().size() == 1
                        && selected().front().value.pitch == 62, "D156: Cmd-drag copies an inline note and selects the copy");
            require(s.undo() && s.notes(part).size() == 2, "D156: the inline copy is one undo step");
            main.refresh();
            drag(*timeline, at(6.1, 62), at(6.1, 62), cmd);
            require(noteAt(s, part, 6, 62) && s.undo() && s.notes(part).size() == 2, "D156: Cmd draws an inline note");
            main.refresh();
        }
        require(main.commands.invoke(command::inlineVelocityLane) && s.inlineVelocityLane(track), "The velocity lane command");
        main.refresh();
        const auto lane = layoutNow();
        drag(*timeline, at(2.5, 64), at(2.5, 64));
        drag(*timeline, { lane.xOf(0.3), lane.velocity.getY() + 1 }, { lane.xOf(0.3), lane.velocity.getY() + 1 });
        require(noteAt(s, part, 0, 60)->velocity == 80, "A press away from every dot changes nothing");
        const juce::Point<float> dot(lane.xOf(0), lane.velocityY(80));
        drag(*timeline, dot, dot - juce::Point<float>(0, lane.velocity.getHeight()));
        require(noteAt(s, part, 0, 60)->velocity == 127 && noteAt(s, part, 2, 64)->velocity == 80
                    && main.roll.selectedNotes().size() == 1, "Grabbing a dot selects its note and drags its velocity");
        require(s.undo() && noteAt(s, part, 0, 60)->velocity == 80, "The velocity drag is one undo step");
        main.refresh();

        // A plain wheel over the part scrolls the track's pitches, not the rows.
        const auto wheel = [&](float deltaY)
        {
            juce::MouseWheelDetails details { 0, deltaY, false, false, false };
            const auto p = at(4, 60);
            main.arrangement.viewport.onWheel(event(*timeline, p, 0).withNewPosition(p), details);
        };
        const auto rowsView = main.arrangement.viewport.getViewPositionY();
        wheel(0.5f);
        pitchOffset = 4;
        require(main.arrangement.viewport.getViewPositionY() == rowsView, "The wheel does not scroll the rows over an inline part");
        drag(*timeline, at(0.5, 60), at(0.5, 60));
        require(main.roll.selectedNotes().size() == 1 && main.roll.selectedNotes().front().value.pitch == 60,
                "After scrolling up four semitones the note is found on its new row");
        wheel(-0.5f);
        pitchOffset = 0;

        // Arrow keys move selected notes in the inline editor, matching the piano roll.
        require(timeline->keyPressed(juce::KeyPress(juce::KeyPress::upKey)) && noteAt(s, part, 0, 61).has_value(),
                "Up arrow moves the selected inline note up one semitone");
        require(timeline->keyPressed(juce::KeyPress(juce::KeyPress::rightKey)) && !noteAt(s, part, 0, 61).has_value(),
                "Right arrow nudges the selected inline note forward");
        require(timeline->keyPressed(juce::KeyPress(juce::KeyPress::leftKey)) && noteAt(s, part, 0, 61).has_value(),
                "Left arrow nudges the selected inline note back");
        require(timeline->keyPressed(juce::KeyPress(juce::KeyPress::downKey)) && noteAt(s, part, 0, 60).has_value(),
                "Down arrow moves the selected inline note down one semitone");

        // The velocity lane's top edge resizes it; up grows it.
        const auto top = juce::Point<float>(lane.xOf(6), layoutNow().velocity.getY());
        drag(*timeline, top, top - juce::Point<float>(0, 20));
        require(s.inlineVelocityHeight(track) == ProjectSession::inlineVelocityDefault + 20, "Dragging the lane edge grows the lane");

        // Velocity readout and entry: hover names the value, a double-click types it.
        main.refresh();
        const auto grown = layoutNow();
        const juce::Point<float> dot60(grown.xOf(0), grown.velocityY(80));
        timeline->mouseMove(event(*timeline, dot60));
        require(main.status.getText() == "Velocity 80 (" + style::pitchName(60) + ")", "Hovering a dot reads its velocity in the status bar");
        drag(*timeline, at(2.5, 64), at(2.5, 64));
        timeline->mouseDoubleClick(event(*timeline, dot60));
        velocity::Field* field = nullptr;
        for (auto* child : timeline->getChildren()) if (auto* f = dynamic_cast<velocity::Field*>(child)) field = f;
        require(field && field->isVisible() && field->getText() == "80", "Double-clicking a dot opens its value");
        require(main.roll.selectedNotes().size() == 1 && main.roll.selectedNotes().front().value.pitch == 60,
                "A dot outside the selection becomes the selection");
        field->setText("100");
        field->keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
        require(!field->isVisible() && noteAt(s, part, 0, 60)->velocity == 100 && noteAt(s, part, 2, 64)->velocity == 80,
                "Enter writes the typed velocity to that note");
        require(s.undo() && noteAt(s, part, 0, 60)->velocity == 80, "The typed velocity is one undo step");
        main.refresh();
        main.roll.setSelectedNotes({ });
        std::vector<juce::ValueTree> both;
        for (const auto& n : s.notes(part)) both.push_back(n.identity);
        main.roll.setSelectedNotes(both);
        timeline->mouseDoubleClick(event(*timeline, dot60));
        field->setText("64");
        field->keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
        require(noteAt(s, part, 0, 60)->velocity == 64 && noteAt(s, part, 2, 64)->velocity == 64,
                "A dot inside the selection writes every selected note");
        require(s.undo(), "Undo the selection entry");
        main.refresh();
        timeline->mouseDoubleClick(event(*timeline, dot60));
        field->setText("50");
        field->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
        require(!field->isVisible() && noteAt(s, part, 0, 60)->velocity == 80, "Escape leaves the velocity unchanged");

        // The label strip keeps part behaviour: dragging it moves the part.
        const auto strip = juce::Point<float>(lane.xOf(8), lane.notes.getY() - 8);
        drag(*timeline, strip, strip + juce::Point<float>(static_cast<float>(4 * scale), 0));
        require(near(s.parts()[0].start, 4), "Dragging the label strip moves the part");

        // Shrinking via track-height decrease keeps inline open at Big and closes it below Big.
        require(s.inlineEditing(track) && s.trackHeight(track) == trackHeight::presets[4], "Inline track is at Jumbo");
        main.arrangement.performCommand(command::trackHeightDecrease);
        require(s.trackHeight(track) == trackHeight::presets[3] && s.inlineEditing(track),
                "Decreasing from Jumbo to Big keeps inline editing open");
        main.arrangement.performCommand(command::trackHeightDecrease);
        require(s.trackHeight(track) == trackHeight::normal && !s.inlineEditing(track),
                "Decreasing below Big closes inline editing");
    }

    static void readouts()
    {
        const NoteEdit a { {}, { 0, 1, 60, 80 } }, b { {}, { 1, 1, 64, 96 } };
        require(velocity::readout({}, { a }) == "Velocity 80 (" + style::pitchName(60) + ")", "One note reads its velocity and pitch");
        require(velocity::readout({}, { a, b }) == "Velocity 80" + juce::String::fromUTF8("\u2013") + "96, 2 notes", "A selection reads its range");
        auto raised = velocity::withVelocity({ a, b }, 200);
        require(raised[0].value.velocity == 127 && raised[1].value.velocity == 127, "Entry clamps to 127");
        require(velocity::targets({ a, b }, b).size() == 2, "Entry on a selected dot writes the selection");
    }

    static void editorEntry(const juce::File& directory)
    {
        MainComponent main(directory.getChildFile("VelocityEditor"));
        main.setSize(1240, 864);
        auto& s = main.session;
        const auto part = s.parts()[0].identity;
        require(s.selectPart(part), "Select the editor part");
        std::vector<juce::ValueTree> added;
        require(s.addNotes({ { 0, 1, 60, 80 } }, added).wasOk(), "One editor note");
        main.setEditorOpen(true);
        main.refresh();
        main.roll.setSelectedNotes(added);
        {
            const juce::ScopedValueSetter<std::optional<MainComponent::CommandContext>> scope(main.commandContextOverride, MainComponent::CommandContext::notes);
            require(main.commands.invoke(command::editVelocity), "The Edit velocity command runs in the editor");
        }
        velocity::Field* field = nullptr;
        std::function<void(juce::Component&)> find = [&](juce::Component& c)
        {
            for (auto* child : c.getChildren())
            {
                if (auto* f = dynamic_cast<velocity::Field*>(child)) field = f;
                find(*child);
            }
        };
        find(main.roll);
        require(field && field->isVisible() && field->getText() == "80", "The editor opens the selected note's velocity");
        field->setText("33");
        field->keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
        require(s.notes(part).front().value.velocity == 33, "The editor writes the typed velocity");
    }

    static void run(const juce::File& directory)
    {
        readouts();
        editorEntry(directory);
        geometry();
        persistence(directory);
        gestures(directory);
    }
};
}
