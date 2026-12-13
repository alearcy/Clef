#pragma once

namespace composer
{
// D48: zoom and fit to width/height in both surfaces, with toggle-back and saved zoom.
struct FitViewChecks
{
    static bool near(double a, double b, double tolerance = 1.0e-6) { return std::abs(a - b) <= tolerance; }

    static void thinning()
    {
        const auto bars = meter::barsBetween({ { 0, 4, 4 } }, 0, 4 * 40);
        require(meter::thinned(bars, 18, 8).size() == bars.size(), "Bars stay at the default zoom");
        const auto kept = meter::thinned(bars, 2, 40);
        require(kept.size() == 5 && kept[0].number == 1 && kept[1].number == 9, "At 2 px/beat every 8th bar keeps its label");
        const auto mixed = meter::thinned(meter::barsBetween({ { 0, 4, 4 }, { 12, 3, 4 } }, 0, 40), 2, 40);
        require(std::any_of(mixed.begin(), mixed.end(), [](const auto& bar) { return bar.number == 4; }),
                "A bar that starts a new meter always stays");
    }

    static void commandDispatch(const juce::File& directory)
    {
        Commands commands(directory.getChildFile("FitKeys.xml"));
        bool rollFocused = false;
        int ran = 0;
        const juce::KeyPress w('W', 0, 0);
        commands.initialise({
            { command::fitRollWidth, "Fit piano roll width", "View", "", { w }, [&] { ran = 1; }, [&] { return rollFocused; } },
            { command::fitArrangementWidth, "Fit arrangement width", "View", "", { w }, [&] { ran = 2; }, [&] { return !rollFocused; } } });
        require(commands.dispatch(w) && ran == 2, "W fits the arrangement while it has focus");
        rollFocused = true;
        require(commands.dispatch(w) && ran == 1, "W fits the piano roll while it has focus");
    }

    static void arrangement(const juce::File& directory)
    {
        ProjectSession session(directory.getChildFile("FitArrangement"));
        require(session.newComposition().wasOk() && session.addTrack().wasOk() && session.addTrack().wasOk(), "Fit fixture tracks");
        require(session.addPart(0, 0, 16).wasOk() && session.addPart(1, 16, 24).wasOk(), "Parts end at beat 40");
        Arrangement view(session);
        view.setSize(900, 500);
        view.onChanged = [&] { view.refresh(); };
        view.refresh();
        auto& viewport = view.viewport;
        const auto lane = viewport.getMaximumVisibleWidth() - view.trackColumnWidth();

        view.zoom(1.25);
        require(near(session.viewZoom().arrangementPixelsPerBeat, 22.5), "Zoom in scales the arrangement");
        view.zoom(1.0 / 1.25);
        viewport.setViewPosition(200, 0);
        view.fitWidth();
        require(near(session.viewZoom().arrangementPixelsPerBeat, lane / 40.0) && viewport.getViewPositionX() == 0,
                "Fit width shows bar 1 to the last part end");
        view.fitWidth();
        require(near(session.viewZoom().arrangementPixelsPerBeat, 18) && viewport.getViewPositionX() == 200,
                "Fit width again returns to the previous zoom and scroll");
        view.fitWidth();
        view.zoom(1.25);
        const auto zoomed = session.viewZoom().arrangementPixelsPerBeat;
        view.fitWidth();
        require(!near(session.viewZoom().arrangementPixelsPerBeat, zoomed) && near(session.viewZoom().arrangementPixelsPerBeat, lane / 40.0),
                "A zoom in between makes the next fit fit again");

        // A selection does not narrow the fit: every visible track shares the area.
        require(session.selectTrack(1), "Select one track");
        std::vector<juce::ValueTree> tracks;
        for (int i = 0; i < session.trackNames().size(); ++i) tracks.push_back(session.trackIdentity(i));
        view.fitHeight();
        const auto fitted = session.trackHeight(tracks.front());
        require(tracks.size() > 1 && fitted > trackHeight::normal
                    && std::all_of(tracks.begin(), tracks.end(), [&](const auto& t) { return session.trackHeight(t) == fitted; }),
                "Every track shares the fitted height");
        const auto last = view.rowOfTrackIndex(static_cast<int>(tracks.size()) - 1);
        require(view.rowTop(last) + view.rowHeight(last) - viewport.getViewPositionY() <= viewport.getMaximumVisibleHeight(),
                "Every fitted track is in view");
        require(session.canUndo(), "Fit height is one undo step");
        view.fitHeight();
        require(session.trackHeight(tracks.front()) == trackHeight::normal && session.trackHeight(tracks.back()) == trackHeight::normal,
                "Fit height again restores the previous heights");

        // W and H toggle independently: each returns on its own axis whatever the order.
        view.zoom(1.25); const auto scale = session.viewZoom().arrangementPixelsPerBeat;
        view.fitWidth();
        view.fitHeight();
        require(view.fitActive(command::fitArrangementWidth) && view.fitActive(command::fitArrangementHeight), "Both fits are active");
        view.fitWidth();
        require(near(session.viewZoom().arrangementPixelsPerBeat, scale) && session.trackHeight(tracks.front()) == fitted
                    && view.fitActive(command::fitArrangementHeight), "W after H returns the width and keeps the height fit");
        view.fitHeight();
        require(session.trackHeight(tracks.front()) == trackHeight::normal, "H then returns the heights");
        view.fitWidth();
        require(!near(session.viewZoom().arrangementPixelsPerBeat, scale), "W fits again");
        session.clearTrackSelection();
        require(view.canFitHeight(), "Without a selection every visible track is a target");

        // Both fits survive save and reopen: lit, and each toggles back on its own axis.
        view.zoom(1.25);
        const auto unfitted = session.viewZoom().arrangementPixelsPerBeat;
        view.fitWidth();
        view.fitHeight();
        const auto fittedScale = session.viewZoom().arrangementPixelsPerBeat;
        const auto saved = directory.getChildFile("FitReopen.composer");
        view.forgetEndedFits();
        require(session.save(saved).wasOk() && session.newComposition().wasOk(), "Save the fitted view");
        view.refresh();
        require(!view.fitActive(command::fitArrangementWidth) && !view.fitActive(command::fitArrangementHeight), "A new document has no fit");
        require(session.open(saved).wasOk(), "Reopen the fitted view");
        view.refresh();
        view.restoreFitView();
        require(view.fitActive(command::fitArrangementWidth) && view.fitActive(command::fitArrangementHeight), "Both fits are lit after reopening");
        view.fitWidth();
        require(near(session.viewZoom().arrangementPixelsPerBeat, unfitted) && !near(unfitted, fittedScale), "W toggles back after reopening");
        view.fitHeight();
        require(session.trackHeight(session.trackIdentity(0)) == trackHeight::normal, "H toggles back after reopening");

        const auto file = directory.getChildFile("FitArrangement.composer");
        session.setViewZoom({ 500000, 1, 99 });
        require(near(session.viewZoom().arrangementPixelsPerBeat, 384000) && near(session.viewZoom().rollPixelsPerQuarter, 2)
                    && session.viewZoom().rollRowHeight == 24, "The zoom is clamped");
        session.setViewZoom({ 40, 150, 12 });
        require(session.save(file).wasOk() && session.newComposition().wasOk() && session.viewZoom() == ProjectSession::ViewZoom {},
                "A new document starts at the default zoom");
        require(session.open(file).wasOk() && session.viewZoom() == ProjectSession::ViewZoom { 40, 150, 12 }, "Reopen restores the zoom");
    }

