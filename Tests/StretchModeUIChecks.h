#pragma once
#include "StretchModeChecks.h"

namespace composer
{
// D75 in the real window: the part menu's Stretch Mode submenu (Auto naming its source, the own mode ticked, a
// mixed selection ticking nothing), the track menu's Default Stretch Mode, File › Project Stretch Mode, the fourteen
// commands in Commands search with their availability and a live binding, the audio editor drawer's Stretch section,
// the name row's mode and Tape's semitones in the tooltip; and the real-component snapshots compared with the
// approved D75 boards.
struct StretchModeUIChecks
{
    using UI = AudioEditingUIChecks;
    struct Row { juce::String text; bool ticked = false, enabled = true; };
    static std::vector<Row> rows(const juce::PopupMenu& menu)
    {
        std::vector<Row> result;
        for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
            if (!it.getItem().isSeparator) result.push_back({ it.getItem().text, it.getItem().isTicked, it.getItem().isEnabled });
        return result;
    }
    static juce::PopupMenu submenu(const juce::PopupMenu& menu, const juce::String& name)
    {
        for (juce::PopupMenu::MenuItemIterator it(menu, true); it.next();)
            if (it.getItem().text == name && it.getItem().subMenu != nullptr) return *it.getItem().subMenu;
        require(false, ("D75 UI: the " + name + " submenu exists").toRawUTF8());
        return {};
    }
    static juce::String ticked(const std::vector<Row>& list)
    {
        juce::StringArray names;
        for (const auto& r : list) if (r.ticked) names.add(r.text);
        return names.joinIntoString(", ");
    }

