#pragma once
// D148: tracks of another project imported, with each choice on and off, and the dialog that asks for them.
#include "ProjectSession.h"
#include "ImportSessionView.h"
#include "MainComponent.h"
#include "AudioEditingChecks.h"
#include "BrowserChecks.h"

namespace composer
{
struct ImportSessionChecks
{
static void run(const juce::File& directory, const juce::File& renders)
{
    const auto file = directory.getChildFile("Adagio.clefproject");
    const auto channel = [](const ProjectSession& session, const juce::String& name)
    {
        for (int i = 0; i < session.trackNames().size(); ++i)
            if (session.trackName(session.trackIdentity(i)) == name) return session.trackIdentity(i);
        return juce::ValueTree();
    };
    const auto idOf = [](const std::vector<ImportRow>& rows, const juce::String& name)
    {
        for (const auto& row : rows) if (row.name == name) return row.id;
        return juce::String();
    };

    // ---- The source: 60 bpm; a folder with a MIDI and an audio track, sending to an FX return -------
    {
        ProjectSession source(directory.getChildFile("ImportSource"));
        RackPresetChecks::hostTestEffect(true);
        require(source.newComposition().wasOk() && source.setTempo(60).wasOk(), "D148: source composition");
        const auto violins = source.trackIdentity(0);
        require(source.renameTrack(violins, "Violins").wasOk(), "D148: named");
        require(source.addPart(0, 4, 8).wasOk(), "D148: a MIDI part at beat 4");
        std::vector<juce::ValueTree> notes;
        require(source.addNotes({ { 0, 1, 60, 90 } }, notes).wasOk(), "D148: a note");
        require(source.addAudioTrack().wasOk(), "D148: an audio track");
        const auto field = source.selectedTrackIdentity();
        require(source.renameTrack(field, "Field").wasOk(), "D148: named Field");
        const auto wave = AudioEditingChecks::writeWave(directory.getChildFile("Loop.wav"), 48000, 2, 1.0);
        require(source.importAudio({ wave }, field, 8.0).wasOk(), "D148: audio import starts");
        AudioEditingChecks::finish(source);
        require(source.addFxTrack().wasOk() && source.renameTrack(source.fxTracks().front(), "Hall").wasOk(), "D148: an FX return");
        require(source.setSend(violins, source.fxBuses().front().bus, true, -6.0, false).wasOk(), "D148: a send");
        require(source.loadEffect(RackPresetChecks::testEffect(), violins).wasOk(), "D148: an insert");
        require(source.setTrackGainDb(violins, -4.0).wasOk() && source.setTrackState({ violins }, false, true).wasOk(), "D148: fader and mute");
        require(source.setAutomationPoints(violins, "channel/pan", { { 0.0, 0.2, 0.0 }, { 12.0, 0.8, 0.0 } }).wasOk(), "D148: pan automation");
        require(source.createFolder("Strings", { violins, field }).wasOk(), "D148: a folder");
        require(source.save(file).wasOk(), "D148: the source is saved");
    }
    const auto document = file.getChildFile("Project.xml");
    const auto original = document.loadFileAsString();

    ProjectSession session(directory.getChildFile("ImportTarget"));
    RackPresetChecks::hostTestEffect(true);
    require(session.newComposition().wasOk() && session.setTempo(120).wasOk(), "D148: target composition");
    // The plugin is installed for this project too, as a scan would list it.
    te::Engine::getEngines()[0]->getPluginManager().knownPluginList.addType(RackPresetChecks::testEffect());
    std::vector<ImportRow> rows;
    require(session.readImportSource(file, rows).wasOk(), "D148: the source is read");
    juce::StringArray listed;
    for (const auto& row : rows) listed.add(row.name + ":" + row.kind + ":" + juce::String(row.depth));
    require(listed == juce::StringArray { "Strings:Folder:0", "Violins:MIDI:1", "Field:Audio:1", "Hall:FX:0" },
            "D148: folders, their tracks and the FX are listed, not the master");

    const auto partsOn = [&session](const juce::ValueTree& track)
    {
        std::vector<PartInfo> result;
        for (const auto& part : session.parts())
            if (session.trackIdentity(part.track) == track) result.push_back(part);
        std::sort(result.begin(), result.end(), [](const PartInfo& a, const PartInfo& b) { return a.start < b.start; });
        return result;
    };
    const auto ownParts = session.parts().size();

    // ---- Everything, one track: its FX comes with it ------------------------------------------------
    const auto before = session.trackNames();
    ImportChoice choice;
    choice.rows = { idOf(rows, "Violins") };
    ImportOutcome outcome;
    require(session.importFromSession(file, choice, 1, {}, &outcome).wasOk(), "D148: import");
    const auto violins = channel(session, "Violins");
    require(violins.isValid() && outcome.created.size() == 2 && session.fxTracks().size() == 1 && outcome.missing.isEmpty()
            && outcome.lostRoutes.isEmpty() && session.folders().empty(), "D148: the track and its FX, no folder");
    require(session.sends(violins).size() == 1 && session.sends(violins)[0].destination == "Hall"
            && std::abs(session.sends(violins)[0].levelDb + 6.0) < 0.05, "D148: the send reaches the imported FX");
    require(session.trackOutputDestination(violins) == session.masterTrackIdentity(), "D148: output on the master");
    require(session.effectNames(violins).size() == 1 && std::abs(session.trackGainDb(violins) + 4.0) < 0.05 && session.trackMuted(violins),
            "D148: insert, fader and mute");
    // The new composition's own part, and the one added at beat 4 for 8 beats.
    const auto parts = partsOn(violins);
    require(parts.size() == 2 && std::abs(parts[1].start - 4) < 1.0e-6 && std::abs(parts[1].length - 8) < 1.0e-6
            && session.notes(parts[0].identity).size() + session.notes(parts[1].identity).size() == 1,
            "D148: the parts keep their bar and beat at another tempo");
    const auto points = session.automationPoints(violins, "channel/pan");
    require(points.size() == 2 && std::abs(points[1].beat - 12.0) < 1.0e-6, "D148: automation keeps its beats");
    require(document.loadFileAsString() == original, "D148: the source is not written");
    require(session.undo() && session.trackNames() == before && session.fxTracks().empty(), "D148: one undo step");
    require(session.redo() && session.fxTracks().size() == 1, "D148: redo");

    // ---- Again: the FX here is reused ----------------------------------------------------------------
    outcome = {};
    require(session.importFromSession(file, choice, 1, {}, &outcome).wasOk() && outcome.created.size() == 1
            && session.fxTracks().size() == 1 && session.sends(outcome.created[0]).size() == 1, "D148: an FX of the same name is reused");
    require(session.undo() && session.undo() && session.trackNames() == before, "D148: undone");

    // ---- Every choice off ----------------------------------------------------------------------------
    auto bare = choice;
    bare.parts = bare.automation = bare.mixer = bare.inserts = bare.sends = false;
    outcome = {};
    require(session.importFromSession(file, bare, 1, {}, &outcome).wasOk() && outcome.created.size() == 1, "D148: structure only");
    const auto plain = channel(session, "Violins");
    require(session.parts().size() == ownParts && session.automationPoints(plain, "channel/pan").empty() && std::abs(session.trackGainDb(plain)) < 0.05
            && !session.trackMuted(plain) && session.effectNames(plain).isEmpty() && session.sends(plain).empty() && session.fxTracks().empty(),
            "D148: no parts, automation, mixer settings, inserts, sends or FX");
    require(session.undo(), "D148: undone");

    // ---- A folder with its audio ---------------------------------------------------------------------
    auto folder = ImportChoice();
    folder.rows = { idOf(rows, "Strings"), idOf(rows, "Violins"), idOf(rows, "Field") };
    outcome = {};
    require(session.importFromSession(file, folder, 1, {}, &outcome).wasOk() && session.folders().size() == 1
            && session.folders()[0].name == "Strings" && session.folderTracks(session.folders()[0].id).size() == 2, "D148: the folder and its tracks");
    require(session.parts().size() == ownParts + 3 && session.mediaRoot().getChildFile("Audio").getChildFile("Loop.wav").existsAsFile(),
            "D148: the audio file is in this project");
    const auto imported = session.parts();
    require(std::none_of(imported.begin(), imported.end(), [](const PartInfo& p) { return p.missing; }), "D148: nothing missing");
    require(session.undo() && session.folders().empty() && session.trackNames() == before, "D148: folder import undone");

    // ---- A plugin that cannot load ---------------------------------------------------------------------
    RackPresetChecks::hostTestEffect(false);
    outcome = {};
    require(session.importFromSession(file, choice, 1, {}, &outcome).wasOk() && outcome.missing.contains("D59.5 test effect")
            && session.undo(), "D148: a missing plugin is named and does not stop the import");
    RackPresetChecks::hostTestEffect(true);

    // ---- What cannot be read -------------------------------------------------------------------------
    const auto junk = directory.getChildFile("Junk.clefproject");
    junk.replaceWithText("not a project");
    require(session.readImportSource(junk, rows).failed() && session.importFromSession(junk, choice, 1, {}).failed()
            && session.trackNames() == before, "D148: an unreadable file changes nothing");
    require(session.importFromSession(file, ImportChoice(), 1, {}).failed(), "D148: nothing ticked, nothing imported");

    // ---- The command and the dialog ------------------------------------------------------------------
    MainComponent main(directory.getChildFile("ImportUI"));
    RackPresetChecks::hostTestEffect(true);
    main.setSize(1240, 864);
    require(!main.commands.search("Import from Clef Session").empty(), "D148: the command is searchable");
    bool inFileMenu = false;
    const auto fileMenu = main.menuModel->getMenuForIndex(0, "File");
    for (juce::PopupMenu::MenuItemIterator item(fileMenu, true); item.next();)
        inFileMenu = inFileMenu || item.getItem().itemID == command::importFromSession;
    require(inFileMenu, "D148: the command is in the File menu");
    main.showImportSession(file);
    auto* dialog = style::Dialog::frontmost();
    require(dialog != nullptr && dialog->options().heading.contains("Adagio"), "D148: the dialog names the source");
    auto* view = dynamic_cast<ImportSessionView*>(dialog->options().content.get());
    require(view != nullptr && !dialog->button(1)->isEnabled(), "D148: Import waits for a ticked track");
    view->tick("folder:" + juce::String("F1"), true);
    if (view->choice().rows.empty())
        for (const auto& row : rows) view->tick(row.id, true);
    require(view->choice().rows.size() == 3 && dialog->button(1)->isEnabled(), "D148: a folder ticks its tracks");
    if (renders != juce::File())
    {
        renders.createDirectory();
        const auto image = main.createComponentSnapshot(main.getLocalBounds(), true, 2.0f);
        const auto target = renders.getChildFile("import-session.png");
        target.deleteFile();
        juce::FileOutputStream stream(target);
        juce::PNGImageFormat().writeImageToStream(image, stream);
    }
    require(dialog->answer(1) && main.session.folders().size() == 1, "D148: Import brings them in");
}
};
}