    static void pianoRoll(const juce::File& directory)
    {
        ProjectSession session(directory.getChildFile("FitRoll"));
        require(session.newComposition().wasOk() && session.addPart(0, 0, 16).wasOk(), "Fit roll fixture");
        std::vector<juce::ValueTree> added;
        require(session.addNotes({ { 0, 1, 60, 80 }, { 4, 1, 64, 80 } }, added).wasOk(), "A narrow range");
        PianoRoll roll(session);
        roll.setSize(900, 520);
        roll.refresh();
        juce::Viewport* viewport = nullptr;
        for (auto* child : roll.getChildren()) if (auto* v = dynamic_cast<juce::Viewport*>(child)) viewport = v;
        require(viewport != nullptr, "Find the note viewport");
        const auto width = viewport->getMaximumVisibleWidth(), height = viewport->getMaximumVisibleHeight();

        roll.fitHeight();
        require(session.viewZoom().rollRowHeight == 18, "A range too narrow for the largest rows leaves the view alone");
        require(session.addNotes({ { 8, 1, 36, 80 }, { 12, 1, 84, 80 } }, added).wasOk(), "A wide range");
        roll.refresh();
        roll.fitHeight();
        const auto row = session.viewZoom().rollRowHeight;
        const auto top = viewport->getViewPositionY();
        require(row == std::max(6, height / 49), "Pitches 36-84 fill the height");
        require(top <= (127 - 84) * row && top + height >= (128 - 36) * row, "The range is in view");
        roll.fitHeight();
        require(session.viewZoom().rollRowHeight == 18, "Fit height again restores the row height");

        viewport->setViewPosition(120, viewport->getViewPositionY());
        roll.fitWidth();
        require(near(session.viewZoom().rollPixelsPerQuarter, width / 16.0) && viewport->getViewPositionX() == 0,
                "Fit width shows the whole part");
        roll.fitWidth();
        require(near(session.viewZoom().rollPixelsPerQuarter, 88) && viewport->getViewPositionX() == 120,
                "Fit width again restores zoom and scroll");
    }

    static juce::Button* button(juce::Component& parent, const juce::String& title)
    {
        for (auto* child : parent.getChildren())
            if (auto* b = dynamic_cast<juce::Button*>(child); b && b->getTitle() == title) return b;
        return nullptr;
    }
    static juce::MouseEvent wheelEvent(juce::Component& target, juce::Point<float> point, int mods)
    {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point, juce::ModifierKeys(mods), 1.0f, 0, 0, 0, 0,
                                &target, &target, juce::Time::getCurrentTime(), point, juce::Time::getCurrentTime(), 0, false);
    }

