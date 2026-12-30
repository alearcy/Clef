#pragma once
#include "ProjectSession.h"
#include "Arrangement.h"
#include "ArrangementLane.h"
#include "MainComponent.h"

namespace composer
{
// Section 3: arrangement and track state (D50-D55).
struct ArrangementStateChecks
{
    // D50: root tracks and root folders pin to a sticky block above the scrolling rows.
    static void render(Arrangement& view, const juce::File& renders, const char* name)
    {
        if (renders == juce::File()) return;
        renders.createDirectory();
        juce::PNGImageFormat png;
        juce::FileOutputStream stream(renders.getChildFile(name));
        stream.setPosition(0); stream.truncate();
        require(png.writeImageToStream(view.createComponentSnapshot(view.getLocalBounds()), stream), name);
    }
    static void pinToTop(const juce::File& directory, const juce::File& renders)
    {
        ProjectSession session(directory.getChildFile("PinTop"));
        require(session.newComposition().wasOk(), "Pin fixture");
        for (int i = 0; i < 11; ++i) require(session.addTrack().wasOk(), "Pin fixture tracks");
        for (int i = 0; i < session.musicalTrackCount(); ++i) require(session.addPart(i, i * 4.0, 8).wasOk(), "Pin fixture parts");
        const auto first = session.trackIdentity(0), member = session.trackIdentity(1), last = session.trackIdentity(11);
        require(session.createFolder("Strings", { member, session.trackIdentity(2) }).wasOk(), "Pin fixture folder");
        const auto folderID = session.trackFolder(member);
        require(session.setPinnedTop({ member }, {}, true).failed(), "A folder member cannot be pinned alone");
        require(session.setPinnedTop({ session.masterTrackIdentity() }, {}, true).failed(), "The master stays in the bottom block");

        Arrangement view(session);
        view.setSize(1040, 720);
        view.onChanged = [&] { view.refresh(); };
        view.refresh();
        const auto lastIndex = session.musicalTrackCount() - 1;
        require(view.rowOfTrackIndex(lastIndex) > 0, "The last track starts at the bottom of the list");
        require(session.setPinnedTop({ last }, {}, true).wasOk() && session.pinnedTop(last) && session.isModified(),
                "Pinning a root track is a document change");
        require(session.setPinnedTop({}, { folderID }, true).wasOk() && session.folderPinnedTop(folderID), "Pin a root folder");
        view.refresh();
        const auto rows = view.rowInfo();
        require(rows[0].isFolder && rows[0].folder == folderID && rows[1].depth == 1 && rows[2].depth == 1,
                "A pinned folder leads the rows and brings its members along");
        require(rows[3].track == lastIndex, "Pinned rows keep their list order");
        require(view.rowOfTrackIndex(0) == 4, "Unpinned tracks follow the pinned block");

        // The block sticks under the header while the rest scrolls beneath it.
        const auto pinnedTop = view.rowTop(0), firstTop = view.rowTop(4);
        view.viewport.setViewPosition(0, 100);
        render(view, renders, "d50-pinned-top.png");
        require(view.rowTop(0) == pinnedTop + 100, "Pinned rows follow the visible top");
        require(view.rowTop(4) == firstTop, "Unpinned rows scroll");
        require(view.rowAt(view.rowTop(0) + 2) == 0, "Hit testing finds the pinned row over the scrolled ones");
        {
            // A scrolled row's seam that slid under the block must not show through it.
            const auto image = view.createComponentSnapshot(view.getLocalBounds(), true, 1.0f);
            const auto seam = view.rowTop(4) + view.rowHeight(4);
            const auto blockBottom = view.rowTop(3) + view.rowHeight(3);
            const auto viewY = view.viewport.getViewPositionY();
            require(seam > view.rowTop(0) + 2 && seam < blockBottom - 3, "Fixture: a scrolled seam lies under the block");
            const auto x = view.viewport.getX() + view.trackColumnWidth() + juce::roundToInt(30 * session.viewZoom().arrangementPixelsPerBeat);
            const auto y = view.viewport.getY() + seam - viewY;
            require(image.getPixelAt(x, y) == image.getPixelAt(x, y - 2),
                    "Scrolled row seams never cross the pinned block");
        }
        view.viewport.setViewPosition(0, 0);
        (void) first;

        require(session.undo() && !session.folderPinnedTop(folderID) && session.pinnedTop(last), "Unpinning undoes one step");
        require(session.redo() && session.folderPinnedTop(folderID), "Redo pins again");
        const auto file = directory.getChildFile("PinTop.composer");
        require(session.save(file).wasOk() && session.open(file).wasOk(), "Reopen pinned document");
        require(session.pinnedTop(session.trackIdentity(lastIndex)) && session.folderPinnedTop(folderID) && !session.isModified(),
                "Pins persist and reopen clean");
        // A pinned track that joins a folder follows the folder instead.
        require(session.moveTracksToFolder({ session.trackIdentity(lastIndex) }, folderID).wasOk()
                && !session.pinnedTop(session.trackIdentity(lastIndex)), "A folder member is never pinned on its own");
    }

