#pragma once
#include "MainComponent.h"
#include "OrchestraView.h"
// D154 — the Orchestra view in the window: opening, giving, dragging and correcting voices with the mouse and keys,
// rows only for what is in view, the read-only notice in the piano roll, its own window. With a folder it writes the
// snapshots that are compared with the mockup.

namespace composer
{
struct OrchestraUIChecks
{
    static juce::MouseEvent event(juce::Component& target, juce::Point<float> at, juce::Point<float> down, int mods, bool dragged)
    {
        return { juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | mods), 1.0f, 0, 0, 0, 0,
                 &target, &target, juce::Time::getCurrentTime(), down, juce::Time::getCurrentTime(), 1, dragged };
    }
    // Delivers posted messages until `done`: how long they take depends on the machine's load.
    static void settle(const std::function<bool()>& done)
    {
        for (int i = 0; i < 100 && (i == 0 || !done()); ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    }
    static void click(juce::Component& c, juce::Point<float> at, int mods = 0)
    {
        c.mouseDown(event(c, at, at, mods, false));
        c.mouseUp(event(c, at, at, mods, false));
    }
    static void drag(juce::Component& c, juce::Point<float> from, juce::Point<float> to, int mods = 0)
    {
        c.mouseDown(event(c, from, from, mods, false));
        c.mouseDrag(event(c, (from + to) * 0.5f, from, mods, true));
        c.mouseDrag(event(c, to, from, mods, true));
        c.mouseUp(event(c, to, from, mods, true));
    }
    static void snapshot(juce::Component& c, const juce::File& folder, const char* name)
    {
        if (folder == juce::File()) return;
        folder.createDirectory();
        juce::MemoryOutputStream out;
        require(juce::PNGImageFormat().writeImageToStream(c.createComponentSnapshot(c.getLocalBounds(), true, 2.0f), out)
                    && folder.getChildFile(name).replaceWithData(out.getData(), out.getDataSize()), "Snapshot written");
    }
    // The mockup's project: an eight-bar sketch in bars 9 to 16 over three folders of players.
    static juce::ValueTree fixture(MainComponent& main)
    {
        auto& s = main.session;
        require(s.newComposition().wasOk(), "A new composition");
        const std::pair<const char*, std::vector<const char*>> sections[] { { "Woodwinds", { "Flute", "Oboe", "Clarinet", "Bassoon" } }, { "Brass", { "Horns" } },
                                                                             { "Strings", { "Violins I", "Violins II", "Violas", "Cellos", "Basses" } } };
        require(s.renameTrack(s.trackIdentity(0), "Sketch Piano").wasOk(), "The source track");
        int colour = 4, index = 1;
        for (const auto& [name, tracks] : sections)
        {
            std::vector<juce::ValueTree> members;
            for (const auto* track : tracks)
            {
                require(s.addTrack().wasOk(), "A player");
                const auto identity = s.trackIdentity(index++);
                require(s.renameTrack(identity, track).wasOk(), "named");
                members.push_back(identity);
            }
            require(s.createFolder(name, members).wasOk() && s.setFolderColour(s.trackFolder(members.front()), style::colours::tracks[static_cast<size_t>(colour)]).wasOk(), "A folder");
            colour = colour == 4 ? 1 : 2;
        }
        for (const auto& part : s.parts()) if (part.track == 0) require(s.deletePart(part.identity).wasOk(), "The first part is removed");
        require(s.addPart(0, 32, 32).wasOk(), "The source part");
        juce::ValueTree source;
        for (const auto& part : s.parts()) if (part.track == 0) source = part.identity;
        require(s.renamePart(source, "Piano_Sketch_Strings").wasOk() && s.selectPart(source), "The source is selected");
        const int bars[8][5] { { 74, 69, 64, 57, 50 }, { 74, 67, 62, 58, 46 }, { 72, 67, 64, 60, 48 }, { 69, 65, 60, 53, 41 },
                               { 77, 70, 65, 58, 46 }, { 79, 70, 67, 62, 43 }, { 76, 69, 64, 61, 45 }, { 74, 69, 65, 57, 38 } };
        std::vector<NoteValue> notes;
        for (int b = 0; b < 8; ++b)
            for (int v = 0; v < 5; ++v)
            {
                if (v == 0) { notes.push_back({ b * 4.0, 2.1, bars[b][0], 96 }); notes.push_back({ b * 4.0 + 2.0, 2.0, bars[b][0] - 2, 90 }); }
                else notes.push_back({ b * 4.0 + 0.01 * v, 3.98 - 0.01 * v, bars[b][v], 80 });
            }
        for (int k = 0; k < 5; ++k) notes.push_back({ 5.0 + k * 5.0, 0.03, 52 + k * 3, 30 });
        std::vector<juce::ValueTree> added;
        require(s.addNotes(notes, added).wasOk(), "The sketch");
        s.moveTransport(32);
        main.refresh();
        return source;
    }
    static juce::ValueTree track(OrchestraView& view, const char* name)
    {
        for (const auto& p : view.picture().players) if (p.name == name) return p.track;
        return {};
    }
    static OrchestraView::RowPlace row(OrchestraView& view, const char* name)
    {
        if (auto found = view.rowPlace(track(view, name)); found.row != nullptr) return found;
        throw std::runtime_error(std::string("No row for ") + name);
    }
    static juce::Component& noteView(OrchestraView& view)
    {
        for (auto* child : view.getChildren()) if (child->getTitle() == "Notes of the source by voice") return *child;
        throw std::runtime_error("No notes");
    }
    static unsigned roles(OrchestraView& view, const char* name)
    {
        for (const auto& p : view.picture().players) if (p.name == name) return p.playing.roles;
        return 0;
    }
    static void give(OrchestraView& view, int number, const char* name)
    {
        require(view.keyPressed(juce::KeyPress('0' + number, juce::ModifierKeys(), static_cast<juce::juce_wchar>('0' + number))), "A number picks its voice");
        const auto target = row(view, name);
        click(*target.row, target.range.getTopLeft() + juce::Point<float>(3, 9));
    }

    static void run(const juce::File& directory, const juce::File& renders)
    {
        MainComponent main(directory.getChildFile("OrchestraUI"));
        main.setSize(1440, 900);
        const auto source = fixture(main);
        auto& s = main.session;
        main.inspectorVisible = false;
        main.refresh();
        auto& view = *main.orchestraView;
        using View = MainComponent::CentreView;
        require(!main.orchestraButton.isVisible() && !main.commands.enabled(command::showOrchestra) && !main.commands.search("orchestrate").empty(),
                "No orchestration: no ORCHESTRA in the view switch");
        auto menu = ArrangementChecks::menu(main.arrangement, source);
        bool offered = false;
        for (juce::PopupMenu::MenuItemIterator it(menu); it.next();) offered = offered || (it.getItem().itemID == command::orchestrate && it.getItem().isEnabled);
        require(offered, "The part menu offers Orchestrate");
        require(main.commands.invoke(command::orchestrate) && main.centreView() == View::orchestra && view.isVisible() && main.orchestraButton.isVisible()
                    && main.orchestraButton.getToggleState() && !main.sequencerButton.getToggleState(), "Orchestrate… opens the view");
        require(view.getBounds() == main.arrangement.getBounds() && view.voiceCount() == 5, "over the whole arrangement, with five voices");
        require(main.commandContext() == MainComponent::CommandContext::orchestra && !main.commands.enabled(command::deleteSelection),
                "Delete does not reach the parts under the view");

        // A click on a range gives the voice in hand, a second one takes it.
        const char* players[] { "Violins I", "Violins II", "Violas", "Cellos", "Basses" };
        for (int i = 0; i < 5; ++i) give(view, i + 1, players[i]);
        require(roles(view, "Violins I") == 1u && roles(view, "Basses") == 1u << orchestra::bassRole && view.picture().linked == 5 && s.partMuted(source), "Five players");
        give(view, 5, "Basses");
        require(roles(view, "Basses") == 0, "The same click takes it back");
        give(view, 5, "Basses");
        click(*row(view, "Basses").row, { 60, 15 });
        require(s.trackName(s.selectedTrackIdentity()) == "Basses" && main.centreView() == View::orchestra, "A click on the name selects the track");
        snapshot(main, renders, "orchestra-midi.png");
        snapshot(view, renders, "orchestra-view.png");

        // The number is dragged to another row; with Option both play it.
        const auto dragNumber = [&](const char* from, const char* to, int mods)
        {
            const auto a = row(view, from), b = row(view, to);
            drag(*a.row, a.numbers.front().getCentre(), a.row->getLocalPoint(b.row, b.range.getCentre()), mods);
        };
        dragNumber("Violins I", "Flute", 0);
        require(roles(view, "Violins I") == 0 && roles(view, "Flute") == 1u, "A dragged number moves the voice");
        dragNumber("Flute", "Violins I", juce::ModifierKeys::altModifier);
        require(roles(view, "Violins I") == 1u && roles(view, "Flute") == 1u, "With Option it is shared");
        require(s.undo(), "Undo"); main.refresh();
        require(roles(view, "Violins I") == 0 && s.undo(), "One step each"); main.refresh();
        require(roles(view, "Violins I") == 1u && roles(view, "Flute") == 0, "Back");

        // Notes: select one, press a number.
        auto& notes = noteView(view);
        const auto& all = view.picture().notes;
        const auto low = std::find_if(all.begin(), all.end(), [](const auto& n) { return n.pitch == 50; });
        click(notes, view.noteBounds(*low).getCentre());
        require(view.selected.size() == 1, "A note is selected");
        require(main.commands.invoke(command::orchestraGiveVoice1 + 3) && view.picture().voices.byHand == 1, "The command corrects the selected note");
        require(view.keyPressed(juce::KeyPress('5', juce::ModifierKeys(), '5')) && view.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)) && view.selected.empty(), "So does its number; Escape lets go");
        require(main.commands.invoke(command::orchestraClearCorrections) && view.picture().voices.byHand == 0, "Corrections cleared");
        drag(notes, { 2, 24 }, { static_cast<float>(notes.getWidth()) - 2, static_cast<float>(notes.getHeight()) - 12 });
        require(view.selected.size() == static_cast<size_t>(view.picture().voices.kept), "A band selects every note, never a removed one");
        view.selectNotes({});

