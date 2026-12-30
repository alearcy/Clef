#pragma once
#include "MainComponent.h"
#include "AudioSettingsPanel.h"
#include "TemplateUIChecks.h"

namespace composer
{
// UI07: drawn chrome (menu bar, transport bar), four editing tools on both surfaces, and the
// transport loop. These are automatic checks of layout, registry wiring and model effects.
// Native gestures, listening, look and accessibility inspection remain separate evidence.
struct ChromeChecks
{
    static juce::MenuBarComponent* findMenuBar(MainComponent& main)
    {
        for (auto* child : main.getChildren())
            if (auto* bar = dynamic_cast<juce::MenuBarComponent*>(child)) return bar;
        return nullptr;
    }
    static std::vector<std::pair<int, juce::PopupMenu::Item>> items(const juce::PopupMenu& menu)
    {
        std::vector<std::pair<int, juce::PopupMenu::Item>> result;
        for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
            if (!it.getItem().isSeparator && !it.getItem().isSectionHeader)
                result.emplace_back(it.getItem().itemID, it.getItem());
        return result;
    }
    // D97: launch reopens the last document behind the loading screen; off, missing or crashed: empty session.
    static void checkStartup(const juce::File& directory)
    {
        const auto file = directory.getChildFile("StartupLast.composer");
        {
            // GUI fixture for the 2026-11-09 fixes: four notes to join, a CC1 lane with one point, two tracks.
            MainComponent gui(directory.getChildFile("GuiFixture"));
            auto& s = gui.session;
            const auto part = s.selectedPart();
            std::vector<juce::ValueTree> added;
            require(s.addNotes({ { 0, 0.5, 60, 90 }, { 1, 0.5, 64, 70 }, { 2, 0.5, 67, 110 }, { 3, 0.5, 72, 50 } }, added).wasOk()
                        && s.addControllerLane(part, 1).wasOk() && s.setControllerPoints(part, 1, { { 1.0, 80 } }).wasOk()
                        && s.addTrack().wasOk(), "GUI fixture content");
            s.setDocumentViewState(true, 520);
            require(s.save(juce::File("/tmp/d-gui-fixture.composer")).wasOk(), "GUI fixture saved");
        }
        {
            MainComponent main(directory.getChildFile("Startup"));
            require(main.session.save(file).wasOk(), "D97 fixture document");
        }
        using Mode = ProjectSession::StartupMode;
        const auto pump = [](MainComponent& m)
        {
            for (int i = 0; i < 60 && (m.loadingView != nullptr || m.chooserView != nullptr); ++i)
                juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
        };
        const auto snapshot = [](juce::Component& c, const char* path)
        {
            juce::MemoryOutputStream png;
            juce::PNGImageFormat().writeImageToStream(c.createComponentSnapshot(c.getLocalBounds()), png);
            juce::File(path).replaceWithData(png.getData(), png.getDataSize());
        };
        MainComponent main(directory.getChildFile("Startup"));
        main.setSize(1240, 864);
        // D98: the default launch covers an empty session with the chooser, the last session preselected.
        main.startup();
        require(main.chooserView != nullptr && main.chooserView->isVisible() && main.chooserView->getBounds() == main.getLocalBounds()
                    && main.loadingView == nullptr && main.session.parts().empty() && main.chooserView->selectedFile() == file
                    && main.chooserView->list.getNumRowsOnScreen() > 0 && main.chooserView->list.getListBoxModel()->getNumRows() == 1,
                "D98: launch shows the chooser with the last session preselected");
        snapshot(main, "/tmp/d98-chooser.png");
        {
            const auto recent = items(main.recentMenu());
            require(recent.size() == 2 && recent[0].second.text == file.getFileNameWithoutExtension() && recent[0].second.isEnabled
                        && recent[1].first == command::clearRecentSessions && recent[1].second.commandManager == &main.commands.manager,
                    "D98: File > Open Recent lists the session and ends with Clear Menu from the registry");
        }
        require(main.commands.enabled(command::openRecentSession) && main.commands.enabled(command::removeRecentSession)
                    && main.commands.invoke(command::openRecentSession), "D98: the open command runs while the chooser shows a session");
        // The open is deferred and a fast load can start and finish within one dispatch slice, so the loading state is
        // read by a message queued behind the open and ahead of the load's completion.
        bool read = false, handedOver = false, waiting = false;
        juce::MessageManager::callAsync([&]
        {
            read = true;
            handedOver = main.loadingView != nullptr && main.chooserView == nullptr;
            waiting = main.loadHandle != nullptr && !main.commands.enabled(command::newDocument) && !main.commands.enabled(command::openDocument);
        });
        for (int i = 0; i < 200 && !read; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
        require(handedOver, "D98: opening hands over to the loading screen");
        require(waiting, "D97 revision: the session loads on Tracktion's loader thread and every command waits for it");
        pump(main);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(20); // the finished loader is released asynchronously
        require(main.loadHandle == nullptr && main.commands.enabled(command::newDocument), "D97 revision: the loader is released and commands return");
        {
            // No control comes up selected: focus lands in the editor, never on a transport button.
            auto* focused = juce::Component::getCurrentlyFocusedComponent();
            require(focused == nullptr || dynamic_cast<juce::Button*>(focused) == nullptr, "Opening a session leaves no button focused");
        }
        require(main.loadingView == nullptr && main.chooserView == nullptr && main.session.file() == file && main.session.parts().size() == 1
                    && !main.session.startupLoadInterrupted() && !main.commands.enabled(command::openRecentSession),
                "D98: the chosen session opens and both screens go away");
        // D97 behaviour, now the Reopen last mode.
        require(main.session.setStartupMode(Mode::reopenLast).wasOk(), "D98: choose Reopen last");
        main.startup();
        require(main.loadingView != nullptr && main.loadingView->isVisible() && main.loadingView->getBounds() == main.getLocalBounds()
                    && main.chooserView == nullptr, "D97: the loading screen covers the window before the load");
        snapshot(main, "/tmp/d97-loading.png");
        pump(main);
        require(main.loadingView == nullptr && main.session.file() == file && main.session.parts().size() == 1
                    && !main.session.startupLoadInterrupted(), "D97: the last session opens and the screen goes away");
        require(main.session.setStartupMode(Mode::empty).wasOk(), "D98: choose Start empty");
        main.startup();
        require(main.loadingView == nullptr && main.chooserView == nullptr && main.session.parts().empty() && main.session.musicalTrackCount() == 0,
                "D98: Start empty opens an empty session");
        require(main.session.setStartupMode(Mode::reopenLast).wasOk(), "D98: back to Reopen last");
        main.session.markStartupLoad(file); // as a crash during the last load leaves it
        main.startup();
        require(main.loadingView == nullptr && main.session.parts().empty() && !main.session.startupLoadInterrupted(),
                "D97: after a crash during the last load, launch does not reopen it and clears the mark");
        require(main.session.setStartupMode(Mode::chooser).wasOk(), "D98: back to the chooser");
        main.session.markStartupLoad(file);
        main.startup();
        require(main.chooserView != nullptr && main.chooserView->selectedFile() == juce::File() && !main.session.startupLoadInterrupted()
                    && !main.commands.enabled(command::openRecentSession), "D98: the session that crashed is listed but not preselected");
        main.chooserView->list.selectRow(0);
        require(main.commands.invoke(command::removeRecentSession), "D98: remove the selected entry");
        for (int i = 0; i < 20 && !main.session.recentDocuments().empty(); ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
        require(main.session.recentDocuments().empty() && projectPackage::exists(file) && main.chooserView != nullptr
                    && main.chooserView->list.getListBoxModel()->getNumRows() == 0, "D98: removal empties the list and keeps the file");
        main.chooserView.reset();
        require(main.session.save(file).wasOk() && file.deleteRecursively(), "D97: remember, then remove the document");
        main.startup();
        require(main.chooserView != nullptr && !main.chooserView->canOpenSelected(), "D98: a missing file is listed but cannot be opened");
        main.chooserView.reset();
        require(main.session.setStartupMode(Mode::reopenLast).wasOk(), "D98: Reopen last for the missing file");
        main.startup();
        require(main.loadingView == nullptr && main.session.parts().empty(), "D97: a missing last document opens an empty session");
        require(main.session.setStartupMode(Mode::chooser).wasOk(), "D98: restore the default");
    }

    static void checkLoop(const juce::File& directory)
    {
        ProjectSession session(directory.getChildFile("LoopTransport"));
        require(!session.isLooping(), "Loop starts off");
        require(session.setLooping(true).wasOk() && session.isLooping(), "Loop command enables transport looping");
        auto range = session.loopRangeInBeats();
        require(std::abs(range.startBeats - 0) < 1e-6 && std::abs(range.endBeats - 16) < 1e-6,
                "Loop follows the selected part range");
        require(session.setLooping(false).wasOk() && !session.isLooping(), "Loop command switches looping off");
        require(session.addPart(0, 40).wasOk(), "Loop fixture part away from the origin");
        require(session.setLooping(true).wasOk(), "Loop the newly selected part");
        range = session.loopRangeInBeats();
        require(std::abs(range.startBeats - 40) < 1e-6 && std::abs(range.endBeats - 56) < 1e-6,
                "Loop range follows the newly selected part");
        // The loop follows the selection, not the arrangement extent: an earlier part stays out.
        require(session.selectPart(session.parts().front().identity) && session.setLooping(true).wasOk(),
                "Re-arm the loop for the first part");
        range = session.loopRangeInBeats();
        require(std::abs(range.startBeats - 0) < 1e-6 && std::abs(range.endBeats - 16) < 1e-6,
                "The loop never extends past the selected part");
        // Looping is view state: starting playback keeps the composer's choice.
        if (session.canPlay()) require(session.play().wasOk() && session.isLooping(), "Playback keeps the loop enabled");
        session.stop();
        require(session.newComposition().wasOk() && !session.isLooping(), "A new composition starts with the loop off");
        require(session.setLooping(true).wasOk() && session.save(directory.getChildFile("Loop.composer")).wasOk()
            && session.open(directory.getChildFile("Loop.composer")).wasOk() && !session.isLooping(),
            "Loop is view state and does not survive reopening");
    }
    static void checkPartBatches(const juce::File& directory)
    {
        ProjectSession session(directory.getChildFile("PartBatches"));
        const auto before = session.parts().size();
        require(session.addParts({{0, 32, 16}, {0, 48, 16}}).wasOk() && session.parts().size() == before + 2,
                "Part batch inserts every painted part");
        require(session.undo() && session.parts().size() == before, "One undo removes the whole painted run");
        require(session.addParts({{0, 32, 16}, {9, 48, 16}}).failed() && session.parts().size() == before,
                "An invalid paint target rejects the whole stroke");
        require(session.addParts({{0, -1, 16}}).failed() && session.addParts({}).wasOk(),
                "Invalid start and empty strokes are safe");
        auto parts = session.parts();
        const std::vector<juce::ValueTree> targets { parts[0].identity };
        require(session.deleteParts(targets).wasOk() && session.parts().size() == before - 1,
                "Part batch deletion removes the stroke targets");
        require(session.undo() && session.parts().size() == before, "One undo restores the erased stroke");
        require(session.deleteParts({parts[0].identity, parts[0].identity}).failed(),
                "A repeated erase target is rejected");
        require(session.deleteParts({juce::ValueTree()}).failed() && session.parts().size() == before,
                "A stale erase target is rejected before mutation");
    }
    static juce::MouseEvent event(juce::Component& target, juce::Point<float> point)
    {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point,
            juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 1.0f, 0, 0, 0, 0,
            &target, &target, juce::Time::getCurrentTime(), point, juce::Time::getCurrentTime(), 1, false);
    }
    static void checkArrangementTools(const juce::File& directory)
    {
        ProjectSession session(directory.getChildFile("ArrangementTools"));
        Arrangement arrangement(session);
        arrangement.setSize(1000, 320);
        arrangement.onChanged = [&] { arrangement.refresh(); };
        for (const auto tool : { Arrangement::Tool::select, Arrangement::Tool::draw, Arrangement::Tool::paint,
                                 Arrangement::Tool::erase, Arrangement::Tool::cut, Arrangement::Tool::glue })
        {
            arrangement.setTool(tool);
            require(arrangement.currentTool() == tool, "Arrangement tool state follows the tool command");
        }
        juce::Viewport* viewport = nullptr;
        for (auto* child : arrangement.getChildren())
            if (auto* v = dynamic_cast<juce::Viewport*>(child)) viewport = v;
        require(viewport != nullptr, "Arrangement tool viewport");
        auto* timeline = viewport->getViewedComponent();
        const float column = static_cast<float>(arrangement.trackColumnWidth());
        const auto beatAt = [column](double beat) { return column + static_cast<float>(beat * 18.0) + 2.0f; };
        const float lane = 34.0f + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight; // ruler + D42 tempo row + inset

        arrangement.setTool(Arrangement::Tool::paint);
        timeline->mouseDown(event(*timeline, { beatAt(16), lane }));
        timeline->mouseDrag(event(*timeline, { beatAt(24), lane }));
        timeline->mouseDrag(event(*timeline, { beatAt(40), lane }));
        timeline->mouseUp(event(*timeline, { beatAt(40), lane }));
        auto starts = std::vector<double>();
        for (const auto& part : session.parts()) starts.push_back(part.start);
        require(session.parts().size() == 3 && std::find(starts.begin(), starts.end(), 16) != starts.end()
            && std::find(starts.begin(), starts.end(), 32) != starts.end(),
            "Paint adds contiguous bar-aligned parts while dragging");
        require(session.undo() && session.parts().size() == 1, "One undo removes the whole painted run");
        require(arrangement.currentTool() == Arrangement::Tool::paint, "Undo does not change the active tool");

        arrangement.setTool(Arrangement::Tool::erase);
        timeline->mouseDown(event(*timeline, { beatAt(2), lane }));
        timeline->mouseUp(event(*timeline, { beatAt(2), lane }));
        require(session.parts().empty(), "Erase removes the part under the pointer");
        require(session.undo() && session.parts().size() == 1, "One undo restores the erased part");

        arrangement.setTool(Arrangement::Tool::draw);
        const auto partsBefore = session.parts().size();
        timeline->mouseDown(event(*timeline, { beatAt(64), lane }));
        timeline->mouseUp(event(*timeline, { beatAt(64), lane }));
        require(session.parts().size() == partsBefore + 1, "Draw still creates exactly one part per click");
        require(session.undo() && session.parts().size() == partsBefore, "Drawn part undoes in one step");

        arrangement.setTool(Arrangement::Tool::select);
        const auto partsAtSelect = session.parts().size();
        timeline->mouseDown(event(*timeline, { beatAt(64), lane }));
        timeline->mouseUp(event(*timeline, { beatAt(64), lane }));
        require(session.parts().size() == partsAtSelect, "Select never creates parts");

        // D79: a Glue stroke glues the parts it crosses on each track; a click glues a part to the next one.
        std::vector<juce::ValueTree> glued;
        arrangement.onGlue = [&](std::vector<juce::ValueTree> parts) { glued = parts; require(session.glueParts(parts).wasOk(), "D79 UI: glue"); arrangement.refresh(); };
        require(session.addParts({ { 0, 16, 16 }, { 0, 40, 8 } }).wasOk(), "D79 UI: two more parts on the track");
        arrangement.refresh();
        const auto three = session.parts().size();
        arrangement.setTool(Arrangement::Tool::glue);
        timeline->mouseDown(event(*timeline, { beatAt(2), lane }));
        timeline->mouseDrag(event(*timeline, { beatAt(10), lane }));
        timeline->mouseDrag(event(*timeline, { beatAt(20), lane }));
        timeline->mouseUp(event(*timeline, { beatAt(20), lane }));
        require(glued.size() == 2 && session.parts().size() == three - 1 && session.undoDescription() == "Glue",
                "D79 UI: the stroke glues the two parts it crossed, one undo step");
        require(session.undo() && session.parts().size() == three, "D79 UI: one undo restores them");
        arrangement.refresh();
        glued.clear();
        timeline->mouseDown(event(*timeline, { beatAt(20), lane }));
        timeline->mouseUp(event(*timeline, { beatAt(20), lane }));
        require(glued.size() == 2 && session.parts().size() == three - 1, "D79 UI: a click glues the part to the next one on its track");
        require(session.undo(), "D79 UI: undo the click glue");
        arrangement.refresh();
        glued.clear();
        timeline->mouseDown(event(*timeline, { beatAt(44), lane }));
        timeline->mouseUp(event(*timeline, { beatAt(44), lane }));
        require(glued.empty() && session.parts().size() == three, "D79 UI: the last part has no next one: nothing");

        // Overlapping parts of the same measure: a click glues the whole pile, the covered parts included, and only it.
        require(session.addParts({ { 0, 40, 8 }, { 0, 40, 8 }, { 0, 40, 8 } }).wasOk(), "D79 UI: three parts over the last one");
        std::vector<juce::ValueTree> pile;
        for (const auto& part : session.parts()) if (part.start == 40) pile.push_back(part.identity);
        require(pile.size() == 4 && session.setPartsMuted({ pile[0] }, true).wasOk(), "D79 UI: a pile of four, one muted");
        std::vector<juce::ValueTree> written;
        for (size_t i = 1; i < pile.size(); ++i)
            require(session.selectPart(pile[i]) && session.addNotes({ { 1, 1, 60 + static_cast<int>(i), 90 } }, written).wasOk(), "D79 UI: a note in each");
        const auto piled = session.parts().size();
        arrangement.refresh();
        timeline->mouseDown(event(*timeline, { beatAt(44), lane }));
        timeline->mouseUp(event(*timeline, { beatAt(44), lane }));
        require(glued.size() == 3 && glued.front() == pile.back() && std::find(glued.begin(), glued.end(), pile[0]) == glued.end()
                && session.parts().size() == piled - 2 && session.selectPart(pile.back()) && session.notes().size() == 3,
                "D79 UI: a click glues the overlapping parts into one with every note; a covered muted part stays");
        require(session.undo() && session.parts().size() == piled, "D79 UI: one undo restores the pile");
    }
    static void checkPianoRollTools(const juce::File& directory)
    {
        ProjectSession session(directory.getChildFile("RollTools"));
        require(session.addPart(0, 0).wasOk(), "Roll tool part");
        PianoRoll roll(session);
        roll.setSize(900, 520);
        roll.refresh();
        juce::Viewport* viewport = nullptr;
        for (auto* child : roll.getChildren())
            if (auto* v = dynamic_cast<juce::Viewport*>(child)) viewport = v;
        require(viewport != nullptr, "Roll tool viewport");
        auto* canvas = viewport->getViewedComponent();
        // Kit-independent geometry from PianoRoll: 18-pixel rows, pitch 72 sits at row 55.
        const float row = static_cast<float>((127 - 72) * 18 + 6);

        roll.setTool(PianoRoll::Tool::paint);
        canvas->mouseDown(event(*canvas, { 2.0f, row }));
        for (int step = 1; step <= 8; ++step)
            canvas->mouseDrag(event(*canvas, { 2.0f + step * 22.0f, row }));
        canvas->mouseUp(event(*canvas, { 2.0f + 8 * 22.0f, row }));
        const auto stroke = session.notes().size();
        require(stroke >= 2, "Paint writes repeated notes along the stroke");
        {
            // A note longer than the grid steps the stroke by its own length: end to end, never stacked.
            auto notes = session.notes();
            std::sort(notes.begin(), notes.end(), [](const auto& a, const auto& b) { return a.value.start < b.value.start; });
            bool endToEnd = true;
            for (size_t i = 1; i < notes.size(); ++i)
                endToEnd = endToEnd && std::abs(notes[i].value.start - (notes[i - 1].value.start + notes[i - 1].value.duration)) < 1.0e-6;
            require(endToEnd, "Painted notes follow each other without overlapping");
        }
        require(session.undo() && session.notes().empty(), "One undo removes the whole painted stroke");
        require(session.redo() && session.notes().size() == stroke, "Redo restores the painted stroke");

        roll.setTool(PianoRoll::Tool::erase);
        const auto painted = session.notes().size();
        canvas->mouseDown(event(*canvas, { 4.0f, row }));
        canvas->mouseUp(event(*canvas, { 4.0f, row }));
        require(session.notes().size() == painted - 1, "Erase removes the note under the pointer");
        require(session.undo() && session.notes().size() == painted, "One undo restores the erased note");

        roll.setTool(PianoRoll::Tool::draw);
        const auto beforeDraw = session.notes().size();
        canvas->mouseDown(event(*canvas, { 300.0f, row }));
        canvas->mouseUp(event(*canvas, { 300.0f, row }));
        require(session.notes().size() == beforeDraw + 1, "Draw still creates one note per gesture");

        roll.setTool(PianoRoll::Tool::select);
        const auto beforeSelect = session.notes().size();
        canvas->mouseDown(event(*canvas, { 500.0f, row }));
        canvas->mouseUp(event(*canvas, { 500.0f, row }));
        require(session.notes().size() == beforeSelect, "Select never creates notes");
    }
    static void checkNoteEntry(const juce::File& directory)
    {
        ProjectSession session(directory.getChildFile("NoteEntry"));
        require(session.addPart(0, 0).wasOk(), "Note entry part");
        PianoRoll roll(session);
        roll.setSize(900, 520);
        roll.refresh();
        juce::Viewport* viewport = nullptr;
        for (auto* child : roll.getChildren())
            if (auto* v = dynamic_cast<juce::Viewport*>(child)) viewport = v;
        require(viewport != nullptr, "Note entry viewport");
        auto* canvas = viewport->getViewedComponent();
        const float row = static_cast<float>((127 - 72) * 18 + 6);
        const auto beatX = [](double beat) { return static_cast<float>(beat * 88.0 + 4.0); };

        roll.setTool(PianoRoll::Tool::draw);
        require(std::abs(roll.proposedNoteLength() - 1.0) < 1.0e-9,
                "The first proposal is the Durata value");
        const auto beforeUndo = session.canUndo(), beforeModified = session.isModified();
        canvas->mouseMove(event(*canvas, { beatX(1.0), row }));
        auto ghost = roll.ghostNote();
        require(ghost.has_value() && std::abs(ghost->start - 1.0) < 1.0e-9
                && ghost->pitch == 72 && std::abs(ghost->duration - 1.0) < 1.0e-9,
                "Draw hover shows the note and length the click would insert");
        require(session.notes().empty() && session.canUndo() == beforeUndo
                && session.isModified() == beforeModified,
                "Hover preview never touches the model or its history");

        roll.setTool(PianoRoll::Tool::paint);
        canvas->mouseMove(event(*canvas, { beatX(1.0), row }));
        require(roll.ghostNote().has_value(), "Paint hover previews the repeated note");
        roll.setTool(PianoRoll::Tool::select);
        canvas->mouseMove(event(*canvas, { beatX(1.0), row }));
        require(!roll.ghostNote().has_value(), "Select has no insertion ghost");
        roll.setTool(PianoRoll::Tool::erase);
        canvas->mouseMove(event(*canvas, { beatX(1.0), row }));
        require(!roll.ghostNote().has_value(), "Erase has no insertion ghost");

        // A committed note under the pointer is an edit target, never a place to insert another one.
        roll.setTool(PianoRoll::Tool::draw);
        std::vector<juce::ValueTree> existing;
        require(session.addNotes({ { 3.0, 1.0, 72, 80 } }, existing).wasOk(), "Existing note fixture");
        roll.refresh();
        canvas->mouseMove(event(*canvas, { beatX(3.0), row }));
        require(!roll.ghostNote().has_value(), "Hovering an existing note hides the ghost");
        canvas->mouseMove(event(*canvas, { beatX(1.0), row }));
        require(roll.ghostNote().has_value(), "Leaving the note restores the insertion ghost");

        canvas->mouseDown(event(*canvas, { beatX(1.0), row }));
        canvas->mouseUp(event(*canvas, { beatX(1.0), row }));
        auto notes = session.notes();
        const auto noteAt = [&notes](double start)
        {
            return std::find_if(notes.begin(), notes.end(), [start](const NoteEdit& note)
            { return std::abs(note.value.start - start) < 1.0e-9; });
        };
        auto first = noteAt(1.0);
        require(first != notes.end() && std::abs(first->value.duration - 1.0) < 1.0e-9,
                "A single click inserts the proposed length");

        canvas->mouseDown(event(*canvas, { beatX(4.0), row }));
        canvas->mouseDrag(event(*canvas, { 4.75f * 88.0f, row }));
        canvas->mouseUp(event(*canvas, { 4.75f * 88.0f, row }));
        notes = session.notes();
        auto dragged = noteAt(4.0);
        require(dragged != notes.end() && std::abs(dragged->value.duration - 0.75) < 1.0e-9,
                "A draw drag sets a longer or shorter length");
        require(std::abs(roll.proposedNoteLength() - 0.75) < 1.0e-9,
                "The dragged note becomes the next proposal");

        canvas->mouseMove(event(*canvas, { beatX(6.0), row }));
        ghost = roll.ghostNote();
        require(ghost.has_value() && std::abs(ghost->duration - 0.75) < 1.0e-9,
                "The next ghost carries the last inserted length");
        canvas->mouseDown(event(*canvas, { beatX(6.0), row }));
        require(!roll.ghostNote().has_value(), "A gesture replaces the hover ghost with its preview");
        canvas->mouseUp(event(*canvas, { beatX(6.0), row }));
        notes = session.notes();
        auto repeated = noteAt(6.0);
        require(repeated != notes.end() && std::abs(repeated->value.duration - 0.75) < 1.0e-9,
                "A single click after a drag keeps the last inserted length");

        roll.setGrid({ grid::Mode::fixed, 8 });
        require(std::abs(roll.proposedNoteLength() - 0.5) < 1.0e-9,
                "Changing Snap also seeds the proposed length");
        canvas->mouseMove(event(*canvas, { beatX(7.0), row }));
        ghost = roll.ghostNote();
        require(ghost.has_value() && std::abs(ghost->duration - 0.5) < 1.0e-9,
                "The ghost follows the Snap seed");
        canvas->mouseDown(event(*canvas, { beatX(7.0), row }));
        canvas->mouseUp(event(*canvas, { beatX(7.0), row }));
        notes = session.notes();
        auto snapNote = noteAt(7.0);
        require(snapNote != notes.end() && std::abs(snapNote->value.duration - 0.5) < 1.0e-9,
                "Snap also defines the inserted note's length");

        roll.setNoteLength(2.0);
        require(std::abs(roll.proposedNoteLength() - 2.0) < 1.0e-9,
                "Changing Durata explicitly re-seeds the proposal");
        canvas->mouseDown(event(*canvas, { beatX(8.5), row }));
        canvas->mouseUp(event(*canvas, { beatX(8.5), row }));
        notes = session.notes();
        auto durataNote = noteAt(8.5);
        require(durataNote != notes.end() && std::abs(durataNote->value.duration - 2.0) < 1.0e-9,
                "Durata defines the inserted note's length");
        roll.setGrid({ grid::Mode::free });
        require(std::abs(roll.proposedNoteLength() - 2.0) < 1.0e-9,
                "An Off grid leaves the proposal untouched");

        // Both edges resize the selected note; the opposite edge never moves.
        roll.setGrid({ grid::Mode::fixed, 16 });
        roll.setTool(PianoRoll::Tool::select);
        const auto resizeStartX = 8.5f * 88.0f + 2.0f;
        canvas->mouseDown(event(*canvas, { resizeStartX, row }));
        canvas->mouseDrag(event(*canvas, { 8.0f * 88.0f + 2.0f, row }));
        canvas->mouseUp(event(*canvas, { 8.0f * 88.0f + 2.0f, row }));
        notes = session.notes();
        auto leftResized = noteAt(8.0);
        require(leftResized != notes.end() && std::abs(leftResized->value.duration - 2.5) < 1.0e-9
                && std::abs(leftResized->value.start + leftResized->value.duration - 10.5) < 1.0e-9,
                "The left edge moves the start and keeps the right edge fixed");
        const auto resizeEndX = 10.5f * 88.0f - 3.0f;
        canvas->mouseDown(event(*canvas, { resizeEndX, row }));
        canvas->mouseDrag(event(*canvas, { 10.0f * 88.0f, row }));
        canvas->mouseUp(event(*canvas, { 10.0f * 88.0f, row }));
        notes = session.notes();
        auto rightResized = noteAt(8.0);
        require(rightResized != notes.end() && std::abs(rightResized->value.duration - 2.0) < 1.0e-9
                && std::abs(rightResized->value.start - 8.0) < 1.0e-9,
                "The right edge keeps the start fixed");
        require(std::abs(roll.proposedNoteLength() - 0.25) < 1.0e-9,
                "Resizing an existing note never changes the next proposal");
        canvas->mouseMove(event(*canvas, { 8.0f * 88.0f + 2.0f, row }));
        require(canvas->getMouseCursor() == juce::MouseCursor::LeftRightResizeCursor,
                "The left edge promises a resize");
        canvas->mouseMove(event(*canvas, { 10.0f * 88.0f - 3.0f, row }));
        require(canvas->getMouseCursor() == juce::MouseCursor::LeftRightResizeCursor,
                "The right edge promises a resize");

        // The primary note paints a handle at both ends; a multi-selection keeps one pair only.
        const auto sampleCanvas = [&roll, canvas](int canvasX, int canvasY)
        {
            const auto area = roll.getLocalArea(canvas, juce::Rectangle<int>(canvasX, canvasY, 1, 1));
            return roll.createComponentSnapshot(area).getPixelAt(0, 0);
        };
        const int handleY = juce::roundToInt(row) + 2;
        const auto beforeLeftHandle = sampleCanvas(88 + 3, handleY);
        const auto beforeRightHandle = sampleCanvas(176 - 4, handleY);
        canvas->mouseDown(event(*canvas, { 88.0f + 40.0f, row + 6.0f }));
        canvas->mouseUp(event(*canvas, { 88.0f + 40.0f, row + 6.0f }));
        require(sampleCanvas(88 + 3, handleY) != beforeLeftHandle
                && sampleCanvas(176 - 4, handleY) != beforeRightHandle,
                "The primary note shows a resize handle at both ends");

        // A new/open document forgets the sticky insertion and returns to the visible Durata seed.
        roll.setGrid({ grid::Mode::fixed, 16 });
        roll.setNoteLength(1.0);
        roll.setTool(PianoRoll::Tool::draw);
        canvas->mouseDown(event(*canvas, { beatX(12.0), row }));
        canvas->mouseDrag(event(*canvas, { 12.5f * 88.0f, row }));
        canvas->mouseUp(event(*canvas, { 12.5f * 88.0f, row }));
        require(std::abs(roll.proposedNoteLength() - 0.5) < 1.0e-9,
                "The last drag overrides the visible seed for this editor session");
        roll.resetProposedNoteLength();
        require(std::abs(roll.proposedNoteLength() - 1.0) < 1.0e-9,
                "A new/open document returns the proposal to the Durata seed");
    }
    static void checkPianoRollPartResize(const juce::File& directory)
    {
        ProjectSession session(directory.getChildFile("RollPartResize"));
        require(session.parts().size() == 1, "Editor part resize fixture");
        const auto part = session.parts().front();
        require(session.resizePart(part.identity, 6).wasOk(), "Seed a six-beat part");
        std::vector<juce::ValueTree> notes;
        require(session.addNotes({ { 1.0, 1.0, 60, 80 }, { 3.0, 2.0, 64, 90 } }, notes).wasOk(),
                "Editor part resize notes");
        const auto notesBefore = session.notes();
        PianoRoll roll(session);
        roll.setSize(900, 520);
        roll.setGrid({ grid::Mode::fixed, 16 });
        roll.refresh();
        juce::Component* ruler = nullptr;
        for (auto* child : roll.getChildren())
            if (child->getTitle().startsWith("Bars and grid")) ruler = child;
        require(ruler != nullptr, "Editor part resize ruler");
        juce::String status;
        roll.onStatus = [&status](juce::String text) { status = text; };
        const auto endX = [](double beat) { return static_cast<float>(beat * 88.0); };
        const auto altEvent = [ruler](juce::Point<float> point)
        {
            return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point,
                juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier),
                1.0f, 0, 0, 0, 0, ruler, ruler, juce::Time::getCurrentTime(), point,
                juce::Time::getCurrentTime(), 1, false);
        };
        require(std::abs(roll.partEndInBeats() - 6) < 1e-9, "Editor exposes the part end");
        const auto rulerImage = ruler->createComponentSnapshot(ruler->getLocalBounds());
        require(rulerImage.getPixelAt(juce::roundToInt(endX(6.0)), 8) != palette::surface,
                "The editor paints a visible part-end grip in the ruler");
        ruler->mouseMove(event(*ruler, { endX(6.0), 10.0f }));
        require(ruler->getMouseCursor() == juce::MouseCursor::LeftRightResizeCursor,
                "The editor part end handle promises a horizontal resize");