    // D51: a folder row shows dimmed miniatures of its members' parts, open or collapsed.
    static void folderThumbnails(const juce::File& directory, const juce::File& renders)
    {
        ProjectSession session(directory.getChildFile("FolderThumbs"));
        require(session.newComposition().wasOk() && session.addTrack().wasOk() && session.addTrack().wasOk(), "Thumb fixture");
        require(session.addPart(0, 0, 8).wasOk() && session.addPart(1, 8, 8).wasOk(), "Thumb parts");
        require(session.createFolder("Winds", { session.trackIdentity(0), session.trackIdentity(1) }).wasOk(), "Thumb folder");
        const auto folderID = session.trackFolder(session.trackIdentity(0));
        Arrangement view(session);
        view.setSize(900, 420);
        view.refresh();
        const auto rows = view.rowInfo();
        const auto row = static_cast<int>(std::find_if(rows.begin(), rows.end(), [](const auto& r) { return r.isFolder; }) - rows.begin());
        const auto sample = [&](double beat, bool upper)
        {
            const auto image = view.createComponentSnapshot(view.getLocalBounds(), true, 1.0f);
            const auto y = view.viewport.getY() + view.rowTop(row) + (upper ? view.rowHeight(row) / 3 : view.rowHeight(row) * 2 / 3);
            return image.getPixelAt(view.viewport.getX() + view.trackColumnWidth() + juce::roundToInt(beat * session.viewZoom().arrangementPixelsPerBeat), y);
        };
        const auto empty = sample(18, true); // a bar shaded like those of beats 2 and 10
        require(sample(2, true) != empty && sample(10, false) != empty, "Each member's part shows in its own band");
        require(sample(2, false) == empty, "A band shows only its member's parts");
        const auto colour = session.trackColour(session.trackIdentity(0));
        require(std::abs(sample(2, true).getBrightness() - colour.getBrightness()) > 0.05f, "Miniatures are dimmed");
        session.setFolderCollapsed(folderID, true);
        view.refresh();
        require(sample(2, true) != empty, "Miniatures stay while the folder is collapsed");
        render(view, renders, "d51-folder-thumbnails.png");
    }

    // D52: a child without its own colour shows the nearest coloured folder's; its own colour wins.
    static void folderColourInheritance(const juce::File& directory)
    {
        ProjectSession session(directory.getChildFile("FolderColour"));
        require(session.newComposition().wasOk() && session.addTrack().wasOk() && session.addTrack().wasOk(), "Colour fixture");
        const auto plain = session.trackIdentity(0), own = session.trackIdentity(1), nestedChild = session.trackIdentity(2);
        const auto fallback = session.trackColour(plain);
        const juce::Colour outer(0xffa8703a), inner(0xff4a6ba8), mine(0xff8b6fa8);
        require(session.createFolder("Outer", { plain, own }).wasOk() && session.createFolder("Inner", { nestedChild }).wasOk(), "Folders");
        const auto outerID = session.trackFolder(plain), innerID = session.trackFolder(nestedChild);
        require(session.setFolderParent(innerID, outerID).wasOk(), "Nest the inner folder");
        require(session.setTrackColour(own, mine).wasOk(), "One child has its own colour");
        require(session.trackColour(plain) == fallback && !session.trackHasColour(plain), "An uncoloured folder passes nothing on");
        require(session.setFolderColour(outerID, outer).wasOk(), "Colour the outer folder");
        require(session.trackColour(plain) == outer && session.trackHasColour(plain) && !session.trackHasCustomColour(plain),
                "A child without a colour inherits it, without writing its own");
        require(session.trackColour(own) == mine, "A child's own colour wins");
        require(session.trackColour(nestedChild) == outer, "A nested child inherits through an uncoloured folder");
        require(session.setFolderColour(innerID, inner).wasOk() && session.trackColour(nestedChild) == inner, "The nearest folder wins");
        require(session.undo() && session.trackColour(nestedChild) == outer, "Undoing the folder colour updates the child");
        require(session.moveTracksToFolder({ plain }, {}).wasOk() && session.trackColour(plain) == fallback,
                "Leaving the folder drops the inherited colour");
        require(session.resetTrackColour(own).wasOk() && session.trackColour(own) == outer, "Resetting a child returns to the folder's colour");
    }