        // The number of voices, by button.
        view.counts[1]->onClick();
        require(view.voiceCount() == 3 && roles(view, "Violins II") == 2u && row(view, "Violins II").numbers.empty(), "Three voices: the seconds rest and keep their voice");
        view.counts[0]->onClick();
        require(view.voiceCount() == 5 && row(view, "Violins II").numbers.size() == 1, "and have it again");
        view.inUse.onClick();
        require(view.listHeight() == 5 * 31 + 22, "In use shows the five players in their folder");
        view.allTracks.onClick();

        // The selected track takes a voice by command.
        require(main.commands.enabled(command::orchestraGiveVoice1) && main.commands.invoke(command::orchestraGiveVoice1) && roles(view, "Basses") == (1u | 1u << 7),
                "Give Voice 1 to the selected track");
        snapshot(*row(view, "Basses").row, renders, "orchestra-two-voices.png");
        require(s.undo(), "Undo"); main.refresh();

        // The linked part is shown in the piano roll, read only.
        juce::ValueTree linked;
        for (const auto& part : s.parts()) if (part.linked && s.trackNames()[part.track] == "Violins I") linked = part.identity;
        require(linked.isValid(), "The arrangement knows its linked parts");
        require(main.commands.invoke(command::closeEditor) && main.centreView() == View::sequencer && !view.isVisible() && !main.orchestraButton.getToggleState(), "Show Sequencer");
        main.setSize(1440, 1500); main.arrangement.fitWidth();
        snapshot(main.arrangement, renders, "orchestra-linked-parts.png");
        main.setSize(1440, 900);
        require(s.selectPart(linked), "The linked part is selected"); main.refresh();
        main.showView(View::editor);
        require(main.linkedNotice->isVisible() && main.roll.isVisible(), "The piano roll says it is linked");
        snapshot(main, renders, "orchestra-linked-roll.png");
        require(main.commands.enabled(command::orchestrate) && main.commands.invoke(command::orchestrate) && main.centreView() == View::orchestra && !main.linkedNotice->isVisible(),
                "Open in Orchestra");

