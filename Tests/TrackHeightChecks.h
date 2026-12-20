#pragma once

static void checkTrackHeights(const juce::File& directory)
{
    ProjectSession session(directory.getChildFile("Heights"));
    auto first = session.trackIdentity(0);
    require(session.trackHeight(first) == trackHeight::normal, "Legacy tracks default to Normal");
    for (const juce::var bad : {juce::var("not a height"), juce::var(-1), juce::var(321), juce::var(50.5),
                               juce::var(std::numeric_limits<double>::quiet_NaN())})
    {
        first.setProperty(trackHeight::property, bad, nullptr);
        require(session.trackHeight(first) == trackHeight::normal, "Invalid heights fall back to Normal");
    }
    first.removeProperty(trackHeight::property, nullptr);
    require(session.addTrack().wasOk(), "Create independent height target");
    const auto second = session.trackIdentity(1);
    require(session.addPart(1, 8).wasOk(), "Create variable-height part");
    const auto part = session.selectedPart();
    std::vector<juce::ValueTree> added;
    require(session.addNotes({{1, 2, 60, 80}, {4, 1, 72, 90}}, added).wasOk(), "Prepare preview notes");
    for (int value : trackHeight::presets)
    {
        require(session.setTrackHeight(first, value).wasOk() && session.trackHeight(first) == value,
                "Each preset is supported");
        require(session.trackHeight(second) == trackHeight::normal, "Track heights remain independent");
    }
    require(session.setTrackHeight(first, 83).wasOk() && session.setTrackHeight(second, 152).wasOk(), "Custom heights");
    require(session.setTrackHeight(first, 23).failed() && session.setTrackHeight(first, 321).failed()
        && session.setTrackHeight({}, 76).failed(), "Validate bounds and target before mutation");
    const auto file = directory.getChildFile("Heights.composer");
    require(session.save(file).wasOk() && session.open(file).wasOk(), "Save and reopen heights");
    first = session.trackIdentity(0);
    require(session.trackHeight(first) == 83 && session.trackHeight(session.trackIdentity(1)) == 152,
            "Tracktion state persists independent custom and preset heights");
    require(!session.canUndo(), "Reopen resets history for gesture proof");
    Arrangement arrangement(session);
    arrangement.setSize(700, 300);
    arrangement.onChanged = [&] { arrangement.refresh(); };
    juce::Viewport* viewport = nullptr;
    for (auto* child : arrangement.getChildren()) if (auto* v = dynamic_cast<juce::Viewport*>(child)) viewport = v;
    require(viewport != nullptr, "Find variable-height viewport");
    auto* timeline = viewport->getViewedComponent();
    // The timeline grows with the cumulative row heights; the old "+" button under the tracks is
    // gone, so the same fact is asserted on the scrolled content height.
    // D29: the pinned master adds its own always-visible row under the scrolling channels.
    // D42: the tempo row sits between the ruler and the first track.
    const int tempoRow = session.tempoTrackHeight() + locator::bandHeight + style::trackBandHeight; // D90: the locator band closes the ruler; the seam closes the global band
    const auto masterHeight = session.trackHeight(session.masterTrackIdentity());
    const auto expectedContentHeight = [masterHeight, tempoRow](int stacked) { return 24 + tempoRow + stacked + masterHeight + 38; };
    require(timeline->getHeight() == expectedContentHeight(83 + 152), "Timeline height follows cumulative track heights");
    const auto event = [&](float x, float y)
    {
        const juce::Point<float> point(x, y);
        const auto time = juce::Time::getCurrentTime();
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point,
            juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 1, 0, 0, 0, 0,
            timeline, timeline, time, point, time, 1, false);
    };
    timeline->mouseMove(event(20, 107 + tempoRow));
    require(timeline->getMouseCursor() == juce::MouseCursor(juce::MouseCursor::UpDownResizeCursor), "Edge resize cursor");
    timeline->mouseDown(event(20, 107 + tempoRow));
    timeline->mouseUp(event(20, 107 + tempoRow));
    require(!session.canUndo() && !session.isModified(), "Stationary resize is a no-op");
    timeline->mouseDown(event(20, 107 + tempoRow));
    timeline->mouseDrag(event(20, 122 + tempoRow));
    timeline->mouseDrag(event(20, 138 + tempoRow));
    require(session.trackHeight(first) == 83 && !session.isModified() && !session.canUndo(),
            "Live preview does not dirty project or create history");
    require(timeline->getHeight() == expectedContentHeight(76 + 152), "The live preview snaps to the nearest preset");
    require(timeline->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)), "Escape cancels resize");
    timeline->mouseUp(event(20, 138 + tempoRow));
    require(session.trackHeight(first) == 83 && !session.canUndo() && timeline->getHeight() == expectedContentHeight(83 + 152),
            "Cancel restores layout without history");
    timeline->mouseDown(event(20, 107 + tempoRow));
    for (int y : {110, 115, 120, 130}) timeline->mouseDrag(event(20, static_cast<float>(y + tempoRow)));
    timeline->mouseUp(event(20, 130 + tempoRow));
    require(session.trackHeight(first) == 76 && session.isModified(), "Gesture commits the nearest preset height");
    require(session.undo() && session.trackHeight(first) == 83 && !session.canUndo(), "Whole resize undoes in one step");
    require(session.redo() && session.trackHeight(first) == 76, "Resize redo");
    arrangement.refresh();
    timeline->mouseDown(event(20, 100 + tempoRow));
    timeline->mouseDrag(event(20, 2000 + tempoRow));
    timeline->mouseUp(event(20, 2000 + tempoRow));
    require(session.trackHeight(first) == trackHeight::presets.back(), "Drag stops at Jumbo");
    require(session.selectTrack(0), "Select first track for height preset commands");
    arrangement.performCommand(command::trackBig);
    require(session.trackHeight(first) == 152, "Big preset is 152");
    arrangement.performCommand(command::trackJumbo);
    require(session.trackHeight(first) == 304, "Jumbo preset is double Big (304)");
    session.setTrackHeight(first, 152);
    arrangement.refresh();
    timeline->mouseDown(event(20, 176 + tempoRow));
    timeline->mouseDrag(event(20, -1000 + tempoRow));
    timeline->mouseUp(event(20, -1000 + tempoRow));
    require(session.trackHeight(first) == trackHeight::minimum, "Drag clamps at minimum");
    require(session.setTrackHeight(first, 83).wasOk(), "Restore unequal heights");
    // A height command acts on every selected track in one undo step, and Increase moves one preset.
    require(session.selectTrack(0) && session.selectTrack(1, true), "Select both tracks");
    arrangement.performCommand(command::trackNormal);
    require(session.trackHeight(first) == 76 && session.trackHeight(session.trackIdentity(1)) == 76, "A preset sizes every selected track");
    arrangement.performCommand(command::trackHeightDecrease);
    require(session.trackHeight(first) == 38 && session.trackHeight(session.trackIdentity(1)) == 38, "Decrease steps every selected track one preset");
    require(session.undo() && session.undo() && session.trackHeight(first) == 83 && session.trackHeight(session.trackIdentity(1)) == 152,
            "Each multi-track height change undoes in one step");
    arrangement.refresh();
    viewport->setViewPosition(80, 70);
    // D29: the sticky master block covers the view's bottom; the second track shows above it.
    timeline->mouseDown(event(100, 120 + tempoRow));
    require(session.selectedTrackIndex() == 1, "Fixed header hit testing respects both scroll axes and variable heights");
    // The part starts at beat 8 behind the fixed track column, so the press lands on its bounds.
    const float partX = static_cast<float>(arrangement.trackColumnWidth() + 8 * 18 + 20);
    timeline->mouseDown(event(partX, 120 + tempoRow));
    timeline->mouseUp(event(partX, 120 + tempoRow));
    require(session.selectedPart().isValid() && session.parts().size() == 2, "Tall part is selectable below old fixed row");
    // Move that part back into the short first lane, keeping musical time independent of height.
    timeline->mouseDown(event(partX, 120 + tempoRow));
    timeline->mouseDrag(event(partX + 18, 70 + tempoRow));
    timeline->mouseUp(event(partX + 18, 70 + tempoRow));
    bool moved = false;
    for (const auto& p : session.parts()) if (p.start == 9 && p.track == 0) moved = true;
    require(moved && session.notes().size() == 2, "Part movement uses variable destination rows and preserves notes");
    require(session.undo(), "Restore moved part");
    arrangement.refresh();
    arrangement.performCommand(command::arrangementDraw);
    // Empty canvas to the right of every part, still in the tall lane.
    timeline->mouseDown(event(static_cast<float>(arrangement.trackColumnWidth() + 40 * 18), 120 + tempoRow));
    require(session.parts().size() == 3 && session.parts().back().track == 1, "Draw creates on the variable-height lane");
    require(session.undo(), "Undo variable-height creation");
    arrangement.refresh();
    // Rendering is automated evidence, not a native gesture or accessibility acceptance claim.
    for (int i = 0; i < 3; ++i) require(session.addTrack().wasOk(), "Add preset render track");
    for (int i = 0; i < 5; ++i)
    {
        require(session.setTrackHeight(session.trackIdentity(i), trackHeight::presets[i]).wasOk(), "Set render preset");
        if (i > 1) require(session.addPart(i, 2).wasOk(), "Add render part");
        else require(session.selectPart(session.parts()[i].identity), "Select existing render part");
        if (session.notes().empty()) require(session.addNotes({{1, 2, 60, 80}, {4, 1, 72, 90}}, added).wasOk(), "Render notes at every preset");
    }
    arrangement.setSize(1000, 600);
    viewport->setViewPosition(0, 0);
    arrangement.refresh();
    const auto render = arrangement.createComponentSnapshot(arrangement.getLocalBounds());
    juce::MemoryOutputStream out;
    require(juce::PNGImageFormat().writeImageToStream(render, out)
        && juce::File("/tmp/d18-heights.png").replaceWithData(out.getData(), out.getDataSize()),
        "Render all five heights");
    require(session.notes(part).empty(), "Reopening invalidates old clip identity safely");
    auto xml = juce::XmlDocument::parse(projectPackage::editFile(file));
    require(xml != nullptr, "Read legacy height fixture");
    xml->setAttribute("composerSchemaVersion", 1);
    int index = 0;
    for (auto* track : xml->getChildIterator())
        if (track->hasTagName("TRACK"))
        {
            if (index++ == 0) track->removeAttribute(trackHeight::property);
            else track->setAttribute(trackHeight::property, "broken");
        }
    const auto legacy = directory.getChildFile("LegacyHeights.composer");
    require(xml->writeTo(legacy) && session.open(legacy).wasOk(), "Open legacy and malformed height metadata");
    require(session.trackHeight(session.trackIdentity(0)) == trackHeight::normal
        && session.trackHeight(session.trackIdentity(1)) == trackHeight::normal,
        "Legacy or invalid saved values safely use Normal");
}
