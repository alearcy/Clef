#pragma once
// D46 — several MIDI parts in one editor: part selection, editor frame, visibility, group move and
// delete, persistence, arrangement gestures, the part column and its commands.

namespace composer
{
struct MultiPartChecks
{
    using V = ProjectSession::PartVisibility;
    static bool near(double a, double b) { return std::abs(a - b) <= 1.0e-6; }
    static PartInfo info(const ProjectSession& s, const juce::ValueTree& id)
    {
        for (const auto& part : s.parts()) if (part.identity == id) return part;
        return {};
    }
    static std::optional<NoteEdit> note(const ProjectSession& s, const juce::ValueTree& id)
    {
        for (const auto& n : s.notes()) if (n.identity == id) return n;
        return {};
    }
    static juce::ValueTree addOne(ProjectSession& s, NoteValue value)
    {
        std::vector<juce::ValueTree> added;
        require(s.addNotes({ value }, added).wasOk() && added.size() == 1, "Add one note");
        return added.front();
    }
    static juce::MouseEvent event(juce::Component& target, juce::Point<float> point, int mods = 0)
    {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point,
            juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | mods), 1.0f, 0, 0, 0, 0,
            &target, &target, juce::Time::getCurrentTime(), point, juce::Time::getCurrentTime(), 1, false);
    }
    static void click(juce::Component& target, juce::Point<float> point, int mods = 0)
    {
        target.mouseDown(event(target, point, mods));
        target.mouseUp(event(target, point, mods));
    }
    static void drag(juce::Component& target, juce::Point<float> from, juce::Point<float> to, int mods = 0)
    {
        target.mouseDown(event(target, from, mods));
        for (int i = 1; i <= 6; ++i) target.mouseDrag(event(target, from + (to - from) * (i / 6.0f), mods));
        target.mouseUp(event(target, to, mods));
    }

    static void model(const juce::File& directory)
    {
        ProjectSession s(directory.getChildFile("MultiPart"));
        const auto a = s.parts()[0].identity;
        require(s.addTrack().wasOk() && s.addPart(1, 8).wasOk(), "Second track with part B at 8");
        const auto b = s.selectedPart();
        require(s.addPart(0, 32).wasOk(), "Part C at 32 on the first track");
        const auto c = s.selectedPart();
        require(s.selectedParts() == std::vector<juce::ValueTree> { c }, "Creating a part selects only it");

        require(s.selectPart(a), "Select A");
        const auto noteA = addOne(s, { 0, 1, 60, 80 });
        require(s.selectPart(b), "Select B");
        const auto noteB = addOne(s, { 0, 1, 64, 80 });
        require(s.selectParts({ b, a }, b) && s.selectedParts() == std::vector<juce::ValueTree> { a, b }
                    && s.selectedPart() == b && s.isPartSelected(a) && !s.isPartSelected(c),
                "A selection keeps arrangement order and its active part");
        require(near(s.editorOriginInBeats(), 0) && near(s.editorLengthInBeats(), 24),
                "The editor spans the union of the open parts");
        auto all = s.notes();
        require(all.size() == 2 && all.back().identity == noteB && near(note(s, noteB)->value.start, 8)
                    && near(note(s, noteA)->value.start, 0) && s.partOfNote(noteB) == b,
                "Notes of every shown part arrive in the editor frame, the active part last");

        const auto added = addOne(s, { 10, 1, 67, 80 });
        require(s.partOfNote(added) == b && near(note(s, added)->value.start, 10)
                    && s.notes(b).size() == 2 && near(info(s, b).start, 8),
                "A new note goes into the active part at its editor position");
        require(s.deleteNotes({ added }).wasOk(), "Remove the probe note");

        require(s.editNotes({ { noteA, { 18, 1, 60, 80 } }, { noteB, { 30, 1, 64, 80 } } }).wasOk()
                    && near(info(s, a).length, 19) && near(info(s, b).length, 23)
                    && near(note(s, noteA)->value.start, 18) && near(note(s, noteB)->value.start, 30),
                "One edit moves notes of two parts; each stays in its part, which grows");
        require(s.undo() && near(info(s, a).length, 16) && near(info(s, b).length, 16)
                    && near(note(s, noteA)->value.start, 0) && near(note(s, noteB)->value.start, 8),
                "One undo restores both parts and both notes");
        require(s.editNotes({ { noteB, { 4, 1, 64, 80 } } }).wasOk() && near(info(s, b).start, 4)
                    && near(note(s, noteB)->value.start, 4) && s.partOfNote(noteB) == b,
                "A note of another part grows it to the left in absolute time");
        require(s.undo(), "Undo the left growth");
        require(s.deleteNotes({ noteA, noteB }).wasOk() && s.notes().empty() && s.undo() && s.notes().size() == 2,
                "Deleting notes of two parts is one undo step");

        require(s.setPartVisibility(a, V::ghost).wasOk() && s.notes().size() == 1 && s.ghostNotes().size() == 1
                    && s.ghostNotes().front().identity == noteA && near(s.editorOriginInBeats(), 0),
                "A ghost part is drawn but not editable, and still spans the editor");
        require(s.setPartVisibility(b, V::hidden).failed() && s.selectedPart() == b,
                "The last shown part cannot be hidden");
        require(s.setPartVisibility(a, V::shown).wasOk() && s.setPartVisibility(b, V::hidden).wasOk()
                    && s.selectedPart() == a && s.partVisibility(b) == V::hidden && s.notes().size() == 1
                    && s.ghostNotes().empty() && near(s.editorLengthInBeats(), 16),
                "Hiding the active part hands the active role on; a hidden part leaves the editor span");
        require(s.undo() && s.partVisibility(b) == V::hidden && s.redo(), "Visibility never enters the history");
        require(s.setActivePart(b) && s.partVisibility(b) == V::shown && s.selectedPart() == b,
                "Activating a hidden part shows it");

        require(s.moveParts({ a, b }, 0, 4).wasOk() && near(info(s, a).start, 4) && near(info(s, b).start, 12)
                    && s.undo() && near(info(s, a).start, 0) && near(info(s, b).start, 8),
                "A group move shifts every part by one offset in one undo step");
        require(s.moveParts({ a, b }, 0, -2).failed() && near(info(s, a).start, 0) && near(info(s, b).start, 8),
                "A group move that would cross the project start moves nothing");
        require(s.moveParts({ a, b }, 1, 0).failed() && info(s, a).track == 0, "A group move off the tracks moves nothing");

        require(s.selectParts({ a, b, c }, b) && s.setPartVisibility(c, V::ghost).wasOk(), "Three parts, C ghost");
        const auto file = directory.getChildFile("MultiPart.composer");
        require(s.save(file).wasOk(), "Save the multi-part selection");
        {
            ProjectSession reopened(directory.getChildFile("MultiPartReopen"));
            require(reopened.open(file).wasOk(), "Reopen");
            const auto parts = reopened.selectedParts();
            const auto active = info(reopened, reopened.selectedPart());
            const auto ghosts = std::count_if(parts.begin(), parts.end(), [&](const juce::ValueTree& part)
            { return reopened.partVisibility(part) == V::ghost && near(info(reopened, part).start, 32); });
            require(parts.size() == 3 && active.track == 1 && near(active.start, 8) && ghosts == 1,
                    "Selection, active part and visibility reopen with the document");
        }

        require(s.deleteParts({ b }).wasOk() && s.selectedPart() == a && s.selectedParts() == std::vector<juce::ValueTree> { a, c },
                "Deleting the active part hands the role to the next shown part and keeps the others");
    }

    static void arrangement(const juce::File& directory)
    {
        MainComponent main(directory.getChildFile("MultiPartArrangement"));
        main.setSize(1240, 864);
        auto& s = main.session;
        const auto a = s.parts()[0].identity;
        require(s.addPart(0, 32).wasOk() && s.addPart(0, 64).wasOk(), "Parts at 0, 32 and 64 on one track");
        const auto c = s.parts()[1].identity, d = s.parts()[2].identity;
        main.refresh();
        juce::Component* timeline = nullptr;
        for (auto* child : main.arrangement.getChildren())
            if (auto* viewport = dynamic_cast<juce::Viewport*>(child)) timeline = viewport->getViewedComponent();
        require(timeline != nullptr, "Arrangement timeline");
        const float column = static_cast<float>(main.arrangement.trackColumnWidth());
        const auto x = [column](double beat) { return column + static_cast<float>(beat * 18.0); };
        const float y = 34.0f + locator::bandHeight + s.tempoTrackHeight() + style::trackBandHeight;

        click(*timeline, { x(1), y });
        click(*timeline, { x(65), y }, juce::ModifierKeys::commandModifier);
        require(s.selectedParts() == std::vector<juce::ValueTree> { a, d } && s.selectedPart() == d, "Cmd-click adds a part");
        click(*timeline, { x(65), y }, juce::ModifierKeys::commandModifier);
        require(s.selectedParts() == std::vector<juce::ValueTree> { a }, "Cmd-click again removes it");
        click(*timeline, { x(1), y });
        click(*timeline, { x(65), y }, juce::ModifierKeys::shiftModifier);
        require(s.selectedParts() == std::vector<juce::ValueTree> { a, c, d } && s.selectedPart() == d,
                "Shift-click selects the range from the last clicked part");

        drag(*timeline, { x(33), y }, { x(37), y });
        require(near(info(s, a).start, 4) && near(info(s, c).start, 36) && near(info(s, d).start, 68),
                "Dragging a selected part moves the whole selection");
        require(s.undo() && near(info(s, a).start, 0) && near(info(s, d).start, 64), "One undo for the group move");
        click(*timeline, { x(33), y });
        require(s.selectedParts() == std::vector<juce::ValueTree> { c }, "A click without drag collapses the selection");

        // Marquee from empty space past the last part, back across C and D.
        drag(*timeline, { x(90), y }, { x(40), y + 4 });
        require(s.selectedParts() == std::vector<juce::ValueTree> { c, d }, "A Select marquee picks the parts it touches");

        const auto none = [&] { return s.selectedArrangementParts().empty() && !s.selectedPart().isValid(); };
        const juce::KeyPress escape(juce::KeyPress::escapeKey);
        click(*timeline, { x(90), y }, juce::ModifierKeys::commandModifier);
        require(s.selectedParts() == std::vector<juce::ValueTree> { c, d }, "Cmd-click on the empty grid keeps the selection");
        click(*timeline, { x(90), y });
        require(none() && s.selectedTrackIdentity() == s.trackIdentity(0), "A click on the empty grid deselects every part and keeps the track");
        main.refresh();
        require(none(), "A refresh does not pick a part again");
        require(s.addTrack().wasOk() && none() && s.undo() && none(), "An edit and its undo do not pick a part again");
        main.refresh();
        require(s.selectParts({ a, d }) && timeline->keyPressed(escape) && none(), "Escape deselects every part");
        require(s.selectParts({ a, d }) && main.commands.invoke(command::deselectParts) && none()
                    && !main.commands.enabled(command::deselectParts), "Deselect all parts is a command");
        timeline->mouseDown(event(*timeline, { x(90), y }));
        timeline->mouseDrag(event(*timeline, { x(40), y + 4 }));
        timeline->keyPressed(escape);
        timeline->mouseUp(event(*timeline, { x(40), y + 4 }));
        require(none(), "Escape cancels a marquee");
        click(*timeline, { x(33), y }); // the marquee scrolled the view, which hides the first beats
        require(s.selectedParts() == std::vector<juce::ValueTree> { c }, "A part is selected again by a click");

        main.commands.invoke(command::selectAllPartsOfTrack);
        require(s.selectedParts().size() == 3, "Select all parts of track");
        main.arrangement.performCommand(command::deleteSelection);
        require(s.parts().empty() && s.undo() && s.parts().size() == 3, "Delete removes the whole selection in one undo step");
    }

    static void editor(const juce::File& directory)
    {
        MainComponent main(directory.getChildFile("MultiPartEditor"));
        main.setSize(1240, 864);
        auto& s = main.session;
        auto& roll = main.roll;
        const auto a = s.parts()[0].identity;
        require(s.addPart(0, 32).wasOk(), "Second part");
        const auto c = s.selectedPart();
        const auto noteC = addOne(s, { 0, 1, 72, 80 });
        require(s.selectParts({ a, c }, a), "Open both parts");
        main.setEditorOpen(true);
        main.refresh();
        require(!roll.isPartColumnShown() && roll.keybedBounds().getX() == roll.leftInsetWidth(),
                "Parts sharing the same track do not show the part column");
        require(roll.selectedNotes().empty() && near(note(s, noteC)->value.start, 32), "C's note in the editor frame");

        require(main.commands.invoke(command::nextActivePart) && s.selectedPart() == c, "Next active part");
        require(main.commands.invoke(command::previousActivePart) && s.selectedPart() == a, "Previous active part");
        require(main.commands.invoke(command::showOnlyActivePart) && s.partVisibility(c) == V::ghost
                    && s.notes().empty() && s.ghostNotes().size() == 1,
                "Show only active part ghosts the others");
        require(main.commands.invoke(command::showAllParts) && s.partVisibility(c) == V::shown, "Show all parts");
        require(main.commands.invoke(command::cyclePartVisibility) && s.selectedPart() == c && s.partVisibility(a) == V::ghost,
                "Cycling the active part's visibility hands the active role on");
        require(main.commands.invoke(command::showAllParts), "Show all again");

        // Clicking a note of the other part makes that part active.
        require(s.setActivePart(a), "A active");
        main.refresh();
        juce::Component* canvas = nullptr;
        juce::Viewport* viewport = nullptr;
        for (auto* child : roll.getChildren())
            if (auto* v = dynamic_cast<juce::Viewport*>(child)) { viewport = v; canvas = v->getViewedComponent(); }
        require(canvas != nullptr && viewport != nullptr, "Piano-roll canvas");
        const auto bounds = roll.noteBounds(note(s, noteC)->value);
        click(*canvas, bounds.getCentre());
        require(s.selectedPart() == c && roll.selectedNotes().size() == 1 && roll.selectedNotes().front().identity == noteC,
                "Clicking another part's note activates it and selects the note");

        // Horizontal scroll stays anchored to the keybed even when scrolling left of the first open part.
        require(s.movePart(a, 0, 16).wasOk() && s.movePart(c, 0, 48).wasOk(), "Move parts past bar 1");
        require(s.selectParts({ a, c }, a), "Select moved parts");
        main.refresh();
        main.arrangement.scrollViewTo(0.0);
        main.syncRollTimeline();
        require(roll.gridPad == 0 && viewport->getX() == roll.keybedRight() && viewport->getWidth() > 200,
                "Scrolling left of editorOriginInBeats keeps the grid anchored to the keybed with no gap");
        const auto [axisWidth, axisX] = roll.timelineAxis();
        require(near(axisX, 0.0) && axisWidth >= viewport->getViewWidth(),
                "Locked timeline scrollbar range matches the arrangement scroll extent");

        // Double-click entry on a single-track part opens every MIDI part on that track and fits the active part.
        main.setEditorOpen(false);
        require(s.selectParts({ a, c }, a), "Prepare active part on multi-part track");
        const double activeScaleBefore = main.arrangement.viewScale();
        main.arrangement.onOpenEditor();
        require(main.centreView() == MainComponent::CentreView::editor && s.selectedParts().size() == 2 && s.selectedPart() == a,
                "Opening a part keeps all MIDI parts of its track open with the clicked one active");
        require(main.arrangement.viewScale() > activeScaleBefore || main.arrangement.viewX() > 0.0,
                "Opening a part from the sequencer zooms to that part");

        // Multi-track part selection shows the part column, which can be hidden and shown.
        require(s.addTrack().wasOk(), "Second track");
        require(s.addPart(1, 0).wasOk(), "Part on second track");
        const auto d = s.selectedPart();
        require(s.selectParts({ a, d }, a), "Open parts from two tracks");
        main.refresh();
        require(roll.isPartColumnShown() && roll.keybedBounds().getX() > roll.leftInsetWidth(),
                "Parts from different tracks show the part column");
        require(main.commands.invoke(command::togglePartColumn) && !roll.isPartColumnShown() && roll.keybedBounds().getX() == roll.leftInsetWidth()
                    && main.commands.invoke(command::togglePartColumn) && roll.isPartColumnShown(),
                "The part column can be hidden and shown");
    }

    // D47: legato per part, chords together, exact length, same-pitch walls, last attack unchanged.
    static void legato(const juce::File& directory)
    {
        MainComponent main(directory.getChildFile("Legato"));
        main.setSize(1240, 864);
        auto& s = main.session;
        auto& roll = main.roll;
        require(s.setLegatoOverlapTicks(-1).failed() && s.setLegatoOverlapTicks(961).failed()
                    && s.setLegatoOverlapTicks(120).wasOk() && s.legatoOverlapTicks() == 120,
                "The overlap accepts 0-960 ticks and is kept");
        const auto a = s.parts()[0].identity;
        require(s.addPart(0, 32).wasOk(), "Second part");
        const auto c = s.selectedPart();
        const auto c1 = addOne(s, { 0, 1, 72, 80 }), c2 = addOne(s, { 1, 0.25, 70, 80 });
        require(s.selectParts({ a, c }, a), "Open both parts");
        const auto n1 = addOne(s, { 0, 0.5, 60, 80 }), n2 = addOne(s, { 0, 0.5, 64, 80 }),
                   n3 = addOne(s, { 1, 3, 62, 80 }), u = addOne(s, { 1.5, 0.25, 62, 80 }),
                   n4 = addOne(s, { 2, 0.25, 60, 80 }), n5 = addOne(s, { 4, 3, 60, 80 });
        main.setEditorOpen(true);
        main.refresh();
        require(!main.commands.enabled(command::legato), "Legato needs a selection");
        roll.selection = { n1, n2, n3, n4, n5, c1, c2 };
        require(main.commands.invoke(command::legato), "Legato runs from the registry");
        const auto length = [&](const juce::ValueTree& id) { return note(s, id)->value.duration; };
        require(near(length(n1), 1.125) && near(length(n2), 1.125), "A chord reaches the next attack plus the overlap");
        require(near(length(n3), 0.5), "A long note is cut at an unselected note of the same pitch");
        require(near(length(n4), 2), "The overlap never crosses the next note of the same pitch");
        require(near(length(n5), 3) && near(length(u), 0.25), "The last attack and unselected notes keep their length");
        require(near(length(c1), 1.125), "Each part is legato on its own");
        require(s.undo() && near(length(n1), 0.5) && near(length(n3), 3) && near(length(c1), 1), "One undo step");
        roll.selection = { n1, n5 };
        require(main.commands.invoke(command::legato) && near(length(n1), 1.125) && near(length(n5), 3),
                "A selected note joins the next attack of its part even when that note is unselected");
    }

    static void run(const juce::File& directory)
    {
        model(directory);
        arrangement(directory);
        editor(directory);
        legato(directory);
        std::cout << "D46 multi-part editor PASS\n";
    }
};
}