        // Writing, then linking again asks about an edited part.
        require(main.commands.invoke(command::orchestraWrite) && view.picture().written == 5 && view.picture().linked == 0, "Written");
        const auto written = view.picture().player(track(view, "Violins I"))->part;
        require(s.selectPart(written), "The written part");
        const auto first = s.notes().front();
        require(s.editNotes({ { first.identity, { 0, 1, 80, 80 } } }).wasOk(), "is edited"); main.refresh();
        require(main.commands.invoke(command::orchestraLinkAgain) && view.question != nullptr, "Link Again asks");
        snapshot(view, renders, "orchestra-link-again.png");
        view.question->primaryButton().onClick();
        settle([&] { return view.question == nullptr; });
        require(view.question == nullptr && view.picture().linked == 4 && view.picture().written == 1, "Keep Edited links the others");

        // Its own window.
        view.detach.onClick();
        require(main.orchestraWindow != nullptr && main.centreView() == View::sequencer && view.isShowing() && !view.detach.isVisible(), "Detached");
        require(main.commands.invoke(command::showOrchestra) && main.centreView() == View::sequencer, "Show Orchestra brings the window forward");
        main.orchestraWindow->closeButtonPressed();
        settle([&] { return main.orchestraWindow == nullptr; });
        require(main.orchestraWindow == nullptr && view.getParentComponent() == &main && !view.isVisible(), "Closing it brings the view back to the window");
        main.commands.invoke(command::showOrchestra);

        // The smallest window, and a template of many tracks.
        main.setSize(1024, 640);
        snapshot(main, renders, "orchestra-small.png");
        main.setSize(1440, 900);
        for (int i = 0; i < 60; ++i) require(s.addTrack().wasOk(), "A long list");
        main.refresh();
        require(view.picture().players.size() == 70 && view.rowsShown() < 24, "Rows exist only for what is in view");

        require(main.commands.invoke(command::orchestraRemove) && main.centreView() == View::sequencer && !main.orchestraButton.isVisible(), "Removing the last orchestration closes the view");
        require(s.undo(), "Undo"); main.refresh();
        require(main.orchestraButton.isVisible(), "brings it back");
    }
};
}
