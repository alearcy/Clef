#pragma once
#include "LocatorChecks.h"

namespace composer
{
struct ArticulationLaneChecks
{
    // 2026-11-10 crash on quit: tearing the window down moved keyboard focus to the articulation band, whose
    // focus callback updated the inspector after its fields were gone.
    static void checkTeardownWithFocus(const juce::File& directory)
    {
        auto main = std::make_unique<MainComponent>(directory.getChildFile("D63Teardown"));
        main->setSize(1024, 640);
        auto& s = main->session;
        const auto track = s.selectedPart().getParent();
        require(s.addInstrumentRack(track).wasOk(), "Teardown: rack");
        require(s.addRackNode(s.instrumentRack(track), rackNode::articulationType, {}).wasOk(), "Teardown: Split");
        main->showView(MainComponent::CentreView::editor);
        main->roll.refresh();
        main->addToDesktop(0);
        main->setVisible(true);
        main->roll.focusEditor();
        juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
        require(main->roll.articulationLane() != nullptr && main->roll.articulationLane()->isShowing()
                    && main->hasKeyboardFocus(true), "Teardown: the editor has focus with the articulation band shown");
        main.reset(); // must not reach the inspector while the window is being destroyed
    }
    // Copy a note, place the playhead on the shared ruler, paste: the ruler belongs to the arrangement (D121), but
    // the keys stay with the editor. A ruler drag selects time, so there the arrangement keeps them.
    static void checkPasteAfterRulerLocate(const juce::File& directory)
    {
        MainComponent main(directory.getChildFile("PasteAfterLocate"));
        main.setSize(1280, 800);
        auto& s = main.session;
        const auto track = s.selectedPart().getParent();
        require(s.addInstrumentRack(track).wasOk()
                && s.addRackNode(s.instrumentRack(track), rackNode::articulationType, {}).wasOk(), "Paste after locate: Split");
        std::vector<juce::ValueTree> added;
        require(s.addNotes({ { 1, 0.5, 72, 90 } }, added).wasOk(), "Paste after locate: a note");
        main.showView(MainComponent::CentreView::editor);
        main.refresh();
        main.addToDesktop(0);
        main.setVisible(true);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
        auto& roll = main.roll;
        auto& timeline = *LocatorChecks::timelineOf(main.arrangement);
        const auto at = [&](double beat)
        { return juce::Point<float>(timeline.getLocalPoint(&main.arrangement, juce::Point<float>(main.arrangement.localXOfBeat(beat), 0)).x, 6.0f); };
        roll.focusEditor();
        roll.setSelectedNotes(added);
        require(main.commandContext() == MainComponent::CommandContext::notes && main.commands.invoke(command::copy),
                "Paste after locate: copy from the grid");
        timeline.mouseDown(LocatorChecks::event(timeline, at(3)));
        timeline.mouseUp(LocatorChecks::event(timeline, at(3)));
        const auto placed = s.positionInBeats();
        require(placed > 1.5, "Paste after locate: the ruler click moves the playhead");
        require(main.commandContext() == MainComponent::CommandContext::notes, "Paste after locate: the grid keeps the keys");
        require(main.commands.enabled(command::paste) && main.commands.invoke(command::paste) && s.notes().size() == 2,
                "Paste after locate: the note is pasted");
        const auto notes = s.notes();
        require(std::any_of(notes.begin(), notes.end(), [&](const auto& note)
                { return std::abs(note.value.start + s.editorOriginInBeats() - placed) < 1.0e-6; }), "Paste after locate: at the playhead");
        roll.articulationCommand(command::articulationFocus);
        require(roll.articulationFocus(), "Paste after locate: articulation lanes focused");
        timeline.mouseDown(LocatorChecks::event(timeline, at(5)));
        timeline.mouseUp(LocatorChecks::event(timeline, at(5)));
        require(roll.articulationFocus() && main.commandContext() == MainComponent::CommandContext::notes,
                "Paste after locate: the articulation lanes keep the keys");
        LocatorChecks::drag(timeline, at(8), at(12));
        require(s.timelineSelection().has_value() && main.commandContext() == MainComponent::CommandContext::parts,
                "Paste after locate: a ruler drag selects time and gives the arrangement the keys");
    }
    // D129: a part says "staccato"; each track plays it on its own row.
    static void checkAbstract(const juce::File& directory)
    {
        MainComponent main(directory.getChildFile("D129"));
        auto& s = main.session;
        const auto part = s.selectedPart(), first = part.getParent();
        const auto split = [&](const juce::ValueTree& track, const juce::StringArray& links)
        {
            require(s.addInstrumentRack(track).wasOk(), "D129: rack");
            const auto rack = s.instrumentRack(track);
            require(s.addRackNode(rack, rackNode::articulationType, {}).wasOk(), "D129: Split");
            const auto id = RackMidiChecks::node(*s.rack(rack), rackNode::articulationType)->id;
            require(s.setRackNodeValue(rack, id, "rows", links.size()).wasOk(), "D129: rows");
            for (int r = 0; r < links.size(); ++r)
                require(s.setArticulationRowLink(rack, id, r, links[r]).wasOk(), "D129: link a row");
            return std::pair { rack, id };
        };
        const auto rows = [&](const std::pair<juce::String, juce::String>& node)
        {
            juce::StringArray result;
            const auto view = s.rack(node.first);
            for (const auto& n : view->nodes)
                if (n.id == node.second)
                    for (const auto& output : n.outputs) if (output.midi && output.via.isNotEmpty()) result.add(output.via);
            return result;
        };
        const auto a = split(first, { "sustain", "staccato" });
        {
            // Loading a library links its rows, also over an earlier load of the same library.
            const auto map = articulationmap::parse(R"({"schema_version":1,"library":"Links","articulations":{
                "sustain":{"trigger":{"type":"keyswitch","note":"C0"}},"staccato":{"trigger":{"type":"keyswitch","note":"D0"}}}})");
            require(map.ok() && s.loadArticulationLibrary(a.first, a.second, *map.map).wasOk(), "D129: load a library");
            for (int r = 0; r < 2; ++r) require(s.setArticulationRowLink(a.first, a.second, r, {}).wasOk(), "D129: unlink as an older node");
            require(s.articulationRowsReplaceable(a.first, a.second), "D129: an unlinked earlier load reloads without asking");
            require(s.loadArticulationLibrary(a.first, a.second, *map.map).wasOk()
                && s.articulationRowLink(a.first, a.second, 0) == "sustain" && s.articulationRowLink(a.first, a.second, 1) == "staccato",
                "D129: loading a library links its rows");
        }
        std::vector<juce::ValueTree> notes;
        require(s.addNotes({ { 0, 0.5, 60, 90 }, { 1, 0.5, 62, 90 }, { 2, 0.5, 64, 90 } }, notes).wasOk(), "D129: notes");
        require(s.applyArticulation(part, { notes[1] }, "staccato").wasOk(), "D129: apply to a selection");
        auto made = s.articulationDirections(part);
        require(made.size() == 2 && made[0].beat == 1 && made[0].abstract == "staccato" && made[0].playsRow == rows(a)[1]
            && made[1].beat == 2 && made[1].playsRow == rows(a)[0], "D129: the previous articulation returns after the selection");
        require(s.undo() && s.articulationDirections(part).empty() && s.redo(), "D129: one undo step");
        require(s.applyArticulation(part, { notes[0] }, "pizzicato").wasOk(), "D129: apply one the split lacks");
        made = s.articulationDirections(part);
        require(made[0].abstract == "pizzicato" && made[0].substituted && made[0].playsRow == rows(a)[0], "D129: a missing articulation plays Sustain");
        require(s.undo(), "D129: undo pizzicato");