    // D55: every visible channel header carries a small post-fader stereo meter at its right edge.
    static void headerMeters(const juce::File& directory, const juce::File& renders)
    {
        ProjectSession session(directory.getChildFile("HeaderMeters"));
        require(session.newComposition().wasOk() && session.addTrack().wasOk() && session.addBusTrack().wasOk(), "Meter fixture");
        require(session.setTrackHeight(session.trackIdentity(0), 152).wasOk(), "One tall row");
        Arrangement view(session);
        view.setSize(1040, 520);
        view.refresh();
        std::vector<juce::Component*> meters;
        std::function<void(juce::Component&)> collect = [&](juce::Component& c)
        {
            for (auto* child : c.getChildren())
            {
                if (child->getTitle() == "Track level") meters.push_back(child);
                collect(*child);
            }
        };
        collect(view);
        require(static_cast<int>(meters.size()) == session.trackNames().size(), "Tracks, the bus and the master each have a meter");
        for (auto* meter : meters)
        {
            const auto* header = meter->getParentComponent();
            require(meter->isVisible() && meter->getWidth() == 9 && meter->getRight() >= header->getWidth() - 3,
                    "The meter sits at the header's right edge");
            require(meter->getHeight() == header->getHeight() - 4, "The meter follows the row height, tall rows included");
            for (auto* sibling : header->getChildren())
                if (sibling != meter && sibling->isVisible())
                    require(!sibling->getBounds().intersects(meter->getBounds()), "The meter never covers a header control");
        }
        const auto track = session.trackIdentity(0);
        const auto strip = session.trackMeter(track, 0), header = session.trackMeter(track, 1);
        require(strip.leftDb <= -60 && header.leftDb <= -60 && !header.clipped, "Both readers read silence independently");
        require(ProjectSession::MeterBallistics::fraction(6.0) == 1.0f && ProjectSession::MeterBallistics::fraction(-60.0) == 0.0f,
                "The header shares the strip's -60..+6 dB scale");
        // D45 fix: marker lines cross the pinned bus/FX/master footer too.
        juce::String lane;
        require(session.addMarkerLane("Markers", &lane).wasOk() && session.addMarker(lane, 30, 0, false).wasOk(), "A marker at beat 30");
        require(session.setMarkerLaneColour(lane, juce::Colour(0xffff0000)).wasOk(), "A red lane");
        view.refresh();
        const auto image = view.createComponentSnapshot(view.getLocalBounds(), true, 1.0f);
        const auto master = view.rowOfTrackIndex(session.trackNames().size() - 1);
        const auto x = view.viewport.getX() + view.trackColumnWidth() + juce::roundToInt(30 * session.viewZoom().arrangementPixelsPerBeat);
        const auto y = view.viewport.getY() + view.rowTop(master) + view.rowHeight(master) / 2;
        require(image.getPixelAt(x, y).getRed() > image.getPixelAt(x + 3, y).getRed() + 60, "The marker line crosses the master row");
        render(view, renders, "d55-header-meters.png");
    }

    // D54: hidden channels lose their row but keep playing; ten named presets recall visibility.
    static void visibilityPresets(const juce::File& directory)
    {
        ProjectSession session(directory.getChildFile("ViewPresets"));
        require(session.newComposition().wasOk() && session.addTrack().wasOk() && session.addTrack().wasOk(), "Preset fixture");
        const auto a = session.trackIdentity(0), b = session.trackIdentity(1), c = session.trackIdentity(2);
        require(session.createFolder("Brass", { c }).wasOk(), "Preset folder");
        const auto folderID = session.trackFolder(c);
        Arrangement view(session);
        view.setSize(900, 420);
        view.refresh();
        require(session.setTracksHidden({ b }, true).wasOk() && session.trackHidden(b) && session.isModified(), "Hide a track");
        view.refresh();
        require(view.rowOfTrackIndex(1) < 0 && view.rowOfTrackIndex(0) >= 0, "A hidden track has no row");
        require(!session.trackMuted(b), "Hiding never mutes");
        session.setFolderCollapsed(folderID, true);
        require(session.saveViewPreset(3, "  Strings only ").wasOk(), "Save preset 3");
        require(session.saveViewPreset(0, "x").failed() && session.saveViewPreset(11, "x").failed()
                && session.saveViewPreset(2, " ").failed(), "Slots and names are validated");
        require(session.viewPresets().size() == 1 && session.viewPresets()[0].name == "Strings only", "The preset is named");
        require(session.setTracksHidden({ b }, false).wasOk(), "Show the track again");
        session.setFolderCollapsed(folderID, false);
        require(session.addTrack().wasOk(), "A track added after the preset");
        const auto later = session.trackIdentity(3);
        require(session.recallViewPreset(3).wasOk() && session.trackHidden(b) && !session.trackHidden(a)
                && !session.trackHidden(later) && session.folderCollapsed(folderID),
                "Recall hides the saved tracks, keeps new tracks shown and restores folder states");
        require(session.undo() && !session.trackHidden(b), "Recall is one undo step");
        require(session.recallViewPreset(5).failed(), "An empty slot reports itself");
        const auto file = directory.getChildFile("ViewPresets.composer");
        require(session.redo() && session.save(file).wasOk() && session.open(file).wasOk(), "Reopen with presets");
        require(session.trackHidden(session.trackIdentity(1)) && session.viewPresets().size() == 1 && !session.isModified(),
                "Hidden tracks and presets persist");
    }

