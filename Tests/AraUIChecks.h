#pragma once
#include "AudioProcessUIChecks.h"

namespace composer
{
// D87 in the real window: the three ARA commands (registry, Commands search, availability, the audio part menu),
// Edit with Melodyne through the registry, the editor panel (header, embedded editor, minimum height, detach and
// re-attach), the name-row badge and tooltip, the unavailable-plugin badge, tooltip and panel notice, the
// "Render ARA edits first?" question before Reverse, and the real-component snapshots compared with the approved
// D87 boards. The checks that need Melodyne are skipped (exit 77), never passed, when it is not installed.
struct AraUIChecks
{
    using UI = AudioEditingUIChecks;
    static tracktion::Engine& engine() { return *tracktion::Engine::getEngines()[0]; }
    static tracktion::WaveAudioClip* clipOf(const juce::ValueTree& part)
    {
        for (auto* track : tracktion::getAudioTracks(*engine().getActiveEdits().getEdits()[0]))
            for (auto* item : track->getClips())
                if (item->state == part) return dynamic_cast<tracktion::WaveAudioClip*>(item);
        return nullptr;
    }
    static std::vector<int> araRows(const juce::PopupMenu& menu, juce::String& editLabel)
    {
        std::vector<int> rows;
        for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
        {
            const auto& item = it.getItem();
            if (item.itemID == command::araEdit || item.itemID == command::araRender || item.itemID == command::araRemove) rows.push_back(item.itemID);
            if (item.itemID == command::araEdit) editLabel = item.text;
        }
        return rows;
    }

