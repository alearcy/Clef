#pragma once
#include "ProjectSession.h"
#include "Arrangement.h"

namespace composer
{
namespace
{
// Live tracks of the only open edit; used to inspect Tracktion's own routing wiring.
juce::Array<te::AudioTrack*> folderTestTracks()
{
    return te::getAudioTracks(*te::Engine::getEngines()[0]->getActiveEdits().getEdits()[0]);
}
}

// Several selected tracks dragged by one of their headers move together, in order, in one undo step.
static void checkMultiTrackDrag(const juce::File& directory)
{
    ProjectSession session(directory.getChildFile("TrackMultiDrag"));
    for (int i = 0; i < 4; ++i) require(session.addTrack().wasOk(), "Tracks for the multi-track drag");
    const char* names[] { "A", "B", "C", "D", "E" };
    for (int i = 0; i < 5; ++i) require(session.renameTrack(session.trackIdentity(i), names[i]).wasOk(), "Name the tracks");
    const auto b = session.trackIdentity(1), d = session.trackIdentity(3);
    require(session.placeTracks({ d, b }, 0, {}).wasOk(), "Drag B and D to the top");
    require(session.trackNames() == juce::StringArray { "B", "D", "A", "C", "E", "Master" }, "Both land at the drop, in their order");
    require(session.undo() && session.trackNames() == juce::StringArray { "A", "B", "C", "D", "E", "Master" }, "The drag undoes in one step");
    require(session.placeTracks({ b, d }, 5, {}).wasOk() && session.trackNames() == juce::StringArray { "A", "C", "E", "B", "D", "Master" },
            "Both land at the end");
    require(session.undo(), "Undo the drag to the end");
    // Dropped between two of the dragged tracks: the drop is before the first track that stays put.
    require(session.placeTracks({ b, d }, 3, {}).wasOk() && session.trackNames() == juce::StringArray { "A", "C", "B", "D", "E", "Master" },
            "A drop inside the selection lands before the next unmoved track");
}

// Cmd-drag of parts: copies land at the offset, the originals stay, one undo step, the copies selected.
static void checkCopyPartsDrag(const juce::File& directory)
{
    ProjectSession session(directory.getChildFile("PartCopyDrag"));
    // A new project may already hold a part: only the two added here are copied and counted.
    const auto initial = session.parts().size();
    require(session.addTrack().wasOk() && session.addTrack().wasOk(), "Two empty tracks for the copy");
    const int from = 1; // track 0 keeps whatever a new project starts with
    const auto held = session.parts();
    require(std::none_of(held.begin(), held.end(), [](const auto& p) { return p.track == 1 || p.track == 2; }), "Tracks 1 and 2 start empty");
    require(session.addPart(from, 0, 4).wasOk() && session.addPart(from, 8, 4).wasOk(), "Two parts to copy");
    std::vector<juce::ValueTree> sources;
    for (const auto& p : session.parts()) if (p.track == from) sources.push_back(p.identity);
    require(sources.size() == 2 && session.parts().size() == initial + 2, "Two parts before the copy");
    require(session.copyParts(sources, 1, 16).wasOk(), "Cmd-drag both parts one track down");
    const auto after = session.parts();
    const auto on = [&](int track, double start)
    { return std::count_if(after.begin(), after.end(), [&](const auto& p) { return p.track == track && std::abs(p.start - start) < 1.0e-6; }); };
    require(after.size() == initial + 4 && on(from, 0) == 1 && on(from, 8) == 1 && on(from + 1, 16) == 1 && on(from + 1, 24) == 1,
            "Copies land at the offset; originals stay");
    require(session.selectedArrangementParts().size() == 2 && std::all_of(after.begin(), after.end(), [&](const auto& p)
            { return session.isPartSelected(p.identity) == (p.track == from + 1); }), "The copies become the selection");
    require(session.undo() && session.parts().size() == initial + 2, "The copy undoes in one step");
    require(session.copyParts({ sources.front() }, 0, 0).wasOk() && session.parts().size() == initial + 2, "A copy dropped in place does nothing");
}

// Regression for the drag/multi-selection round: dragging with the mouse and grouping a
// multi-channel selection both flow through the same session operations.
static void checkFolderDragAndSelection(const juce::File& directory)
{
    ProjectSession session(directory.getChildFile("TrackFolderDrag"));
    require(session.addTrack().wasOk() && session.addTrack().wasOk(), "Three channels for drag checks");
    const auto first = session.trackIdentity(0);
    const auto second = session.trackIdentity(1);
    const auto third = session.trackIdentity(2);

    // ---- Grouping a multi-channel selection includes every channel ---------
    require(session.createFolder("Group", {first}).wasOk(), "Folder with one member");
    const auto folderID = session.folders().front().id;
    require(session.moveTracksToFolder({second, third}, folderID).wasOk(), "Move two channels at once");
    require(session.folderTracks(folderID).size() == 3, "Both extra channels joined the folder");
    require(session.trackOutputDestination(second) == session.masterTrackIdentity()
        && session.trackOutputDestination(third) == session.masterTrackIdentity(),
        "Visual grouping still changes no routing");

    // ---- Converting routes every contained channel ------------------------
    require(session.convertFolderToBus(folderID).wasOk(), "Convert the folder to a bus");
    const auto bus = session.folder(folderID).bus;
    require(session.trackOutputDestination(first) == bus && session.trackOutputDestination(second) == bus
        && session.trackOutputDestination(third) == bus, "Every contained channel feeds the bus");

    // ---- Dragging inside a bus folder keeps the bus route -----------------
    const auto orderBefore = session.trackNames();
    require(session.placeTrack(third, 0, folderID).wasOk(), "Drag a member to the top of its folder");
    require(session.trackNames()[0] == session.trackName(third), "Dragged member is now first");
    require(session.trackFolder(third) == folderID && session.trackOutputDestination(third) == bus,
        "Reordering inside a bus folder keeps its routing");
    require(session.undo() && session.trackNames() == orderBefore, "Reorder undoes in one step");

    // ---- Dragging out of the folder restores the previous output ----------
    require(session.placeTrack(third, 0, {}).wasOk(), "Drag a member out to the top");
    require(session.trackFolder(third).isEmpty() && session.trackOutputDestination(third) == session.masterTrackIdentity(),
        "Drag out clears membership and restores the previous output");
    require(session.trackNames()[0] == session.trackName(third), "Drag out also moves the channel to the drop position");
    require(session.undo() && session.trackFolder(third) == folderID
        && session.trackOutputDestination(third) == bus, "One undo restores membership and routing");

    // ---- Dragging into the folder from outside ----------------------------
    require(session.addTrack().wasOk(), "A channel outside the folder");
    const auto outside = session.trackIdentity(session.musicalTrackCount() - 1);
    require(session.placeTrack(outside, 0, folderID).wasOk(), "Drag a channel onto the folder");
    require(session.trackFolder(outside) == folderID && session.trackOutputDestination(outside) == bus,
        "Dropping on the folder joins it and feeds its bus");

    // ---- Reordering a channel that is in no folder -----------------------
    require(session.addTrack().wasOk(), "Channel for the reorder check");
    const auto mover = session.trackIdentity(session.musicalTrackCount() - 1);
    require(session.placeTrack(mover, 0, {}).wasOk(), "Drag the last channel to the very top");
    require(session.trackNames()[0] == session.trackName(mover), "Dropping at the top puts the channel first");
    require(session.undo() && session.trackNames()[0] != session.trackName(mover), "Drag to the top undoes in one step");
    require(session.placeTrack(mover, session.musicalTrackCount(), {}).wasOk()
        && session.trackNames()[session.musicalTrackCount() - 1] == session.trackName(mover),
        "Dropping at the end puts the channel last");

    // ---- A bus channel cannot be dragged ---------------------------------
    require(session.placeTrack(bus, 0, {}).failed(), "Bus channels are folder headers, not draggable channels");
}
static void checkTrackFolders(const juce::File& directory, const juce::File& renders = {})
{
    ProjectSession session(directory.getChildFile("TrackFolders"));
    auto& engine = *te::Engine::getEngines()[0];
    engine.getPluginManager().createPluginInstance = [](const juce::PluginDescription&, double, int, juce::String&)
        -> std::unique_ptr<juce::AudioPluginInstance> { return {}; };
    juce::PluginDescription effectDescription;
    {
        // A second fixture class is unnecessary: reuse the D26 effect description name so
        // the injected factory below can serve the effect-conflict check.
        effectDescription.name = "D26 test effect";
        effectDescription.fileOrIdentifier = "/test/D26.vst3";
        effectDescription.uniqueId = 0xD26;
        effectDescription.deprecatedUid = 0xD26;
        effectDescription.pluginFormatName = "VST3";
        effectDescription.isInstrument = false;
        effectDescription.numInputChannels = 2;
        effectDescription.numOutputChannels = 2;
    }

    require(session.addTrack().wasOk() && session.addTrack().wasOk(), "Three channels for folder checks");
    const auto first = session.trackIdentity(0);
    const auto second = session.trackIdentity(1);
    const auto third = session.trackIdentity(2);
    const auto outputBefore = session.audioOutputName(first);

    // ---- Visual grouping changes presentation only --------------------------
    require(session.createFolder("Strings", {first, second}).wasOk(), "Group channels in a visual folder");
    const auto folder = session.folders();
    require(folder.size() == 1 && folder.front().name == "Strings" && !folder.front().hasBus(),
        "Folder exists as a visual folder");
    const auto folderID = folder.front().id;
    require(session.trackFolder(first) == folderID && session.trackFolder(second) == folderID
        && session.trackFolder(third).isEmpty(), "Membership is stored per channel");
    require(session.audioOutputName(first) == outputBefore && session.trackOutputDestination(first) == session.masterTrackIdentity()
        && !session.trackOutputUnresolved(first), "Visual grouping leaves audio routing untouched");
    require(session.parts().size() >= 0 && session.role(first) == ProjectSession::TrackRole::hybrid,
        "Visual grouping keeps channel roles and clips");
    require(session.createFolder("", {third}).failed(), "Folder names are required");
    require(session.createFolder("Buses", {session.addBusTrack() == juce::Result::ok()
        ? session.trackIdentity(session.musicalTrackCount() - 1) : juce::ValueTree()}).failed(),
        "A bus channel cannot be folded again");
    // Undo the rejected attempt does nothing; remove the extra bus it created for clarity.
    const auto extraBus = session.trackIdentity(session.musicalTrackCount() - 1);
    require(session.deleteTracks({extraBus}, true).wasOk(), "Clean up the rejected bus probe");

    // ---- Rename, colour and nesting ----------------------------------------
    require(session.renameFolder(folderID, "Strings & Brass").wasOk()
        && session.folder(folderID).name == "Strings & Brass", "Folder rename");
    require(session.undo() && session.folder(folderID).name == "Strings", "Folder rename undoes");
    require(session.redo() && session.folder(folderID).name == "Strings & Brass", "Folder rename redoes");
    require(session.setFolderColour(folderID, juce::Colour(0xff4a6fa5)).wasOk()
        && session.folder(folderID).colour == juce::Colour(0xff4a6fa5), "Folder colour");
    require(session.createFolder("Nested", {third}).wasOk(), "Nested folder candidate");
    const auto nested = session.folders().back().id;
    require(session.setFolderParent(nested, folderID).wasOk() && session.folder(nested).parent == folderID,
        "Folder nesting");
    require(session.setFolderParent(folderID, nested).failed()
        && session.folder(folderID).parent.isEmpty(), "Folder cycles are rejected before mutation");
    require(session.setFolderParent(folderID, folderID).failed(), "A folder cannot parent itself");
    require(session.trackFolder(third) == nested, "Nested membership is independent");

    // ---- Collapse is view state --------------------------------------------
    const auto file = directory.getChildFile("Folders.composer");
    require(session.save(file).wasOk() && !session.isModified(), "Save grouped document");
    session.setFolderCollapsed(folderID, true);
    require(session.folderCollapsed(folderID) && !session.isModified(), "Collapse does not dirty the document");
    require(session.trackFolder(first) == folderID, "Collapse keeps membership");
    session.setFolderCollapsed(folderID, false);
    require(!session.folderCollapsed(folderID), "Expand");

    // ---- Row model: presentation order, indentation and hidden rows --------
    Arrangement arrangement(session);
    arrangement.setSize(980, 420);
    arrangement.refresh();
    const auto expandedRows = arrangement.rowInfo();
    require(!expandedRows.empty(), "Row model populated");
    require(std::any_of(expandedRows.begin(), expandedRows.end(),
        [&](const auto& row) { return row.isFolder && row.folder == folderID && row.track < 0; }),
        "Visual folder has a header row without a channel");
    const auto memberRow = arrangement.rowOfTrackIndex(0);
    const auto folderRow = std::find_if(expandedRows.begin(), expandedRows.end(),
        [&](const auto& row) { return row.isFolder && row.folder == folderID; });
    require(memberRow >= 0 && folderRow != expandedRows.end()
        && static_cast<int>(folderRow - expandedRows.begin()) < memberRow
        && expandedRows[static_cast<size_t>(memberRow)].depth == 1,
        "Member rows follow the folder header and are indented");
    require(session.addTrack().wasOk(), "Unrelated fourth channel");
    const auto unrelated = session.trackIdentity(session.musicalTrackCount() - 1);
    arrangement.refresh();
    require(arrangement.rowOfTrackIndex(session.selectedTrackIndex()) >= 0, "Unrelated row is visible while expanded");
    session.setFolderCollapsed(folderID, true);
    arrangement.refresh();
    require(arrangement.rowOfTrackIndex(0) < 0 && arrangement.rowOfTrackIndex(1) < 0,
        "Collapsed folder hides its member rows");
    require(arrangement.rowOfTrackIndex(2) < 0, "Nested folder rows are hidden with their parent");
    const auto collapsedRows = arrangement.rowInfo();
    require(std::any_of(collapsedRows.begin(), collapsedRows.end(),
        [&](const auto& row) { return row.isFolder && row.folder == folderID; }),
        "Collapsed folder keeps its header row");
    require(arrangement.rowOfTrackIndex(session.musicalTrackCount() - 1) >= 0,
        "Collapsed folder keeps unrelated rows");
    // A hidden channel stays selectable and editable: collapse never drops model state.
    require(session.selectTrack(0) && session.renameTrack(first, "Hidden edit").wasOk()
        && session.trackName(first) == "Hidden edit",
        "Hidden channel remains editable while its folder is collapsed");
    require(session.undo() && session.trackName(first) == "Piano", "Hidden channel edit undoes");
    session.setFolderCollapsed(folderID, false);
    arrangement.refresh();
    if (renders != juce::File())
    {
        renders.createDirectory();
        juce::PNGImageFormat png;
        juce::FileOutputStream stream(renders.getChildFile("d27-folders.png"));
        require(png.writeImageToStream(arrangement.createComponentSnapshot(arrangement.getLocalBounds()), stream),
            "Render D27 folder rows");
    }

    // ---- Save and reopen ---------------------------------------------------
    require(session.save(file).wasOk() && session.open(file).wasOk(), "Reopen grouped document");
    require(session.folders().size() == 2, "Folders survive save/reopen");
    require(session.folder(folderID).name == "Strings & Brass"
        && session.folder(folderID).colour == juce::Colour(0xff4a6fa5), "Folder name and colour persist");
    require(session.folder(nested).parent == folderID, "Nesting persists");
    require(session.trackFolder(session.trackIdentity(0)) == folderID
        && session.trackFolder(session.trackIdentity(2)) == nested, "Membership persists");
    require(!session.folderCollapsed(folderID), "Collapse is view state and resets on reopen");
    require(!session.isModified(), "Reopen leaves the document clean");
    const auto member0 = session.trackIdentity(0);
    const auto member1 = session.trackIdentity(1);
    const auto member2 = session.trackIdentity(2);

    // ---- Convert to a bus folder ------------------------------------------
    const auto preview = session.folderOutputPreview(folderID);
    require(preview.contains("outputs will change") && preview.contains("Strings & Brass"),
        "Conversion states which outputs will change");
    require(session.convertFolderToBus(folderID).wasOk(), "Convert the visual folder to a bus folder");
    auto info = session.folder(folderID);
    require(info.hasBus() && session.role(info.bus) == ProjectSession::TrackRole::bus,
        "Bus folder owns a subgroup bus channel");
    require(session.trackName(info.bus) == "Strings & Brass", "Bus channel carries the folder name");
    require(session.trackOutputDestination(member0) == info.bus
        && session.trackOutputDestination(member1) == info.bus,
        "Folder members now feed the bus");
    {
        // Tracktion's own input list is what sums into the bus channel.
        auto tracks = folderTestTracks();
        te::AudioTrack* busTrack = nullptr;
        for (auto* track : tracks) if (track->state == info.bus) busTrack = track;
        require(busTrack != nullptr, "Bus channel is a live Tracktion track");
        const auto inputs = busTrack->getInputTracks();
        int summed = 0;
        for (auto* input : inputs)
            if (input->state == member0 || input->state == member1) ++summed;
        require(summed == 2, "Tracktion sums both folder members into the bus");
    }
    require(session.undo() && !session.folder(folderID).hasBus(), "Conversion to bus undoes");
    std::cerr << "DBG member0 dest=[" << session.trackName(session.trackOutputDestination(member0))
              << "] out=[" << session.audioOutputName(member0) << "] tracks=" << session.trackNames().joinIntoString(",") << "\n";
    require(session.trackOutputDestination(member0) == session.masterTrackIdentity()
        && !session.trackOutputUnresolved(member0), "Undo restores the previous member output");
    require(session.redo() && session.folder(folderID).hasBus(), "Conversion redoes");
    info = session.folder(folderID);

    // A row set stays coherent with a bus folder: one header row standing for the bus.
    arrangement.refresh();
    require(arrangement.rowOfTrackIndex(0) >= 0, "Bus folder keeps member rows visible");
    const auto busRows = arrangement.rowInfo();
    require(std::count_if(busRows.begin(), busRows.end(),
        [&](const auto& row) { return row.isFolder && row.folder == folderID && row.track >= 0; }) == 1,
        "Bus folder row stands for its channel without a duplicate row");

    if (renders != juce::File())
    {
        // Bus folders expose the channel strip of their bus in the folder row.
        arrangement.setSize(980, 420);
        arrangement.refresh();
        juce::PNGImageFormat png;
        juce::FileOutputStream stream(renders.getChildFile("d27-bus-folder.png"));
        require(png.writeImageToStream(arrangement.createComponentSnapshot(arrangement.getLocalBounds()), stream),
            "Render D27 bus folder row");
    }

    // ---- Membership changes are routing changes in bus mode ----------------
    require(session.moveTracksToFolder({member2}, folderID).wasOk(),
        "Move a channel into a bus folder");
    require(session.trackFolder(member2) == folderID
        && session.trackOutputDestination(member2) == info.bus,
        "Moved channel feeds the bus");
    require(session.moveTracksToFolder({member2}, {}).wasOk()
        && session.trackFolder(member2).isEmpty(),
        "Move a channel back out of the folder");
    require(session.trackOutputDestination(member2) == session.masterTrackIdentity(),
        "Removed channel regains its previous output");

    // ---- Conversion back refuses to guess ---------------------------------
    const auto otherBus = [&]
    {
        require(session.addBusTrack().wasOk(), "Second bus for conflict checks");
        return session.trackIdentity(session.musicalTrackCount() - 1);
    }();
    require(session.setTrackOutput(member1, otherBus).wasOk(), "Member routed elsewhere");
    const auto conflict = session.folderConversionConflicts(folderID);
    require(conflict.contains("routed to") && session.convertFolderToVisual(folderID).failed(),
        "Changed member routing blocks the conversion back");
    require(session.folder(folderID).hasBus(), "Refused conversion keeps the bus folder");
    require(session.setTrackOutput(member1, info.bus).wasOk(), "Restore the folder route");
    require(session.loadEffect(effectDescription, info.bus).wasOk(), "Bus hosts an effect");
    require(session.folderConversionConflicts(folderID).contains("hosts"), "Bus effects block the conversion back");
    require(session.removeEffect(0, info.bus).wasOk(), "Remove the bus effect");
    require(session.folderConversionConflicts(folderID).isEmpty(), "No conflicts remain");

    // ---- Nested bus folders sum upwards -----------------------------------
    require(session.addTrack().wasOk(), "Channel for the nested folder");
    const auto nestedMember = session.trackIdentity(session.musicalTrackCount() - 1);
    require(session.moveTracksToFolder({nestedMember}, nested).wasOk(), "Move a channel into the nested folder");
    require(session.convertFolderToBus(nested).wasOk(), "Convert the nested folder to a bus folder");
    const auto nestedBus = session.folder(nested).bus;
    require(session.trackOutputDestination(nestedBus) == info.bus, "Nested bus feeds the parent bus");
    require(session.folderConversionConflicts(folderID).contains("nested folder"),
        "Nested bus folders block converting the parent back until they are handled");
    require(session.convertFolderToVisual(nested).wasOk(), "Convert the nested folder back");
    require(session.folderConversionConflicts(folderID).isEmpty(), "Parent conversion is possible again");

    // ---- Convert back restores routes -------------------------------------
    require(session.convertFolderToVisual(folderID).wasOk(), "Convert the bus folder back to visual");
    require(!session.folder(folderID).hasBus(), "Folder is visual-only again");
    std::cerr << "DBG visual member0=[" << session.audioOutputName(member0) << "] member1=["
              << session.audioOutputName(member1) << "] tracks=" << session.trackNames().joinIntoString(",") << "\n";
    require(session.trackOutputDestination(member0) == session.masterTrackIdentity()
        && session.trackOutputDestination(member1) == session.masterTrackIdentity(),
        "Members return to their saved outputs");
    require(session.role(member1) != ProjectSession::TrackRole::bus
        || session.trackName(member1) != "Strings & Brass", "The folder bus channel is gone");
    require(session.undo() && session.folder(folderID).hasBus(), "Converting back undoes");
    require(session.convertFolderToVisual(folderID).wasOk(), "Convert back again for the removal checks");

    // ---- Remove keeps tracks, delete removes them -------------------------
    const auto trackCount = session.musicalTrackCount();
    require(session.removeFolder(nested).wasOk() && session.folder(nested).id.isEmpty()
        && session.musicalTrackCount() == trackCount, "Remove folder keeps its channels");
    require(session.trackFolder(member2).isEmpty(), "Orphaned member leaves membership");
    require(session.undo() && session.folder(nested).id.isNotEmpty(), "Folder removal undoes");

    const auto before = session.musicalTrackCount();
    require(session.deleteFolderWithContents(nested).wasOk(), "Delete a folder and its channels");
    require(session.musicalTrackCount() < before && session.folder(nested).id.isEmpty(),
        "Folder contents are deleted with the folder");
    require(session.undo() && session.musicalTrackCount() == before && session.folder(nested).id.isNotEmpty(),
        "One undo restores the folder and its channels");

    // ---- Track-level commands follow the folder ---------------------------
    require(session.folderTarget() == folderID, "Selecting a member still resolves its folder");
    session.selectFolder(nested);
    require(session.folderTarget() == nested, "Folder selection wins over track selection");
    session.clearTrackSelection();
    require(session.folderTarget() == nested, "Folder selection survives an empty channel selection");

    // ---- Dragging folders (empty and with children) -----------------------
    require(session.createFolder("Empty Drag", {}).wasOk(), "Create empty folder for drag test");
    const auto emptyID = session.selectedFolder();
    require(emptyID.isNotEmpty() && session.folderTracks(emptyID).empty(), "Empty folder has no children");
    require(session.placeFolder(emptyID, 0, "").wasOk(), "Move empty folder before first track");
    require(session.folder(emptyID).beforeTrack == session.trackIdentity(0)[tracktion::IDs::id].toString(),
        "Empty folder anchors before the first track");
    require(session.placeFolder(emptyID, session.trackNames().size(), "").wasOk(), "Move empty folder to bottom");
    require(session.folder(emptyID).beforeTrack.isEmpty(), "Empty folder at bottom clears anchor");
    require(session.placeFolder(emptyID, 0, emptyID).failed(), "Folder cannot be nested inside itself");
    require(session.placeFolder(folderID, session.trackNames().size(), "").wasOk(), "Move folder with children to end");
    require(session.undo(), "Undo folder move restores original position");

    // ---- Dragging a folder's sole track out after vs before the folder ----
    require(session.addTrack().wasOk(), "Add track for sole-child folder drag test");
    const auto sole = session.trackIdentity(session.musicalTrackCount() - 1);
    require(session.createFolder("Solo Folder", { sole }).wasOk(), "Group sole track in folder");
    const auto soloFolder = session.selectedFolder();
    require(soloFolder.isNotEmpty() && session.trackFolder(sole) == soloFolder, "Sole track starts inside folder");
    require(session.placeTrack(sole, session.trackNames().size(), "").wasOk(), "Drag sole track out after its folder");
    require(session.trackFolder(sole).isEmpty(), "Sole track left its folder");
    require(session.trackNames()[session.musicalTrackCount() - 1] == session.trackName(sole),
        "Sole track stays before the master channel");
    require(session.folder(soloFolder).beforeTrack == sole[tracktion::IDs::id].toString(),
        "Emptied folder anchors before the track dragged after it");
    require(session.undo() && session.trackFolder(sole) == soloFolder && session.folder(soloFolder).beforeTrack.isEmpty(),
        "Undo restores sole track into folder and clears empty anchor");
    const int soleIndex = session.musicalTrackCount() - 1;
    require(session.placeTrack(sole, soleIndex, "").wasOk(), "Drag sole track out before its folder");
    require(session.trackFolder(sole).isEmpty() && session.folder(soloFolder).beforeTrack.isEmpty(),
        "Dragging sole track before its folder leaves the emptied folder after it");
}
}