    // D53: blocks welded to their parts (split at the edges, ripple on delete/insert) or loose.
    static std::vector<std::tuple<int, double, double>> layout(const ProjectSession& session)
    {
        std::vector<std::tuple<int, double, double>> result;
        for (const auto& p : session.parts())
            result.emplace_back(p.track, std::round(p.start * 1000) / 1000, std::round((p.start + p.length) * 1000) / 1000);
        std::sort(result.begin(), result.end());
        return result;
    }
    static void arrangementBlocks(const juce::File& directory, const juce::File& renders)
    {
        using T = std::tuple<int, double, double>;
        ProjectSession session(directory.getChildFile("ArrangementBlocks"));
        require(session.newComposition().wasOk() && session.addTrack().wasOk(), "Block fixture");
        require(session.deleteParts([&] { std::vector<juce::ValueTree> all; for (const auto& p : session.parts()) all.push_back(p.identity); return all; }()).wasOk(),
                "Start without parts");
        require(session.addPart(0, 0, 16).wasOk() && session.addPart(1, 4, 8).wasOk() && session.addPart(0, 20, 4).wasOk(), "Block parts");
        require(session.arrangementWelded() && !session.arrangementTrackShown(), "Blocks start welded; the lane starts hidden");
        int a = 0, b = 0;
        require(session.addArrangementBlock(0, 8, "Verse", &a).wasOk() && session.addArrangementBlock(8, 16, "Chorus", &b).wasOk(), "Two blocks");
        require(session.arrangementTrackShown(), "Adding a block shows the lane");
        require(session.addArrangementBlock(12, 20, "Bridge").failed(), "Blocks never overlap");
        require(session.addArrangementBlock(30, 34, " ").failed(), "Blocks need a name");
        const auto original = layout(session);

        require(session.moveArrangementBlock(b, 32, false).wasOk(), "Move the welded chorus");
        require(layout(session) == std::vector<T> { { 0, 0, 8 }, { 0, 20, 24 }, { 0, 32, 40 }, { 1, 4, 8 }, { 1, 32, 36 } },
                "Parts are split at the block edges and the inside follows the block");
        require(session.arrangementBlocks().back().start == 32, "The block moved");
        require(session.undo() && layout(session) == original && session.arrangementBlocks()[1].start == 8, "One undo restores parts and block");

        require(session.setArrangementWelded(false).wasOk() && session.moveArrangementBlock(b, 40, false).wasOk()
                && layout(session) == original, "A loose block moves alone");
        require(session.undo() && session.undo() && session.arrangementWelded(), "Undo the loose move and the switch");

        require(session.moveArrangementBlock(a, 40, true).wasOk(), "Copy the verse");
        require(layout(session) == std::vector<T> { { 0, 0, 8 }, { 0, 8, 16 }, { 0, 20, 24 }, { 0, 40, 48 }, { 1, 4, 8 }, { 1, 8, 12 }, { 1, 44, 48 } },
                "A welded copy duplicates the inside and leaves the source");
        require(session.arrangementBlocks().size() == 3 && session.arrangementBlocks().back().name == "Verse", "The copy keeps the name");
        require(session.undo() && layout(session) == original, "Copy undoes");

        require(session.deleteArrangementBlock(a).wasOk(), "Delete the welded verse");
        require(layout(session) == std::vector<T> { { 0, 0, 8 }, { 0, 12, 16 }, { 1, 0, 4 } }, "Its content goes and later parts close the gap");
        require(session.arrangementBlocks().size() == 1 && session.arrangementBlocks()[0].start == 0, "Later blocks close the gap");
        require(session.undo() && layout(session) == original, "Delete undoes");

        require(session.insertArrangementBlock(10, 4, "Break").failed(), "Insert only at a block edge");
        require(session.insertArrangementBlock(8, 4, "Break").wasOk(), "Insert a break between the blocks");
        require(layout(session) == std::vector<T> { { 0, 0, 8 }, { 0, 12, 20 }, { 0, 24, 28 }, { 1, 4, 8 }, { 1, 12, 16 } },
                "Later parts make room");
        require(session.undo() && layout(session) == original, "Insert undoes");

        require(session.duplicateArrangementBlock(a).wasOk(), "Duplicate the verse");
        require(session.arrangementBlocks().size() == 3 && session.arrangementBlocks()[1].start == 8
                && session.arrangementBlocks()[2].start == 16, "The copy follows the block and pushes the rest");
        require(session.undo() && layout(session) == original, "Duplicate undoes");

        require(session.setPlaylist({ a, 999 }).failed(), "Playlist entries must exist");
        require(session.setPlaylist({ a, a, b }).wasOk() && session.playlist() == std::vector<int> { a, a, b }, "A playlist with a repeat");
        const auto file = directory.getChildFile("ArrangementBlocks.composer");
        require(session.save(file).wasOk() && session.open(file).wasOk(), "Reopen with blocks");
        require(session.arrangementBlocks().size() == 2 && session.playlist().size() == 3 && session.arrangementWelded()
                && session.arrangementTrackShown() && !session.isModified(), "Blocks, playlist and lane persist");
        require(session.flattenPlaylist().wasOk(), "Flatten the playlist");
        require(session.arrangementBlocks().empty(), "Flatten leaves a linear song without blocks");
        require(layout(session) == std::vector<T> { { 0, 0, 8 }, { 0, 8, 16 }, { 0, 16, 24 }, { 0, 28, 32 }, { 1, 4, 8 }, { 1, 12, 16 }, { 1, 16, 20 } },
                "Each entry carries its block's parts and the rest moves after the sequence");
        require(session.playlist().empty() && !session.playlistPlayback(), "The playlist starts over");
        require(session.undo() && session.arrangementBlocks().size() == 2 && layout(session) == original, "Flatten is one undo step");

        // The lane: shown with the document, under the markers, blocks drawn at their beats.
        Arrangement view(session);
        view.setSize(900, 420);
        view.refresh();
        ArrangementLane* found = nullptr;
        std::function<void(juce::Component&)> find = [&](juce::Component& c)
        { for (auto* child : c.getChildren()) { if (auto* l = dynamic_cast<ArrangementLane*>(child)) found = l; find(*child); } };
        find(view);
        require(found != nullptr, "The arrangement lane exists");
        auto& lane = *found;
        require(lane.isVisible() && lane.getHeight() == ArrangementLane::height, "The lane sits in the sticky header");
        const auto chorus = session.arrangementBlocks()[1];
        const auto inside = lane.xOf((chorus.start + chorus.end) / 2);
        require(lane.blockAt(inside).has_value() && lane.blockAt(inside)->id == chorus.id, "Hit testing finds the block under the pointer");
        // Inline rename: Tab commits and moves to the next block, Escape cancels.
        const auto verse = session.arrangementBlocks()[0];
        lane.beginRename(verse.id);
        require(lane.editing() && lane.editor.getText() == verse.name, "Rename opens inline over the block");
        lane.editor.setText("Intro", false);
        lane.editor.keyPressed(juce::KeyPress(juce::KeyPress::tabKey));
        require(session.arrangementBlocks()[0].name == "Intro" && lane.editing() && lane.renaming == chorus.id,
                "Tab commits and moves to the next block");
        lane.editor.setText("Discarded", false);
        lane.editor.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
        require(!lane.editing() && session.arrangementBlocks()[1].name == chorus.name, "Escape cancels");
        require(session.undo() && session.arrangementBlocks()[0].name == verse.name, "An inline rename is one undo step");
        session.setArrangementTrackShown(false);
        view.refresh();
        require(!lane.isVisible(), "Hiding the lane gives its height back");
        session.setArrangementTrackShown(true);
        view.refresh();
        render(view, renders, "d53-arrangement-track.png");
    }