    // D91: lit fit buttons, scroll-bar zoom buttons, vertical zoom and the modifier wheel.
    static void controls(const juce::File& directory)
    {
        ProjectSession session(directory.getChildFile("ZoomControls"));
        require(session.newComposition().wasOk() && session.addTrack().wasOk() && session.addPart(0, 0, 16).wasOk(), "Zoom controls fixture");
        Arrangement view(session);
        view.setSize(900, 500);
        view.onChanged = [&] { view.refresh(); };
        view.refresh();
        auto& viewport = view.viewport;
        auto* fitWidth = button(view, "Fit arrangement width");
        auto* zoomIn = button(view, "Zoom arrangement in");
        auto* zoomOut = button(view, "Zoom arrangement out");
        auto* tallerIn = button(view, "Zoom arrangement vertically in");
        auto* tallerOut = button(view, "Zoom arrangement vertically out");
        require(fitWidth && button(view, "Fit arrangement height") && zoomIn && zoomOut && tallerIn && tallerOut,
                "The arrangement shows its fit and scroll-bar zoom buttons");
        require(fitWidth->getRight() == view.getWidth() - 32 && zoomIn->getRight() + ZoomScrollBars::gap == viewport.getRight() && zoomOut->getRight() + ZoomScrollBars::gap == zoomIn->getX()
                    && zoomIn->getY() == viewport.getBottom() && tallerIn->getBottom() + ZoomScrollBars::gap == viewport.getBottom()
                    && tallerOut->getBottom() + ZoomScrollBars::gap == tallerIn->getY() && tallerIn->getX() == viewport.getRight(),
                "Fit buttons close the tool row and both zoom pairs leave a gap before the waveform corner");

        fitWidth->onClick(); // synchronous: a posted click may miss a fixed wait on a loaded runner
        require(view.fitActive(command::fitArrangementWidth) && fitWidth->getToggleState(), "Fit width lights its button");
        view.zoom(1.25);
        require(!view.fitActive(command::fitArrangementWidth) && !fitWidth->getToggleState(), "A zoom after the fit darkens the button");

        session.setViewZoom({});
        view.refresh();
        zoomIn->onClick(); // synchronous: a posted click may miss a fixed wait on a loaded runner
        require(near(session.viewZoom().arrangementPixelsPerBeat, 22.5), "The + at the horizontal bar zooms in");

        const auto track = session.trackIdentity(0);
        const auto before = session.trackHeight(track);
        view.zoomTracks(true);
        require(session.trackHeight(track) == trackHeight::stepped(before, true) && session.canUndo(), "Vertical zoom steps every track one preset in one undo step");
        require(session.undo() && session.trackHeight(track) == before, "Undo returns the heights");
        for (int i = 0; i < 20; ++i) view.zoomTracks(false);
        require(session.trackHeight(track) == trackHeight::minimum, "Vertical zoom out stops at the minimum");

        session.setViewZoom({});
        view.refresh();
        const juce::MouseWheelDetails wheel { 0, 0.1f, false, false, false };
        viewport.mouseWheelMove(wheelEvent(viewport, { 300, 100 }, juce::ModifierKeys::commandModifier), wheel);
        require(near(session.viewZoom().arrangementPixelsPerBeat, 18 * 1.25 * 1.25), "⌘-wheel zooms in whole steps");
        const auto zoomedY = viewport.getViewPositionY();
        viewport.mouseWheelMove(wheelEvent(viewport, { 300, 100 }, 0), wheel);
        require(near(session.viewZoom().arrangementPixelsPerBeat, 18 * 1.25 * 1.25) && viewport.getViewPositionY() <= zoomedY,
                "A plain wheel still scrolls");

        std::vector<juce::ValueTree> added;
        require(session.addNotes({ { 0, 1, 60, 80 } }, added).wasOk(), "A note for the roll");
        PianoRoll roll(session);
        roll.setSize(900, 520);
        roll.refresh();
        require(button(roll, "Zoom piano roll vertically in") && button(roll, "Zoom piano roll out"), "The roll ends its scroll bars with zoom buttons");
        roll.zoomRows(true);
        require(session.viewZoom().rollRowHeight == juce::roundToInt(18 * 1.25), "Vertical zoom grows the rows one step");
        roll.zoomRows(true); roll.zoomRows(true);
        require(session.viewZoom().rollRowHeight == 24, "Rows stop at 24 pixels");
        roll.fitWidth();
        require(roll.fitActive(true) && !roll.fitActive(false), "Fit width is active in the roll");
        roll.zoom(1.25);
        require(!roll.fitActive(true), "A zoom after the fit ends it");
    }

    static void run(const juce::File& directory)
    {
        controls(directory);
        thinning();
        commandDispatch(directory);
        arrangement(directory);
        pianoRoll(directory);
    }
};
}