        require(s.addTrack().wasOk(), "D129: second track");
        const auto second = s.selectedTrackIdentity();
        const auto b = split(second, { "sustain", "legato", "staccato" });
        require(s.moveParts({ part }, 1, 0).wasOk(), "D129: move the part");
        const auto moved = s.selectedPart().getParent() == second ? s.selectedPart() : second.getChildWithName(part.getType());
        made = s.articulationDirections(moved);
        require(made.size() == 2 && made[0].available && !made[0].substituted && made[0].playsRow == rows(b)[2],
            "D129: staccato stays staccato on another split");
        std::vector<directions::Span> spans;
        require(s.compiledArticulationSpans(spans).wasOk()
            && std::any_of(spans.begin(), spans.end(), [&](const auto& span) { return span.row == rows(b)[2] && span.start == 1; }),
            "D129: playback spans follow the new track");
        require(s.setArticulationRowLink(b.first, b.second, 1, "staccato").wasOk()
            && s.articulationRowLink(b.first, b.second, 2).isEmpty()
            && s.articulationDirections(moved)[0].playsRow == rows(b)[1], "D129: an articulation links one row, and linking moves it");
        const auto file = directory.getChildFile("D129.composer");
        require(s.save(file).wasOk() && s.open(file).wasOk(), "D129: saves and reopens");
        require(s.articulationRowLink(b.first, b.second, 1) == "staccato", "D129: links survive reopen");
    }
    static void run(const juce::File& directory, const juce::File& images)
    {
        checkTeardownWithFocus(directory);
        checkAbstract(directory);
        MainComponent main(directory.getChildFile("D63Lane"));
        // D121: the roll shares the arrangement's area with the track column and the MIDI functions drawer.
        main.setSize(1280, 800);
        auto& s = main.session;
        auto& roll = main.roll;
        const auto part = s.selectedPart(), track = part.getParent();
        require(s.addInstrumentRack(track).wasOk(), "D63 lane: rack");
        const auto rack = s.instrumentRack(track);
        require(s.addRackNode(rack, rackNode::articulationType, {}).wasOk(), "D63 lane: Split");
        auto node = *RackMidiChecks::node(*s.rack(rack), rackNode::articulationType);
        require(s.setRackNodeText(rack, node.id, "name1", "Legato").wasOk()
            && s.setRackNodeText(rack, node.id, "name2", "Staccato").wasOk(), "D63 lane: row names");
        main.showView(MainComponent::CentreView::editor);
        roll.setSize(1024, 430);
        roll.refresh();
        const juce::ScopedValueSetter<std::optional<MainComponent::CommandContext>> context(main.commandContextOverride, MainComponent::CommandContext::notes);
        auto* band = roll.articulationLane();
        require(band && band->getY() == roll.rulerHeight() && band->getBottom() == roll.noteTop()
            && roll.noteAreaHeight() >= 80, "D63 lane: band below locators, usable note space at minimum size");
        // The viewport's type is private to PianoRoll.cpp; it derives from juce::Viewport alone.
        const auto scrollX = [&] { return reinterpret_cast<juce::Viewport*>(roll.viewport.get())->getViewPositionX(); };
        // A beat of the active part, as the band draws it: the editor's time axis follows the arrangement's ruler (D121), so the
        // canvas is shifted by the display shift and may be scrolled.
        const auto point = [&](double beat, int row)
        { return juce::Point<float>((float) (roll.keyWidth + (beat + roll.displayShiftInBeats()) * roll.pixelsPerQuarter - scrollX()),
                                    (float) (28 + row * 20 + 10)); };
        const auto click = [&](double beat, int row) { band->mouseDown(LocatorChecks::event(*band, point(beat, row))); band->mouseUp(LocatorChecks::event(*band, point(beat, row))); };
        roll.setTool(PianoRoll::Tool::draw);
        band->mouseDown(LocatorChecks::event(*band, point(2.137, 0), juce::ModifierKeys::altModifier));
        band->mouseUp(LocatorChecks::event(*band, point(2.137, 0), juce::ModifierKeys::altModifier));
        require(std::abs(s.articulationDirections(part).front().beat - 2.137) < 1.0e-4 && s.undo(), "D63 lane: Alt bypasses snap in one undo step");
        roll.refresh();
        click(2.137, 0);
        require(std::abs(s.articulationDirections(part).front().beat - 2.137) < 1.0e-4 && s.undo(),
            "D63 lane: empty part draws freely instead of snapping to grid");
        roll.refresh();
        {
            std::vector<juce::ValueTree> humanNotes;
            require(s.addNotes({ { 2.137, 5, 67, 90 }, { 6.183, 0.7, 71, 80 }, { 6.183, 0.7, 74, 95 } }, humanNotes).wasOk(),
                "D63 lane: unquantised held note and chord");
            roll.refresh();
            const auto beforePadding = part.createCopy();
            for (float y : { 25.0f, (float) band->getHeight() - 4 })
            {
                auto at = point(2, 0); at.y = y;
                band->mouseDown(LocatorChecks::event(*band, at)); band->mouseUp(LocatorChecks::event(*band, at));
            }
            require(part.isEquivalentTo(beforePadding), "D63 lane: upper and lower breathing space has no edit targets");
            click(2, 0); click(6, 1);
            auto directions = s.articulationDirections(part);
            require(directions.size() == 2 && std::abs(directions[0].beat - 2.137) < 1.0e-9
                && std::abs(directions[1].beat - 6.183) < 1.0e-9,
                "D63 lane: draw follows exact attacks, not grid or held-note ends");
            LocatorChecks::drag(*band, point(3.8, 0), point(5.5, 0));
            require(s.articulationDirections(part).size() == 2 && s.articulationDirections(part)[1].row == directions[0].row
                && std::abs(s.articulationDirections(part)[1].beat - 6.183) < 1.0e-9 && s.undo(),
                "D63 lane: draw drag follows cursor attacks without carrying initial snap displacement");
            roll.refresh();
            roll.setTool(PianoRoll::Tool::select);
            LocatorChecks::drag(*band, point(6.183, 1), point(2.1, 0));
            require(s.articulationDirections(part).size() == 1 && std::abs(s.articulationDirections(part)[0].beat - 2.137) < 1.0e-9
                && s.undo() && s.articulationDirections(part).size() == 2,
                "D63 lane: snapped drag replaces destination in one undo step");
            roll.refresh();
            LocatorChecks::drag(*band, point(6.183, 1), point(5.413, 1), juce::ModifierKeys::altModifier);
            require(std::abs(s.articulationDirections(part)[1].beat - 5.413) < 1.0e-4 && s.undo(), "D63 lane: Alt drag bypasses note snap");
            roll.refresh();
            require(s.deleteArticulationDirections(part, { directions[0].id, directions[1].id }).wasOk(), "D63 lane: clear snap fixture directions");
            require(s.movePart(part, 0, 4).wasOk(), "D63 lane: moved part snap fixture");
            roll.refresh(); roll.setTool(PianoRoll::Tool::draw); click(2, 0);
            require(std::abs(s.articulationDirections(part)[0].beat - 2.137) < 1.0e-9 && s.undo(),
                "D63 lane: snap maps project attacks back into moved part source");
            require(s.movePart(part, 0, 0).wasOk(), "D63 lane: restore part position");
            auto loopPart = part;
            loopPart.setProperty(te::IDs::loopStartBeats, 2.0, nullptr);
            loopPart.setProperty(te::IDs::loopLengthBeats, 4.0, nullptr);
            roll.refresh(); click(4, 0);
            require(std::abs(s.articulationDirections(part)[0].beat - 2.137) < 1.0e-9 && s.undo(),
                "D63 lane: repeated attacks snap to the loop source window");
            loopPart.removeProperty(te::IDs::loopStartBeats, nullptr);
            loopPart.removeProperty(te::IDs::loopLengthBeats, nullptr);
            require(s.deleteNotes(humanNotes).wasOk(), "D63 lane: clear snap fixture notes");
            roll.refresh();
        }
        click(2, 0); click(6, 1);
        require(s.articulationDirections(part).size() == 2 && roll.hasArticulationSelection(), "D63 lane: draw inserts and selects explicit starts");
        const auto original = s.articulationDirections(part);
        roll.setTool(PianoRoll::Tool::select);
        band->mouseDown(LocatorChecks::event(*band, point(6, 1)));
        band->mouseDrag(LocatorChecks::event(*band, point(7, 0)));
        require(s.articulationDirections(part)[1].beat == 6, "D63 lane: move preview never mutates state");
        band->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
        band->mouseUp(LocatorChecks::event(*band, point(7, 0)));
        require(s.articulationDirections(part)[1].beat == 6 && s.articulationDirections(part)[1].row == original[1].row, "D63 lane: Escape cancels without committing");
        require(s.undo() && s.articulationDirections(part).size() == 1 && s.redo(), "D63 lane: cancel did not create an undo step");
        roll.refresh();
        LocatorChecks::drag(*band, point(6, 1), point(7, 0));
        require(s.articulationDirections(part)[1].beat == 7 && s.articulationDirections(part)[1].row == original[0].row
            && s.undo() && s.articulationDirections(part)[1].beat == 6, "D63 lane: drag changes start and row in one undo step");
        roll.refresh();
        click(6, 1);
        require(main.commands.invoke(command::copy) && s.seek(10).wasOk() && main.commands.enabled(command::paste)
            && main.commands.invoke(command::paste) && s.articulationDirections(part).size() == 3,
            "D63 lane: shared copy/paste uses articulation focus");
        require(main.commands.invoke(command::deleteSelection) && s.articulationDirections(part).size() == 2
            && s.undo() && s.articulationDirections(part).size() == 3, "D63 lane: shared delete is one undo step");
        roll.refresh();
        require(main.commands.invoke(command::articulationNextRow) && main.commands.invoke(command::articulationPreviousRow)
            && main.commands.invoke(command::articulationNext) && main.commands.invoke(command::articulationMoveRight),
            "D63 lane: row navigation, selection and movement run through registry");
        const auto beforeView = RackMidiChecks::liveEdit().getUndoManager().getUndoDescription();
        const auto noteHeight = roll.noteAreaHeight();
        require(main.commands.invoke(command::articulationFold) && roll.articulationsFolded() && roll.noteAreaHeight() > noteHeight
            && RackMidiChecks::liveEdit().getUndoManager().getUndoDescription() == beforeView,
            "D63 lane: folding preserves history and returns note space");
        require(main.commands.invoke(command::articulationFocus) && !roll.articulationsFolded(), "D63 lane: focus reveals rows");
        for (int id = command::articulationShow; id <= command::articulationMoveDown; ++id)
            require(main.commands.find(id) != nullptr, "D63 lane: every new action is registered");
        // Two directions move together even when one lands on the other's previous beat.
        auto batch = s.articulationDirections(part); batch.resize(2);
        for (auto& d : batch) d.beat += 4;
        require(s.editArticulationDirections(part, batch).wasOk(), "D63 lane: atomic multi-direction move");
        const auto state = part.createCopy();
        batch[0].beat = 12; batch[1].beat = 20;
        require(s.editArticulationDirections(part, batch).failed() && part.isEquivalentTo(state), "D63 lane: invalid clipboard batch changes nothing");
        const auto sourceCount = s.articulationDirections(part).size();
        require(s.addPart(0, 20, 8).wasOk(), "D63 lane: second active part");
        const auto other = s.selectedPart();
        roll.refresh(); roll.setTool(PianoRoll::Tool::draw); click(2, 1);
        require(s.articulationDirections(other).size() == 1 && s.articulationDirections(part).size() == sourceCount,
            "D63 lane: editing follows the active part only");
        require(s.selectPart(part), "D63 lane: return to source part");
        roll.refresh();
        const auto render = [&](const char* name, bool whole = false)
        {
            if (images == juce::File()) return;
            images.createDirectory();
            juce::FileOutputStream stream(images.getChildFile(name));
            stream.setPosition(0); stream.truncate();
            const auto image = whole ? main.createComponentSnapshot(main.getLocalBounds()) : roll.createComponentSnapshot(roll.getLocalBounds());
            require(juce::PNGImageFormat().writeImageToStream(image, stream), "D63 lane: real JUCE snapshot");
        };
        std::vector<juce::ValueTree> notes;
        require(s.addNotes({ { 0, 9, 67, 90 }, { 1, 2.8, 71, 80 }, { 4, 3.5, 74, 95 }, { 8, 0.7, 77, 96 }, { 9, 0.7, 74, 83 } }, notes).wasOk(), "D63 lane: musical snapshot fixture");
        require(s.setArticulationColour(rack, node.id, node.outputs[0].via, style::colours::tracks[2]).wasOk()
            && s.setArticulationColour(rack, node.id, node.outputs[1].via, style::colours::tracks[1]).wasOk(), "D63 colour: two lane colours");
        roll.refresh(); roll.fitWidth(); roll.fitHeight();
        const auto bandImage = band->createComponentSnapshot(band->getLocalBounds());
        int warm = 0, cool = 0;
        for (int x = roll.keyWidth + 4; x < bandImage.getWidth() - 8; ++x)
        {
            const auto a = bandImage.getPixelAt(x, 38), b = bandImage.getPixelAt(x, 58);
            if (a.getBlue() > a.getRed() + 20) ++cool;
            if (b.getRed() > b.getBlue() + 20) ++warm;
        }
        require(warm > 10 && cool > 10, "D63 colour: existing piano-roll bars render each articulation's colour");
        render("D63-minimum-window.png", true);
        roll.setSize(1024, 500); roll.fitWidth(); roll.fitHeight();
        render("D63-expanded.png");
        roll.setSize(520, 314);
        require(s.setRackNodeValue(rack, node.id, "rows", 16).wasOk(), "D63 lane: dense rows");
        require(s.setRackNodeText(rack, node.id, "name1", "Very long orchestral articulation name").wasOk(), "D63 lane: long caption");
        roll.refresh();
        require(band->getHeight() <= 116 && roll.noteAreaHeight() >= 80 && roll.keyWidth > 120, "D63 lane: bounded dense rows and full caption column");
        require(main.commands.invoke(command::articulationFocus), "D63 lane: keyboard focus");
        for (int n = 0; n < 15; ++n) main.commands.invoke(command::articulationNextRow);
        require((int) part["composerArticulationsScroll"] > 0, "D63 lane: keyboard reveals rows beyond scroll boundary");
        const auto file = directory.getChildFile("Lane.composer");
        require(s.save(file).wasOk() && s.open(file).wasOk(), "D63 lane: view state saves and reopens");
        roll.refresh();
        require((int) s.selectedPart()["composerArticulationsScroll"] > 0, "D63 lane: scroll survives reopen");
        require(s.removeArticulationRow(rack, node.id, 1).wasOk(), "D63 lane: remove referenced row");
        roll.refresh();
        const auto retained = s.articulationDirections(s.selectedPart());
        require(!retained.empty() && std::any_of(retained.begin(), retained.end(), [](const auto& d) { return !d.available; }), "D63 lane: unavailable directions retained");
        if (images != juce::File())
        {
            images.createDirectory();
            const auto save = [&](const char* name)
            { juce::FileOutputStream stream(images.getChildFile(name)); stream.setPosition(0); stream.truncate(); require(juce::PNGImageFormat().writeImageToStream(roll.createComponentSnapshot(roll.getLocalBounds()), stream), "D63 lane: real JUCE snapshot"); };
            save("D63-dense.png");
            roll.articulationCommand(command::articulationFold); save("D63-folded.png");
            roll.articulationCommand(command::articulationFold);
            require(s.removeRackNodes(rack, { node.id }).wasOk(), "D63 lane: unavailable node fixture");
            roll.refresh(); save("D63-unavailable.png");
        }
        require(s.newComposition().wasOk(), "D63 lane: empty fixture");
        roll.refresh();
        require(!roll.canEditArticulations() && !main.commands.enabled(command::articulationInsert), "D63 lane: empty state disables editing");
    }
};
}