        ruler->mouseDown(event(*ruler, { endX(6.0), 10.0f }));
        ruler->mouseDrag(event(*ruler, { endX(6.4), 10.0f }));
        ruler->mouseUp(event(*ruler, { endX(6.4), 10.0f }));
        require(std::abs(session.lengthInBeats() - 6.5) < 1e-9
                && session.parts().front().start == part.start
                && session.notes()[0].value == notesBefore[0].value
                && session.notes()[1].value == notesBefore[1].value,
                "The editor part end snaps to the piano-roll grid without moving notes");
        require(session.undo() && std::abs(session.lengthInBeats() - 6) < 1e-9,
                "One undo restores the editor part length");

        roll.refresh();
        ruler->mouseDown(event(*ruler, { endX(6.0), 10.0f }));
        ruler->mouseDrag(altEvent({ endX(6.4), 10.0f }));
        ruler->mouseUp(altEvent({ endX(6.4), 10.0f }));
        require(std::abs(session.lengthInBeats() - 6.4) < 1e-6,
                "Alt bypasses the editor part-end snap");
        require(session.undo() && std::abs(session.lengthInBeats() - 6) < 1e-9,
                "Undo after an unsnapped editor resize");

        roll.refresh();
        require(session.resizePart(part.identity, 8).wasOk(), "Grow the editor part for the trim guard");
        std::vector<juce::ValueTree> tail;
        require(session.addNotes({ { 6.0, 1.0, 67, 80 } }, tail).wasOk(), "Editor tail note fixture");
        roll.refresh();
        const auto tailBefore = session.notes().back().value;
        status.clear();
        ruler->mouseDown(event(*ruler, { endX(8.0), 10.0f }));
        ruler->mouseDrag(event(*ruler, { endX(6.5), 10.0f }));
        ruler->mouseUp(event(*ruler, { endX(6.5), 10.0f }));
        require(std::abs(session.lengthInBeats() - 8) < 1e-9
                && session.notes().back().value == tailBefore && status.containsIgnoreCase("note"),
                "An editor trim that would cut a note is blocked with a status message");
    }
    static void checkPaintDrawLengthMemory(const juce::File& directory)
    {
        ProjectSession session(directory.getChildFile("PaintDrawLengthMemory"));
        PianoRoll roll(session);
        roll.setSize(900, 520);
        roll.refresh();
        juce::Viewport* viewport = nullptr;
        for (auto* child : roll.getChildren())
            if (auto* v = dynamic_cast<juce::Viewport*>(child)) viewport = v;
        require(viewport != nullptr, "Paint/Draw length viewport");
        auto* canvas = viewport->getViewedComponent();
        const float row = static_cast<float>((127 - 72) * 18 + 6);
        const auto noteAt = [&session](double start)
        {
            for (auto& note : session.notes())
                if (std::abs(note.value.start - start) < 1e-9) return note.value;
            return NoteValue {};
        };

        roll.setTool(PianoRoll::Tool::draw);
        require(std::abs(roll.proposedNoteLength() - 1.0) < 1e-9, "Draw starts from Durata");
        canvas->mouseDown(event(*canvas, { 92.0f, row }));
        canvas->mouseDrag(event(*canvas, { 154.0f, row }));
        canvas->mouseUp(event(*canvas, { 154.0f, row }));
        require(std::abs(noteAt(1.0).duration - 0.75) < 1e-9
                && std::abs(roll.proposedNoteLength() - 0.75) < 1e-9,
                "Draw remembers its own last inserted length");

        roll.setTool(PianoRoll::Tool::paint);
        require(std::abs(roll.proposedNoteLength() - 1.0) < 1e-9,
                "Paint ignores the last Draw length and uses Durata");
        canvas->mouseMove(event(*canvas, { 264.0f, row }));
        require(roll.ghostNote().has_value()
                && std::abs(roll.ghostNote()->duration - 1.0) < 1e-9,
                "The Paint ghost uses Durata after a Draw drag");
        canvas->mouseDown(event(*canvas, { 264.0f, row }));
        canvas->mouseUp(event(*canvas, { 264.0f, row }));
        require(std::abs(noteAt(3.0).duration - 1.0) < 1e-9,
                "Paint inserts Durata-length notes");

        roll.setTool(PianoRoll::Tool::draw);
        require(std::abs(roll.proposedNoteLength() - 0.75) < 1e-9,
                "Returning to Draw restores the last Draw length, not the Paint length");
        canvas->mouseMove(event(*canvas, { 440.0f, row }));
        require(roll.ghostNote().has_value()
                && std::abs(roll.ghostNote()->duration - 0.75) < 1e-9,
                "The Draw ghost returns to the Draw memory");
        canvas->mouseDown(event(*canvas, { 440.0f, row }));
        canvas->mouseUp(event(*canvas, { 440.0f, row }));
        require(std::abs(noteAt(5.0).duration - 0.75) < 1e-9,
                "A Draw click after Paint uses the preserved Draw length");
    }
    static void checkMultiSelectionFill(const juce::File& directory)
    {
        ProjectSession session(directory.getChildFile("MultiSelectionFill"));
        const auto part = session.parts().front();
        std::vector<juce::ValueTree> added;
        require(session.addNotes({ { 1.0, 1.0, 60, 80 }, { 3.0, 1.0, 64, 90 }, { 5.0, 1.0, 67, 100 } }, added).wasOk(),
                "Multi-selection note fixture");
        require(session.setTrackColour(session.trackIdentity(part.track), juce::Colour(0xff4a6ba8)).wasOk(),
                "Multi-selection track colour");
        PianoRoll roll(session);
        roll.setSize(900, 520);
        roll.refresh();
        juce::Viewport* viewport = nullptr;
        for (auto* child : roll.getChildren())
            if (auto* v = dynamic_cast<juce::Viewport*>(child)) viewport = v;
        require(viewport != nullptr, "Multi-selection viewport");
        auto* canvas = viewport->getViewedComponent();
        const auto rowOf = [](int pitch) { return static_cast<float>((127 - pitch) * 18 + 6); };
        const auto sample = [&roll, canvas](double beat, int pitch)
        {
            const auto area = roll.getLocalArea(canvas, juce::Rectangle<int>(
                juce::roundToInt(beat * 88.0) + 30, (127 - pitch) * 18 + 1, 1, 1)); // the note's top pixel row, past its rounded corner
            return roll.createComponentSnapshot(area).getPixelAt(0, 0);
        };
        const auto click = [canvas, &rowOf](double beat, int pitch, bool shift)
        {
            auto mods = juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier);
            if (shift) mods = mods.withFlags(juce::ModifierKeys::shiftModifier);
            const juce::Point<float> point(static_cast<float>(beat * 88.0 + 20.0), rowOf(pitch));
            return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point, mods,
                1.0f, 0, 0, 0, 0, canvas, canvas, juce::Time::getCurrentTime(), point,
                juce::Time::getCurrentTime(), 1, false);
        };
        canvas->mouseDown(click(1.0, 60, false));
        canvas->mouseUp(click(1.0, 60, false));
        canvas->mouseDown(click(3.0, 64, true));
        canvas->mouseUp(click(3.0, 64, true));
        require(roll.selectedNotes().size() == 2, "Shift-click extends the note selection");
        // Composer, 2026-11-13: selection is a white outline over the track colour, never a red fill.
        require(colourCloseTo(sample(1.0, 60), composer::style::colours::capLight)
                && colourCloseTo(sample(3.0, 64), composer::style::colours::capLight),
                "Every selected note takes the white outline, not just the primary");
        require(colourCloseTo(sample(5.0, 67), juce::Colour(0xff4a6ba8)),
                "An unselected note keeps its track colour");
    }
    static void checkNoteDrivenPartGrowth(const juce::File& directory)
    {
        ProjectSession session(directory.getChildFile("NoteDrivenGrowth"));
        std::vector<juce::ValueTree> added;
        require(session.addNotes({ { 5.0, 1.0, 60, 80 } }, added).wasOk(), "D37 note fixture");
        PianoRoll roll(session);
        roll.setSize(900, 520);
        roll.setGrid({ grid::Mode::fixed, 16 });
        roll.setTool(PianoRoll::Tool::select);
        roll.refresh();
        juce::Viewport* viewport = nullptr;
        for (auto* child : roll.getChildren())
            if (auto* v = dynamic_cast<juce::Viewport*>(child)) viewport = v;
        require(viewport != nullptr, "D37 viewport");
        auto* canvas = viewport->getViewedComponent();
        const auto row = static_cast<float>((127 - 60) * 18 + 6);
        const auto point = [row](double beat) { return juce::Point<float>(static_cast<float>(beat * 88.0 + 20.0), row); };
        canvas->mouseDown(event(*canvas, point(5.0)));
        canvas->mouseDrag(event(*canvas, point(17.0)));
        canvas->mouseUp(event(*canvas, point(17.0)));
        require(std::abs(session.lengthInBeats() - 18.0) < 1.0e-9
                    && std::abs(session.parts().front().start) < 1.0e-9
                    && std::abs(session.notes().front().value.start - 17.0) < 1.0e-9,
                "D37: dragging a note past the end grows the part in one transaction");
        require(session.undo() && std::abs(session.lengthInBeats() - 16.0) < 1.0e-9
                    && std::abs(session.notes().front().value.start - 5.0) < 1.0e-9,
                "D37: one undo reverts note and part growth");
        require(session.redo() && std::abs(session.lengthInBeats() - 18.0) < 1.0e-9,
                "D37: redo restores the grown part");
        roll.refresh();
        canvas->mouseDown(event(*canvas, point(17.0)));
        canvas->mouseUp(event(*canvas, point(17.0)));
        canvas->keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
        require(std::abs(session.lengthInBeats() - 18.25) < 1.0e-9
                    && std::abs(session.notes().front().value.start - 17.25) < 1.0e-9,
                "D37: arrow keys also grow the part");
        require(session.undo() && std::abs(session.lengthInBeats() - 18.0) < 1.0e-9
                    && std::abs(session.notes().front().value.start - 17.0) < 1.0e-9,
                "D37: one undo reverts the arrow edit and its growth");
    }
    static void checkPartResize(const juce::File& directory)
    {
        ProjectSession session(directory.getChildFile("PartResize"));
        require(session.parts().size() == 1 && std::abs(session.parts().front().length - 16) < 1e-9,
                "Part resize starts from the default 16-beat part");
        const auto target = session.parts().front();
        std::vector<juce::ValueTree> notes;
        require(session.addNotes({ { 2.0, 1.0, 60, 80 } }, notes).wasOk(), "Part resize note fixture");
        const auto notesBefore = session.notes();
        Arrangement arrangement(session);
        arrangement.setSize(1000, 320);
        arrangement.setTool(Arrangement::Tool::select);
        arrangement.onChanged = [&] { arrangement.refresh(); };
        juce::String error;
        arrangement.onError = [&](juce::String text) { error = text; };
        arrangement.refresh();
        juce::Viewport* viewport = nullptr;
        for (auto* child : arrangement.getChildren())
            if (auto* v = dynamic_cast<juce::Viewport*>(child)) viewport = v;
        require(viewport != nullptr, "Part resize viewport");
        auto* timeline = viewport->getViewedComponent();
        const float column = static_cast<float>(arrangement.trackColumnWidth());
        const auto edgeX = [column](double beat) { return column + static_cast<float>(beat * 18.0); };
        const auto altEvent = [timeline](juce::Point<float> point)
        {
            return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point,
                juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier),
                1.0f, 0, 0, 0, 0, timeline, timeline, juce::Time::getCurrentTime(), point,
                juce::Time::getCurrentTime(), 1, false);
        };

        timeline->mouseMove(event(*timeline, { edgeX(16.0) - 2.0f, 34.0f + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight }));
        require(timeline->getMouseCursor() == juce::MouseCursor::LeftRightResizeCursor,
                "The arrangement part end promises a horizontal resize");
        timeline->mouseDown(event(*timeline, { edgeX(16.0), 34.0f + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight }));
        timeline->mouseDrag(event(*timeline, { edgeX(18.0), 34.0f + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight }));
        timeline->mouseUp(event(*timeline, { edgeX(18.0), 34.0f + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight }));
        require(std::abs(session.parts().front().length - 18) < 1e-9
                && session.parts().front().start == target.start
                && session.notes()[0].value == notesBefore[0].value,
                "Dragging the arrangement end lengthens the part without moving its start or notes");
        require(session.undo() && std::abs(session.parts().front().length - 16) < 1e-9,
                "One undo restores the arrangement part length");

        // D39: the arrangement snaps to the project grid; 1/4 is one beat.
        session.setGridSetting({ grid::Mode::fixed, 4 });
        timeline->mouseDown(event(*timeline, { edgeX(16.0), 34.0f + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight }));
        timeline->mouseDrag(event(*timeline, { edgeX(17.4), 34.0f + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight }));
        timeline->mouseUp(event(*timeline, { edgeX(17.4), 34.0f + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight }));
        require(std::abs(session.parts().front().length - 17) < 1e-9,
                "Arrangement part resizing snaps to the 1/4 project grid");
        require(session.undo() && std::abs(session.parts().front().length - 16) < 1e-9,
                "Undo after a snapped arrangement resize");

        timeline->mouseDown(event(*timeline, { edgeX(16.0), 34.0f + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight }));
        timeline->mouseDrag(altEvent({ edgeX(17.4), 34.0f + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight }));
        timeline->mouseUp(altEvent({ edgeX(17.4), 34.0f + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight }));
        require(std::abs(session.parts().front().length - 17.4) < 1e-6,
                "Alt bypasses the arrangement beat snap");
        require(session.undo() && std::abs(session.parts().front().length - 16) < 1e-9,
                "Undo after an unsnapped arrangement resize");

        // Add a note in the extension, then try to trim over it: the model must stay intact.
        timeline->mouseDown(event(*timeline, { edgeX(16.0), 34.0f + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight }));
        timeline->mouseDrag(event(*timeline, { edgeX(18.4), 34.0f + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight }));
        timeline->mouseUp(event(*timeline, { edgeX(18.4), 34.0f + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight }));
        require(std::abs(session.parts().front().length - 18) < 1e-9, "Grow for the trim guard");
        std::vector<juce::ValueTree> tail;
        require(session.addNotes({ { 16.0, 1.0, 67, 80 } }, tail).wasOk()
                && session.notes().size() == 2, "Tail note fixture");
        arrangement.refresh();
        const auto tailBefore = session.notes().back().value;
        error.clear();
        timeline->mouseDown(event(*timeline, { edgeX(18.0), 34.0f + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight }));
        timeline->mouseDrag(event(*timeline, { edgeX(16.1), 34.0f + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight }));
        timeline->mouseUp(event(*timeline, { edgeX(16.1), 34.0f + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight }));
        require(std::abs(session.parts().front().length - 18) < 1e-9
                && session.notes().back().value == tailBefore && error.containsIgnoreCase("note"),
                "A trim that would cut a note is blocked with a status message");
    }
    static void checkPaintPreview(const juce::File& directory)
    {
        ProjectSession session(directory.getChildFile("PaintPreview"));
        require(session.addPart(0, 0).wasOk(), "Paint preview part");
        PianoRoll roll(session);
        roll.setSize(900, 520);
        roll.refresh();
        juce::Viewport* viewport = nullptr;
        for (auto* child : roll.getChildren())
            if (auto* v = dynamic_cast<juce::Viewport*>(child)) viewport = v;
        require(viewport != nullptr, "Paint preview viewport");
        auto* canvas = viewport->getViewedComponent();
        const float row = static_cast<float>((127 - 72) * 18 + 6);
        const auto sample = [&roll, canvas](int x, int y)
        {
            const auto area = roll.getLocalArea(canvas, juce::Rectangle<int>(x, y, 1, 1));
            return roll.createComponentSnapshot(area).getPixelAt(0, 0);
        };
        roll.setGrid({ grid::Mode::fixed, 16 });
        roll.setNoteLength(0.25);
        roll.setTool(PianoRoll::Tool::paint);
        const auto beforeFirst = sample(90, juce::roundToInt(row) + 2);
        const auto beforeLast = sample(136, juce::roundToInt(row) + 2);
        canvas->mouseDown(event(*canvas, { 92.0f, row }));
        canvas->mouseDrag(event(*canvas, { 136.0f, row }));
        require(session.notes().empty(), "Paint commits the stroke only when the pointer is released");
        require(sample(90, juce::roundToInt(row) + 2) != beforeFirst
                && sample(136, juce::roundToInt(row) + 2) != beforeLast,
                "Paint paints every crossed cell while the pointer is still down");
        canvas->mouseUp(event(*canvas, { 136.0f, row }));
        require(!session.notes().empty(), "Paint commits the stroke on release");
    }
    static void checkToolCursors(const juce::File& directory, const juce::File& renders)
    {
        using style::Icon;
        require(style::toolCursor(Icon::select) == juce::MouseCursor::NormalCursor,
                "Select keeps the platform arrow");
        for (const auto icon : { Icon::draw, Icon::paint, Icon::erase, Icon::range })
        {
            const auto cursor = style::toolCursor(icon);
            require(cursor != juce::MouseCursor::NormalCursor,
                    "A drawing tool replaces the arrow with its own glyph");
            require(cursor == style::toolCursor(icon), "Cursor glyphs are cached and compare equal");
            require(cursor != style::toolCursor(icon == Icon::draw ? Icon::paint : Icon::draw),
                    "Each tool has its own pointer");
        }
        ProjectSession session(directory.getChildFile("ToolCursors"));
        require(session.addPart(0, 0).wasOk(), "Cursor part fixture");
        std::vector<juce::ValueTree> notes;
        require(session.addNotes({{2, 2, 64, 90}}, notes).wasOk(), "Cursor note fixture");
        PianoRoll roll(session);
        roll.setSize(900, 520);
        roll.refresh();
        juce::Viewport* viewport = nullptr;
        for (auto* child : roll.getChildren())
            if (auto* v = dynamic_cast<juce::Viewport*>(child)) viewport = v;
        require(viewport != nullptr, "Cursor roll viewport");
        auto* canvas = viewport->getViewedComponent();
        const float row = static_cast<float>((127 - 64) * 18 + 6);
        roll.setTool(PianoRoll::Tool::draw);
        require(canvas->getMouseCursor() == style::toolCursor(Icon::draw), "Piano roll shows the pencil");
        roll.setTool(PianoRoll::Tool::paint);
        require(canvas->getMouseCursor() == style::toolCursor(Icon::paint), "Piano roll shows the brush");
        roll.setTool(PianoRoll::Tool::erase);
        canvas->mouseMove(event(*canvas, { 2.0f * 88.0f + 5.0f, row }));
        require(canvas->getMouseCursor() == style::toolCursor(Icon::erase),
                "Erase keeps its glyph over a note instead of promising a resize");
        roll.setTool(PianoRoll::Tool::select);
        canvas->mouseMove(event(*canvas, { 2.0f * 88.0f + 20.0f, row }));
        require(canvas->getMouseCursor() == juce::MouseCursor::NormalCursor,
                "Select is the arrow over the note body");
        canvas->mouseMove(event(*canvas, { 4.0f * 88.0f - 3.0f, row }));
        require(canvas->getMouseCursor() == juce::MouseCursor::LeftRightResizeCursor,
                "Select keeps the resize cursor on the note edge");

        Arrangement arrangement(session);
        arrangement.setSize(1000, 320);
        arrangement.refresh();
        juce::Viewport* arrangementViewport = nullptr;
        for (auto* child : arrangement.getChildren())
            if (auto* v = dynamic_cast<juce::Viewport*>(child)) arrangementViewport = v;
        require(arrangementViewport != nullptr, "Cursor arrangement viewport");
        auto* timeline = arrangementViewport->getViewedComponent();
        const float lane = 34.0f + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight; // ruler + D42 tempo row + inset
        arrangement.setTool(Arrangement::Tool::paint);
        require(timeline->getMouseCursor() == style::toolCursor(Icon::paint),
                "Arrangement shows the brush as soon as Paint is armed");
        timeline->mouseMove(event(*timeline, { 600.0f, lane }));
        require(timeline->getMouseCursor() == style::toolCursor(Icon::paint),
                "Arrangement keeps the brush over the timeline");
        timeline->mouseMove(event(*timeline, { 600.0f, 10.0f }));
        require(timeline->getMouseCursor() == style::toolCursor(Icon::range), // D113: away from the playhead the ruler selects time
                "The ruler shows the Range pointer while a tool is armed");
        timeline->mouseMove(event(*timeline, { 600.0f, 24.0f + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight + static_cast<float>(trackHeight::normal) }));
        require(timeline->getMouseCursor() == juce::MouseCursor::UpDownResizeCursor,
                "A track edge still shows the resize cursor while a tool is armed");
        arrangement.setTool(Arrangement::Tool::erase);
        require(timeline->getMouseCursor() == style::toolCursor(Icon::erase), "Arrangement shows the eraser");
        arrangement.setTool(Arrangement::Tool::select);
        require(timeline->getMouseCursor() == juce::MouseCursor::NormalCursor,
                "Arrangement returns to the arrow for Select");

        // Artwork check: 26-pixel cursor images with a transparent background and a solid glyph.
        const std::array<style::Icon, 4> icons { style::Icon::draw, style::Icon::paint, style::Icon::erase, style::Icon::range };
        for (const auto icon : icons)
        {
            const auto art = style::toolCursorImage(icon);
            require(art.getWidth() == 26 && art.getHeight() == 26, "Tool cursor artwork keeps its 26-pixel box");
            require(art.getPixelAt(1, 1).getAlpha() == 0, "Tool cursor artwork has a transparent background");
            int solid = 0;
            for (int y = 0; y < art.getHeight(); ++y) for (int x = 0; x < art.getWidth(); ++x)
                if (art.getPixelAt(x, y).getAlpha() > 200) ++solid;
            require(solid > 40, "Tool cursor artwork paints a readable glyph");
        }
        if (renders != juce::File())
        {
            require(renders.createDirectory().wasOk(), "Create cursor render directory");
            const auto scale = 4, size = 26 * scale;
            juce::Image sheet(juce::Image::ARGB, size * static_cast<int>(icons.size()), size * 2, true);
            {
                juce::Graphics g(sheet);
                g.fillAll(style::colours::canvas);
                for (size_t i = 0; i < icons.size(); ++i)
                {
                    const auto art = style::toolCursorImage(icons[i]);
                    const juce::Rectangle<float> box((float) (static_cast<int>(i) * size), 0, (float) size, (float) size);
                    g.drawImage(art, box);
                    // Second row: the same artwork over a mid-light track colour, where the halo must
                    // carry the glyph without a background box.
                    g.setColour(style::colours::tracks[3]);
                    g.fillRect(box.translated(0.0f, (float) size));
                    g.drawImage(art, box.translated(0.0f, (float) size));
                }
            }
            juce::MemoryOutputStream stream;
            require(juce::PNGImageFormat().writeImageToStream(sheet, stream)
                && renders.getChildFile("tool-cursors.png").replaceWithData(stream.getData(), stream.getDataSize()),
                "Render the tool pointer artwork");
        }
    }
    static void checkMetronome(const juce::File& directory)
    {
        const auto root = directory.getChildFile("Metronome");
        {
            ProjectSession session(root);
            require(!session.metronomeEnabled(), "Metronome starts off");
            require(session.setMetronomeEnabled(true).wasOk() && session.metronomeEnabled(),
                    "Metronome command enables the click");
            require(!session.isModified() && !session.canUndo(),
                    "Metronome state is transport state, not musical history");
            require(session.save(root.getChildFile("Click.composer")).wasOk() && !session.isModified(),
                    "Save a document with the metronome running");
            require(session.newComposition().wasOk() && !session.metronomeEnabled(),
                    "A new composition starts with the metronome off");
            require(session.open(root.getChildFile("Click.composer")).wasOk() && !session.metronomeEnabled()
                    && !session.isModified(), "A reopened document starts with the metronome off and stays clean");
            // The level is an application setting on the engine's own click gain (0.2..1.0).
            require(session.metronomeDefaultDb == ProjectSession::metronomeDefaultDb
                    && AudioSettingsPanel::metronomeDefaultDb == ProjectSession::metronomeDefaultDb,
                    "The click level's default is -6 dB in the session and in its control");
            require(std::abs(session.metronomeVolumeDb() - ProjectSession::metronomeDefaultDb) < 0.01,
                    "Click level starts at the -6 dB default");
            require(session.setMetronomeVolumeDb(-6).wasOk()
                    && std::abs(session.metronomeVolumeDb() + 6.0) < 0.01, "Click level is settable in dB");
            require(!session.isModified() && !session.canUndo(), "Click level never dirties the document");
            require(session.setMetronomeVolumeDb(-100).wasOk()
                    && std::abs(session.metronomeVolumeDb() - 20.0 * std::log10(0.2)) < 0.01,
                    "Click level clamps to the quietest gain Tracktion renders");
            require(session.setMetronomeVolumeDb(12).wasOk() && std::abs(session.metronomeVolumeDb()) < 0.01,
                    "Click level clamps to unity");
            require(session.setMetronomeVolumeDb(std::numeric_limits<double>::quiet_NaN()).failed()
                    && std::abs(session.metronomeVolumeDb()) < 0.01, "Reject a non-finite click level");
            require(session.setMetronomeVolumeDb(-3).wasOk(), "Set a level to persist");
        }
        // A new session reads the level back from the application settings file.
        ProjectSession reopened(root);
        require(std::abs(reopened.metronomeVolumeDb() + 3.0) < 0.01 && !reopened.metronomeEnabled(),
                "Click level survives the session as an application setting");
        require(reopened.open(root.getChildFile("Click.composer")).wasOk()
                && std::abs(reopened.metronomeVolumeDb() + 3.0) < 0.01,
                "Reopening a document reapplies the application click level");
        std::cout << "D30 metronome state and level PASS\n";
    }
    // D138: the notice in the real status row, in every theme, without network access.
    static void checkUpdateBadge(MainComponent& main, const juce::File& renders)
    {
        auto& badge = main.updateBadge;
        const auto overview = main.projectOverview.getBounds();
        require(!badge.isVisible(), "D138: no notice before a newer release is known");
        releaseUpdate::CheckOutcome found;
        found.status = releaseUpdate::CheckStatus::updateAvailable;
        found.currentVersion = "0.1.0";
        found.release = releaseUpdate::ReleaseInfo { "0.2.0", "v0.2.0", releaseUpdate::releasesPageUrl };
        const auto theme = style::currentTheme();
        for (const auto next : { style::Theme::dark, style::Theme::light, style::Theme::grey })
        {
            style::setTheme(next);
            main.updateService->applyOutcome(found, true);
            const auto right = main.mcpIndicator.isVisible() ? main.mcpIndicator.getX() : main.assistantButton.getX();
            require(badge.isVisible() && badge.getWidth() == badge.preferredWidth() && badge.getHeight() == ReleaseUpdateBadge::height
                    && main.projectOverview.getRight() < badge.getX() && badge.getRight() <= right
                    && main.projectOverview.getWidth() > 0 && main.getLocalBounds().contains(badge.getBounds()),
                    "D138: the notice sits between the overview and the assistant without overlapping them");
            auto& light = badge.attentionLight();
            require(light.running(), "D147: the light runs while the notice shows");
            style::motion::setEnabled(true);
            light.updateAt(1000.0);
            light.updateAt(1800.0);
            style::motion::setEnabled(false);
            if (renders != juce::File())
            {
                const auto file = renders.getChildFile("update-badge-" + juce::String(static_cast<int>(next)) + ".png");
                file.deleteFile();
                juce::FileOutputStream stream(file);
                require(stream.openedOk() && juce::PNGImageFormat().writeImageToStream(
                            main.createComponentSnapshot(main.getLocalBounds().removeFromBottom(40), true, 2.0f), stream), "D138: the notice renders");
            }
            badge.onDismiss();
            require(!light.running() && !badge.isVisible() && main.projectOverview.getBounds() == overview, "D138: dismissing gives the space back to the overview");
        }
        style::setTheme(theme);
    }
    static void checkChrome(const juce::File& directory, const juce::File& renders)
    {
        MainComponent main(directory.getChildFile("Chrome"));
        main.setSize(1240, 864);
        const auto file = items(main.menuModel->getMenuForIndex(0, "File"));
        const auto edit = items(main.menuModel->getMenuForIndex(1, "Edit"));
        require(main.menuModel->getMenuBarNames() == juce::StringArray { "File", "Edit", "Tracks", "View", "Window" },
                "Menu bar exposes File, Edit, Tracks, View and Window (D48, F05, D93)");
        const auto window = items(main.menuModel->getMenuForIndex(4, "Window"));
        const auto tracks = items(main.menuModel->getMenuForIndex(2, "Tracks"));
        const std::vector<int> trackIDs { command::addTrack, command::addAudioTrack, command::addFxTrack, command::addBusTrack,
                                          command::addMultipleTracks, command::routeSelectionToNewBus,
                                          command::sendSelectionToNewFx, command::newFromTrackPreset, command::saveTrackPreset };
        require(tracks.size() == trackIDs.size(), "D93, D94, D100: Tracks menu holds the seven creation commands, New from Track Preset (D110) and Save track as preset");
        require(tracks[0].second.text == "New MIDI Track" && tracks[1].second.text == "New Audio Track",
                "D100: New MIDI Track and New Audio Track replace New Audio/MIDI Track");
        for (size_t i = 0; i < trackIDs.size(); ++i)
            require(tracks[i].first == trackIDs[i] && !tracks[i].second.text.containsIgnoreCase("hybrid")
                    && tracks[i].second.shortcutKeyDescription == main.commands.shortcut(trackIDs[i]),
                    "D93: Tracks menu rows are registry commands with live keys and no 'hybrid' label");
        require(window.size() == 4 && window[0].first == command::minimiseWindow && window[1].first == command::zoomWindow
                && window[2].first == command::showAbout && window[3].first == command::showLicenses
                && !main.commands.search("Minimise window").empty() && !main.commands.search("Zoom window").empty()
                && !main.commands.search("About Clef").empty() && !main.commands.search("Licenses").empty(),
                "F05, D125: Window holds Minimise, Zoom, About Clef and Licenses, all searchable registry commands");
        const auto app = items(main.appMenu());
        require(app.size() == 2 && app[0].first == command::checkForUpdates && app[1].first == command::settings
                && app[0].second.commandManager == &main.commands.manager
                && app[1].second.commandManager == &main.commands.manager
                && !main.commands.search("Check for Updates").empty(),
                "F05, D138: the Clef app menu holds Check for Updates and Settings, bound to the registry");
        // F05: the command manager invokes every row, so the macOS bar shows each live key equivalent.
        for (int index = 0; index < 5; ++index)
        {
            auto menu = main.menuModel->getMenuForIndex(index, {});
            for (juce::PopupMenu::MenuItemIterator it(menu, true); it.next();)
                if (it.getItem().itemID > 0)
                    require(it.getItem().commandManager == &main.commands.manager
                            && main.commands.find(it.getItem().itemID) != nullptr,
                            "F05: every menu row is a registry command bound to the command manager");
                else if (it.getItem().itemID < 0)
                    require(it.getItem().action != nullptr, "D98: an Open Recent file row opens its file");
        }
        checkUpdateBadge(main, renders);
        const std::vector<int> fileIDs { command::newDocument,
                                         0, // D110: the New from Template submenu
                                         command::newFromDefaultTemplate, command::openDocument,
                                         0, // D98: the Open Recent submenu
                                         command::save, command::saveAs, command::saveAsTemplate, command::editTemplate, command::closeDocument, // D99, D110
                                         command::importAudio, command::relinkMissingAudio, // D05
                                         command::renderDialog, command::renderAgain, command::cancelRender, // D80
                                         command::importMidi, command::importMidiIntoProject, command::exportMidi, command::exportMusicXml, // D117
                                         command::scoreLayout, command::scoreExportPdf, command::scorePrint, // D120
                                         command::importFromSession, // D148
                                         command::importDawProject, command::exportDawProject, // D85
                                         0 }; // D75: the Project Stretch Mode submenu
        // D31 adds the chase setting to the Edit menu; it stays a registry entry with a live tick.
        const std::vector<int> editIDs { command::undo, command::redo, command::cutSelection, command::rangeCutCloseGap, // D112
                                        command::copy, command::paste,
                                        command::duplicate, command::deleteSelection, command::rangeDeleteCloseGap,
                                        command::splitAtPlayhead, command::glueParts, // D79
                                        command::arrangementRange, command::tabTargetNext,
                                        command::bounceInPlace, command::bounceAgain, // D82
                                        command::mergeMonoTracks, command::resampleSelected, // D127
                                        command::legato, // D47
                                        command::araEdit, command::araRender, command::araRemove, command::araFollowTrack, command::araOpenEditor, // D87, D123
                                        command::addMarkerTrack, command::addMarkerAtPlayhead, command::showMarkerList, // D45
                                        command::showChordTrack, command::addChordAtPlayhead, command::addScaleChangeAtPlayhead, // D06.1
                                        command::toggleChordLaneArm,
                                        command::writeChordsToTrack, command::stampChord, // D06.2
                                        command::showTransposeTrack, command::addTranspositionAtPlayhead, // D78
                                        command::transpositionUp, command::transpositionDown, command::resetTransposition,
                                        command::showArrangementTrack, command::addArrangementBlock, command::insertArrangementBlock, // D53
                                        command::toggleArrangementWeld, command::togglePlaylistPlayback, command::flattenPlaylist,
                                        0, // D90: the Locators submenu
                                        0, // D46: the Parts submenu
                                        0, // D63: the Articulations submenu
                                        command::chaseMidiState };
        require(file.size() == fileIDs.size() && edit.size() == editIDs.size(),
                "File and Edit project exactly the documented actions");
        for (size_t i = 0; i < file.size(); ++i)
        {
            if (fileIDs[i] == 0)
            {
                // D98's Open Recent after Open composition; D75's Project Stretch Mode closes the menu.
                // D110: New from Template follows New….
                const auto submenuName = i + 1 == file.size() ? juce::String("Project Stretch Mode")
                                       : i == 1 ? juce::String("New from Template") : juce::String("Open Recent");
                require(file[i].second.text == submenuName && file[i].second.subMenu != nullptr,
                        "D98: File holds the Open Recent submenu after Open composition (D75: and Project Stretch Mode last)");
                continue;
            }
            require(file[i].first == fileIDs[i] && file[i].second.text == main.commands.find(fileIDs[i])->name,
                    "File menu entry comes from the command registry");
            require(file[i].second.shortcutKeyDescription == main.commands.shortcut(fileIDs[i]),
                    "File menu shows the live shortcut");
            require(file[i].second.isEnabled == main.commands.enabled(fileIDs[i]),
                    "File menu availability mirrors the registry");
        }
        for (size_t i = 0; i < edit.size(); ++i)
        {
            if (editIDs[i] == 0 && edit[i].second.text == "Articulations")
            {
                const auto lanes = edit[i].second.subMenu ? items(*edit[i].second.subMenu) : decltype(edit) {};
                require(lanes.size() == 29 && lanes.front().first == command::articulationShow
                    && lanes[11].first == command::articulationMoveDown && lanes.back().first == command::articulationRandomColours,
                    "D63: Articulations menu keeps twelve lane actions, sixteen row-colour submenus and random row colours");
                for (int row = 0; row < 16; ++row)
                {
                    const auto& entry = lanes[(size_t) row + 12].second;
                    const auto colours = entry.subMenu ? items(*entry.subMenu) : decltype(edit) {};
                    require(colours.size() == 2 && colours[0].first == command::articulationColour1 + row
                        && colours[1].first == command::articulationResetColour1 + row,
                        "D63 colour: each row submenu projects choose and reset registry actions");
                    for (const auto& colour : colours)
                        require(colour.second.shortcutKeyDescription == main.commands.shortcut(colour.first)
                            && colour.second.isEnabled == main.commands.enabled(colour.first), "D63 colour: menu mirrors live bindings and availability");
                }
                continue;
            }
            if (editIDs[i] == 0 && edit[i].second.text == "Parts")
            {
                const auto parts = edit[i].second.subMenu ? items(*edit[i].second.subMenu) : decltype(edit) {};
                require(parts.size() == 8 && parts.front().first == command::selectAllPartsOfTrack
                            && parts.back().first == command::togglePartColumn && parts.back().second.isTicked,
                        "D46: Edit > Parts lists the eight part actions, the column ticked while it is not hidden");
                continue;
            }
            if (editIDs[i] == 0)
            {
                const auto locators = edit[i].second.subMenu ? items(*edit[i].second.subMenu) : decltype(edit) {};
                require(edit[i].second.text == "Locators" && locators.size() == 12 && locators.front().first == command::setLoopFromSelection
                            && locators.back().first == command::projectEndFollowsContent
                            && locators.back().second.shortcutKeyDescription == main.commands.shortcut(command::projectEndFollowsContent),
                        "D90: Edit > Locators lists the twelve locator actions from the registry");
                continue;
            }
            require(edit[i].first == editIDs[i] && edit[i].second.text == main.commands.find(editIDs[i])->name
                && edit[i].second.shortcutKeyDescription == main.commands.shortcut(editIDs[i]),
                "Edit menu entry comes from the command registry with its live shortcut");
        }
        require(!edit[0].second.isEnabled && !main.session.canUndo(), "Edit Undo is disabled while history is empty");
        require(edit.back().second.isTicked == main.session.midiChaseEnabled(),
                "D31 chase menu row shows the live setting");
        require(!edit[3].second.isEnabled && !main.session.canPastePart(), "Edit Paste is disabled without a clipboard");
        require(main.session.addTrack().wasOk() && main.session.undo(), "Prepare undo history");
        main.refresh();
        require(items(main.menuModel->getMenuForIndex(1, "Edit"))[1].second.isEnabled,
                "Edit Redo availability follows the registry after an edit");

        const auto settings = items(main.settingsMenu());
        require(settings.size() == 1 && settings[0].first == command::settings
            && settings[0].second.shortcutKeyDescription == main.commands.shortcut(command::settings),
            "D96: the settings menu holds only Settings..., with its live shortcut");
        {
            // D96: one window, categories and search; the legacy commands open their page.
            main.showSettings(MainComponent::settingsEditing);
            auto* panel = main.settingsWindow ? dynamic_cast<SettingsPanel*>(main.settingsWindow->getContentComponent()) : nullptr;
            require(panel != nullptr && panel->category() == MainComponent::settingsEditing && panel->page() != nullptr,
                    "D96: Settings opens on the requested category with its page");
            require(panel->visibleCategories() == juce::StringArray { "Audio", "MIDI", "Plugins", "Editing", "Automation", "Keyboard shortcuts", "Startup", "Appearance", "General", "Render", "Assistant", "Articulation Libraries", "Transcription" },
                    "D96: every category is listed without a query");
            for (const int id : { command::openArticulationLibraries, command::importArticulationLibrary, command::newArticulationLibrary, command::duplicateArticulationLibrary,
                                  command::deleteArticulationLibrary, command::showArticulationLibrariesFolder, command::saveArticulationLibrary, command::revertArticulationLibrary })
                require(main.commands.find(id) != nullptr && main.commands.find(id)->defaults.isEmpty(), "D127: every articulation library command is registered with no fixed key");
            for (const int id : { command::clearArticulationLibrary, command::updateArticulationLibrary })
                require(main.commands.find(id) != nullptr && main.commands.find(id)->defaults.isEmpty() && !main.commands.enabled(id),
                        "D128: None and Update are registered and need a selected Articulation Split");
            require(main.articulationLibrariesPage() == nullptr, "D127: no articulation page while another category shows");
            require(!main.commands.enabled(command::saveArticulationLibrary) && !main.commands.enabled(command::revertArticulationLibrary), "D127: Save and Revert need an open page with edits");
            panel->setSearch("follow playhead");
            require(panel->matches() == juce::StringArray { "General/Follow playhead" }, "D99: Follow playhead is found in General");
            panel->setSearch({});
            panel->setSearch("latency");
            require(panel->visibleCategories() == juce::StringArray { "Audio", "Plugins" } && !panel->page()->isVisible(),
                    "D96: the search narrows the categories and hides the page behind the results");
            {
                // Real-component snapshots for the D96 board comparison.
                const auto snap = [&](const juce::String& name)
                {
                    juce::MemoryOutputStream png;
                    juce::PNGImageFormat().writeImageToStream(panel->createComponentSnapshot(panel->getLocalBounds()), png);
                    juce::File("/tmp/" + name).replaceWithData(png.getData(), png.getDataSize());
                };
                snap("d96-settings-search.png");
                panel->setSearch("");
                panel->showCategory(MainComponent::settingsMidi);
                for (auto* child : panel->page()->getChildren())
                    if (auto* modes = dynamic_cast<style::SegmentedControl*>(child))
                        for (int i = 0; i < modes->size(); ++i)
                        {
                            auto& option = modes->segment(i);
                            require(option.getWidth() >= juce::GlyphArrangement::getStringWidthInt(style::font(), option.getButtonText()) + 4,
                                    "MIDI monitoring choices fit without truncation");
                        }
                snap("d96-settings-midi.png");
                panel->setSearch("latency");
            }
            panel->setSearch("click");
            require(panel->matches() == juce::StringArray { "Audio/Metronome click level", "Editing/Anti-click fades" }, "D96: keywords find a setting (D70: the anti-click fades too)");
            panel->setSearch("glide");
            panel->openMatch(0);
            require(panel->category() == MainComponent::settingsAutomation && panel->page()->isVisible(),
                    "D96: a result opens its category");
            require(main.commands.invoke(command::keybindings) && panel->category() == MainComponent::settingsKeys,
                    "D96: a legacy settings command opens its page in the same window");
            // UI16: Appearance category in Settings, live theme switching, command discovery/bindings,
            // preference persistence and fallback, without dirtying the project or changing track colours.
            {
                const bool wasClean = !main.session.isModified();
                const auto track = main.session.selectedTrackIdentity();
                const auto trackColourBefore = main.session.trackColour(track);
                panel->setSearch("theme");
                require(panel->matches() == juce::StringArray { "Appearance/Theme" },
                        "UI16: Settings search finds Appearance/Theme");
                panel->openMatch(0);
                require(panel->category() == MainComponent::settingsAppearance && panel->page() != nullptr,
                        "UI16: Appearance page opens in Settings");
                require(main.commands.find(command::themeComposerDark) != nullptr
                        && main.commands.find(command::themeComposerLight) != nullptr
                        && main.commands.find(command::themeComposerGrey) != nullptr,
                        "UI16: all three theme choices are registered commands");
                const auto foundLight = main.commands.search("Composer Light");
                require(std::find(foundLight.begin(), foundLight.end(), command::themeComposerLight) != foundLight.end(),
                        "UI16: Commands search discovers theme commands");
                // Assign a user shortcut to Composer Grey and invoke it live while Settings is open.
                const juce::KeyPress greyKey('g', juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier | juce::ModifierKeys::shiftModifier, 0);
                main.commands.manager.getKeyMappings()->addKeyPress(command::themeComposerGrey, greyKey);
                require(main.commands.shortcut(command::themeComposerGrey).isNotEmpty(),
                        "UI16: theme commands support user-assignable shortcuts");
                require(main.commands.invoke(command::themeComposerLight)
                        && style::currentTheme() == style::Theme::light
                        && palette::background == style::paletteFor(style::Theme::light).background
                        && main.look.findColour(juce::ResizableWindow::backgroundColourId) == palette::background
                        && main.settingsWindow->getBackgroundColour() == palette::background,
                        "UI16: switching to Composer Light updates open main and Settings windows immediately");
                require(main.commands.dispatch(greyKey)
                        && style::currentTheme() == style::Theme::grey
                        && palette::background == style::paletteFor(style::Theme::grey).background
                        && main.settingsWindow->getBackgroundColour() == palette::background,
                        "UI16: user-assigned shortcut switches to Composer Grey live");
                require(loadAppearanceTheme(main.session.applicationSettings()) == style::Theme::grey,
                        "UI16: theme choice is saved as an application preference");
                require(main.session.isModified() == !wasClean
                        && main.session.trackColour(track) == trackColourBefore,
                        "UI16: changing theme does not dirty the project or alter track colours");
                // Fallback on unknown stored value.
                main.session.applicationSettings().setValue(appearanceThemeSettingKey, "nonexistent-theme");
                require(loadAppearanceTheme(main.session.applicationSettings()) == style::Theme::dark,
                        "UI16: unknown preference value falls back to Composer Dark");
                // Persistence across relaunch: store Light, construct a fresh EngineHost on the same settings dir.
                require(saveAppearanceTheme(main.session.applicationSettings(), style::Theme::light).wasOk(),
                        "UI16: saving Light preference succeeds");
                style::setTheme(style::Theme::dark);
                {
                    EngineHost relaunched(directory.getChildFile("Chrome"));
                    require(style::currentTheme() == style::Theme::light,
                            "UI16: saved appearance theme is restored on launch");
                }
                main.commands.manager.getKeyMappings()->removeKeyPress(command::themeComposerGrey, 0);
                require(main.commands.invoke(command::themeComposerDark) && style::currentTheme() == style::Theme::dark,
                        "UI16: switching back to Composer Dark succeeds");
            }
            main.settingsWindow.reset();
        }
        // D93: the native menus own the settings; no glyph duplicates them in the chrome.
        require(std::none_of(main.getChildren().begin(), main.getChildren().end(),
                    [](auto* child) { return child->getTitle() == "Settings"; }),
                "No settings glyph in the top bar");

        // Transport glyphs use the kit icons and reflect transport state rather than text.
        require(main.playButton.getTitle() == "Play" && main.stopButton.getTitle() == "Stop"
            && main.recordButton.getTitle() == "Record" && main.rewindButton.getTitle() == "Back to start"
            && main.loopButton.getTitle() == "Loop", "Transport controls expose icon names, not text labels");
        require(!main.loopButton.getToggleState(), "Loop glyph starts off");
        // The play lamp is the accent green and the record lamp the readable red, so the running
        // transport is legible while the button itself is unavailable.
        require(main.playButton.getActiveColour() == composer::style::colours::accent
                && main.recordButton.getActiveColour() == composer::style::colours::danger
                && main.stopButton.getActiveColour() == composer::style::colours::accent
                && main.loopButton.getActiveColour() == composer::style::colours::solo,
                "Play is the green lamp, record the red lamp, loop the yellow one while on, and nothing else claims a colour");
        main.loopButton.onClick();
        require(main.session.isLooping() && main.loopButton.getToggleState(), "Loop glyph toggles the transport loop");
        main.loopButton.onClick();
        require(!main.session.isLooping() && !main.loopButton.getToggleState(), "Loop glyph toggles back off");
        // The metronome glyph sits directly beside loop and lights in the accent while the click runs.
        require(main.metronomeButton.getTitle() == "Metronome"
            && main.metronomeButton.getBounds().getX() == main.loopButton.getBounds().getRight() + 4,
            "Metronome glyph follows loop in the transport bar");
        require(!main.metronomeButton.getToggleState()
            && main.metronomeButton.getActiveColour() == composer::style::colours::accent,
            "Metronome glyph starts off and claims the accent lamp");
        main.metronomeButton.onClick();
        require(main.session.metronomeEnabled() && main.metronomeButton.getToggleState(),
            "Metronome glyph toggles the click");
        main.metronomeButton.onClick();
        require(!main.session.metronomeEnabled() && !main.metronomeButton.getToggleState(),
            "Metronome glyph toggles the click back off");
        // The level control resets to the default on a double-click and on an Option-click.
        {
            AudioSettingsPanel panel(nullptr);
            panel.setSize(660, 600);
            std::vector<double> reported;
            panel.onMetronomeLevel = [&reported](double db) { reported.push_back(db); };
            panel.setMetronomeLevel(-12.0);
            const juce::Point<float> point(200, 13);
            const auto event = [&](juce::ModifierKeys mods)
            {
                return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point, mods,
                    1.0f, 0, 0, 0, 0, &panel.metronome, &panel.metronome,
                    juce::Time::getCurrentTime(), point, juce::Time::getCurrentTime(), 1, false);
            };
            panel.metronome.mouseDoubleClick(event(juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
            require(std::abs(panel.metronomeLevel() - ProjectSession::metronomeDefaultDb) < 0.001,
                "Double-click returns the click level to -6 dB");
            panel.setMetronomeLevel(-12.0);
            panel.metronome.mouseDown(event(juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier
                | juce::ModifierKeys::altModifier)));
            require(std::abs(panel.metronomeLevel() - ProjectSession::metronomeDefaultDb) < 0.001,
                "Option-click returns the click level to -6 dB");
            require(!reported.empty()
                && std::abs(reported.back() - ProjectSession::metronomeDefaultDb) < 0.001,
                "Resetting the click level notifies the session");
        }
        require(main.playButton.getParentComponent() == &main && main.playButton.getBounds().getRight() <= main.getWidth(),
                "Transport belongs to the drawn bar, not to an editing surface");

        // The four roll tools are independent from the arrangement tools and driven by commands.
        // The context is set explicitly because a headless test has no real focus owner.
        main.setEditorOpen(true);
        {
            const juce::ScopedValueSetter<std::optional<MainComponent::CommandContext>> scope(
                main.commandContextOverride, MainComponent::CommandContext::notes);
            require(main.commands.invoke(command::notePaint) && main.roll.currentTool() == PianoRoll::Tool::paint,
                    "Piano-roll Paint tool runs through the command registry");
            require(main.rollPaintButton.getToggleState() && !main.rollSelectButton.getToggleState(),
                    "Only the active roll tool takes the toggle state");
            require(main.arrangement.currentTool() == Arrangement::Tool::select,
                    "Piano-roll tools never change the arrangement tool");
            require(main.commands.search("Erase notes under the pointer").size() == 1
                && main.commands.search("Paint consecutive MIDI parts").size() == 1,
                "New tools are discoverable in command search");
        }
        {
            const juce::ScopedValueSetter<std::optional<MainComponent::CommandContext>> scope(
                main.commandContextOverride, MainComponent::CommandContext::parts);
            require(main.commands.invoke(command::arrangementErase)
                && main.arrangement.currentTool() == Arrangement::Tool::erase
                && main.roll.currentTool() == PianoRoll::Tool::paint,
                "Arrangement tools never change the piano-roll tool");
        }
        main.arrangement.setTool(Arrangement::Tool::select);
        // Each surface answers its own tool keys only: the piano roll has focus here.
        require(!main.dispatchCommandKey(juce::KeyPress('P'), MainComponent::CommandContext::notes)
            && main.arrangement.currentTool() == Arrangement::Tool::select,
            "Arrangement tool keys stay inactive while the piano roll has focus");
        require(main.dispatchCommandKey(juce::KeyPress('3'), MainComponent::CommandContext::notes)
            && main.roll.currentTool() == PianoRoll::Tool::paint,
            "Piano-roll tool keys work from the roll context");
        require(!main.dispatchCommandKey(juce::KeyPress('3'), MainComponent::CommandContext::tracks)
            && main.roll.currentTool() == PianoRoll::Tool::paint,
            "Piano-roll tool keys stay inactive from the arrangement context");
        require(main.dispatchCommandKey(juce::KeyPress('E'), MainComponent::CommandContext::parts)
            && main.arrangement.currentTool() == Arrangement::Tool::erase,
            "Arrangement tool keys work from the arrangement context");
        main.arrangement.setTool(Arrangement::Tool::select);
        // D32: Snap seeds the proposal and the named length readout follows it when it can.
        main.roll.setGrid({ grid::Mode::fixed, 8 });
        require(main.lengthBox.getSelectedId() == 2,
                "Snap seeding updates the named length readout");
        main.roll.setNoteLength(2.0);
        require(main.lengthBox.getSelectedId() == 4,
                "Durata seeding keeps the readout in step");
        main.roll.setNoteLength(0.75);
        require(main.lengthBox.getSelectedId() == 4,
                "An unnamed dragged length leaves the readout on its last named value");
        main.roll.setNoteLength(1.0);
        require(main.commands.invoke(command::loopTransport) && main.session.isLooping(),
                "Loop is a registry command");
        require(main.commands.invoke(command::metronome) && main.session.metronomeEnabled()
                && main.metronomeButton.getToggleState()
                && !main.commands.search("Toggle metronome").empty(),
                "Metronome is a discoverable registry command");
        main.metronomeButton.onClick();

        // The drawn chrome keeps one row order; nothing overlaps at the supported widths.
       #if JUCE_MAC
        require(!main.menuBar.isVisible() && !main.subtitle.isVisible() && main.transportBounds.getY() == style::metrics::workspacePadding,
                "F05: on macOS no drawn menu row; the transport bar is the first chrome row");
       #else
        auto* menuBar = findMenuBar(main);
        require(menuBar != nullptr, "Menu bar component exists");
        require(menuBar->getBottom() <= main.transportBounds.getY(),
                "Menu bar sits above the transport bar");
       #endif
        require(main.transportBounds.getHeight() == style::metrics::transportHeight,
                "Transport bar keeps the designed height");
        require(main.inspectorViewport.getX() == main.transportBounds.getX()
                && main.inspectorViewport.getY() - main.transportBounds.getBottom() == style::metrics::workspacePadding
                && main.arrangement.getX() - main.inspectorViewport.getRight() == style::metrics::workspacePadding,
                "UI15: the transport, inspector and track column share the workspace spacing");
        const auto gapImage = main.createComponentSnapshot({ main.inspectorViewport.getX(), main.transportBounds.getBottom(),
                                                              main.inspectorViewport.getWidth(), 12 });
        for (int y = 0; y < 12; ++y)
            for (int x = 0; x < gapImage.getWidth(); ++x)
                require(gapImage.getPixelAt(x, y) == style::colours::background, "UI17: clear 12 px below transport");
        require(main.playButton.getBounds().getCentreY() == main.transportBounds.getCentreY(),
                "Transport glyphs are vertically centred in the drawn bar");
       #if ! JUCE_MAC
        require(menuBar->getBounds().getRight() <= main.subtitle.getX()
            && main.subtitle.getRight() <= main.commandsButton.getX()
            && main.commandsButton.getRight() <= main.getWidth(),
            "Menu row keeps title and search from overlapping");
       #endif
        main.setSize(1920, 864);
        const int preferredColumn = main.arrangement.trackColumnWidth();
        require(preferredColumn == 380, "Default track header column width is 380 px");
        for (const int width : { 1024, 1040, 1152, 1180, 1240, 1280, 1366, 1440, 1536, 1920, 2560 })
        {
            main.setSize(width, 864);
            require(main.commandsButton.getRight() <= width && main.transportBounds.getRight() <= width
                && main.transportBounds.getX() >= style::metrics::workspacePadding,
                "Chrome stays inside the window at every supported width");
           #if JUCE_MAC
            require(main.secondaryPosition.getRight() <= main.commandsButton.getX()
                && main.commandsButton.getRight() <= main.monitorFxButton.getX()
                && main.transportBounds.contains(main.commandsButton.getBounds()),
                "F05: the Commands search glyph sits just before MONITOR FX without overlap");
           #endif
            require(main.roll.getWidth() - main.roll.keybedRight() - ZoomScrollBars::thickness >= style::metrics::minimumHeaderWidth,
                    "UI15: the editor leaves room to scroll past the drawer and keybed");
            if (width >= 1440)
                require(main.arrangement.trackColumnWidth() == preferredColumn, "UI15: widening restores the track column");
            const bool below = main.sequencerButton.getY() > main.transportBounds.getBottom();
            require(main.positionField.getRight() + 6 <= (below ? main.commandsButton.getX() : main.sequencerButton.getX())
                    && main.sequencerButton.getRight() < main.editorButton.getX()
                    && main.editorButton.getRight() < main.racksButton.getX()
                    && main.racksButton.getRight() < main.mixerButton.getX()
                    && main.inspectorButton.getRight() < main.infoButton.getX()
                    && main.mixerButton.getRight() < (below ? main.projectOverview.getX() : main.commandsButton.getX())
                    && main.projectOverview.getRight() < main.visibilityButton.getX()
                    && main.visibilityButton.getRight() < main.assistantButton.getX()
                    && main.assistantButton.getRight() < main.browserButton.getX(),
                    "UI15: the counter, view switch, overview and drawers never overlap");
            require((width != 1024 || below) && (width != 1240 || (!below && main.editorButton.getWidth() == style::metrics::toolTarget))
                    && (width != 1920 || (!below && main.editorButton.getWidth() > style::metrics::toolTarget)),
                    "UI15: navigation moves from status icons to transport icons to labels");
            for (auto* b : { &main.sequencerButton, &main.editorButton, &main.racksButton, &main.mixerButton, &main.assistantButton, &main.browserButton })
                require(b->getTitle().isNotEmpty() && b->getTooltip().isNotEmpty(), "UI15: compact navigation keeps its title and hint");
            // D99: the count-in chip follows the metronome and keeps clear of READ.
            require(main.countInButton.getX() > main.metronomeButton.getRight()
                    && main.countInButton.getRight() < main.automationReadButton.getX(), "D99: count-in chip after the metronome");
            {
                juce::MemoryOutputStream png;
                juce::PNGImageFormat().writeImageToStream(main.createComponentSnapshot(main.transportBounds), png);
                juce::File("/tmp/d99-transport-" + juce::String(width) + ".png").replaceWithData(png.getData(), png.getDataSize());
            }
            // D65: Capture MIDI follows Record directly; the time counter yields only when it cannot fit.
            // D66: the record-mode chip follows Capture MIDI, before Punch, and the counters still fit at 1024 px.
            const int transportGap = width < 1040 ? 2 : 4;
            require(main.recordModeButton.getX() == main.captureButton.getRight() + transportGap && main.punchButton.getX() == main.recordModeButton.getRight() + 4
                && main.positionField.getRight() <= main.monitorFxButton.getX(), "D66 the REC chip sits between Capture MIDI and Punch");
            require(main.captureButton.getX() == main.recordButton.getRight() + transportGap
                && main.captureButton.getTitle() == "Capture MIDI" && main.captureButton.getActiveColour() == composer::style::colours::accent,
                "D65 the capture glyph sits between Record and Punch and lights in the accent");
            // D121: the view switch sits after the counters, so the time counter yields to it.
            require((width == 1024 ? !main.secondaryPosition.isVisible() : width == 1920 ? main.secondaryPosition.isVisible() : true) && main.positionField.isVisible()
                && (!main.secondaryPosition.isVisible() || main.secondaryPosition.getRight() <= main.sequencerButton.getX()),
                "D65 the time counter hides at the 1024 px minimum and returns when it fits");
           #if JUCE_MAC
            require(main.positionField.getRight() <= main.commandsButton.getX(), "UI11 the bars counter clears the search glyph");
            // D121: the view switch takes room at the right, so the thresholds move; the rule stays.
            const auto shownWidth = main.formatDisplay.isVisible() ? main.formatDisplay.getWidth() : 0;
            require((width == 1024 ? shownWidth == 0 : width == 1920 ? shownWidth == style::FormatDisplay::wideWidth : true)
                    && (shownWidth == 0 || ((shownWidth == style::FormatDisplay::wideWidth || shownWidth == style::FormatDisplay::compactWidth)
                        && main.formatDisplay.getX() > main.positionField.getRight()
                        && main.formatDisplay.getRight() <= main.sequencerButton.getX())),
                    "UI11 the device format is wide, compact or hidden as the row allows");
           #endif
        }
        main.setSize(1240, 864);
        if (renders != juce::File())
        {
            require(renders.createDirectory().wasOk(), "Create chrome render directory");
            main.setEditorOpen(false);
            main.setSize(1920, 960);
            for (const auto theme : { style::Theme::light, style::Theme::grey, style::Theme::dark })
            {
                style::setTheme(theme);
                const auto name = style::themeKey(theme);
                juce::MemoryOutputStream out;
                require(juce::PNGImageFormat().writeImageToStream(main.createComponentSnapshot(main.getLocalBounds()), out)
                        && renders.getChildFile(juce::String("ui17-") + name + ".png").replaceWithData(out.getData(), out.getDataSize()),
                        "UI17: render the real workspace in each theme");
            }
            main.setEditorOpen(true);
            for (const int width : { 1024, 1240, 1440, 1920 })
            {
                main.setSize(width, 864);
                auto image = main.createComponentSnapshot(main.getLocalBounds());
                juce::MemoryOutputStream stream;
                require(juce::PNGImageFormat().writeImageToStream(image, stream)
                    && renders.getChildFile("chrome-" + juce::String(width) + ".png")
                        .replaceWithData(stream.getData(), stream.getDataSize()),
                    "Render the drawn chrome at every supported width");
            }
            main.setSize(1240, 864);
            {
                // D65: the ready glyph, forced here because no MIDI is buffered in this harness.
                main.captureButton.setEnabled(true);
                main.captureButton.setToggleState(true, juce::dontSendNotification);
                auto image = main.createComponentSnapshot(main.transportBounds);
                juce::MemoryOutputStream stream;
                require(juce::PNGImageFormat().writeImageToStream(image, stream)
                    && renders.getChildFile("chrome-transport-capture-ready.png").replaceWithData(stream.getData(), stream.getDataSize()),
                    "D65 render the ready capture glyph");
                main.updateCaptureButton();
            }
        }
    }
    // UI11: the kit's dialog replaces every stock JUCE box. It covers its window, answers with the button's number,
    // runs the primary on Return and cancels on Escape, and a second box over the same window is refused.
    static void checkDialog(const juce::File& directory, const juce::File& renders)
    {
        MainComponent main(directory.getChildFile("DialogBox"));
        main.setSize(1240, 864);
        const auto save = [&](const juce::String& name)
        {
            if (renders == juce::File()) return;
            require(renders.createDirectory().wasOk(), "Create dialog render directory");
            juce::MemoryOutputStream stream;
            require(juce::PNGImageFormat().writeImageToStream(main.createComponentSnapshot(main.getLocalBounds()), stream)
                && renders.getChildFile(name).replaceWithData(stream.getData(), stream.getDataSize()), "Render the dialog");
        };
        const auto utf8 = [](const char* text) { return juce::String::fromUTF8(text); };
        using Dialog = style::Dialog;
        int answered = -1;
        auto three = Dialog::showScopedAsync(Dialog::Options().withTitle(utf8("Save changes to \xe2\x80\x9c" "Adagio" "\xe2\x80\x9d?"))
            .withMessage(utf8("If you don\xe2\x80\x99t save, the changes since the last save are lost.")).withAssociatedComponent(&main)
            .withButton("Save", 1).withButton(utf8("Don\xe2\x80\x99t save"), 2, true).withButton("Cancel", 0),
            [&](const Dialog::Answer& answer) { answered = answer.result; });
        auto* box = Dialog::frontmost();
        require(box != nullptr && box->getParentComponent() == &main && box->getBounds() == main.getLocalBounds() && static_cast<bool>(three),
                "UI11 the dialog covers its window");
        require(box->box().getWidth() == Dialog::width && box->box().getCentre().getDistanceFrom(main.getLocalBounds().getCentre()) <= 1,
                "UI11 the box is 480 wide and centred");
        require(box->button(0)->getX() < box->button(2)->getX() && box->button(2)->getX() < box->button(1)->getX()
                && box->button(1)->getButtonText().endsWith(utf8(" \xe2\x86\xa9")) && !box->button(0)->getButtonText().endsWith(utf8("\xe2\x86\xa9"))
                && box->button(2)->findColour(juce::TextButton::textColourOffId) == style::colours::danger
                && box->button(1)->findColour(juce::TextButton::buttonColourId) == style::colours::peacock,
                "UI11 Cancel left, the others between, the primary rightmost with the return glyph, Don't save in danger");
        int refused = -1;
        auto second = Dialog::showScopedAsync(Dialog::Options().withTitle("Second").withAssociatedComponent(&main).withButton("Yes", 1).withButton("No", 0),
                                              [&](const Dialog::Answer& answer) { refused = answer.result; });
        require(refused == 0 && !second && Dialog::frontmost() == box, "UI11 a second box over the same window is answered as cancelled");
        save("dialog-save.png");
        require(box->keyPressed(juce::KeyPress(juce::KeyPress::returnKey)) && answered == 1 && !three && Dialog::frontmost() == nullptr
                && box->getParentComponent() == nullptr, "UI11 Return runs the primary button and closes the box");
        three.reset();

        auto cancelled = Dialog::showScopedAsync(Dialog::Options().withTitle("Escape").withAssociatedComponent(&main)
            .withButton("Replace", 1).withButton("Cancel", 0), [&](const Dialog::Answer& answer) { answered = answer.result; });
        require(Dialog::frontmost()->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)) && answered == 0 && !cancelled,
                "UI11 Escape runs the cancelling button");
        cancelled = Dialog::showScopedAsync(Dialog::Options().withTitle("Outside").withAssociatedComponent(&main)
            .withButton("Replace", 1).withButton("Cancel", 0), [&](const Dialog::Answer& answer) { answered = answer.result; });
        answered = -1;
        Dialog::frontmost()->mouseDown(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), { 4.0f, 4.0f }, {}, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                                         &main, Dialog::frontmost(), {}, { 4.0f, 4.0f }, {}, 1, false));
        require(answered == 0, "UI11 a click outside the box cancels it");

        auto destructive = Dialog::showScopedAsync(Dialog::Options().withTitle("Delete 3 tracks?").withAssociatedComponent(&main)
            .withMessage("Violas, Celli and Basses go with their parts. One Undo step brings them back.")
            .withButton("Delete", 1).withButton("Cancel", 0), nullptr);
        save("dialog-delete.png");
        require(Dialog::frontmost()->answer(1) && !Dialog::frontmost(), "UI11 answer() runs a button as a click does");

        juce::String typed;
        int picked = -1;
        auto prompt = Dialog::showScopedAsync(Dialog::Options().withTitle("Save view preset 1").withMessage("Name this view.")
            .withAssociatedComponent(&main).withTextField("name", "Name", "Strings only").withButton("Save", 1).withButton("Cancel", 0),
            [&](const Dialog::Answer& answer) { typed = answer.text("name"); answered = answer.result; });
        require(Dialog::frontmost()->editor("name") != nullptr && Dialog::frontmost()->editor("name")->getText() == "Strings only",
                "UI11 a text field starts with its text");
        save("dialog-prompt.png");
        Dialog::frontmost()->editor("name")->setText("Tutti", false);
        require(Dialog::frontmost()->keyPressed(juce::KeyPress(juce::KeyPress::returnKey)) && typed == "Tutti" && answered == 1,
                "UI11 the answer carries what the field holds");

        auto two = Dialog::showScopedAsync(Dialog::Options().withTitle("Timecode settings")
            .withMessage("Frame rate and the timecode at project start. Time and Samples always count from project zero.")
            .withAssociatedComponent(&main).withChoice("rate", "Frame rate", juce::StringArray { "24 fps", "25 fps", "30 fps" }, 1)
            .withTextField("start", "Start timecode (hh:mm:ss:ff)", "01:00:00:00").withButton("Apply", 1).withButton("Cancel", 0),
            [&](const Dialog::Answer& answer) { picked = answer.index("rate"); typed = answer.text("start"); });
        require(Dialog::frontmost()->choice("rate") != nullptr && Dialog::frontmost()->choice("rate")->getSelectedItemIndex() == 1,
                "UI11 a choice starts on its selection");
        save("dialog-two-inputs.png");
        require(Dialog::frontmost()->answer(1) && picked == 1 && typed == "01:00:00:00", "UI11 the answer carries a choice's index and the text");

        Dialog::notify(&main, "Session recovery", "The recovery copy could not be written. The project on disk is unchanged.");
        require(Dialog::frontmost() != nullptr && Dialog::frontmost()->button(1) != nullptr && Dialog::frontmost()->button(0) == nullptr,
                "UI11 a notice has one OK button");
        save("dialog-warning.png");
        require(Dialog::frontmost()->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)) && Dialog::frontmost() == nullptr,
                "UI11 Escape closes a notice");
        juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
        // The owner dropping its handle closes a box nobody answered, without calling back.
        int calls = 0;
        {
            auto dropped = Dialog::showScopedAsync(Dialog::Options().withTitle("Dropped").withAssociatedComponent(&main).withButton("OK", 1),
                                                   [&](const Dialog::Answer&) { ++calls; });
            require(Dialog::frontmost() != nullptr, "UI11 a box is open");
        }
        require(Dialog::frontmost() == nullptr && calls == 0 && main.getNumChildComponents() > 0, "UI11 dropping the handle closes the box without an answer");
    }

    // UI11: a note scrolled out of view leaves a 3-pixel tick in its track colour on that edge of the grid.
    static void checkHiddenNoteTicks(const juce::File& directory, const juce::File& renders)
    {
        ProjectSession session(directory.getChildFile("RollTicks"));
        require(session.addPart(0, 0).wasOk(), "Tick part");
        PianoRoll roll(session);
        roll.setSize(900, 520);
        roll.refresh();
        juce::Viewport* viewport = nullptr;
        for (auto* child : roll.getChildren())
            if (auto* v = dynamic_cast<juce::Viewport*>(child)) viewport = v;
        require(viewport != nullptr, "Tick viewport");
        auto* canvas = viewport->getViewedComponent();
        const float row = static_cast<float>((127 - 72) * 18 + 6);
        roll.setTool(PianoRoll::Tool::draw);
        canvas->mouseDown(event(*canvas, { 300.0f, row }));
        canvas->mouseUp(event(*canvas, { 300.0f, row }));
        require(session.notes().size() == 1, "Tick note");
        const auto colour = session.trackColour(session.selectedPart().getParent());
        const auto framed = [&](int x, int y)
        {
            viewport->setViewPosition(x, y);
            return roll.createComponentSnapshot(roll.getLocalBounds());
        };
        // How many pixels of the track colour lie on a line of the grid's edge.
        const auto count = [&](const juce::Image& image, juce::Rectangle<int> line)
        {
            int found = 0;
            for (int y = line.getY(); y < line.getBottom(); ++y)
                for (int x = line.getX(); x < line.getRight(); ++x) found += image.getPixelAt(x, y) == colour ? 1 : 0;
            return found;
        };
        const auto area = viewport->getBounds();
        const auto top = area.withHeight(3), bottom = area.withTop(area.getBottom() - 3), left = area.withWidth(3).withTrimmedBottom(0);
        // The note sits at pitch 72 (row 55): visible in the middle of the rows, below when scrolled to the top.
        auto image = framed(0, 55 * 18 - 100);
        require(count(image, top) == 0 && count(image, bottom) == 0 && count(image, left) == 0, "UI11 a visible note leaves no tick");
        image = framed(0, 0);
        require(count(image, bottom) > 20 && count(image, top) == 0, "UI11 a note below the view ticks the bottom edge");
        if (renders != juce::File())
        {
            juce::MemoryOutputStream stream;
            require(renders.createDirectory().wasOk() && juce::PNGImageFormat().writeImageToStream(image, stream)
                && renders.getChildFile("roll-ticks-bottom.png").replaceWithData(stream.getData(), stream.getDataSize()), "Render the bottom tick");
        }
        image = framed(0, 127 * 18);
        require(count(image, top) > 20 && count(image, bottom) == 0, "UI11 a note above the view ticks the top edge");
        if (renders != juce::File())
        {
            juce::MemoryOutputStream stream;
            require(juce::PNGImageFormat().writeImageToStream(image, stream)
                && renders.getChildFile("roll-ticks-top.png").replaceWithData(stream.getData(), stream.getDataSize()), "Render the top tick");
        }
        roll.zoom(8.0);
        viewport->setViewPosition(0, 55 * 18 - 100);
        const auto before = count(roll.createComponentSnapshot(roll.getLocalBounds()), left);
        image = framed(viewport->getMaximumVisibleWidth() * 6, 55 * 18 - 100);
        require(before == 0 && count(image, left) > 6, "UI11 a note left of the view ticks the left edge at its row");
        if (renders != juce::File())
        {
            juce::MemoryOutputStream stream;
            require(juce::PNGImageFormat().writeImageToStream(image, stream)
                && renders.getChildFile("roll-ticks-left.png").replaceWithData(stream.getData(), stream.getDataSize()), "Render the left tick");
        }
    }
    static void checkSegmentCounter()
    {
        const std::uint8_t digits[] { 0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f };
        for (int d = 0; d < 10; ++d)
            require(style::segmentsFor(static_cast<char>('0' + d)) == digits[d], "Seven-segment digit mask");
        for (auto c : { '.', ':', ';' }) require(style::segmentsFor(c) == 0x80, "Separators are narrow marks");
        require(style::segmentsFor('x') == 0 && style::segmentsFor(' ') == 0, "Unknown characters stay dark");
        auto litPixels = [](const juce::String& text, juce::Colour colour)
        {
            juce::Image image(juce::Image::ARGB, 112, 24, true);
            juce::Graphics g(image);
            style::paintSegmentDisplay(g, image.getBounds(), text, colour);
            int lit = 0;
            for (int y = 0; y < image.getHeight(); ++y)
                for (int x = 0; x < image.getWidth(); ++x)
                    lit += image.getPixelAt(x, y).getAlpha() > 100 && image.getPixelAt(x, y).getRed() > 150;
            return lit;
        };
        require(litPixels("8", style::colours::text) > litPixels("1", style::colours::text),
                "Counter glyphs are distinct");
        for (auto c : { '.', ':', ';', '-' })
            require(litPixels(juce::String::charToString(c), style::colours::text) > 0, "Counter punctuation is visible");
        require(litPixels(" ", style::colours::text) == 0, "Empty counter has no LCD ghosts");
        require(litPixels("1", style::colours::danger) > 0, "The recording red is painted");
        require(litPixels("0000000000", style::colours::text) > 0, "Ten-digit samples still paint inside the counter");
    }
    static void run(const juce::File& directory, const juce::File& renders = {})
    {
        checkStartup(directory);
        TemplateUIChecks::check(directory); // D110
        checkLoop(directory);
        checkMetronome(directory);
        checkPartBatches(directory);
        checkArrangementTools(directory);
        checkPianoRollTools(directory);
        checkNoteEntry(directory);
        checkPaintPreview(directory);
        checkNoteDrivenPartGrowth(directory);
        checkPartResize(directory);
        checkMultiSelectionFill(directory);
        checkPaintDrawLengthMemory(directory);
        checkPianoRollPartResize(directory);
        checkToolCursors(directory, renders);
        checkChrome(directory, renders);
        checkDialog(directory, renders);
        checkHiddenNoteTicks(directory, renders);
        checkSegmentCounter();
        std::cout << "PASS: chrome, menus, transport loop and four tools\n";
    }
};
}
