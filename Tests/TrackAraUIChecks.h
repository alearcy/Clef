#pragma once
#include "AraUIChecks.h"

namespace composer
{
// D123 in the real window: the four track ARA commands (registry, Commands search, unbound, availability), the ARA
// slot in the channel strip and the mixer (empty, plugin missing, loaded), the audio track header's ARA chip, Follow
// Track ARA in the audio part menu, the follower without a badge, and the real-component snapshots compared with the
// approved D123 mockup. `melodyne` runs the loaded-slot half, skipped (exit 77) when Melodyne is not installed.
struct TrackAraUIChecks
{
    using UI = AudioEditingUIChecks;
    // Visible up to the window (the test window is not on the desktop, so isShowing() is false).
    static bool shown(const juce::Component* c)
    {
        for (; c != nullptr && c->getParentComponent() != nullptr; c = c->getParentComponent()) if (!c->isVisible()) return false;
        return true;
    }
    static void collect(juce::Component& root, const juce::String& title, std::vector<style::SlotButton*>& found)
    {
        for (auto* child : root.getChildren())
        {
            if (auto* slot = dynamic_cast<style::SlotButton*>(child); slot != nullptr && shown(slot) && slot->getTitle() == title) found.push_back(slot);
            collect(*child, title, found);
        }
    }
    static std::vector<style::SlotButton*> slots(juce::Component& root, const juce::String& title)
    {
        std::vector<style::SlotButton*> found;
        collect(root, title, found);
        return found;
    }
    static juce::TextButton* chip(juce::Component& root, const juce::String& text)
    {
        for (auto* child : root.getChildren())
        {
            if (auto* button = dynamic_cast<juce::TextButton*>(child); button != nullptr && shown(button) && button->getButtonText() == text) return button;
            if (auto* nested = chip(*child, text)) return nested;
        }
        return nullptr;
    }
    static bool hasRow(const juce::PopupMenu& menu, int id)
    {
        for (juce::PopupMenu::MenuItemIterator it(menu, true); it.next();) if (it.getItem().itemID == id) return true;
        return false;
    }
    // A snapshot of `area` (in `main`'s coordinates), grown by `margin`.
    static void render(MainComponent& main, juce::Rectangle<int> area, const juce::File& renders, const char* name)
    {
        if (renders == juce::File()) return;
        renders.createDirectory();
        juce::PNGImageFormat png;
        juce::FileOutputStream stream(renders.getChildFile(name));
        stream.setPosition(0); stream.truncate();
        if (!png.writeImageToStream(main.createComponentSnapshot(area.getIntersection(main.getLocalBounds())), stream)) throw std::runtime_error(name);
    }
    static juce::Rectangle<int> around(MainComponent& main, juce::Component& c, int x, int y)
    {
        return main.getLocalArea(&c, c.getLocalBounds()).expanded(x, y);
    }

