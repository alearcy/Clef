#pragma once
#include "MainComponent.h"

namespace composer
{
// D153: right-side Visibility drawer beside Assistant and Browser, tri-state folder checkboxes,
// vertical drag-paint, Visibility Agents, Saved Views (Save/Recall/Update/Rename/Delete),
// keyboard shortcut assignment and MIDI trigger/learn bindings.
struct VisibilityPanelUIChecks
{
    static void writePng(const juce::Image& image, const juce::File& file)
    {
        file.getParentDirectory().createDirectory();
        juce::PNGImageFormat png;
        juce::MemoryOutputStream out;
        require(png.writeImageToStream(image, out) && file.replaceWithData(out.getData(), out.getDataSize()),
                ("Write snapshot: " + file.getFileName()).toRawUTF8());
    }

    static juce::MouseEvent makeEvent(juce::Component& target, juce::Point<float> pos, juce::ModifierKeys mods)
    {
        return { juce::Desktop::getInstance().getMainMouseSource(), pos, mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                 &target, &target, juce::Time::getCurrentTime(), pos, juce::Time::getCurrentTime(), 1, false };
    }

    static void run(const juce::File& directory, const juce::File& renders)
    {
        MainComponent main(directory.getChildFile("VisibilityPanelUI"));
        main.setSize(1280, 760);
        auto& s = main.session;
        require(s.newComposition().wasOk(), "D153 UI: fresh composition");

        // Build an orchestral fixture: Strings folder (3 tracks), Brass folder (2 tracks), 1 audio track, 1 bus.
        const auto vln1 = s.trackIdentity(0);
        require(s.renameTrack(vln1, "Violins I Legato").wasOk() && s.setTrackColour(vln1, style::colours::tracks[1]).wasOk(), "D153: Violins I");
        require(s.addTrack().wasOk(), "D153: Violins II");
        const auto vln2 = s.trackIdentity(1);
        require(s.renameTrack(vln2, "Violins II Staccato").wasOk() && s.setTrackColour(vln2, style::colours::tracks[1]).wasOk(), "D153: Violins II name");
        require(s.addTrack().wasOk(), "D153: Cellos");
        const auto vlc = s.trackIdentity(2);
        require(s.renameTrack(vlc, "Cellos Sustain").wasOk() && s.setTrackColour(vlc, style::colours::tracks[1]).wasOk(), "D153: Cellos name");
        require(s.addTrack().wasOk(), "D153: Horns");
        const auto horns = s.trackIdentity(3);
        require(s.renameTrack(horns, "Horns 1-4").wasOk() && s.setTrackColour(horns, style::colours::tracks[7]).wasOk(), "D153: Horns name");
        require(s.addTrack().wasOk(), "D153: Trumpets");
        const auto trumpets = s.trackIdentity(4);
        require(s.renameTrack(trumpets, "Trumpets").wasOk() && s.setTrackColour(trumpets, style::colours::tracks[7]).wasOk(), "D153: Trumpets name");
        require(s.addAudioTrack().wasOk(), "D153: Solo Cello Mic");
        const auto audioTrack = s.trackIdentity(5);
        require(s.renameTrack(audioTrack, "Solo Cello Mic").wasOk() && s.setTrackColour(audioTrack, style::colours::tracks[3]).wasOk(), "D153: Audio track");
        require(s.addBusTrack().wasOk(), "D153: Strings Bus");
        const auto bus = s.busTracks().front();
        require(s.renameTrack(bus, "Strings Bus").wasOk(), "D153: Bus name");

        require(s.createFolder("Strings", { vln1, vln2, vlc }).wasOk(), "D153: Strings folder");
        const auto stringsFolder = s.trackFolder(vln1);
        require(s.setFolderColour(stringsFolder, style::colours::tracks[1]).wasOk(), "D153: Strings colour");
        require(s.createFolder("Brass", { horns, trumpets }).wasOk(), "D153: Brass folder");
        const auto brassFolder = s.trackFolder(horns);
        require(s.setFolderColour(brassFolder, style::colours::tracks[7]).wasOk(), "D153: Brass colour");

        // Add parts to vln1 and horns; mute trumpets; disable vlc.
        require(s.addPart(0, 0.0, 8.0).wasOk() && s.addPart(3, 4.0, 8.0).wasOk(), "D153: parts on Violins I and Horns");
        require(s.setTrackState({ trumpets }, false, true).wasOk(), "D153: mute Trumpets");
        require(s.setTracksDisabled({ vlc }, {}, true).wasOk(), "D153: disable Cellos");

        // ---- Command registration, dock exclusivity and status-bar placement ----
        require(main.commands.find(command::showVisibilityPanel) != nullptr
                && !main.commands.search("visibility panel").empty(),
                "D153 UI: Show visibility panel command registered and discoverable");
        require(!main.visibilityVisible && !main.visibilityPanel.isVisible(), "D153 UI: Visibility starts closed");
        require(main.commands.invoke(command::showBrowser) && main.browserVisible, "D153 UI: open Browser first");
        require(main.commands.invoke(command::showVisibilityPanel) && main.visibilityVisible && !main.browserVisible,
                "D153 UI: opening Visibility closes Browser");
        require(main.commands.invoke(command::toggleAssistant) && main.assistantVisible && !main.visibilityVisible,
                "D153 UI: opening Assistant closes Visibility");
        require(main.commands.invoke(command::showVisibilityPanel) && main.visibilityVisible && !main.assistantVisible,
                "D153 UI: reopening Visibility closes Assistant");
        main.refresh();
        main.resized();
        require(main.visibilityButton.getRight() < main.assistantButton.getX()
                && main.assistantButton.getRight() < main.browserButton.getX(),
                "D153 UI: status bar order is VISIBILITY | ASSISTANT | BROWSER without overlap");

        // ---- Folder tri-state checkbox and single-step undo ----
        const auto findFolderRow = [&](const juce::String& folderId)
        {
            const auto& rows = main.visibilityPanel.displayedRows();
            for (int i = 0; i < static_cast<int>(rows.size()); ++i)
                if (rows[(size_t) i].kind == VisibilityPanel::Row::Kind::folder && rows[(size_t) i].folderId == folderId)
                    return i;
            return -1;
        };
        const auto findTrackRow = [&](const juce::ValueTree& id)
        {
            const auto& rows = main.visibilityPanel.displayedRows();
            for (int i = 0; i < static_cast<int>(rows.size()); ++i)
                if (rows[(size_t) i].kind == VisibilityPanel::Row::Kind::track && rows[(size_t) i].track == id)
                    return i;
            return -1;
        };
        juce::Viewport* treeViewport = nullptr;
        for (auto* child : main.visibilityPanel.getChildren())
            if (auto* vp = dynamic_cast<juce::Viewport*>(child)) { treeViewport = vp; break; }
        require(treeViewport != nullptr && treeViewport->getViewedComponent() != nullptr, "D153 UI: tree viewport exists");
        auto* tree = treeViewport->getViewedComponent();

        const int brassRow = findFolderRow(brassFolder);
        require(brassRow >= 0, "D153 UI: Brass folder row present");
        {
            const auto box = tree->getLocalArea(&main.visibilityPanel, main.visibilityPanel.checkboxBoundsInPanel(brassRow));
            tree->mouseDown(makeEvent(*tree, box.getCentre().toFloat(), juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
            tree->mouseUp(makeEvent(*tree, box.getCentre().toFloat(), {}));
            require(s.trackHidden(horns) && s.trackHidden(trumpets) && !s.trackMuted(horns),
                    "D153 UI: clicking folder checkbox hides all members without muting");
            require(s.undo() && !s.trackHidden(horns) && !s.trackHidden(trumpets),
                    "D153 UI: folder visibility toggle undoes in one step");
            main.refresh();
        }

        // ---- Vertical drag-paint across track checkboxes (one atomic undo step) ----
        {
            const int r1 = findTrackRow(vln1), r2 = findTrackRow(vln2);
            require(r1 >= 0 && r2 == r1 + 1, "D153 UI: Violins I and II are adjacent rows");
            const auto b1 = tree->getLocalArea(&main.visibilityPanel, main.visibilityPanel.checkboxBoundsInPanel(r1)).getCentre().toFloat();
            const auto b2 = tree->getLocalArea(&main.visibilityPanel, main.visibilityPanel.checkboxBoundsInPanel(r2)).getCentre().toFloat();
            tree->mouseDown(makeEvent(*tree, b1, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
            tree->mouseDrag(makeEvent(*tree, b2, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
            tree->mouseUp(makeEvent(*tree, b2, {}));
            require(s.trackHidden(vln1) && s.trackHidden(vln2) && !s.trackHidden(vlc),
                    "D153 UI: vertical drag-paint hides both swept tracks");
            const int stringsRow = findFolderRow(stringsFolder);
            require(stringsRow >= 0 && main.visibilityPanel.displayedRows()[(size_t) stringsRow].partial,
                    "D153 UI: partially hidden folder shows indeterminate tri-state");
            require(s.undo() && !s.trackHidden(vln1) && !s.trackHidden(vln2),
                    "D153 UI: drag-paint undoes in one atomic step");
            main.refresh();
        }

        // ---- Search filter only filters panel rows, never hides tracks in project ----
        main.visibilityPanel.setSearchText("Horns");
        require(findTrackRow(horns) >= 0 && findTrackRow(vln1) < 0 && !s.trackHidden(vln1),
                "D153 UI: panel filter narrows tree without hiding tracks in arrangement");
        main.visibilityPanel.setSearchText({});

        // ---- Visibility Agents (one undo step each) ----
        require(main.visibilityPanel.applyAgent(VisibilityPanel::Agent::withParts).wasOk()
                && !s.trackHidden(vln1) && !s.trackHidden(horns) && s.trackHidden(vln2) && s.trackHidden(audioTrack),
                "D153 UI: With Parts agent shows only tracks with parts");
        require(s.undo() && !s.trackHidden(vln2), "D153 UI: Agent undoes in one step");

        require(main.visibilityPanel.applyAgent(VisibilityPanel::Agent::audioOnly).wasOk()
                && !s.trackHidden(audioTrack) && s.trackHidden(vln1) && s.trackHidden(bus),
                "D153 UI: Audio Only agent shows only audio tracks");
        require(main.visibilityPanel.applyAgent(VisibilityPanel::Agent::midiOnly).wasOk()
                && !s.trackHidden(vln1) && s.trackHidden(audioTrack) && s.trackHidden(bus),
                "D153 UI: MIDI Only agent shows only MIDI tracks");
        require(main.visibilityPanel.applyAgent(VisibilityPanel::Agent::routingOnly).wasOk()
                && !s.trackHidden(bus) && s.trackHidden(vln1),
                "D153 UI: Routing Only agent shows only buses/FX/master");
        require(main.visibilityPanel.applyAgent(VisibilityPanel::Agent::showAll).wasOk()
                && !s.trackHidden(vln1) && !s.trackHidden(audioTrack) && !s.trackHidden(bus),
                "D153 UI: Show All agent restores every channel");
        require(main.visibilityPanel.applyAgent(VisibilityPanel::Agent::hideMuted).wasOk()
                && s.trackHidden(trumpets) && !s.trackHidden(horns),
                "D153 UI: Hide Muted agent hides muted tracks");
        require(main.visibilityPanel.applyAgent(VisibilityPanel::Agent::hideDisabled).wasOk()
                && s.trackHidden(vlc) && !s.trackHidden(vln1),
                "D153 UI: Hide Disabled agent hides disabled tracks");
        require(main.visibilityPanel.applyAgent(VisibilityPanel::Agent::invert).wasOk()
                && !s.trackHidden(trumpets) && !s.trackHidden(vlc) && s.trackHidden(vln1),
                "D153 UI: Invert agent flips every channel");
        require(main.visibilityPanel.applyAgent(VisibilityPanel::Agent::showAll).wasOk(), "D153 UI: reset to all shown");

        // ---- Saved Views: Save, Update, Rename, Delete, Save/Reopen ----
        require(s.saveViewPreset(1, "Full Orchestra").wasOk(), "D153 UI: save view 1");
        require(s.setTracksHidden({ horns, trumpets, audioTrack }, true).wasOk(), "D153 UI: strings-only state");
        require(s.saveViewPreset(2, "Strings Only").wasOk() && s.viewPresetMatchesCurrent(2) && !s.viewPresetMatchesCurrent(1),
                "D153 UI: save view 2 and active-match detection");
        require(s.renameViewPreset(2, "Strings Section").wasOk() && s.viewPresets()[1].name == "Strings Section",
                "D153 UI: rename view preset");
        require(s.setTracksHidden({ vlc }, true).wasOk() && !s.viewPresetMatchesCurrent(2),
                "D153 UI: modifying visibility clears active match");
        require(s.saveViewPreset(3, "Temp View").wasOk() && s.viewPresets().size() == 3, "D153 UI: save view 3");
        require(s.deleteViewPreset(3).wasOk() && s.viewPresets().size() == 2, "D153 UI: delete view 3");
        require(s.undo() && s.viewPresets().size() == 3, "D153 UI: undo restores deleted view");
        require(s.redo() && s.viewPresets().size() == 2, "D153 UI: redo removes deleted view");

        // ---- Per-view Keyboard Shortcut assignment & live dispatch ----
        const juce::KeyPress view1Key('1', juce::ModifierKeys::altModifier | juce::ModifierKeys::ctrlModifier, 0);
        main.visibilityPanel.onAssignViewShortcut(1, view1Key);
        require(main.commands.shortcut(command::recallViewPreset1).isNotEmpty(), "D153 UI: shortcut assigned to View 1");
        require(main.commands.dispatch(view1Key) && s.viewPresetMatchesCurrent(1) && !s.trackHidden(horns),
                "D153 UI: keyboard shortcut recalls View 1 live");

        // ---- Per-view MIDI Learn & MIDI Trigger recall (Note On, CC rising edge, Program Change) ----
        int lastMidiRecalled = 0;
        const auto prevCallback = s.onViewPresetMidiRecalled;
        s.onViewPresetMidiRecalled = [&](int slot) { lastMidiRecalled = slot; if (prevCallback) prevCallback(slot); };

        // Learn Note On for View 2
        s.learnViewPresetMidiTrigger(2);
        require(s.learningViewPresetMidiTrigger() == 2, "D153 UI: MIDI learn armed for View 2");
        s.handleViewPresetMidiMessage("Control Surface", juce::MidiMessage::noteOn(3, 60, (juce::uint8) 100));
        require(s.learningViewPresetMidiTrigger() == 0 && s.viewPresetMidiTrigger(2).has_value()
                && s.viewPresetMidiTrigger(2)->kind == viewTrigger::Kind::note
                && s.viewPresetMidiTrigger(2)->channel == 3 && s.viewPresetMidiTrigger(2)->number == 60,
                "D153 UI: MIDI learn captured Note On trigger");

        // Non-matching device/channel ignored; matching Note On recalls View 2
        s.handleViewPresetMidiMessage("Other Device", juce::MidiMessage::noteOn(3, 60, (juce::uint8) 100));
        require(lastMidiRecalled == 0 && s.viewPresetMatchesCurrent(1), "D153 UI: wrong device does not trigger view");
        s.handleViewPresetMidiMessage("Control Surface", juce::MidiMessage::noteOn(3, 60, (juce::uint8) 100));
        require(lastMidiRecalled == 2 && s.viewPresetMatchesCurrent(2) && s.trackHidden(horns),
                "D153 UI: matching MIDI Note On recalls View 2");

        // CC rising-edge trigger for View 1 (value < 64 ignored; crossing >= 64 fires; repeated >= 64 without drop ignored)
        s.setViewPresetMidiTrigger(1, viewTrigger::Trigger { "Control Surface", 1, 21, viewTrigger::Kind::cc });
        lastMidiRecalled = 0;
        s.handleViewPresetMidiMessage("Control Surface", juce::MidiMessage::controllerEvent(1, 21, 32));
        require(lastMidiRecalled == 0 && s.viewPresetMatchesCurrent(2), "D153 UI: CC below 64 does not recall");
        s.handleViewPresetMidiMessage("Control Surface", juce::MidiMessage::controllerEvent(1, 21, 127));
        require(lastMidiRecalled == 1 && s.viewPresetMatchesCurrent(1) && !s.trackHidden(horns),
                "D153 UI: CC rising edge >= 64 recalls View 1");
        // Program Change trigger
        require(s.setTracksHidden({ vln2 }, true).wasOk() && s.saveViewPreset(3, "Lead Only").wasOk(), "D153 UI: view 3 for PC");
        s.setViewPresetMidiTrigger(3, viewTrigger::Trigger { "Pedalboard", 2, 4, viewTrigger::Kind::program });
        s.handleViewPresetMidiMessage("Pedalboard", juce::MidiMessage::programChange(2, 4));
        require(lastMidiRecalled == 3 && s.viewPresetMatchesCurrent(3) && s.trackHidden(vln2),
                "D153 UI: Program Change recalls View 3");

        // Save/reopen preserves saved views and hidden states; MIDI triggers survive reload from properties.
        require(s.recallViewPreset(2).wasOk(), "D153 UI: recall view 2 before snapshot");
        const auto file = directory.getChildFile("VisibilityPanel.composer");
        require(s.save(file).wasOk() && s.newComposition().wasOk() && s.open(file).wasOk(), "D153 UI: save and reopen");
        require(s.viewPresets().size() == 3 && s.trackHidden(horns) && !s.trackHidden(vln1),
                "D153 UI: saved views and hidden flags survive reopen");
        main.refresh();
        main.resized();

        // Render real-component snapshot of the right-side Visibility panel + status bar at desktop width
        if (renders != juce::File())
        {
            main.setSize(1520, 760);
            main.refresh();
            main.resized();
            const auto rightArea = main.getLocalBounds().withTrimmedLeft(main.getWidth() - 560).withTrimmedTop(56);
            writePng(main.createComponentSnapshot(rightArea, true, 1.0f), renders.getChildFile("visibility-panel.png"));
        }

        // Clean up per-user MIDI trigger properties set by this test
        for (int slot = 1; slot <= 3; ++slot) s.setViewPresetMidiTrigger(slot, std::nullopt);
        main.visibilityPanel.onAssignViewShortcut(1, std::nullopt);
        std::cout << "PASS: D153 Visibility panel (dock, tree, drag-paint, Agents, Saved Views, keyboard & MIDI triggers)\n";
    }
};
}