    static void run(const juce::File& directory, const juce::File& renders)
    {
        using stretch::Mode;
        const auto sources = directory.getChildFile("StretchModeUISources");
        sources.createDirectory();
        const auto strings = AudioEditingChecks::writeWave(sources.getChildFile("Strings sus.wav"), 48000, 2, 6.0, 0.6f);
        const auto loop = AudioEditingChecks::writeWave(sources.getChildFile("Taiko loop.wav"), 48000, 2, 4.0, 0.5f);
        const auto fill = AudioEditingChecks::writeWave(sources.getChildFile("Taiko fill.wav"), 48000, 2, 4.0, 0.45f);

        MainComponent main(directory.getChildFile("StretchModeUI"));
        main.setSize(1400, 900);
        auto& session = main.session;
        require(session.newComposition().wasOk(), "D75 UI fixture");
        const auto add = [&](const juce::String& name, juce::Colour colour)
        {
            require(session.addAudioTrack().wasOk() && session.renameTrack(session.selectedTrackIdentity(), name).wasOk()
                    && session.setTrackColour(session.selectedTrackIdentity(), colour).wasOk(), "D75 UI: a track");
            return session.selectedTrackIdentity();
        };
        const auto stringsTrack = add("Strings", juce::Colour(0xff2e7d6e));
        const auto taikoTrack = add("Taiko", juce::Colour(0xffa8703a));
        const auto big = trackHeight::presets[3];
        require(session.setTrackHeights({ { stringsTrack, big }, { taikoTrack, big } }).wasOk(), "D75 UI: Big rows");
        main.importAudioFiles({ strings }, stringsTrack, 0);
        UI::settle(main);
        main.importAudioFiles({ loop }, taikoTrack, 0);
        UI::settle(main);
        main.importAudioFiles({ fill }, taikoTrack, 12);
        UI::settle(main);
        const auto pad = UI::audioOn(session, stringsTrack).front().identity;
        const auto taikoParts = UI::audioOn(session, taikoTrack);
        const auto loopPart = taikoParts[0].identity, fillPart = taikoParts[1].identity;
        main.refresh();

        // ---- Board 1: the part menu's Stretch Mode ----
        require(session.selectParts({ pad }, pad), "D75 UI: the pad selected");
        main.refresh();
        {
            const auto list = rows(submenu(main.arrangement.partMenu(pad), "Stretch Mode"));
            require(list.size() == 5 && list[0].text == "Auto (Track: Polyphonic)" && list[1].text == "Polyphonic" && list[2].text == "Rhythmic"
                    && list[3].text == "Light" && list[4].text == "Tape" && ticked(list) == "Auto (Track: Polyphonic)",
                    ("D75 UI: Auto names the track's mode and is ticked: " + ticked(list)).toRawUTF8());
        }
        require(main.commands.invoke(command::stretchModeTape) && session.partStretchMode(pad) == Mode::tape, "D75 UI: Stretch Mode: Tape from the registry");
        main.refresh();
        require(ticked(rows(submenu(main.arrangement.partMenu(pad), "Stretch Mode"))) == "Tape", "D75 UI: the pad's own Tape is ticked");
        require(session.selectParts({ pad, loopPart }, pad), "D75 UI: two parts selected");
        main.refresh();
        {
            const auto list = rows(submenu(main.arrangement.partMenu(pad), "Stretch Mode"));
            require(ticked(list).isEmpty() && list[0].text == "Auto (Track: Polyphonic)", "D75 UI: a mixed selection ticks nothing");
        }
        // The fill takes Rhythmic too, so its track default below leaves one part with its own mode.
        require(session.selectParts({ fillPart }, fillPart) && main.commands.invoke(command::stretchModeRhythmic), "D75 UI: the fill Rhythmic");

        // ---- Board 2: the track menu and File › Project Stretch Mode ----
        {
            const auto list = rows(submenu(main.arrangement.trackMenu(taikoTrack), "Default Stretch Mode"));
            require(list.size() == 5 && list[0].text == "Auto (Project: Polyphonic)" && ticked(list) == "Auto (Project: Polyphonic)", "D75 UI: the track follows the project");
        }
        require(session.selectTrack(UI::indexOf(session, taikoTrack)) && main.commands.invoke(command::trackStretchModeRhythmic)
                && session.trackStretchMode(taikoTrack) == Mode::rhythmic, "D75 UI: Track Stretch Mode: Rhythmic");
        require(ticked(rows(submenu(main.arrangement.trackMenu(taikoTrack), "Default Stretch Mode"))) == "Rhythmic", "D75 UI: the track's own mode is ticked");
        {
            const auto file = main.menuModel->getMenuForIndex(0, "File");
            const auto list = rows(submenu(file, "Project Stretch Mode"));
            require(list.size() == 4 && ticked(list) == "Polyphonic" && list[3].text == "Tape", "D75 UI: File › Project Stretch Mode, Polyphonic ticked");
        }

        // ---- Board 4: Commands search, availability and a live binding ----
        {
            const auto found = main.commands.search("stretch mode");
            require(found.size() == 14, ("D75 UI: fourteen stretch mode commands, found " + juce::String(static_cast<int>(found.size()))).toRawUTF8());
            require(main.commands.enabled(command::stretchModeTape) && main.commands.enabled(command::trackStretchModeLight)
                    && main.commands.enabled(command::projectStretchModeLight), "D75 UI: the part, track and project modes are available");
            juce::KeyPress key('1', juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier, 0);
            main.commands.manager.getKeyMappings()->addKeyPress(command::stretchModePolyphonic, key);
            require(session.selectParts({ pad }, pad), "D75 UI: the pad again");
            main.refresh();
            bool shown = false;
            const auto modes = submenu(main.arrangement.partMenu(pad), "Stretch Mode"); // kept: the iterator holds a reference
            for (juce::PopupMenu::MenuItemIterator it(modes); it.next();)
                if (it.getItem().text == "Polyphonic")
                    shown = main.commands.shortcut(command::stretchModePolyphonic).isNotEmpty()
                         && it.getItem().shortcutKeyDescription == main.commands.shortcut(command::stretchModePolyphonic);
            require(shown, "D75 UI: the menu row shows the live binding");
            main.commands.manager.getKeyMappings()->removeKeyPress(key);
        }

        // ---- Board 3: stretched parts, the name row and the audio editor's Stretch section ----
        require(session.stretchParts({ pad }, 1.5, false).wasOk() && session.setPartStretchMode({ pad }, std::nullopt).wasOk(), "D75 UI: the pad at 150 %, Auto");
        require(session.stretchParts({ loopPart }, 2.0, false).wasOk() && session.setPartStretchMode({ loopPart }, Mode::tape).wasOk(), "D75 UI: the loop in Tape at 200 %");
        require(session.stretchParts({ fillPart }, 0.5, false).wasOk() && session.setPartStretchMode({ fillPart }, Mode::tape).wasOk(), "D75 UI: the fill in Tape at 50 %");
        StretchChecks::waitPrepared(session, loopPart);
        StretchChecks::waitPrepared(session, fillPart);
        StretchChecks::waitPrepared(session, pad);
        require(main.arrangement.audioPartTooltip(loopPart).contains(juce::String::fromUTF8("Stretch 200 % · Tape — Resampling")),
                ("D75 UI: the loop's tooltip names Tape: " + main.arrangement.audioPartTooltip(loopPart)).toRawUTF8());
        require(!main.arrangement.audioPartTooltip(pad).contains("Polyphonic"), "D75 UI: Polyphonic is not named");
        require(session.setTrackStretchMode({ stringsTrack }, Mode::rhythmic).wasOk(), "D75 UI: the strings track Rhythmic: the pad prepares again");
        main.refresh();
        require(session.audioPart(pad)->warpPending, "D75 UI: the pad plays its Polyphonic copy while the Rhythmic one is prepared");
        if (renders != juce::File())
        {
            UI::loadWaveforms(main);
            UI::write(main.arrangement.createComponentSnapshot(UI::rowsArea(main, { stringsTrack, taikoTrack }).expanded(0, 4)), renders.getChildFile("stretch-modes-arrangement.png"));
        }
        StretchChecks::waitPrepared(session, pad);

        require(session.selectParts({ pad }, pad), "D75 UI: the pad selected");
        main.refresh();
        require(main.commands.invoke(command::openPart) && main.audioEditorShown(), "D75 UI: the pad in the audio editor");
        UI::settle(main);
        auto& d = *main.audioPanel.drawer;
        require(d.modeButton.getButtonText() == juce::String::fromUTF8("Auto · Rhythmic ▾") && d.modeButton.isEnabled()
                && d.stretchText == juce::String::fromUTF8("150 % · 0 warp markers") && d.engineText.contains("Follows the track Strings"),
                ("D75 UI: the Stretch section: " + d.modeButton.getButtonText() + " | " + d.stretchText + " | " + d.engineText).toRawUTF8());
        require(rows(main.audioPanel.stretchModeMenu()).size() == 5, "D75 UI: Mode opens the Stretch Mode rows");
        if (renders != juce::File())
        {
            auto& panel = main.audioPanel;
            StretchModeChecks::pumpUntil([&] { return panel.thumbnailsReady(); }, "D75 UI: the waveform is ready");
            main.refresh();
            d.scroll = 10000;
            d.resized();
            UI::write(panel.createComponentSnapshot(panel.getLocalBounds()), renders.getChildFile("audio-editor-stretch.png"));
        }
        std::cout << "PASS: D75 stretch modes (window)\n";
    }
};
}