    static int run(const juce::File& directory, const juce::File& renders, bool melodyne)
    {
        const auto sources = directory.getChildFile("TrackAraUISources");
        sources.createDirectory();
        MainComponent main(directory.getChildFile("TrackAraUI"));
        main.setSize(1400, 900);
        auto& session = main.session;
        require(session.newComposition().wasOk(), "D123 UI fixture");
        require(session.addAudioTrack().wasOk() && session.renameTrack(session.selectedTrackIdentity(), "Lead vocal").wasOk()
                && session.setTrackColour(session.selectedTrackIdentity(), juce::Colour(0xff5e8f62)).wasOk(), "D123 UI: a vocal track");
        const auto lead = session.selectedTrackIdentity();
        require(session.setTrackHeights({ { lead, trackHeight::presets[3] } }).wasOk(), "D123 UI: a Big row shows the route chips");
        main.importAudioFiles({ AudioEditingChecks::writeWave(sources.getChildFile("Verse take 3.wav"), 48000, 1, 6.0, 0.5f) }, lead, 1);
        UI::settle(main);
        main.importAudioFiles({ AudioEditingChecks::writeWave(sources.getChildFile("Chorus take 1.wav"), 48000, 1, 6.0, 0.5f) }, lead, 12);
        UI::settle(main);
        const auto verse = UI::audioOn(session, lead)[0].identity, chorus = UI::audioOn(session, lead)[1].identity;
        main.refresh();
        UI::pump(50);

        const std::array<int, 4> ids { command::araTrackSet, command::araTrackRender, command::araTrackRemove, command::araFollowTrack };
        if (!melodyne)
        {
            // ---- Commands: the registry, Commands search, unbound, unavailable without an ARA plugin ----
            const auto found = main.commands.search("ara");
            for (const auto id : ids)
                require(main.commands.find(id) != nullptr && std::find(found.begin(), found.end(), id) != found.end() && main.commands.shortcut(id).isEmpty(),
                        "D123 UI: the registry and Commands search have each track ARA command; none is bound by default");
            require(session.selectPart(verse), "D123 UI: select a part");
            for (const auto id : ids) require(!main.commands.enabled(id), "D123 UI: no ARA plugin and no slot: nothing is available");
            require(!hasRow(main.arrangement.partMenu(verse), command::araFollowTrack), "D123 UI: no Follow Track ARA on a track without a slot");

            // ---- The empty slot: channel strip and header chip ----
            auto strip = slots(main, "ARA slot: empty");
            require(strip.size() == 1 && style::araTag(*strip[0]) == style::AraTag::empty && strip[0]->getButtonText() == "+"
                    && strip[0]->getTooltip().contains("Click to choose"), "D123 UI: the channel strip shows the empty ARA slot");
            // The slot's click: an empty slot opens the picker (it once opened the editor of no part).
            {
                int picker = 0, editor = 0;
                main.strip.onAraMenu = [&] { ++picker; };
                main.strip.onAraSlot = [&] { ++editor; };
                strip[0]->onClick();
                require(picker == 1 && editor == 0, "D123 UI: clicking the empty ARA slot in the channel strip opens the picker");
                main.strip.onAraMenu = [&main] { main.showTrackAraMenu(); };
                main.strip.onAraSlot = [&main] { main.openTrackAraEditor(); };
            }
            auto* header = chip(main, juce::String::fromUTF8("ARA: \xe2\x80\x94"));
            require(header != nullptr, "D123 UI: the audio track header shows its ARA chip");
            render(main, around(main, *strip[0], 8, 40), renders, "d123-strip-empty.png");
            render(main, around(main, *header, 260, 30), renders, "d123-header-empty.png");

            // ---- A project naming a plugin that is not installed: the slot and chip in danger ----
            juce::ValueTree(lead).setProperty("composerAraTrack", "VST3-VocAlign Ultra-missing", nullptr);
            juce::ValueTree(lead).setProperty("composerAraTrackName", "VocAlign Ultra", nullptr);
            main.refresh();
            UI::pump(50);
            const auto missing = session.trackAra(lead);
            require(missing.problem == "is not installed" && missing.name == "VocAlign Ultra", "D123 UI: the slot's plugin is missing");
            strip = slots(main, "ARA slot: VocAlign Ultra");
            require(strip.size() == 1 && static_cast<bool>(strip[0]->getProperties()["composerQuarantine"]) && style::araTag(*strip[0]) == style::AraTag::loaded
                    && strip[0]->getTooltip().contains("is not installed"), "D123 UI: a missing plugin's slot carries the danger mark and says why");
            require(chip(main, "ARA: VocAlign Ultra") != nullptr, "D123 UI: the header chip names the missing plugin");
            require(!main.commands.enabled(command::araTrackRender) && main.commands.enabled(command::araTrackRemove), "D123 UI: a missing plugin's slot can be removed, not rendered");
            render(main, around(main, *strip[0], 8, 40), renders, "d123-strip-missing.png");
            main.setSize(1400, 1100);
            main.setMixerOpen(true);
            main.editorHeight = 760;
            main.resized();
            UI::pump(50);
            const auto mixer = slots(main, "ARA slot: VocAlign Ultra");
            require(mixer.size() == 2, "D123 UI: the mixer strip shows the same ARA slot first in its inserts");
            require(session.removeTrackAra(lead, false).wasOk() && session.trackAra(lead).id.isEmpty(), "D123 UI: remove the missing plugin's slot");
            main.refresh();
            UI::pump(50);
            const auto emptyMixer = slots(main, "ARA slot: empty");
            require(emptyMixer.size() == 2, "D123 UI: both strips show the empty slot again");
            for (auto* slot : emptyMixer) if (slot->getParentComponent() != strip[0]->getParentComponent()) render(main, around(main, *slot, 6, 46), renders, "d123-mixer-empty.png");
            std::cout << "PASS: D123 UI (no plugin needed)\n";
            return 0;
        }

        const juce::File melodyneFile("/Library/Audio/Plug-Ins/VST3/Melodyne.vst3");
        juce::String plugin, name;
        if (melodyneFile.exists())
        {
            auto& plugins = AraUIChecks::engine().getPluginManager();
            plugins.setUsesSeparateProcessForScanning(false);
            for (auto* format : plugins.pluginFormatManager.getFormats())
                if (format->getName() == "VST3")
                {
                    juce::OwnedArray<juce::PluginDescription> found;
                    plugins.knownPluginList.scanAndAddFile(melodyneFile.getFullPathName(), true, found, *format);
                }
            for (const auto& p : session.araPlugins()) if (p.name.containsIgnoreCase("Melodyne")) { plugin = p.id; name = p.name; }
        }
        if (plugin.isEmpty()) { std::cout << "SKIP: D123 UI loaded slot (Melodyne is not installed)\n"; return 77; }

        // ---- Set Track ARA Plugin: Commands search offers it per plugin; the slot, the chip, no follower badge ----
        require(session.selectPart(verse) && main.commands.enabled(command::araTrackSet), "D123 UI: an audio track can take an ARA plugin");
        main.showCommandPalette();
        main.commandPalette->searchField.setText("set track ara", false);
        main.commandPalette->searchField.onTextChange();
        {
            const auto& offers = main.commandPalette->offerMatches();
            require(std::any_of(offers.begin(), offers.end(), [&](const auto& o) { return o.name == "Set Track ARA Plugin: " + name; }),
                    "D123 UI: Commands search offers Set Track ARA Plugin per plugin");
        }
        main.dismissCommandPalette();
        main.setTrackAraPlugin(plugin);
        UI::pump(300);
        require(session.trackAra(lead).id == plugin && session.trackAra(lead).followers == 2, "D123 UI: both parts follow the slot");
        require(main.arrangement.audioPartTooltip(verse) == session.partName(verse) + juce::String::fromUTF8(" · ARA: ") + name + " (track)",
                "D123 UI: a follower's tooltip names the track's plugin");
        require(main.commands.enabled(command::araTrackRender) && main.commands.enabled(command::araTrackRemove) && !main.commands.enabled(command::araFollowTrack),
                "D123 UI: a loaded slot can be rendered or removed; followers cannot follow again");
        main.refresh();
        UI::pump(100);
        auto strip = slots(main, "ARA slot: " + name);
        require(strip.size() == 1 && style::araTag(*strip[0]) == style::AraTag::loaded && !static_cast<bool>(strip[0]->getProperties()["composerQuarantine"])
                && strip[0]->getButtonText() == name, "D123 UI: the strip's slot shows the plugin");
        auto* header = chip(main, "ARA: " + name);
        require(header != nullptr, "D123 UI: the header chip names the plugin");
        // ---- Remove ARA on one part excludes it; the part menu offers Follow Track ARA ----
        require(session.selectPart(chorus) && session.removeAra({ chorus }).wasOk() && hasRow(main.arrangement.partMenu(chorus), command::araFollowTrack)
                && main.commands.enabled(command::araFollowTrack), "D123 UI: an excluded part offers Follow Track ARA");
        UI::pump(200);
        main.refresh();
        UI::pump(100);
        render(main, around(main, *slots(main, "ARA slot: " + name)[0], 8, 40), renders, "d123-strip-loaded.png");
        render(main, around(main, *chip(main, "ARA: " + name), 260, 30).withLeft(0).withRight(1000), renders, "d123-header-loaded.png");
        require(main.commands.invoke(command::araFollowTrack) && session.audioPart(chorus)->araFollowsTrack, "D123 UI: Follow Track ARA through the registry");
        UI::pump(200);
        main.closeAraEditor();
        UI::pump(100);
        std::cout << "PASS: D123 UI loaded slot\n";
        return 0;
    }
};
}
