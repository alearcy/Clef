#pragma once
// D149: the icons of tracks and folders: set, removed and taken from names over several tracks in one undo step, kept by
// save, templates, presets and import, an unknown identifier kept; then the real window: menus, commands, the picker,
// the double-click, the four places and the snapshots compared with the approved mockup.
#include "ArrangementTimeline.h"
#include "AudioEditingUIChecks.h"
#include "ImportSessionChecks.h"
#include "SettingsPanel.h"
#include "TrackIconPicker.h"
#include "TrackIcons.h"

namespace composer
{
struct TrackIconChecks
{
    using UI = AudioEditingUIChecks;
    static juce::ValueTree named(const ProjectSession& s, const juce::String& name)
    {
        for (int i = 0; i < s.trackNames().size(); ++i) if (s.trackName(s.trackIdentity(i)) == name) return s.trackIdentity(i);
        return {};
    }
    static juce::String folderNamed(const ProjectSession& s, const juce::String& name)
    {
        for (const auto& folder : s.folders()) if (folder.name == name) return folder.id;
        return {};
    }

    static void model(const juce::File& directory)
    {
        const auto file = directory.getChildFile("Icons.clefproject"), copy = directory.getChildFile("Icons copy.clefproject");
        juce::File structure;
        juce::ValueTree preset;
        {
            ProjectSession s(directory.getChildFile("Icons"));
            s.setTemplateLibraryRoot(directory.getChildFile("Templates"));
            require(s.newComposition().wasOk() && s.addTrack().wasOk() && s.addAudioTrack().wasOk() && s.addFxTrack().wasOk(), "D149: tracks of each kind");
            const auto violins = s.trackIdentity(0), horns = s.trackIdentity(1), field = s.trackIdentity(2), fx = s.fxTracks().front();
            require(s.renameTrack(violins, "Violins").wasOk() && s.renameTrack(horns, "Horns").wasOk() && s.renameTrack(field, "Field").wasOk(), "D149: named");
            require(s.createFolder("Strings", { violins, horns }).wasOk(), "D149: a folder");
            const auto folder = s.folders().front().id;
            require(trackIcons::read(violins).isEmpty() && s.folder(folder).icon.isEmpty(), "D149: no icon by default");
            require(s.iconTargets({ violins, field, fx, s.masterTrackIdentity() }, {}).size() == 2 && s.iconTargets({ fx }, {}).empty()
                    && s.iconTargets({}, folder).size() == 1 && s.iconTargets({}, "F99").empty(), "D149: MIDI and audio tracks and folders only");
            const auto targets = s.iconTargets({ violins, horns, field }, {});
            require(s.save(file).wasOk() && !s.isModified(), "D149: a clean project");
            require(s.setTrackIcons(targets, { "violin.ensemble", "horn.ensemble", "microphone" }).wasOk() && s.isModified(), "D149: three icons");
            require(trackIcons::read(violins) == "violin.ensemble" && trackIcons::read(field) == "microphone", "D149: each its own");
            require(s.undo() && trackIcons::read(violins).isEmpty() && trackIcons::read(horns).isEmpty() && trackIcons::read(field).isEmpty(), "D149: one undo step for all");
            require(s.redo() && trackIcons::read(horns) == "horn.ensemble", "D149: and redo");
            require(s.setTrackIcons(s.iconTargets({}, folder), { "strings" }).wasOk() && s.folder(folder).icon == "strings", "D149: a folder's icon");
            require(s.setTrackIcons({ field }, { "" }).wasOk() && !field.hasProperty(trackIcons::property), "D149: removed, not left empty");
            require(s.undo() && trackIcons::read(field) == "microphone", "D149: removal undoes");
            require(s.setTrackIcons(s.iconTargets({ field }, {}), { "theremin.v9" }).wasOk(), "D149: an identifier from a later version");
            require(s.setTrackIcons({}, {}).failed(), "D149: nothing selected is refused");
            require(s.save(file).wasOk() && s.saveAsTemplate("Film", "Icons", false, ProjectSession::TemplateClash::fail, &structure).wasOk(), "D149: saved, and as a template");
            preset = s.trackPreset(violins, folder);
            require(preset.isValid(), "D149: the folder as a preset");
        }
        const auto kept = [](ProjectSession& s, const char* what)
        {
            const auto folder = folderNamed(s, "Strings");
            require(trackIcons::read(named(s, "Violins")) == "violin.ensemble" && trackIcons::read(named(s, "Horns")) == "horn.ensemble" && s.folder(folder).icon == "strings", (juce::String("D149: the icons follow ") + what).toRawUTF8());
        };
        ProjectSession s(directory.getChildFile("Icons2"));
        require(s.open(file).wasOk(), "D149: reopened");
        kept(s, "save and open");
        require(trackIcons::read(named(s, "Field")) == "theremin.v9" && style::trackIcon::find("theremin.v9") == nullptr, "D149: an unknown identifier is kept");
        require(s.save(copy).wasOk() && s.newComposition().wasOk(), "D149: saved again");
        require(s.open(copy).wasOk() && trackIcons::read(named(s, "Field")) == "theremin.v9", "D149: and survives another save");
        require(s.newFromTemplate(structure).wasOk(), "D149: from the template");
        kept(s, "a template");
        require(s.newComposition().wasOk() && s.loadTrackPreset(preset, 0).wasOk(), "D149: the preset loads");
        kept(s, "a track preset");
        require(s.newComposition().wasOk(), "D149: a target for the import");
        std::vector<ImportRow> rows;
        require(s.readImportSource(file, rows).wasOk(), "D149: the source is read");
        ImportChoice choice;
        choice.mixer = false;
        for (const auto& row : rows) if (row.kind != "FX") choice.rows.insert(row.id);
        require(s.importFromSession(file, choice, 0, {}).wasOk(), "D149: imported without the mixer");
        kept(s, "an import");
    }

