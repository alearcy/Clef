#pragma once
#include "RackPresetChecks.h"

// D94: the Browser: track presets through a file, folder presets, reconnection by name, plugins dropped
// from the browser, and the panel in the right dock.
namespace composer
{
struct BrowserChecks
{
// The hosted test effect inside the track's first rack.
static PresetTestEffect* effectOnTrack(ProjectSession& session, const juce::ValueTree& track)
{
    const auto racks = session.racks(track);
    if (racks.empty()) return nullptr;
    const auto* node = RackPresetChecks::nodeNamed(racks.front(), "D59.5 test effect");
    return node != nullptr ? RackPresetChecks::effectIn(racks.front().id, node->id) : nullptr;
}

static void runPresets(const juce::File& directory)
{
    const auto root = directory.getChildFile("TrackLibrary");
    juce::File saved, folderFile;
    {
        ProjectSession session(directory.getChildFile("TrackPresets"));
        RackPresetChecks::hostTestEffect(true);
        const auto violins = session.trackIdentity(0);
        require(session.renameTrack(violins, "Violins I").wasOk() && session.setTrackColour(violins, juce::Colour(0xff4a6ba8)).wasOk(),
            "D94: name and colour the track");
        require(session.addRack(violins).wasOk() && session.addRackPlugin(session.racks(violins).front().id, RackPresetChecks::testEffect(), { 0.5f, 0.5f }).wasOk(),
            "D94: a rack with the test effect");
        require(effectOnTrack(session, violins) != nullptr, "D94: the effect is hosted");
        effectOnTrack(session, violins)->text = "Violins I room";
        require(session.setTrackGainDb(violins, -4.0).wasOk() && session.setTrackPan(violins, 0.3).wasOk()
            && session.setTrackState({ violins }, false, true).wasOk(), "D94: fader, pan and mute");
        require(session.addFxTrack().wasOk(), "D94: an FX return");
        const auto hall = session.fxTracks().front();
        require(session.renameTrack(hall, "Hall Long").wasOk(), "D94: named Hall Long");
        const auto bus = session.fxBuses().front().bus;
        require(session.setSend(violins, bus, true, -6.0, false).wasOk(), "D94: a post-fader send at -6 dB");

        // ---- One track through a file ---------------------------------------------------------
        const auto preset = session.trackPreset(violins);
        require(preset.hasType(ProjectSession::trackPresetType) && preset["kind"] == "track" && static_cast<int>(preset["count"]) == 1,
            "D94: a lone track saves as kind track");
        require(!preset.getChildWithName(te::IDs::TRACK).getChildWithName(te::IDs::MIDICLIP).isValid(), "D94: no parts in the preset");
        require(presetLibrary::save(root, "Strings", "Violins I", preset, presetLibrary::trackExtension).wasOk(), "D94: write it");
        saved = presetLibrary::fileFor(root, "Strings", "Violins I", presetLibrary::trackExtension);
        const auto listed = presetLibrary::presets(root, "Strings", presetLibrary::trackExtension);
        require(saved.existsAsFile() && listed.size() == 1 && listed[0].kind == "track"
            && ProjectSession::trackPresetCaption(listed[0].kind, listed[0].count) == "Track", "D94: listed from the file's head as Track");
        require(presetLibrary::presets(root, "Strings").empty(), "D94: track files never list as rack presets");

        const int before = session.trackNames().size();
        juce::StringArray missing;
        std::vector<juce::ValueTree> created;
        require(session.loadTrackPreset(presetLibrary::load(saved), 1, {}, &missing, &created).wasOk() && created.size() == 1
            && session.trackNames().size() == before + 1 && session.trackIdentity(1) == created[0], "D94: the preset loads before channel 1");
        const auto copy = created[0];
        require(copy != violins && session.trackName(copy) == "Violins I" && session.trackColour(copy) == session.trackColour(violins),
            "D94: a new channel with the name and colour");
        require(std::abs(session.trackGainDb(copy) + 4.0) < 0.05 && std::abs(session.trackPan(copy) - 0.3) < 0.01 && !session.trackMuted(copy),
            "D94: fader and pan come back, mute does not");
        require(effectOnTrack(session, copy) != nullptr && effectOnTrack(session, copy)->text == "Violins I room"
            && session.racks(copy).front().id != session.racks(violins).front().id, "D94: its own rack, with the plugin's state");
        const auto sends = session.sends(copy);
        require(missing.isEmpty() && sends.size() == 1 && sends[0].destination == "Hall Long" && std::abs(sends[0].levelDb + 6.0) < 0.05 && !sends[0].preFader,
            "D94: the send reconnects to Hall Long by name");
        require(session.undo() && session.trackNames().size() == before, "D94: one load is one undo step");
        require(session.redo() && session.trackNames().size() == before + 1 && session.undo(), "D94: redo brings it back");

        // ---- A bus folder with its tracks ---------------------------------------------------
        require(session.addTrack().wasOk() && session.addTrack().wasOk(), "D94: two more tracks");
        const int n = session.trackNames().size();
        std::vector<juce::ValueTree> members;
        for (int i = 0; i < n; ++i)
            if (session.trackName(session.trackIdentity(i)).startsWith("Track ")) members.push_back(session.trackIdentity(i));
        require(members.size() == 2 && session.createFolder("Strings", members).wasOk(), "D94: a folder of two");
        const auto folderID = session.trackFolder(members[0]);
        require(session.convertFolderToBus(folderID).wasOk() && session.folder(folderID).hasBus(), "D94: converted to a bus folder");
        const auto folderPreset = session.trackPreset({}, folderID);
        require(folderPreset["kind"] == "busfolder" && static_cast<int>(folderPreset["count"]) == 2
            && ProjectSession::trackPresetCaption("busfolder", 2) == juce::String::fromUTF8("Bus · 2"), "D94: a bus folder saves with its two tracks");
        require(session.trackPreset(session.folder(folderID).bus)["kind"] == "busfolder", "D94: the folder's bus saves its folder");
        require(presetLibrary::save(root, "Sections", "Strings Section", folderPreset, presetLibrary::trackExtension).wasOk(), "D94: write the folder");
        folderFile = presetLibrary::fileFor(root, "Sections", "Strings Section", presetLibrary::trackExtension);
        const auto foldersBefore = session.folders().size();
        created.clear();
        require(session.loadTrackPreset(presetLibrary::load(folderFile), 0, {}, nullptr, &created).wasOk() && created.size() == 3
            && session.folders().size() == foldersBefore + 1, "D94: the folder loads with its bus and both tracks");
        juce::String newFolder;
        for (const auto& info : session.folders()) if (info.id != folderID && info.name == "Strings") newFolder = info.id;
        const auto info = session.folder(newFolder);
        require(newFolder.isNotEmpty() && info.hasBus() && std::find(created.begin(), created.end(), info.bus) != created.end(),
            "D94: a new bus folder, its bus among the new channels");
        const auto newMembers = session.folderTracks(newFolder);
        require(newMembers.size() == 2 && session.trackOutputDestination(newMembers[0]) == info.bus && session.trackOutputDestination(newMembers[1]) == info.bus,
            "D94: the new members feed the new bus");
        require(session.folderTracks(folderID).size() == 2 && session.trackOutputDestination(members[0]) == session.folder(folderID).bus,
            "D94: the original folder is untouched");

        // ---- Plugins from the browser -------------------------------------------------------
        const auto insertsBefore = session.effectNames(violins).size();
        require(session.loadEffect(RackPresetChecks::testEffect(), violins, 0).wasOk() && session.effectNames(violins).size() == insertsBefore + 1
            && session.effectNames(violins)[0] == "D59.5 test effect" && session.racks(violins).size() == 1,
            "D94: an effect dropped before insert 1 is a normal insert there, not a rack");
        require(session.loadEffect(RackPresetChecks::testEffect(), violins).wasOk() && session.effectNames(violins).getReference(session.effectNames(violins).size() - 1) == "D59.5 test effect",
            "D94: dropped on the track it goes last");
        require(session.undo() && session.undo() && session.effectNames(violins).size() == insertsBefore, "D94: one undo step each");
        // A rack template on a new track: one undo step for the track and the rack.
        const int tracksBefore = session.trackNames().size();
        juce::String madeRack;
        require(session.addTrackWithRack(ProjectSession::rackTemplate("M/S EQ"), "M/S EQ", 1, {}, &madeRack).wasOk()
            && session.trackNames().size() == tracksBefore + 1 && session.trackName(session.trackIdentity(1)) == "M/S EQ"
            && session.racks(session.trackIdentity(1)).size() == 1 && session.racks(session.trackIdentity(1))[0].id == madeRack
            && !session.racks(session.trackIdentity(1))[0].bypassed && session.selectedTrackIdentity() == session.trackIdentity(1),
            "D94: a rack template on empty space makes a track named after it, selected, with the rack active");
        require(session.undo() && session.trackNames().size() == tracksBefore && session.redo() && session.trackNames().size() == tracksBefore + 1
            && session.undo(), "D94: the track and its rack are one undo step");
        require(session.addTrackWithRack(ProjectSession::rackTemplate("Strings layer"), "Strings layer", 0).wasOk()
            && session.instrumentRack(session.trackIdentity(0)).isNotEmpty(), "D94: an instrument template lands in the new track's Plugin slot");
        require(session.undo(), "D94: undo");
        juce::PluginDescription strings;
        strings.name = "Fake Strings"; strings.pluginFormatName = "VST3"; strings.isInstrument = true; strings.fileOrIdentifier = "/test/fake.vst3";
        const int count = session.trackNames().size();
        session.addInstrumentTrack(strings, 1);
        require(session.trackNames().size() == count + 1 && session.trackName(session.trackIdentity(1)) == "Fake Strings",
            "D94: an instrument dropped between channels makes a track named after it there");
    }
    {
        // ---- Another document: Hall Long is missing --------------------------------------------
        ProjectSession other(directory.getChildFile("TrackPresetsOther"));
        RackPresetChecks::hostTestEffect(true);
        juce::StringArray missing;
        std::vector<juce::ValueTree> created;
        require(other.loadTrackPreset(presetLibrary::load(saved), 0, {}, &missing, &created).wasOk() && created.size() == 1, "D94: loads in another document");
        require(missing == juce::StringArray { "Hall Long" } && other.sends(created[0]).empty() && other.trackOutputDestination(created[0]) == other.masterTrackIdentity(),
            "D94: the missing send goes and is named; the output stays on the master");
        require(other.addFxTrack().wasOk() && other.renameTrack(other.fxTracks().front(), "Hall Long").wasOk(), "D94: add a Hall Long");
        missing.clear(); created.clear();
        require(other.loadTrackPreset(presetLibrary::load(saved), 0, {}, &missing, &created).wasOk() && missing.isEmpty()
            && other.sends(created[0]).size() == 1, "D94: now it reconnects");
        require(other.loadTrackPreset(presetLibrary::load(folderFile), 0).wasOk(), "D94: the folder preset loads here too");
        require(other.trackPreset(other.masterTrackIdentity()).isValid() == false, "D94: the master is never a preset");
    }
}

static juce::DragAndDropTarget* timelineOf(Arrangement& arrangement)
{
    std::function<juce::DragAndDropTarget*(juce::Component&)> find = [&](juce::Component& in) -> juce::DragAndDropTarget*
    {
        for (auto* child : in.getChildren())
        {
            if (auto* target = dynamic_cast<juce::DragAndDropTarget*>(child)) return target;
            if (auto* found = find(*child)) return found;
        }
        return nullptr;
    };
    return find(arrangement);
}

static void runUi(const juce::File& directory)
{
    MainComponent main(directory.getChildFile("BrowserUI"));
    RackPresetChecks::hostTestEffect(true);
    main.setSize(1600, 1000);
    auto& session = main.session;
    session.setTrackLibraryRoot(directory.getChildFile("BrowserTracks"));
    session.setRackLibraryRoot(directory.getChildFile("BrowserRacks"));
    require(session.selectTrack(0), "D94 UI: select the first track");
    main.refresh();

    // ---- The dock -----------------------------------------------------------------------------
    require(main.commands.invoke(command::browserTracks) && main.browser.isVisible() && main.browser.segment() == Browser::tracks
        && main.browser.getWidth() == main.browser.preferredWidth() && main.browser.getRight() == main.getWidth() - style::metrics::workspacePadding,
        "D94 UI: Browser: Tracks opens the Browser at the right edge");
    require(main.arrangement.getRight() < main.browser.getX(), "D94 UI: the arrangement narrows for it");
    // Side drawers take the whole height (review 2026-11-05): the Browser and the channel strip run from
    // the arrangement's top to the status row, and the lower panels narrow between them.
    main.setEditorOpen(true);
    main.resized();
    const int statusTop = main.getHeight() - 44;
    require(main.editorOpen && main.browser.getY() == main.arrangement.getY() && main.browser.getBottom() == statusTop,
        "D94 UI: the Browser fills the window's height, beside the lower panel too");
    require(!main.inspectorVisible || (main.inspectorViewport.getY() == main.arrangement.getY() && main.inspectorViewport.getBottom() == statusTop),
        "UI: the channel strip drawer takes the whole height too");
    require(main.roll.getRight() < main.browser.getX() && main.mixer.getRight() < main.browser.getX() && main.rackEditor.getRight() < main.browser.getX()
        && main.closeEditorButton.getRight() <= main.browser.getX() && (!main.inspectorVisible || main.mixer.getX() > main.inspectorViewport.getRight()),
        "UI: the MIDI editor, Mixer, FX Racks and their toolbar sit between the drawers");
    // D61 review: READ is a text button with TAP's proportions, after Click, lit while read is on.
    require(main.automationReadButton.getButtonText() == "READ" && main.automationReadButton.getBounds().getHeight() == main.tapButton.getHeight()
        && main.automationReadButton.getWidth() == main.tapButton.getWidth() && main.automationReadButton.getX() > main.metronomeButton.getRight()
        && main.automationReadButton.getRight() < main.tempoLabel.getX(), "D61 UI: READ sits after Click, sized like TAP");
    require(main.automationReadButton.getToggleState() && main.commands.invoke(command::automationRead) && !main.automationReadButton.getToggleState()
        && main.commands.invoke(command::automationRead) && main.automationReadButton.getToggleState(), "D61 UI: READ follows the global read");
    require(main.automationReadButton.getTooltip().contains(main.commands.shortcut(command::automationRead)), "D61 UI: READ's tooltip shows the live binding");
    if (const auto folder = juce::SystemStats::getEnvironmentVariable("COMPOSER_NODE_SNAPSHOTS", {}); folder.isNotEmpty())
    {
        auto file = juce::File(folder).getChildFile("Drawers.png");
        file.deleteFile();
        juce::FileOutputStream stream(file);
        juce::PNGImageFormat().writeImageToStream(main.createComponentSnapshot(main.getLocalBounds(), true, 1.0f), stream);
    }
    main.setEditorOpen(false);
    main.resized();
    require(main.browserButton.getToggleState() && main.browserButton.isVisible() && main.browserButton.getRight() == main.getWidth() - 18
        && main.browserButton.getY() == main.assistantButton.getY() && main.status.getRight() < main.browserButton.getX(),
        "D94 UI: BROWSER closes the status row at the right and is lit while the Browser shows");
    RackEditorChecks::snapshot(main, "BrowserWindowOpen");
    require(main.commands.invoke(command::togglePlaylistPanel) && !main.browser.isVisible() && main.playlistPanel.isVisible(), "D94 UI: the playlist takes the dock");
    require(main.commands.invoke(command::browserPlugins) && main.browser.isVisible() && !main.playlistPanel.isVisible()
        && main.browser.segment() == Browser::plugins, "D94 UI: the Browser takes it back, on Plugins");
    require(main.commands.invoke(command::toggleMonitorFxPanel) && !main.browser.isVisible() && main.commands.invoke(command::showBrowser)
        && main.browser.isVisible() && !main.monitorFxPanel.isVisible() && main.browser.segment() == Browser::plugins, "D94 UI: Monitor FX too; Show browser reopens the last segment");
    require(main.commands.invoke(command::showBrowser) && !main.browser.isVisible(), "D94 UI: and closes it");
    require(!main.browserButton.getToggleState(), "D94 UI: BROWSER is unlit once it closes");
    main.browserButton.onClick();
    require(main.browser.isVisible() && main.browserButton.getToggleState(), "D94 UI: clicking BROWSER opens it, lit");
    main.browserButton.onClick();
    require(!main.browser.isVisible() && !main.browserButton.getToggleState(), "D94 UI: and clicking again closes it");
    // D89: the Assistant puts the caret in its message field; the drawer buttons still answer there.
    main.commandContextOverride = MainComponent::CommandContext::text;
    require(main.commands.invoke(command::toggleAssistant), "D89 UI: the Assistant opens");
    main.browserButton.onClick();
    require(main.browser.isVisible() && main.browserButton.getToggleState(), "D89 UI: BROWSER takes the dock from a focused message field");
    require(main.commands.invoke(command::togglePlaylistPanel) && main.playlistPanel.isVisible()
        && main.commands.invoke(command::togglePlaylistPanel), "D89 UI: so does the playlist");
    // D121: MIXER opens the lower panel on its own; FX RACKS is a view of the arrangement's area.
    require(main.commands.invoke(command::showMixer) && session.mixerShown()
        && main.commands.invoke(command::showFxRacks) && main.editorOpen && session.racksShown() && session.mixerShown()
        && main.commands.invoke(command::showFxRacks) && !main.editorOpen
        && main.commands.invoke(command::showMixer) && !session.mixerShown(), "D89 UI: and MIXER and FX RACKS");
    require(main.commands.invoke(command::browserAudio) && main.browser.isVisible()
        && main.commands.invoke(command::showBrowser), "D89 UI: Browser: Audio too");
    main.commandContextOverride.reset();
    require(main.commands.invoke(command::browserTracks), "D94 UI: back on Tracks");

    // ---- Save from the command, then insert ----------------------------------------------------
    require(main.commands.invoke(command::saveTrackPreset) && main.trackSaver.dialogOpen(), "D94 UI: Save track as preset opens its dialog");
    auto* dialog = RackPresetChecks::modalAlert();
    require(dialog != nullptr && dialog->editor("name")->getText() == session.trackName(session.trackIdentity(0)), "D94 UI: named after the track");
    RackPresetChecks::answer(dialog, 1);
    auto* naming = RackPresetChecks::modalAlert();
    require(naming != nullptr, "D94 UI: an empty library asks for a category");
    naming->editor("category")->setText("Solo instruments");
    RackPresetChecks::answer(naming, 1);
    auto& tracks = main.browser.trackPresets();
    const int row = RackPresetChecks::rowNamed(tracks, session.trackName(session.trackIdentity(0)));
    require(row >= 0 && tracks.rows()[static_cast<size_t>(row)].caption == "Track", "D94 UI: listed under its category as Track");
    tracks.selectRow(row);
    RackEditorChecks::snapshot(main.browser, "BrowserTracks");
    RackEditorChecks::snapshot(main, "BrowserWindow");
    const int before = session.trackNames().size();
    tracks.insertRow(row);
    require(session.trackNames().size() == before + 1 && session.selectedTrackIndex() == 1, "D94 UI: Return inserts it below the selected track");

    // ---- Drops on the arrangement --------------------------------------------------------------
    auto* timeline = timelineOf(main.arrangement);
    require(timeline != nullptr, "D94 UI: the arrangement's timeline takes Browser drops");
    const int x = main.arrangement.viewport.getViewPositionX();
    const auto details = [&](const juce::var& description, juce::Point<int> at)
    { return juce::DragAndDropTarget::SourceDetails(description, &tracks, at); };
    const auto presetDrag = tracks.dragDescription(tracks.rows()[static_cast<size_t>(RackPresetChecks::rowNamed(tracks, tracks.rows()[static_cast<size_t>(row)].name))]);
    require(timeline->isInterestedInDragSource(details(presetDrag, {})), "D94 UI: a track preset is wanted");
    const auto between = juce::Point<int>(x + 400, main.arrangement.rowTop(main.arrangement.rowOfTrackIndex(0)) + main.arrangement.rowHeight(main.arrangement.rowOfTrackIndex(0)));
    timeline->itemDragMove(details(presetDrag, between));
    timeline->itemDropped(details(presetDrag, between));
    require(session.trackNames().size() == before + 2, "D94 UI: dropped between channels 0 and 1, it adds a channel");
    const auto first = session.trackIdentity(0);
    const auto racksBefore = session.racks(first).size();
    const auto insertsBefore = session.effectNames(first).size() - racksBefore;
    const auto effectDrag = PluginList::dragDescription(RackPresetChecks::testEffect());
    const auto header = juce::Point<int>(x + 40, main.arrangement.rowTop(main.arrangement.rowOfTrackIndex(0)) + main.arrangement.rowHeight(main.arrangement.rowOfTrackIndex(0)) / 2);
    timeline->itemDragMove(details(effectDrag, header));
    timeline->itemDropped(details(effectDrag, header));
    require(session.racks(first).size() == racksBefore && session.effectNames(first).size() == racksBefore + insertsBefore + 1
        && session.effectNames(first).getReference(session.effectNames(first).size() - 1) == "D59.5 test effect", "D94 UI: an effect dropped on a header is a normal insert, last in the chain");
    const int count = session.trackNames().size();
    timeline->itemDragMove(details(effectDrag, between.withX(x + 600)));
    timeline->itemDropped(details(effectDrag, between.withX(x + 600)));
    require(session.trackNames().size() == count && session.effectNames(first).size() == racksBefore + insertsBefore + 1, "D94 UI: an effect between channels lands nowhere");
    // Rack templates: on a header they join the chain, last; on empty space they make a track.
    auto& racksList = main.browser.rackPresets();
    PresetList::Row template_;
    template_.kind = PresetList::Row::Kind::templ;
    template_.name = "M/S EQ";
    const auto rackDrag = racksList.dragDescription(template_);
    require(timeline->isInterestedInDragSource(details(rackDrag, {})), "D94 UI: a rack template is wanted");
    const auto effectsBefore = session.effectNames(first).size();
    timeline->itemDragMove(details(rackDrag, header));
    timeline->itemDropped(details(rackDrag, header));
    require(session.racks(first).size() == racksBefore + 1 && session.effectNames(first).size() == effectsBefore + 1
        && session.effectNames(first).getReference(session.effectNames(first).size() - 1) == "M/S EQ", "D94 UI: a rack template dropped on a header goes in its chain, last");
    timeline->itemDragMove(details(rackDrag, header));
    timeline->itemDropped(details(rackDrag, header));
    require(session.racks(first).size() == racksBefore + 2 && session.effectNames(first).getReference(session.effectNames(first).size() - 1) == "M/S EQ",
        "D94 UI: a second one queues after the first");
    const int tracksNow = session.trackNames().size();
    timeline->itemDragMove(details(rackDrag, between));
    timeline->itemDropped(details(rackDrag, between));
    require(session.trackNames().size() == tracksNow + 1 && session.racks(session.selectedTrackIdentity()).size() == 1
        && session.trackName(session.selectedTrackIdentity()) == "M/S EQ", "D94 UI: a rack template dropped between channels makes a track holding it");

    // ---- The mixer: an effect on a strip -----------------------------------------------------
    require(main.commands.invoke(command::showMixer), "D94 UI: the mixer");
    main.resized();
    auto* strip = main.mixer.stripFor(first);
    require(strip != nullptr, "D94 UI: the first channel's strip");
    const auto onStrip = main.mixer.getLocalPoint(nullptr, strip->getScreenBounds().getCentre());
    require(main.mixer.isInterestedInDragSource(details(effectDrag, onStrip)), "D94 UI: the mixer wants plugins");
    main.mixer.itemDragMove(details(effectDrag, onStrip));
    main.mixer.itemDropped(details(effectDrag, onStrip));
    const auto insertsNow = session.effectNames(first).size();
    main.mixer.itemDragMove(details(effectDrag, onStrip));
    main.mixer.itemDropped(details(effectDrag, onStrip));
    require(session.effectNames(first).size() == insertsNow + 1 && session.racks(first).size() == racksBefore + 2,
        "D94 UI: an effect dropped on a strip is a normal insert, not a rack");
    main.mixer.itemDragMove(details(rackDrag, onStrip));
    main.mixer.itemDropped(details(rackDrag, onStrip));
    require(session.racks(first).size() == racksBefore + 3 && session.effectNames(first).getReference(session.effectNames(first).size() - 1) == "M/S EQ", "D94 UI: a rack template dropped on a strip goes last in its chain");

    // ---- Plugins segment ------------------------------------------------------------------------
    require(main.commands.invoke(command::browserPlugins), "D94 UI: the Plugins segment");
    auto& plugins = main.browser.pluginList();
    plugins.rescan();
    int effect = -1;
    for (int i = 0; i < static_cast<int>(plugins.rows().size()); ++i)
        if (plugins.rows()[static_cast<size_t>(i)].name == "D59.5 test effect") effect = i;
    if (effect >= 0)
    {
        plugins.toggleFavourite(effect);
        require(plugins.rows().front().name == "FAVOURITES" && session.favouritePlugins().size() == 1, "D94 UI: a star puts it in Favourites");
        plugins.toggleFavourite(1);
        require(session.favouritePlugins().isEmpty(), "D94 UI: and takes it out");
        plugins.setSearch("d59");
        require(!plugins.rows().empty() && plugins.rows().front().name == "D59.5 test effect", "D94 UI: the search matches the name");
        plugins.setSearch({});
    }
    RackEditorChecks::snapshot(main.browser, "BrowserPlugins");
}

// UI10.7: the picker's list: one row per plugin, the preferred format first, a leading action,
// recent plugins, category grouping and a selected first match while searching.
static void runPicker(const juce::File& directory)
{
    ProjectSession session(directory.getChildFile("PickerSession"));
    const auto make = [](const juce::String& name, const juce::String& maker, const juce::String& format, const juce::String& category)
    {
        juce::PluginDescription d;
        d.name = name; d.manufacturerName = maker; d.pluginFormatName = format; d.category = category;
        d.fileOrIdentifier = maker + "/" + name + "." + format; d.uniqueId = (name + format).hashCode(); d.isInstrument = false;
        return d;
    };
    const juce::Array<juce::PluginDescription> plugins {
        make("Valhalla Room", "Valhalla DSP", "AudioUnit", "Effect"), make("Valhalla Room", "Valhalla DSP", "VST3", "Fx|Reverb"),
        make("Pro-Q 3", "FabFilter", "VST3", "Fx|EQ"), make("Pro-R 2", "FabFilter", "VST3", "Fx|Reverb") };
    session.setPreferredPluginFormat("VST3");
    PluginList list(session);
    list.setSize(380, 500);
    list.setShowRecent(true);
    list.setSource(plugins);
    const auto rowsNamed = [&list](const juce::String& name)
    {
        std::vector<PluginList::Row> found;
        for (const auto& row : list.rows()) if (row.kind == PluginList::Row::Kind::plugin && row.name == name) found.push_back(row);
        return found;
    };
    auto room = rowsNamed("Valhalla Room");
    require(room.size() == 1 && room.front().formats.size() == 2 && room.front().plugin.pluginFormatName == "VST3"
            && list.captionFor(room.front()) == juce::String::fromUTF8("VST3 · AU"),
            "UI10.7: a plugin in two formats is one row, the preferred format loads and leads the caption");
    session.setPreferredPluginFormat("AudioUnit");
    list.rescan();
    room = rowsNamed("Valhalla Room");
    require(room.size() == 1 && room.front().plugin.pluginFormatName == "AudioUnit", "UI10.7: the preferred format setting switches the row");
    int actions = 0;
    list.setLeadingAction("New rack", "an empty FX rack in this slot", [&actions] { ++actions; });
    require(list.rows().front().kind == PluginList::Row::Kind::action && list.rows().front().name == "New rack",
            "UI10.7: New rack is the first row");
    list.selectRow(0);
    require(list.activateSelected() && actions == 1, "UI10.7: Return on New rack runs it");
    juce::PluginDescription loaded;
    list.onInsert = [&loaded](const juce::PluginDescription& plugin) { loaded = plugin; };
    list.setSearch("pro-r");
    require(list.listedPlugins() == 1 && list.activateSelected() && loaded.name == "Pro-R 2",
            "UI10.7: typing selects the best match and Return loads it");
    list.setSearch({});
    bool recentShown = false;
    for (size_t i = 0; i < list.rows().size(); ++i)
        if (list.rows()[i].kind == PluginList::Row::Kind::heading && list.rows()[i].name == "RECENT")
            recentShown = i + 1 < list.rows().size() && list.rows()[i + 1].name == "Pro-R 2";
    require(recentShown, "UI10.7: the loaded plugin is listed under RECENT");
    list.setGrouping(PluginList::Grouping::category);
    juce::StringArray groups;
    for (const auto& row : list.rows()) if (row.kind == PluginList::Row::Kind::maker) groups.add(row.name);
    require(groups == juce::StringArray { "EQ", "Reverb" } || groups == juce::StringArray { "EQ", "Other", "Reverb" },
            "UI10.7: Category grouping uses the plugins' own categories");
    std::cout << "UI10.7 plugin picker list PASS\n";
}

static void run(const juce::File& directory)
{
    runPresets(directory);
    runUi(directory);
    runPicker(directory);
}
};
}
