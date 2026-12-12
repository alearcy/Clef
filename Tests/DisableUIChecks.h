#pragma once
#include "FreezeUIChecks.h"
#include "TrackDisable.h"

namespace composer
{
// D83 in the real window: the three commands (registry, no default key, Commands search, availability), the disable
// button of headers, visual folder rows and mixer strips in its four states (enabled, disabled, disabled by a
// folder, unavailable), the track and folder menu rows, the button's click, the dimmed slot labels and the refusal
// to open a disabled track's plugin. Renders the approved boards' real components when asked.
struct DisableUIChecks
{
    using UI = AudioEditingUIChecks;
    static void collect(juce::Component& root, std::vector<style::DisableButton*>& found)
    {
        for (auto* child : root.getChildren())
        {
            if (auto* button = dynamic_cast<style::DisableButton*>(child)) found.push_back(button);
            collect(*child, found);
        }
    }
    static std::vector<style::DisableButton*> shown(juce::Component& root)
    {
        std::vector<style::DisableButton*> all, visible;
        collect(root, all);
        for (auto* b : all) if (b->isVisible() && b->getParentComponent()->isVisible() && !b->getBounds().isEmpty()) visible.push_back(b);
        return visible;
    }
    // Enabled (quiet), disabled (lit), by a folder, unavailable.
    struct Counts { int enabled = 0, disabled = 0, byFolder = 0, unavailable = 0; };
    static Counts count(juce::Component& root)
    {
        Counts c;
        for (auto* b : shown(root))
        {
            if (b->isByFolder()) ++c.byFolder;
            else if (!b->isEnabled()) ++c.unavailable;
            else if (b->getToggleState()) ++c.disabled;
            else ++c.enabled;
        }
        return c;
    }
    static juce::String label(const juce::PopupMenu& menu, int id)
    {
        for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
            if (it.getItem().itemID == id) return it.getItem().text + (it.getItem().isEnabled ? "" : " (off)");
        return {};
    }
    static void run(const juce::File& directory, const juce::File& renders)
    {
        const auto sources = directory.getChildFile("DisableUISources");
        sources.createDirectory();
        MainComponent main(directory.getChildFile("DisableUI"));
        main.setSize(1400, 900);
        auto& session = main.session;
        auto& engine = *tracktion::Engine::getEngines()[0];
        engine.getPluginManager().createPluginInstance = [](const juce::PluginDescription& d, double, int, juce::String&)
            -> std::unique_ptr<juce::AudioPluginInstance> { return std::make_unique<FreezeUIChecks::PassEffect>(d.uniqueId); };
        require(session.newComposition().wasOk(), "D83 UI fixture");
        for (int id : { command::disableTrack, command::enableTrack, command::toggleTrackEnabled })
            require(main.commands.find(id) != nullptr && main.commands.shortcut(id).isEmpty(), "D83 UI: the disable commands are registered, with no default key");
        require(main.commands.search("disable").size() >= 2 && main.commands.search("enable").size() >= 3, "D83 UI: Commands search finds them");

        const auto track = [&](const juce::String& name, juce::Colour colour) {
            require(session.addAudioTrack().wasOk() && session.renameTrack(session.selectedTrackIdentity(), name).wasOk()
                    && session.setTrackColour(session.selectedTrackIdentity(), colour).wasOk(), "D83 UI: a track");
            const auto t = session.selectedTrackIdentity();
            main.importAudioFiles({ AudioEditingChecks::writeWave(sources.getChildFile(name + ".wav"), 48000, 2, 3.0, 0.3f) }, t, 0);
            UI::settle(main);
            return t;
        };
        const auto violins = track("Violins I", juce::Colour(0xff4a6ba8)), violas = track("Violas", juce::Colour(0xff4a6ba8));
        const auto horns = track("Horns", juce::Colour(0xffa8703a)), cello = track("Solo Cello", juce::Colour(0xffb06a7c));
        juce::PluginDescription eq;
        FreezeUIChecks::PassEffect(0xD813).fillInPluginDescription(eq);
        require(session.loadEffect(eq, horns).wasOk(), "D83 UI: an insert on Horns");
        require(session.createFolder("Strings", { violins, violas }).wasOk(), "D83 UI: a Strings folder");
        const auto strings = session.folders().front().id;
        const auto indexOf = [&](const juce::ValueTree& t) { for (int i = 0; i < session.trackNames().size(); ++i) if (session.trackIdentity(i) == t) return i; return -1; };
        const auto select = [&](std::initializer_list<juce::ValueTree> tracks)
        {
            bool first = true;
            for (const auto& t : tracks) { require(session.selectTrack(indexOf(t), !first), "D83 UI: select a track"); first = false; }
            session.selectFolder({});
            main.refresh();
        };
        main.refresh();
        UI::pump(50);

        // Every row but the master carries the button, all quiet.
        {
            const auto c = count(main.arrangement);
            require(c.enabled >= 6 && c.disabled == 0 && c.byFolder == 0, ("D83 UI: a quiet disable button on every row but the master: " + juce::String(c.enabled)).toRawUTF8());
        }
        select({ horns });
        require(main.commands.enabled(command::disableTrack) && main.commands.enabled(command::toggleTrackEnabled) && !main.commands.enabled(command::enableTrack),
                "D83 UI: an enabled track can be disabled, not enabled");
        require(label(main.arrangement.trackMenu(horns), command::toggleTrackEnabled) == "Disable Track", "D83 UI: the track menu reads Disable Track");

        // The header button disables the clicked track.
        {
            style::DisableButton* hornsButton = nullptr;
            for (auto* b : shown(main.arrangement)) if (b->getTitle().startsWith("Horns")) hornsButton = b;
            require(hornsButton != nullptr, "D83 UI: Horns has a disable button");
            hornsButton->triggerClick();
            UI::pump(50);
        }
        require(session.trackDisabled(horns) && session.undoDescription() == "Disable track", "D83 UI: the header button disables the track, one undo step");
        main.refresh();
        UI::pump(50);
        require(count(main.arrangement).disabled == 1, "D83 UI: one lit disable button");
        require(main.commands.enabled(command::enableTrack) && label(main.arrangement.trackMenu(horns), command::toggleTrackEnabled) == "Enable Track",
                "D83 UI: a disabled track can be enabled; the menu reads Enable Track");
        // Its plugin slots say off, and opening one is refused.
        select({ horns });
        UI::pump(50);
        bool offLabel = false;
        std::function<void(juce::Component&)> find = [&](juce::Component& c)
        {
            for (auto* child : c.getChildren())
            {
                if (auto* b = dynamic_cast<juce::Button*>(child); b != nullptr && b->getButtonText().contains("EQ") && b->getButtonText().endsWith(juce::String::fromUTF8("\xc2\xb7 off")))
                    offLabel = true;
                find(*child);
            }
        };
        find(main.strip);
        require(offLabel, "D83 UI: the channel strip's insert reads off");
        require(session.showEffectEditor(0, horns).getErrorMessage() == trackDisable::message, "D83 UI: its insert cannot be opened");
        main.openEffectEditor(0);
        UI::pump(50);

        // A folder: its row button disables its members; their buttons are then by folder.
        require(label(main.arrangement.folderMenu(strings), 6) == "Disable Folder", "D83 UI: the folder menu reads Disable Folder");
        {
            style::DisableButton* folderButton = nullptr;
            for (auto* b : shown(main.arrangement)) if (b->getTitle().startsWith("Strings")) folderButton = b;
            require(folderButton != nullptr, "D83 UI: the visual folder row has a disable button");
            folderButton->triggerClick();
            UI::pump(50);
        }
        main.refresh();
        UI::pump(50);
        require(session.folderDisabled(strings) && session.trackDisabled(violins) && session.trackDisabled(violas), "D83 UI: the folder button disables its members");
        {
            const auto c = count(main.arrangement);
            require(c.byFolder == 2 && c.disabled == 2, ("D83 UI: two members by folder, the folder and Horns lit: " + juce::String(c.byFolder) + ", " + juce::String(c.disabled)).toRawUTF8());
        }
        require(label(main.arrangement.folderMenu(strings), 6) == "Enable Folder", "D83 UI: the folder menu reads Enable Folder");
        require(label(main.arrangement.trackMenu(violins), command::toggleTrackEnabled).endsWith("(off)"), "D83 UI: a member's own row is unavailable");
        // A frozen track's button is unavailable.
        select({ cello });
        require(main.commands.invoke(command::freezeTrack), "D83 UI: freeze Solo Cello");
        for (int i = 0; i < 1500 && main.rendering; ++i) UI::pump(20);
        main.refresh();
        UI::pump(50);
        require(session.trackFrozen(cello) && !main.commands.enabled(command::disableTrack), "D83 UI: a frozen track cannot be disabled");
        require(count(main.arrangement).unavailable >= 1, "D83 UI: its disable button is unavailable");

        // The mixer strips show the same four states.
        main.setMixerOpen(true);
        main.refresh();
        UI::pump(80);
        {
            const auto c = count(main.mixer);
            require(c.disabled >= 1 && c.byFolder == 2 && c.unavailable >= 1 && c.enabled >= 1,
                    ("D83 UI: the mixer shows the four states: " + juce::String(c.enabled) + " " + juce::String(c.disabled) + " "
                     + juce::String(c.byFolder) + " " + juce::String(c.unavailable)).toRawUTF8());
        }
        if (renders != juce::File())
        {
            renders.createDirectory();
            UI::write(main.mixer.createComponentSnapshot(main.mixer.getLocalBounds().withWidth(std::min(main.mixer.getWidth(), 900))), renders.getChildFile("disable-mixer.png"));
            main.showView(MainComponent::CentreView::editor);
            select({ horns });
            UI::pump(50);
            main.setSize(1400, 1300);
            main.refresh();
            UI::pump(80);
            UI::write(main.arrangement.createComponentSnapshot(main.arrangement.getLocalBounds().withTrimmedTop(150).withHeight(330).withWidth(1000)),
                      renders.getChildFile("disable-headers.png"));
            UI::write(main.strip.createComponentSnapshot(main.strip.getLocalBounds()), renders.getChildFile("disable-strip.png"));
        }
        // The toggle on a mixed selection disables the enabled one; on disabled ones it enables them.
        select({ horns });
        require(main.commands.invoke(command::toggleTrackEnabled) && !session.trackDisabled(horns), "D83 UI: Toggle Track Enabled enables a disabled track");
        require(main.commands.invoke(command::toggleTrackEnabled) && session.trackDisabled(horns), "D83 UI: and disables it again");
        engine.getPluginManager().createPluginInstance = {};
        std::cout << "D83 disable in the window PASS\n";
    }
};
}