    // Review fixes: visual folder height, nested header layout, the ruler's arrangement entry.
    static void folderLayout(const juce::File& directory, const juce::File& renders)
    {
        ProjectSession session(directory.getChildFile("FolderLayout"));
        require(session.newComposition().wasOk(), "Layout fixture");
        for (int i = 0; i < 3; ++i) require(session.addTrack().wasOk(), "Layout tracks");
        const auto a = session.trackIdentity(0), b = session.trackIdentity(1), c = session.trackIdentity(2);
        require(session.createFolder("Strings", { a, b }).wasOk() && session.createFolder("Violins", { c }).wasOk(), "Folders");
        const auto outer = session.trackFolder(a), inner = session.trackFolder(c);
        require(session.setFolderParent(inner, outer).wasOk(), "Nest");
        require(session.setFolderColour(outer, juce::Colour(0xffa8703a)).wasOk(), "Colour the outer folder");
        require(session.folderHeight(outer) == trackHeight::normal, "A new folder starts at the Normal height");
        require(session.setFolderHeight(outer, 10).failed(), "Folder heights keep the track range");
        require(session.setFolderHeight(outer, 76).wasOk() && session.folderHeight(outer) == 76, "Resize a visual folder");
        require(session.undo() && session.folderHeight(outer) == trackHeight::normal, "Folder resize undoes");
        require(session.redo(), "Redo the resize");

        Arrangement view(session);
        view.setSize(1040, 520);
        view.refresh();
        const auto rows = view.rowInfo();
        const auto folderRow = static_cast<int>(std::find_if(rows.begin(), rows.end(), [&](const auto& r) { return r.isFolder && r.folder == outer; }) - rows.begin());
        require(view.rowHeight(folderRow) == 76, "The folder row takes its own height");
        std::map<int, juce::Component*> headers;
        std::function<void(juce::Component&)> collect = [&](juce::Component& c)
        {
            for (auto* child : c.getChildren())
            {
                if (child->getTitle() == "Track level") headers[child->getParentComponent()->getY()] = child->getParentComponent();
                collect(*child);
            }
        };
        collect(view);
        const auto headerOf = [&](int track) { return headers.at(view.rowTop(view.rowOfTrackIndex(track))); };
        const auto rootX = headerOf(3)->getX();
        require(headerOf(0)->getX() == rootX + 14 && headerOf(2)->getX() == rootX + 28,
                "A nested header steps right as a whole, 14 px per level");
        require(headerOf(2)->getRight() == headerOf(3)->getRight(), "Every header still ends at the column edge");
        render(view, renders, "folder-layout.png");

        // The ruler menu offers the arrangement track next to the marker actions.
        MainComponent main(directory.getChildFile("FolderLayoutApp"));
        const auto menu = main.rulerRowsMenu();
        bool found = false;
        for (juce::PopupMenu::MenuItemIterator it(menu); it.next();) found = found || it.getItem().itemID == command::showArrangementTrack;
        require(found, "The ruler menu adds the arrangement track");
    }