    static int run(const juce::File& directory, const juce::File& renders)
    {
        const auto sources = directory.getChildFile("AraUISources");
        sources.createDirectory();
        const auto wave = [&](const char* name, double seconds) { return AudioEditingChecks::writeWave(sources.getChildFile(name), 48000, 1, seconds, 0.5f); };
        MainComponent main(directory.getChildFile("AraUI"));
        main.setSize(1400, 900);
        auto& session = main.session;
        require(session.newComposition().wasOk(), "D87 UI fixture");
        const auto add = [&](const juce::String& name, juce::Colour colour)
        {
            require(session.addAudioTrack().wasOk() && session.renameTrack(session.selectedTrackIdentity(), name).wasOk()
                    && session.setTrackColour(session.selectedTrackIdentity(), colour).wasOk(), "D87 UI: a track");
            return session.selectedTrackIdentity();
        };
        const auto lead = add("Lead vocal", juce::Colour(0xff5e8f62));
        const auto cello = add("Solo cello", juce::Colour(0xff6e9ab8));
        const auto backing = add("Backing vocal", juce::Colour(0xff8b6fa8));
        const auto big = trackHeight::presets[3];
        require(session.setTrackHeights({ { lead, big }, { cello, big }, { backing, big } }).wasOk(), "D87 UI: Big rows");
        const auto import = [&](const juce::File& file, const juce::ValueTree& track, double beat) { main.importAudioFiles({ file }, track, beat); UI::settle(main); };
        import(wave("Verse take 3.wav", 8.0), lead, 1);
        import(wave("Chorus take 1.wav", 7.0), lead, 20);
        import(wave("Cello take 3.wav", 6.0), cello, 1);
        import(wave("Cello take 5.wav", 9.0), cello, 16);
        import(wave("BV double.wav", 9.0), backing, 4);
        const auto verse = UI::audioOn(session, lead)[0].identity, chorus = UI::audioOn(session, lead)[1].identity;
        const auto take5 = UI::audioOn(session, cello)[1].identity, double_ = UI::audioOn(session, backing)[0].identity;

        // ---- Commands: the registry, Commands search, unbound, unavailable without an ARA plugin ----
        const std::array<int, 3> ids { command::araEdit, command::araRender, command::araRemove };
        for (const auto id : ids)
        {
            const auto found = main.commands.search("ara");
            require(main.commands.find(id) != nullptr && std::find(found.begin(), found.end(), id) != found.end() && main.commands.shortcut(id).isEmpty(),
                    "D87 UI: the registry and Commands search have each ARA command; none is bound by default");
        }
        require(session.selectPart(verse) && session.araPlugins().empty() && !main.commands.enabled(command::araEdit)
                && !main.commands.enabled(command::araRender) && !main.commands.enabled(command::araRemove), "D87 UI: no ARA plugin scanned, nothing available");
        {
            juce::String label;
            require(araRows(main.arrangement.partMenu(verse), label) == std::vector<int>(ids.begin(), ids.end()) && label == "Edit with ARA Plugin",
                    "D87 UI: the audio part menu lists the three rows in order");
        }

        const juce::File melodyne("/Library/Audio/Plug-Ins/VST3/Melodyne.vst3");
        juce::String plugin, name;
        if (melodyne.exists())
        {
            auto& plugins = engine().getPluginManager();
            plugins.setUsesSeparateProcessForScanning(false);
            for (auto* format : plugins.pluginFormatManager.getFormats())
                if (format->getName() == "VST3")
                {
                    juce::OwnedArray<juce::PluginDescription> found;
                    plugins.knownPluginList.scanAndAddFile(melodyne.getFullPathName(), true, found, *format);
                }
            for (const auto& p : session.araPlugins()) if (p.name.containsIgnoreCase("Melodyne")) { plugin = p.id; name = p.name; }
        }
        if (plugin.isEmpty()) { std::cout << "SKIP: D87 UI live checks (Melodyne is not installed)\n"; return 77; }

        // ---- Availability follows the selection; the menu names the plugin; search lists it ----
        require(main.commands.enabled(command::araEdit) && !main.commands.enabled(command::araRender) && !main.commands.enabled(command::araRemove),
                "D87 UI: an audio part can enter ARA; nothing to render or remove yet");
        {
            juce::String label;
            araRows(main.arrangement.partMenu(verse), label);
            require(label == "Edit with " + name, "D87 UI: with one ARA plugin the row names it");
        }
        main.showCommandPalette();
        main.commandPalette->searchField.setText("ara", false);
        main.commandPalette->searchField.onTextChange();
        {
            const auto& rows = main.commandPalette->matches();
            const auto& offers = main.commandPalette->offerMatches();
            require(std::find(rows.begin(), rows.end(), command::araEdit) == rows.end() && std::find(rows.begin(), rows.end(), command::araRender) != rows.end()
                    && std::count_if(offers.begin(), offers.end(), [](const auto& o) { return o.name.startsWith("Edit with "); }) == 1
                    && std::any_of(offers.begin(), offers.end(), [&](const auto& o) { return o.name == "Edit with " + name; }),
                    "D87 UI: Commands search lists one Edit with entry per ARA plugin (D123 adds the Set Track ARA Plugin ones)");
        }
        main.dismissCommandPalette();
        require(session.addTrack().wasOk() && session.addPart(UI::indexOf(session, session.selectedTrackIdentity()), 0, 4).wasOk(), "D87 UI: a MIDI part");
        juce::ValueTree midiPart;
        for (const auto& p : session.parts()) if (!p.audio) midiPart = p.identity;
        require(session.selectPart(midiPart) && !main.commands.enabled(command::araEdit), "D87 UI: a MIDI selection cannot enter ARA");

        // ---- Edit with Melodyne through the registry: the part, the badge, the panel ----
        require(session.selectPart(verse) && main.commands.invoke(command::araEdit) && session.isAraPart(verse), "D87 UI: Edit with Melodyne through the registry");
        UI::pump(200);
        // D123 feedback: the plugin opens in its own window; the sequencer stays; nothing docks until asked.
        require(main.araEditorOpen && !main.araDocked && !main.araShown() && !main.araPanel.isVisible() && !main.editorOpen, "D123 UI: Edit with opens the ARA editor in its own window, over an untouched sequencer");
        require(main.araPanel.isDetached() && main.araPanel.embeddedEditor() == nullptr && !session.mixerShown(), "D123 UI: no panel, no lower panel");
        {
            auto* floating = session.araEditorPlugin(verse);
            require(floating != nullptr && floating->windowState != nullptr && floating->windowState->isWindowShowing(), "D123 UI: the plugin's own window is showing");
        }
        // The ARA editor docks into the lower panel, like the Mixer.
        require(main.commands.enabled(command::araToggleDock) && main.commands.invoke(command::araToggleDock) && main.araDocked, "D123 UI: Dock ARA Editor through the registry");
        UI::pump(200);
        require(main.araShown() && main.araPanel.isVisible() && session.mixerShown() && !main.mixer.isVisible() && main.closeEditorButton.isVisible(), "D123 UI: the docked editor takes the Mixer's place in the lower panel");
        require(main.araPanel.embeddedEditor() != nullptr && !main.araPanel.unavailable() && !main.araPanel.isDetached(), "D87 UI: the plugin's editor is embedded");
        require(main.araPanel.context == juce::String::fromUTF8("Lead vocal · Verse take 3.wav") && main.araPanel.pluginName == name, "D87 UI: the header names the plugin, the track and the part");
        require(main.lowerPanelHeight() >= 12 + main.araPanel.minimumHeight(), "D87 UI: the panel is never shorter than the plugin's editor");
        std::cout << "D87 UI: the editor asks for a body of at least " << main.araPanel.minimumHeight() - AraEditorPanel::headerHeight << " px\n";
        require(main.arrangement.audioPartTooltip(verse) == session.partName(verse) + juce::String::fromUTF8(" · ARA: ") + name, "D87 UI: the tooltip names the ARA plugin");
        require(!main.commands.enabled(command::araEdit) && main.commands.enabled(command::araRender) && main.commands.enabled(command::araRemove),
                "D87 UI: an ARA part can be rendered or removed, not entered again");
        // ---- The header's button sends it to its own window, which closes the panel's lower half; docking again ----
        auto* instance = session.araEditorPlugin(verse);
        main.araPanel.detachButton.onClick();
        UI::pump(200);
        require(!main.araDocked && main.araPanel.isDetached() && main.araPanel.embeddedEditor() == nullptr && instance->windowState->isWindowShowing() && !session.mixerShown(),
                "D123 UI: the header's button opens the editor in its own window and closes the lower panel it opened");
        require(main.commands.invoke(command::araToggleDock) && main.araShown(), "D123 UI: dock again");
        UI::pump(200);
        require(main.araPanel.embeddedEditor() != nullptr, "D87 UI: docking again puts the editor back in the panel");
        // Closing the lower panel closes the docked editor, as it closes the Mixer.
        require(main.commands.invoke(command::showMixer) && !session.mixerShown() && !main.araEditorOpen && main.araPanel.embeddedEditor() == nullptr, "D123 UI: the lower panel's toggle closes the docked editor");
        require(main.commands.invoke(command::araOpenEditor) && main.araShown() && main.araPanel.embeddedEditor() != nullptr, "D123 UI: Open ARA Editor opens it docked again (the choice is kept)");

        // ---- Another ARA part: the same editor follows the selection; a MIDI part gets the roll and its height back ----
        require(session.selectPart(chorus) && main.commands.invoke(command::araEdit) && session.isAraPart(chorus), "D87 UI: the chorus enters ARA");
        UI::pump(100);
        require(main.araShown() && main.araPanel.embeddedEditor() != nullptr && main.araPanel.context.contains("Chorus take 1.wav"), "D87 UI: the panel follows the selected ARA part");
        require(session.selectPart(midiPart), "D87 UI: select the MIDI part");
        main.setEditorOpen(true);
        require(main.roll.isVisible() && !main.araPanel.isVisible() && main.mixer.isVisible(), "D123 UI: a MIDI part gets the roll, and the lower panel its Mixer back");

        // ---- Badges: stretch and gain before the plugin's name ----
        require(session.stretchParts({ chorus }, 1.25, false).wasOk() && session.selectPart(take5) && main.commands.invoke(command::araEdit)
                && session.setAudioPartGains({ { take5, 4.2 } }).wasOk(), "D87 UI: a stretched ARA part and one with a gain");
        require(main.arrangement.audioPartTooltip(chorus) == session.partName(chorus) + juce::String::fromUTF8(" · Stretch 125 % · ARA: ") + name
                && main.arrangement.audioPartTooltip(take5) == session.partName(take5) + juce::String::fromUTF8(" · Gain +4.2 dB · ARA: ") + name, "D87 UI: the tooltip lists every badge");

        // ---- A part whose plugin is not here: as a project saved elsewhere opens, the part names an ARA plugin
        //      this computer has not scanned ----
        {
            auto ghost = engine().getPluginManager().getARACompatiblePlugDescriptions().getFirst();
            ghost.name = "VocAlign Ultra";
            ghost.descriptiveName = "VocAlign Ultra";
            ghost.fileOrIdentifier = "/Library/Audio/Plug-Ins/VST3/Not Installed.vst3";
            ghost.uniqueId = 0x5641; ghost.deprecatedUid = 0x5641;
            auto* clip = clipOf(double_);
            clip->state.setProperty(tracktion::IDs::proxyAllowed, false, nullptr);
            clip->araPluginDescription.setValue(ghost, nullptr);
            clip->state.setProperty(tracktion::IDs::elastiqueMode, static_cast<int>(tracktion::TimeStretcher::ara), nullptr);
            session.reconcileAra();
            require(session.selectPart(double_), "D87 UI: the backing vocal selected");
        }
        main.refresh();
        {
            const auto view = *session.audioPart(double_);
            require(view.araPlugin == "VocAlign Ultra" && view.araProblem == "is not installed", "D87 UI: the part is flagged with its plugin");
            require(main.arrangement.audioPartTooltip(double_) == session.partName(double_) + juce::String::fromUTF8(" · ARA: VocAlign Ultra is not installed · Plays the original audio"),
                    "D87 UI: the tooltip names the missing plugin");
            require(main.araShown() && main.araPanel.unavailable() && main.araPanel.heading() == "VocAlign Ultra is not installed" && main.araPanel.embeddedEditor() == nullptr
                    && main.araPanel.removeButton.isVisible() && !main.araPanel.detachButton.isVisible(), "D87 UI: the panel shows the notice instead of an editor");
            require(!main.commands.enabled(command::araRender) && main.commands.enabled(command::araRemove), "D87 UI: only Remove ARA is available");
        }
        if (renders != juce::File())
        {
            renders.createDirectory();
            UI::write(main.createComponentSnapshot(main.araPanel.getBounds().expanded(0, 12)), renders.getChildFile("ara-unavailable-panel.png"));
            main.editorOpen = false; // the three rows need the whole arrangement
            main.refresh();
            UI::loadWaveforms(main);
            UI::write(main.arrangement.createComponentSnapshot(UI::rowsArea(main, { lead, cello, backing }).expanded(0, 4)), renders.getChildFile("ara-parts.png"));
            main.editorOpen = true;
            require(session.selectParts({ verse, chorus }, verse), "D87 UI: both lead parts selected");
            main.refresh();
            UI::pump(100);
            UI::write(main.createComponentSnapshot(main.araPanel.getBounds().expanded(0, 12)), renders.getChildFile("ara-editor-panel.png"));
        }

        // ---- Quarantine from an ARA part: the plugin is in no slot ----
        require(session.selectPart(chorus) && main.commands.enabled(command::pluginQuarantine) && main.commands.invoke(command::pluginQuarantine), "D87 UI: quarantine the selected ARA part's plugin");
        main.refresh();
        {
            const auto view = *session.audioPart(chorus);
            require(view.araProblem == "is quarantined" && session.audioPart(verse)->araProblem == "is quarantined" && session.araPlugins().empty()
                    && main.araPanel.unavailable() && main.araPanel.heading() == name + " is quarantined", "D87 UI: every part of the plugin plays its original file and says so");
            bool release = false;
            const auto menu = main.arrangement.partMenu(chorus);
            for (juce::PopupMenu::MenuItemIterator it(menu); it.next();) release = release || it.getItem().itemID == command::pluginReleaseQuarantined;
            require(release && main.commands.enabled(command::pluginReleaseQuarantined) && main.commands.invoke(command::pluginReleaseQuarantined), "D87 UI: release it from the part");
            main.refresh();
            UI::pump(100);
            require(session.audioPart(chorus)->araProblem.isEmpty() && session.audioPart(verse)->araProblem.isEmpty() && session.araEditorPlugin(verse) != nullptr
                    && !main.araPanel.unavailable(), "D87 UI: the parts are live again");
        }

        // ---- Render ARA edits first? before Reverse ----
        require(session.selectPart(verse) && main.commands.invoke(command::reverseAudio) && main.araQuestion != nullptr
                && main.araQuestion->content().heading == "Render ARA edits first?" && main.araQuestion->content().primary == juce::String::fromUTF8("Render and Reverse ↩"),
                "D87 UI: Reverse on an ARA part asks to render first");
        if (renders != juce::File()) UI::write(main.createComponentSnapshot(main.araQuestion->box().expanded(8)), renders.getChildFile("ara-render-question.png"));
        main.araQuestion->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
        UI::pump(50);
        require(main.araQuestion == nullptr && session.isAraPart(verse) && !session.audioPart(verse)->reversed, "D87 UI: Escape cancels: nothing rendered, nothing reversed");
        require(main.commands.invoke(command::reverseAudio) && main.araQuestion != nullptr, "D87 UI: ask again");
        main.araQuestion->primaryButton().onClick();
        for (int i = 0; i < 600 && (main.araQuestion != nullptr || session.isAraPart(verse) || !session.audioPart(verse)->reversed); ++i) UI::pump(50);
        require(!session.isAraPart(verse) && session.audioPart(verse)->reversed && session.audioPart(verse)->reference.contains(" ARA"), "D87 UI: Render and Reverse renders, then reverses");
        AudioProcessChecks::waitPrepared(session, verse);
        require(main.arrangement.audioPartTooltip(verse).endsWith(juce::String::fromUTF8(" · ARA: ") + name + ", rendered") && main.commands.enabled(command::araRemove)
                && main.commands.enabled(command::araEdit), "D87 UI: the rendered part keeps its plugin's name and can return or forget it");
        if (renders != juce::File())
        {
            main.editorOpen = false;
            main.refresh();
            UI::loadWaveforms(main);
            UI::write(main.arrangement.createComponentSnapshot(UI::rowsArea(main, { lead }).expanded(0, 4)), renders.getChildFile("ara-rendered-part.png"));
        }

        // ---- Remove ARA from the part menu; the unavailable part too ----
        {
            const auto info = UI::audioOn(session, lead)[1];
            require(session.selectPart(info.identity), "D87 UI: the chorus selected, as the part menu does");
            main.arrangement.performPartAction(command::araRemove, info.identity, session.trackIdentity(info.track), info.start);
            require(!session.isAraPart(chorus), "D87 UI: Remove ARA from the part menu");
            require(session.selectPart(double_) && main.commands.invoke(command::araRemove) && !session.isAraPart(double_) && session.audioPart(double_)->araPlugin.isEmpty(),
                    "D87 UI: Remove ARA on a part whose plugin is missing");
        }
        main.araPanel.release();
        std::cout << "PASS: D87 ARA in the window\n";
        return 0;
    }
};
}