    static void run(const juce::File& directory, const juce::File& renders)
    {
        directory.createDirectory();
        model(directory);

        style::LookAndFeel look;
        juce::LookAndFeel::setDefaultLookAndFeel(&look);
        struct Reset { ~Reset() { style::setTheme(style::Theme::dark); juce::LookAndFeel::setDefaultLookAndFeel(nullptr); } } reset;
        {
            ProjectSession session(directory.getChildFile("Closing"));
            Arrangement arrangement(session);
            arrangement.setSize(1000, 600);
            arrangement.chooseIconFor(session.trackIdentity(0), { 10, 10, 16, 16 });
            require(arrangement.openIconPicker() != nullptr && juce::ModalComponentManager::getInstance()->getNumModalComponents() == 1, "D149 UI: a picker on its own arrangement");
        }
        require(juce::ModalComponentManager::getInstance()->getNumModalComponents() == 0, "D149 UI: an open picker closes with its project");
        UI::pump(50);
        MainComponent main(directory.getChildFile("Window"));
        auto& s = main.session;
        auto& a = main.arrangement;
        require(s.newComposition().wasOk(), "D149 UI: a composition");
        const juce::StringArray names { "Violins I Legato", "Violins II Legato", "Violas Legato", "Solo Cello", "Basses", "Flutes 1-2", "Horns 1-4", "Timpani", "Modular Drone" };
        while (s.trackNames().size() < names.size() + 1) require(s.addTrack().wasOk(), "D149 UI: MIDI tracks"); // the master too
        for (int i = 0; i < names.size(); ++i) require(s.renameTrack(s.trackIdentity(i), names[i]).wasOk(), "D149 UI: named");
        require(s.addAudioTrack().wasOk() && s.renameTrack(s.selectedTrackIdentity(), "Dialogue").wasOk() && s.addFxTrack().wasOk(), "D149 UI: an audio track and an FX return");
        std::vector<juce::ValueTree> all;
        for (int i = 0; i < names.size(); ++i) all.push_back(named(s, names[i]));
        const auto dialogue = named(s, "Dialogue");
        require(s.createFolder("Strings", { all[0], all[1], all[2] }).wasOk(), "D149 UI: a folder");
        const auto folder = folderNamed(s, "Strings");
        main.setSize(1500, 1000);
        UI::pump(50);
        main.refresh();
        juce::String status;
        a.onStatus = [&status](juce::String text) { status = text; };

        // ---- Commands: registered, no default key, in step with the selection ----
        for (const int id : { command::chooseTrackIcon, command::trackIconFromName, command::removeTrackIcon })
            require(main.commands.find(id) != nullptr && main.commands.find(id)->category == "Track" && main.commands.shortcut(id).isEmpty(), "D149 UI: registered, unbound");
        const auto found = main.commands.search("track icon");
        for (const int id : { command::chooseTrackIcon, command::trackIconFromName, command::removeTrackIcon })
            require(std::find(found.begin(), found.end(), id) != found.end(), "D149 UI: Commands search finds them");
        const auto select = [&](const std::vector<juce::ValueTree>& tracks)
        {
            s.selectTrack(UI::indexOf(s, tracks.front()));
            for (size_t i = 1; i < tracks.size(); ++i) s.selectTrack(UI::indexOf(s, tracks[i]), true);
            main.refresh();
        };
        select({ s.fxTracks().front() });
        require(!main.commands.enabled(command::chooseTrackIcon), "D149 UI: unavailable on an FX return");
        auto chosen = all;
        chosen.push_back(dialogue);
        select(chosen);
        require(s.selectedTrackIdentities().size() == chosen.size() && main.commands.enabled(command::trackIconFromName), "D149 UI: ten tracks selected");
        const juce::KeyPress key('i', juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier | juce::ModifierKeys::shiftModifier, 0);
        main.commands.manager.getKeyMappings()->addKeyPress(command::trackIconFromName, key);
        const auto dialogueIcon = [&] { return trackIcons::read(dialogue); };
        require(main.commands.dispatch(key), "D149 UI: an assigned keystroke");
        require(trackIcons::read(all[0]) == "violin.ensemble" && trackIcons::read(all[3]) == "cello" && trackIcons::read(all[4]) == "doubleBass.ensemble"
                && trackIcons::read(all[5]) == "flute.ensemble" && trackIcons::read(all[6]) == "horn.ensemble" && trackIcons::read(all[7]) == "timpani"
                && trackIcons::read(all[8]) == "modularSynth" && dialogueIcon() == "dialogue" && status == "Icon set from 10 names.", "D149 UI: icons from ten names");
        require(s.undo() && trackIcons::read(all[0]).isEmpty() && trackIcons::read(all[8]).isEmpty() && s.redo(), "D149 UI: one undo step");
        require(s.renameTrack(all[8], "Xyzzy").wasOk(), "D149 UI: a name nobody knows");
        select({ all[7], all[8] });
        require(main.commands.invoke(command::trackIconFromName) && trackIcons::read(all[8]) == "modularSynth" && status == "Icon set from 1 name; 1 name not recognised.", "D149 UI: an unknown name keeps its icon and is counted");
        require(s.renameTrack(all[8], "Modular Drone").wasOk(), "D149 UI: renamed back");

        // ---- Menus: after the colours, plural for several tracks, none on routing channels ----
        const auto labels = [](const juce::PopupMenu& menu)
        {
            juce::StringArray result;
            for (juce::PopupMenu::MenuItemIterator it(menu, true); it.next();) result.add(it.getItem().text);
            return result;
        };
        const auto several = labels(a.trackMenu(all[7]));
        require(several.contains(juce::String::fromUTF8("Track Icons…")) && several.contains("Track Icons from Names")
                && several.indexOf("Remove Track Icons") > several.indexOf("Random Track Colours") && several.indexOf("Remove Track Icons") < several.indexOf("Play and Record"), "D149 UI: the menu for several tracks");
        select({ dialogue });
        require(labels(a.trackMenu(dialogue)).contains(juce::String::fromUTF8("Track Icon…")) && !labels(a.trackMenu(s.fxTracks().front())).contains(juce::String::fromUTF8("Track Icon…")), "D149 UI: one track; none on an FX return");
        require(labels(a.folderMenu(folder)).contains(juce::String::fromUTF8("Folder Icon…")) && labels(a.folderMenu(folder)).contains("Remove Folder Icon"), "D149 UI: the folder menu");
        s.selectFolder(folder);
        require(main.commands.invoke(command::trackIconFromName) && s.folder(folder).icon == "strings", "D149 UI: the command on the selected folder");
        select({ dialogue });
        require(main.commands.invoke(command::removeTrackIcon) && dialogueIcon().isEmpty(), "D149 UI: removed");

        // ---- The header: icon, tooltip, double-click ----
        main.refresh();
        auto& timeline = *a.timeline;
        const auto rowOf = [&](const juce::ValueTree& track)
        {
            for (int r = 0; r < static_cast<int>(timeline.rows.size()); ++r)
                if (const auto& row = timeline.rows[static_cast<size_t>(r)]; !row.isFolder && row.laneOf < 0 && s.trackIdentity(row.track) == track) return r;
            return -1;
        };
        int folderRow = -1;
        for (int r = 0; r < static_cast<int>(timeline.rows.size()); ++r) if (timeline.rows[static_cast<size_t>(r)].isFolder) folderRow = r;
        require(timeline.shownHeaderIcon(rowOf(all[0])) == "violin.ensemble" && timeline.shownHeaderIcon(folderRow) == "strings" && timeline.shownHeaderIcon(rowOf(dialogue)).isEmpty()
                && timeline.headerIconArea(rowOf(s.fxTracks().front())).isEmpty() && timeline.headerIconArea(rowOf(all[0])).getWidth() == 16.0f, "D149 UI: the headers' icons");
        require(s.setTrackIcons({ dialogue }, { "theremin.v9" }).wasOk() && timeline.shownHeaderIcon(rowOf(dialogue)).isEmpty() && s.undo(), "D149 UI: an unknown identifier shows the kind glyph");
        const auto doubleClick = [&](int row, juce::Point<float> at)
        {
            juce::ignoreUnused(row);
            timeline.mouseDoubleClick(UI::event(timeline, at, juce::ModifierKeys::leftButtonModifier, 2));
        };
        const auto picker = [&] { return dynamic_cast<TrackIconPicker*>(a.openIconPicker()); };
        select({ all[3] });
        doubleClick(rowOf(all[3]), timeline.headerIconArea(rowOf(all[3])).getCentre());
        require(picker() != nullptr && !timeline.nameEditor.isVisible(), "D149 UI: a double-click on the icon opens the picker");

        // ---- The picker: families, search, arrows, one click for every selected track ----
        const juce::Component::SafePointer<juce::Component> opened(picker());
        require(picker()->shownIcons().size() == 225 && picker()->pointedIcon() == "cello", "D149 UI: the whole set, on the track's icon");
        if (renders != juce::File())
        {
            renders.createDirectory();
            for (const auto theme : { style::Theme::dark, style::Theme::light, style::Theme::grey })
            {
                style::setTheme(theme);
                picker()->sendLookAndFeelChange();
                UI::write(picker()->getParentComponent()->createComponentSnapshot(picker()->getParentComponent()->getLocalBounds(), true, 2.0f), renders.getChildFile("track-icon-picker-" + style::themeKey(theme) + ".png"));
            }
            style::setTheme(style::Theme::dark);
        }
        picker()->selectFamily(3);
        require(picker()->shownIcons().size() == 14 && picker()->shownIcons()[0] == "horn" && picker()->shownIcons()[1] == "horn.ensemble", "D149 UI: Brass, each instrument then its ensemble");
        picker()->setSearch("viole");
        require(picker()->shownIcons().contains("viola") && picker()->shownIcons().contains("viola.ensemble") && !picker()->shownIcons().contains("violin"), "D149 UI: the search in Italian");
        picker()->setSearch("nothing like this");
        require(picker()->shownIcons().isEmpty() && picker()->handleKey(juce::KeyPress(juce::KeyPress::returnKey)) && opened != nullptr, "D149 UI: Return without a match changes nothing");
        picker()->selectFamily(0);
        picker()->setSearch({});
        const auto down = juce::KeyPress(juce::KeyPress::downKey), right = juce::KeyPress(juce::KeyPress::rightKey);
        require(picker()->handleKey(down) && picker()->pointedIcon() == "violin" && picker()->handleKey(right) && picker()->pointedIcon() == "violin.ensemble"
                && picker()->handleKey(down) && picker()->pointedIcon() == "harp.ensemble" && picker()->handleKey(down) && picker()->pointedIcon() == "piccolo.ensemble", "D149 UI: the arrows move by cells and rows, across families");
        require(picker()->handleKey(juce::KeyPress(juce::KeyPress::returnKey)) && trackIcons::read(all[3]) == "piccolo.ensemble", "D149 UI: Return applies");
        UI::pump(400);
        require(opened == nullptr && picker() == nullptr, "D149 UI: and closes");
        require(s.undo() && trackIcons::read(all[3]) == "cello", "D149 UI: one undo step");
        select({ all[0], all[1], all[2] });
        require(main.commands.invoke(command::chooseTrackIcon) && picker() != nullptr, "D149 UI: the command opens it");
        picker()->onChoose("star");
        require(trackIcons::read(all[0]) == "star" && trackIcons::read(all[2]) == "star" && s.undo() && trackIcons::read(all[2]) == "viola.ensemble", "D149 UI: one icon for every selected track, one undo step");
        if (auto* box = picker()->findParentComponentOfClass<juce::CallOutBox>()) box->dismiss();
        UI::pump(400);
        require(picker() == nullptr && trackIcons::read(all[0]) == "violin.ensemble", "D149 UI: dismissed without a change");

        // ---- The four places, each on and off, applied at once and saved ----
        select({ all[0] });
        s.setMixerShown(true);
        main.resized();
        main.refresh();
        auto& settings = s.applicationSettings();
        const auto snapshot = [&](const juce::String& name, juce::Component& component, juce::Rectangle<int> area)
        {
            if (renders != juce::File()) UI::write(component.createComponentSnapshot(area, true, 2.0f), renders.getChildFile(name + ".png"));
        };
        const auto image = [](juce::Component& component) { return component.createComponentSnapshot(component.getLocalBounds()); };
        const auto same = [](const juce::Image& x, const juce::Image& y)
        {
            if (x.getBounds() != y.getBounds()) return false;
            for (int j = 0; j < x.getHeight(); ++j) for (int i = 0; i < x.getWidth(); ++i) if (x.getPixelAt(i, j) != y.getPixelAt(i, j)) return false;
            return true;
        };
        main.showSettings(MainComponent::settingsAppearance);
        UI::pump(50);
        auto* panel = main.settingsWindow ? dynamic_cast<SettingsPanel*>(main.settingsWindow->getContentComponent()) : nullptr;
        require(panel != nullptr, "D149 UI: the Appearance page");
        std::vector<juce::ToggleButton*> boxes;
        const std::function<void(juce::Component&)> visit = [&](juce::Component& c)
        {
            if (auto* box = dynamic_cast<juce::ToggleButton*>(&c); box != nullptr && c.getTitle().startsWith("Track icons: ")) boxes.push_back(box);
            for (auto* child : c.getChildren()) visit(*child);
        };
        visit(*panel);
        require(boxes.size() == 4 && std::all_of(boxes.begin(), boxes.end(), [](auto* box) { return box->getToggleState() && box->getHeight() == style::metrics::controlHeight; }), "D149 UI: four checkboxes, all on");
        for (const auto theme : { style::Theme::dark, style::Theme::light, style::Theme::grey })
        {
            style::setTheme(theme);
            main.refresh();
            UI::pump(20);
            snapshot("track-icons-headers-" + style::themeKey(theme), timeline, juce::Rectangle<int>(a.viewport.getViewPositionX(), 0, 460, timeline.top(rowOf(dialogue)) + timeline.height(rowOf(dialogue)) + 2));
            snapshot("track-icons-mixer-" + style::themeKey(theme), main.mixer, main.mixer.getLocalBounds().withWidth(std::min(980, main.mixer.getWidth())));
            snapshot("track-icons-strip-" + style::themeKey(theme), main.strip, main.strip.getLocalBounds().withHeight(120));
            snapshot("track-icons-settings-" + style::themeKey(theme), *panel, panel->getLocalBounds());
        }
        style::setTheme(style::Theme::dark);
        main.refresh();
        juce::Component* surfaces[] { &timeline, &timeline, &main.mixer, &main.strip };
        for (size_t i = 0; i < boxes.size(); ++i)
        {
            const auto before = image(*surfaces[i]);
            boxes[i]->setToggleState(false, juce::dontSendNotification);
            boxes[i]->onClick();
            require(!same(before, image(*surfaces[i])) && settings.getIntValue(trackIcons::settingKey, 15) == (15 & ~(1 << i)), ("D149 UI: " + boxes[i]->getButtonText() + " off, at once and saved").toRawUTF8());
            boxes[i]->setToggleState(true, juce::dontSendNotification);
            boxes[i]->onClick();
            require(same(before, image(*surfaces[i])) && settings.getIntValue(trackIcons::settingKey, 0) == 15, ("D149 UI: " + boxes[i]->getButtonText() + " on again").toRawUTF8());
        }
        // Headers off: the double-click on the glyph renames, as before D149.
        require(trackIcons::show(settings, trackIcons::headers, false).wasOk(), "D149 UI: headers off");
        doubleClick(rowOf(all[3]), timeline.headerIconArea(rowOf(all[3])).getCentre());
        require(picker() == nullptr && timeline.nameEditor.isVisible(), "D149 UI: with headers off the double-click renames");
        timeline.cancel();
        require(trackIcons::show(settings, trackIcons::headers, true).wasOk(), "D149 UI: headers on");
        main.settingsWindow.reset();
        std::cout << "PASS: D149 track icons\n";
    }
};
}