    // D53 revision: the playlist panel docked right; the global band closes with its seam.
    static void playlistPanel(const juce::File& directory, const juce::File& renders)
    {
        MainComponent main(directory.getChildFile("PlaylistPanelApp"));
        main.setSize(1400, 800);
        auto& session = main.session;
        int a = 0, b = 0;
        require(session.addArrangementBlock(0, 16, "Verse", &a).wasOk() && session.addArrangementBlock(16, 24, "Chorus", &b).wasOk(), "Panel blocks");
        main.refresh();
        const auto wide = main.arrangement.getWidth();
        require(!main.playlistPanel.isVisible() && main.commands.invoke(command::togglePlaylistPanel)
                && main.playlistPanel.isVisible(), "The command shows the panel");
        require(main.arrangement.getWidth() == wide - style::metrics::inspectorWidth - 12
                && main.playlistPanel.getRight() == main.getWidth() - style::metrics::workspacePadding, "The panel docks right and the arrangement gives way");
        auto& panel = main.playlistPanel;
        // The LIST chip is lit while the panel is open.
        ArrangementLane* lane = nullptr;
        std::function<void(juce::Component&)> find = [&](juce::Component& c)
        { for (auto* child : c.getChildren()) { if (auto* l = dynamic_cast<ArrangementLane*>(child)) lane = l; find(*child); } };
        find(main.arrangement);
        require(lane != nullptr && lane->playlistShown, "LIST is lit while the playlist is open");
        // The lane's "+" adds a four-bar block right after the last one, wherever the playhead is.
        const auto before = session.arrangementBlocks().size();
        const auto lastEnd = session.arrangementBlocks().back().end;
        require(session.seek(2).wasOk(), "Playhead inside a block");
        main.commands.invoke(command::addArrangementBlock);
        require(session.arrangementBlocks().size() == before + 1 && session.arrangementBlocks().back().start == lastEnd
                && session.arrangementBlocks().back().end == lastEnd + 16, "+ appends a four-bar block after the last block");
        require(session.undo(), "Undo the added block");
        panel.insert(a, 0);
        panel.insert(b, 1);
        panel.insert(a, 2);
        require(session.playlist() == std::vector<int> { a, b, a }, "Entries append in order");
        // Drag entry 0 below entry 1.
        panel.move(0, 2);
        require(session.playlist() == std::vector<int> { b, a, a }, "Dragging reorders the playlist");
        require(session.undo() && session.playlist() == std::vector<int> { a, b, a } && session.redo(), "A reorder is one undo step");
        panel.selected = 2;
        require(panel.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey)) && session.playlist() == std::vector<int> { b, a },
                "Delete removes the selected entry");
        require(panel.lengthText(session.arrangementBlocks()[0]) == "4 bars" && panel.lengthText(session.arrangementBlocks()[1]) == "2 bars",
                "Entries show their length in bars");
        // The ruler menu no longer adds markers or blocks: their lanes carry a "+".
        const auto ruler = main.rulerRowsMenu();
        for (juce::PopupMenu::MenuItemIterator it(ruler); it.next();)
            require(it.getItem().itemID != command::addMarkerAtPlayhead && it.getItem().itemID != command::addArrangementBlock,
                    "The ruler menu leaves adding to the lane headers");
        if (renders != juce::File())
        {
            renders.createDirectory();
            juce::PNGImageFormat png;
            juce::FileOutputStream stream(renders.getChildFile("d53-playlist-panel.png"));
            stream.setPosition(0); stream.truncate();
            require(png.writeImageToStream(main.createComponentSnapshot(main.getLocalBounds()), stream), "Render the panel");
        }
        panel.closeButton.triggerClick(); // JUCE posts the click, so wait for it rather than one fixed pause
        for (int i = 0; i < 100 && (panel.isVisible() || lane->playlistShown); ++i)
            juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
        require(!panel.isVisible() && !lane->playlistShown, "The close button hides the panel and unlights LIST");
    }

    // D60: Monitor FX shares the right dock with the playlist; MONITOR and its on/off glyph sit at
    // the right end of the transport bar.
    static void monitorFxPanel(const juce::File& directory, const juce::File& renders)
    {
        MainComponent main(directory.getChildFile("MonitorFxPanelApp"));
        main.setSize(1400, 800);
        auto& fx = main.session.monitorFx();
        main.refresh();
        // Pending document setup settles first, so the history baseline is the document's own.
        juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
        const bool couldUndo = main.session.canUndo();
        require(main.monitorFxButton.getButtonText() == "MONITOR FX" && !main.monitorFxButton.getToggleState()
                && !main.monitorBypassButton.getToggleState() && main.commands.enabled(command::bypassMonitorFx),
                "Monitor starts off and can be switched on");
        const int monitorRight = main.transportBounds.getRight() - 8; // MONITOR FX closes the bar; Commands sits before it.
        // D60 (final): the power glyph lives inside the MONITOR FX button, at its right end.
        require(main.monitorFxButton.getRight() == monitorRight && main.monitorBypassButton.getParentComponent() == &main.monitorFxButton
                && main.monitorBypassButton.getRight() == main.monitorFxButton.getWidth(), "MONITOR and its glyph sit at the right end");
        const auto wide = main.arrangement.getWidth();
        require(main.commands.invoke(command::togglePlaylistPanel) && main.commands.invoke(command::toggleMonitorFxPanel)
                && main.monitorFxPanel.isVisible() && !main.playlistPanel.isVisible()
                && main.arrangement.getWidth() == wide - style::metrics::inspectorWidth - 12
                && main.monitorFxPanel.getRight() == main.getWidth() - style::metrics::workspacePadding, "Monitor FX replaces the playlist in the right dock");
        auto& panel = main.monitorFxPanel;
        // Chains saved for another device list as unavailable, so this check needs no hardware.
        juce::PluginDescription effect;
        effect.pluginFormatName = "VST3";
        const MonitorFx::Pair studio { "Studio interface", 1, false }, booth { "Studio interface", 2, false };
        for (const auto* name : { "Room correction", "Crossfeed", "Limiter" })
        {
            effect.name = name; effect.fileOrIdentifier = juce::String("/test/") + name + ".vst3";
            require(fx.addPlugin(studio, effect).wasOk(), "Store a chain for an absent device");
        }
        fx.setPairName(booth, "Booth");
        require(fx.pairName(studio) == "Studio interface 3-4", "Outputs show their channels until renamed");
        // Rename: Tab commits and moves the editor to the next output; Enter commits and closes.
        panel.beginRename(studio);
        require(panel.nameEditor.isVisible(), "Double-click opens the name editor");
        panel.nameEditor.setText("Speakers", false);
        require(panel.keyPressed(juce::KeyPress(juce::KeyPress::tabKey), &panel.nameEditor) && fx.pairName(studio) == "Speakers"
                && panel.renaming && panel.renaming->same(booth) && panel.nameEditor.getText() == "Booth",
                "Tab renames and moves to the next output");
        panel.nameEditor.setText("Vocal booth", false);
        panel.nameEditor.onReturnKey();
        require(fx.pairName(booth) == "Vocal booth" && !panel.nameEditor.isVisible(), "Enter renames and closes the editor");
        // Drag: the gap under the last slot moves the first slot to the end.
        panel.layoutRows();
        const auto lastSlot = std::find_if(panel.rows.begin(), panel.rows.end(), [&](const auto& r) { return r.slot == 2 && r.pair.same(studio); });
        require(lastSlot != panel.rows.end() && panel.dropIndexAt(studio, lastSlot->bounds.getBottom() - 2) == 3, "The drop gap follows the pointer");
        fx.movePluginTo(studio, 0, panel.dropIndexAt(studio, lastSlot->bounds.getBottom() - 2));
        require(fx.chain(studio)->slots.back().description.name == "Room correction", "Dragging reorders the slots");
        // The glyph switches Monitor on and off; MONITOR follows it.
        main.monitorBypassButton.triggerClick(); // asynchronous: wait for the click to be delivered
        for (int i = 0; i < 100 && (!fx.enabled()); ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
        require(fx.enabled() && main.monitorFxButton.getToggleState() && main.monitorBypassButton.getToggleState(), "The glyph switches Monitor on");
        require(main.monitorBypassButton.getTooltip().contains(main.commands.shortcut(command::bypassMonitorFx)), "The glyph names its live binding");
        require(!main.session.isModified() && main.session.canUndo() == couldUndo, "Monitor FX stays out of the document and its history");
        if (renders != juce::File())
        {
            renders.createDirectory();
            juce::PNGImageFormat png;
            juce::FileOutputStream stream(renders.getChildFile("d60-monitor-fx-panel.png"));
            stream.setPosition(0); stream.truncate();
            require(png.writeImageToStream(main.createComponentSnapshot(main.getLocalBounds()), stream), "Render the Monitor FX panel");
        }
        main.monitorBypassButton.triggerClick();
        for (int i = 0; i < 100 && (fx.enabled()); ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
        for (int i = 0; i < 3; ++i) fx.removePlugin(studio, 0);
        fx.setPairName(studio, {}); fx.setPairName(booth, {});
        panel.closeButton.triggerClick();
        for (int i = 0; i < 100 && (panel.isVisible()); ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
        require(!panel.isVisible() && !fx.enabled() && fx.chain(studio) == nullptr, "Close hides the panel; Monitor off and the chains gone");
    }
    static void emptyFolderMenu(const juce::File& directory)
    {
        ProjectSession session(directory.getChildFile("EmptyFolderMenu"));
        require(session.newComposition().wasOk() && session.createFolder("Empty", {}).wasOk(), "Create empty folder");
        const auto emptyID = session.selectedFolder();
        require(emptyID.isNotEmpty() && session.folderTracks(emptyID).empty(), "Folder starts empty");
        Arrangement view(session);
        require(view.folderMenu(emptyID).getNumItems() > 0, "Context menu builds cleanly for an empty folder");
        view.performFolderCommand(command::deleteFolder);
        require(session.folder(emptyID).id.isEmpty(), "Deleting an empty folder succeeds without crashing");
    }
    // A header dragged past the visible rows scrolls them while the pointer rests there, and lands where the line shows.
    static void trackDragScroll(const juce::File& directory)
    {
        ProjectSession session(directory.getChildFile("TrackDragScroll"));
        require(session.newComposition().wasOk(), "Drag scroll fixture");
        while (session.musicalTrackCount() < 24) require(session.addTrack().wasOk(), "Drag scroll tracks");
        Arrangement view(session);
        view.setSize(1040, 720);
        view.onChanged = [&] { view.refresh(); };
        view.refresh();
        auto* timeline = view.viewport.getViewedComponent();
        const auto dragged = session.trackIdentity(0);
        const auto position = [&](const juce::ValueTree& track)
        {
            for (int i = 0; i < session.musicalTrackCount(); ++i) if (session.trackIdentity(i) == track) return i;
            return -1;
        };
        // `y` is in the viewport: the pointer rests there while the rows move under it.
        const auto event = [&](float y)
        {
            const juce::Point<float> point(6.0f, y + static_cast<float>(view.viewport.getViewPositionY()));
            return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),
                1.0f, 0, 0, 0, 0, timeline, timeline, juce::Time::getCurrentTime(), point, juce::Time::getCurrentTime(), 1, false);
        };
        const auto viewY = [&] { return view.viewport.getViewPositionY(); };
        const auto height = static_cast<float>(view.viewport.getMaximumVisibleHeight());
        const int limit = timeline->getHeight() - view.viewport.getMaximumVisibleHeight();
        require(limit > 300, "Fixture: the tracks do not fit in the view");

        timeline->mouseDown(event(static_cast<float>(view.rowTop(0) + 8)));
        timeline->mouseDrag(event(static_cast<float>(view.rowTop(0) + view.rowHeight(0) + 10)));
        require(viewY() == 0, "A drag inside the visible rows does not scroll");
        for (int i = 0; i < 6; ++i) timeline->mouseDrag(event(height + 60));
        const auto partway = viewY();
        require(partway > 0 && partway < limit, "Past the bottom the rows scroll while the pointer rests");
        timeline->mouseUp(event(height + 60));
        const int landed = position(dragged);
        const int row = view.rowOfTrackIndex(landed);
        require(landed > 0 && landed < session.musicalTrackCount() - 1 && view.rowTop(row) < viewY() + view.viewport.getMaximumVisibleHeight(),
                "A release partway lands at the visible edge, not at the end of the list");
        timeline->mouseDrag(event(height + 60));
        require(viewY() == partway, "Nothing scrolls after the release");
        require(session.undo() && position(dragged) == 0, "The drag is one undo step");
        view.refresh();

        // To the end, then back up past the header to the very top.
        view.viewport.setViewPosition(0, 0);
        timeline->mouseDown(event(static_cast<float>(view.rowTop(0) + 8)));
        for (int i = 0; i < 400; ++i) timeline->mouseDrag(event(height + 60));
        require(viewY() == limit, "The rows scroll to the end");
        timeline->mouseUp(event(height + 60));
        require(position(dragged) == session.musicalTrackCount() - 1, "The track lands last");
        view.viewport.setViewPosition(0, limit);
        timeline->mouseDown(event(static_cast<float>(view.rowTop(view.rowOfTrackIndex(position(dragged))) + 8 - viewY())));
        for (int i = 0; i < 400; ++i) timeline->mouseDrag(event(-40));
        require(viewY() == 0, "The rows scroll back to the top");
        timeline->mouseUp(event(-40));
        require(position(dragged) == 0, "The track lands first");
    }
    static void run(const juce::File& directory, const juce::File& renders = {})
    {
        trackDragScroll(directory);
        emptyFolderMenu(directory);
        playlistPanel(directory, renders);
        monitorFxPanel(directory, renders);
        folderLayout(directory, renders);
        arrangementBlocks(directory, renders);
        visibilityPresets(directory);
        headerMeters(directory, renders);
        folderColourInheritance(directory);
        folderThumbnails(directory, renders);
        pinToTop(directory, renders);
    }
};
}
