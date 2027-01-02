#pragma once

// D61.1: track automation in the session — keys, curves, lanes, read, stages, persistence.
namespace composer::AutomationChecks
{
inline bool near(double a, double b, double tolerance = 1.0e-3) { return std::abs(a - b) <= tolerance; }
// The track identity is Tracktion's own state tree: count a stage by its plugin type.
inline int stagesOf(const juce::ValueTree& track, const juce::String& type)
{
    int count = 0;
    for (auto child : track)
        if (child.hasType(tracktion::IDs::PLUGIN) && child[tracktion::IDs::type].toString() == type) ++count;
    return count;
}

inline void runModel(const juce::File& directory)
{
    ProjectSession session(directory.getChildFile("Automation"));
    auto track = session.trackIdentity(0);
    const auto targets = session.automationTargets(track);
    require(targets.size() >= 4 && targets[0].key == "channel/volume" && targets[1].key == "channel/pan"
        && targets[2].key == "channel/width" && targets[3].key == "channel/mute" && targets[3].discrete
        && targets[0].group == "Channel", "D61: every channel offers volume, pan, width and mute first");
    require(session.automationLanes(track).empty() && session.automatedParameterCount(track) == 0, "D61: a new track has no lanes and no curves");

    // Volume: a Track curve with a bend, one undo step.
    require(session.addAutomationLane(track, "channel/volume").wasOk() && session.automationLanes(track).size() == 1
        && session.automationLanesShown(track), "D61: a lane opens and shows the track's lanes");
    require(!session.canUndo(), "D61: opening a lane is view state, not an undo step");
    require(session.addAutomationLane(track, "nonsense/key").failed(), "D61: an unknown parameter is refused");
    const std::vector<ProjectSession::AutomationPoint> volume { { 0.0, 0.5, 0.0 }, { 4.0, 0.8, 0.3 }, { 8.0, 0.2, 0.0 } };
    require(session.setAutomationPoints(track, "channel/volume", volume).wasOk(), "D61: write a volume curve");
    auto read = session.automationPoints(track, "channel/volume");
    require(read.size() == 3 && near(read[1].beat, 4.0) && near(read[1].value, 0.8) && near(read[1].curve, 0.3) && near(read[2].value, 0.2),
        "D61: points read back in beats, normalised, with their bend");
    require(session.automatedParameterCount(track) == 1 && session.automationTargets(track)[0].automated, "D61: the target reads as automated");
    require(session.canUndo() && session.undo() && session.automationPoints(track, "channel/volume").empty()
        && session.redo() && session.automationPoints(track, "channel/volume").size() == 3, "D61: one gesture is one undo step");
    require(session.setAutomationPoints(track, "channel/volume", { { std::numeric_limits<double>::quiet_NaN(), 0.5, 0.0 } }).failed()
        && session.setAutomationPoints(track, "channel/volume", { { -1.0, 0.5, 0.0 } }).failed()
        && session.automationPoints(track, "channel/volume").size() == 3, "D61: invalid points are refused before any change");
    const auto text = session.automationValueText(track, "channel/volume", 0.8);
    require(text.containsIgnoreCase("dB"), "D61: the volume reads in dB");
    const auto parsed = session.automationValueFromText(track, "channel/volume", text);
    require(parsed && near(*parsed, 0.8, 0.02), "D61: a typed value goes back through the parameter");
    require(!session.automationValueFromText(track, "channel/volume", "loud"), "D61: text without a number is refused");

    // Mute: the stage comes with the lane; a discrete curve is held steps.
    require(stagesOf(track, channelMute::xmlTypeName) == 0, "D61: no mute stage before its lane");
    require(session.addAutomationLane(track, "channel/mute").wasOk() && stagesOf(track, channelMute::xmlTypeName) == 1,
        "D61: a Mute lane creates the post-fader mute stage");
    require(session.setAutomationPoints(track, "channel/mute", { { 0.0, 0.0, 0.0 }, { 4.0, 1.0, 0.5 }, { 6.0, 0.3, 0.0 } }).wasOk(), "D61: write mute steps");
    read = session.automationPoints(track, "channel/mute");
    require(read.size() == 3 && near(read[1].value, 1.0) && near(read[2].value, 0.0) && near(read[1].curve, 0.0),
        "D61: steps read back one point per change, snapped, without bend");
    require(session.automationValueText(track, "channel/mute", 1.0) == "on" && session.automationValueFromText(track, "channel/mute", "off") == 0.0,
        "D61: mute reads on/off");

    // Width: the stage, its percent text.
    require(session.addAutomationLane(track, "channel/width").wasOk()
        && session.automationValueText(track, "channel/width", 0.5) == "100 %"
        && session.automationValueText(track, "channel/width", 1.0) == "200 %", "D61: width reads in percent (0-200%)");

    // Read: per lane, undoable; global.
    require(session.setAutomationLaneRead(track, "channel/volume", false).wasOk() && !session.automationLaneRead(track, "channel/volume"),
        "D61: R off bypasses the curve");
    require(session.undo() && session.automationLaneRead(track, "channel/volume") && session.redo()
        && !session.automationLaneRead(track, "channel/volume"), "D61: R is one undo step");
    require(session.setAutomationLaneRead(track, "channel/pan", false).failed(), "D61: R needs a curve");
    require(session.automationRead(), "D61: global read starts on");
    session.setAutomationRead(false);
    require(!session.automationRead(), "D61: global read switches off");

    // Hide keeps the curve; height clamps; show automated reopens.
    require(session.setAutomationLaneHeight(track, "channel/volume", 500).wasOk() && session.automationLanes(track)[0].height == ProjectSession::automationLaneMaximum,
        "D61: lane height clamps to the roll's range");
    require(session.hideAutomationLane(track, "channel/volume").wasOk() && session.automationLanes(track).size() == 2
        && session.automationPoints(track, "channel/volume").size() == 3, "D61: hiding a lane keeps its curve");
    require(session.setAutomationLanesShown(track, false).wasOk() && !session.automationLanesShown(track), "D61: the A chip hides every lane");
    require(session.showAutomatedLanes(track).wasOk() && session.automationLanesShown(track) && session.automationLanes(track).size() == 3,
        "D61: Show automated lanes reopens one lane per curve");

    // Last touched: a hand move on the fader.
    require(session.setTrackGainDb(track, -6.0).wasOk(), "D61: move the fader");
    const auto touched = session.lastTouchedParameter();
    require(touched && touched->first == track && touched->second == "channel/volume", "D61: the fader is the last touched parameter");

    // Rack macros and nodes; removing the rack takes its curves, undo brings them back.
    require(session.addRack(track).wasOk(), "D61: a rack insert");
    const auto rackID = session.racks(track).front().id;
    require(session.addRackNode(rackID, rackNode::gainType, { 0.5f, 0.5f }).wasOk(), "D61: a Gain node");
    juce::String macroKey, nodeKey;
    for (const auto& target : session.automationTargets(track))
    {
        if (target.name.startsWith("Macro") && macroKey.isEmpty()) macroKey = target.key;
        if (target.name == "Gain › Gain") nodeKey = target.key;
    }
    require(macroKey.isNotEmpty() && nodeKey.isNotEmpty(), "D61: rack macros and node parameters are targets");
    require(session.addAutomationLane(track, macroKey).wasOk()
        && session.setAutomationPoints(track, macroKey, { { 0.0, 0.1, 0.0 }, { 2.0, 0.9, 0.0 } }).wasOk(), "D61: automate a macro");
    const auto lanesBefore = session.automationLanes(track).size();
    require(session.removeEffect(0, track).wasOk() && session.automationLanes(track).size() == lanesBefore - 1,
        "D61: removing the rack drops its lane");
    require(session.undo() && session.automationLanes(track).size() == lanesBefore
        && session.automationPoints(track, macroKey).size() == 2, "D61: undo restores the rack with its curve and lane");

    // Save and reopen: schema 3, curves, lanes, read and heights.
    const auto file = directory.getChildFile("Automation.composer");
    require(session.setAutomationLaneHeight(track, "channel/mute", 90).wasOk() && session.save(file).wasOk(), "D61: save");
    const auto xml = juce::XmlDocument::parse(projectPackage::editFile(file));
    require(xml != nullptr && xml->getIntAttribute("composerSchemaVersion") == 3, "D61: documents are schema 3");
    require(session.open(file).wasOk(), "D61: reopen");
    track = session.trackIdentity(0);
    const auto lanes = session.automationLanes(track);
    require(lanes.size() == lanesBefore && session.automationPoints(track, "channel/volume").size() == 3
        && session.automationPoints(track, "channel/mute").size() == 3 && !session.automationLaneRead(track, "channel/volume")
        && !session.automationRead(), "D61: curves, lanes, R and global read survive reopening");
    bool heightKept = false;
    for (const auto& lane : lanes) heightKept |= lane.key == "channel/mute" && lane.height == 90;
    require(heightKept, "D61: lane heights survive reopening");
    require(session.deleteAutomation(track, "channel/volume").wasOk() && session.automationPoints(track, "channel/volume").empty()
        && session.undo() && session.automationPoints(track, "channel/volume").size() == 3, "D61: Delete automation is one undo step");

    // Reset: no curve, the parameter at its default, one undo step; redo resets again.
    require(session.setAutomationLaneRead(track, "channel/volume", true).wasOk() && session.setTrackGainDb(track, -12.0).wasOk(), "D61: move the fader off its default");
    const auto lanesOpen = session.automationLanes(track).size();
    require(session.resetAutomation(track, "channel/volume").wasOk() && session.automationPoints(track, "channel/volume").empty()
        && std::abs(session.trackGainDb(track)) < 0.05 && session.automationLanes(track).size() == lanesOpen,
        "D61: Reset lane removes the curve and returns Volume to 0 dB, the lane stays open");
    require(session.undo() && session.automationPoints(track, "channel/volume").size() == 3, "D61: undo restores the curve");
    require(session.redo() && session.automationPoints(track, "channel/volume").empty() && std::abs(session.trackGainDb(track)) < 0.05,
        "D61: redo resets again");
    require(session.setTrackPan(track, 0.6).wasOk() && session.resetAutomation(track, "channel/pan").wasOk()
        && std::abs(session.trackPan(track)) < 1.0e-3 && session.undo() && std::abs(session.trackPan(track) - 0.6) < 1.0e-3,
        "D61: a lane without a curve still resets its parameter, undoably");
    require(session.setAutomationPoints(track, "channel/mute", { { 0.0, 1.0, 0.0 } }).wasOk() && session.resetAutomation(track, "channel/mute").wasOk()
        && session.automationCurrentValue(track, "channel/mute") == 0.0, "D61: Mute resets to off");
}

}

namespace composer
{
// D61.1: the lanes in the real arrangement: rows, header, chip, the tools' gestures, resize, picker.
struct AutomationLaneChecks
{
    static juce::MouseEvent event(juce::Component* target, juce::Point<float> point, juce::ModifierKeys mods = juce::ModifierKeys::leftButtonModifier)
    {
        const auto time = juce::Time::getCurrentTime();
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point, mods, 1, 0, 0, 0, 0,
                                target, target, time, point, time, 1, false);
    }
    static void snapshot(juce::Component& component, const juce::String& name)
    {
        const auto folder = juce::SystemStats::getEnvironmentVariable("COMPOSER_NODE_SNAPSHOTS", {});
        if (folder.isEmpty()) return;
        auto file = juce::File(folder).getChildFile(name + ".png");
        file.deleteFile();
        juce::FileOutputStream stream(file);
        juce::PNGImageFormat().writeImageToStream(component.createComponentSnapshot(component.getLocalBounds(), true, 1.0f), stream);
    }
    static void run(const juce::File& directory)
    {
        ProjectSession session(directory.getChildFile("AutomationUI"));
        const auto track = session.trackIdentity(0);
        Arrangement arrangement(session);
        arrangement.setSize(1000, 600);
        arrangement.onChanged = [&] { arrangement.refresh(); };
        arrangement.refresh();
        auto& timeline = arrangement.timelineView();
        const auto laneRow = [&](const juce::String& key) { return arrangement.automationRow(track, key); };
        require(laneRow("channel/volume") < 0, "D61 UI: no lane row before a lane is opened");
        require(session.addAutomationLane(track, "channel/volume").wasOk(), "D61 UI: open the volume lane");
        arrangement.refresh();
        int row = laneRow("channel/volume");
        require(row >= 0 && arrangement.rowHeight(row) == ProjectSession::automationLaneDefault + automationLane::gutter,
            "D61 UI: the lane row sits under its track, 64 px plus its 4 px gutter");
        require(arrangement.addLaneRow(row + 1) && arrangement.rowHeight(row + 1) == automationLane::addRowHeight,
            "D61 UI: the + Lane gap closes the track's lanes");
        require(arrangement.automationHeader(track, "channel/volume") != nullptr, "D61 UI: the lane has its header");

        // Draw: a click writes a point at the grid, the next click a second one.
        arrangement.setTool(Arrangement::Tool::draw);
        auto frame = arrangement.automationFrame(row);
        const auto click = [&](juce::Point<float> at)
        {
            timeline.mouseDown(event(&timeline, at));
            timeline.mouseUp(event(&timeline, at));
        };
        const auto drag = [&](juce::Point<float> from, juce::Point<float> to)
        {
            timeline.mouseDown(event(&timeline, from));
            for (int i = 1; i <= 4; ++i) timeline.mouseDrag(event(&timeline, from + (to - from) * (i / 4.0f)));
            timeline.mouseUp(event(&timeline, to));
        };
        click({ frame.x(4.0) + 1.0f, frame.y(0.75) });
        click({ frame.x(8.0) - 1.0f, frame.y(0.25) });
        auto points = session.automationPoints(track, "channel/volume");
        require(points.size() == 2 && std::abs(points[0].beat - 4.0) < 1.0e-6 && std::abs(points[1].beat - 8.0) < 1.0e-6
            && std::abs(points[0].value - 0.75) < 0.03 && std::abs(points[1].value - 0.25) < 0.03, "D61 UI: Draw writes snapped points");
        auto* chip = arrangement.automationChip(track);
        require(chip != nullptr && chip->getButtonText() == "A 1" && chip->getToggleState(), "D61 UI: the chip reads A 1, lit while the lanes are open");

        // Select: drag the second point up; one undo step restores it.
        arrangement.setTool(Arrangement::Tool::select);
        row = laneRow("channel/volume"); frame = arrangement.automationFrame(row);
        drag({ frame.x(8.0), frame.y(0.25) }, { frame.x(8.0), frame.y(0.5) });
        points = session.automationPoints(track, "channel/volume");
        require(points.size() == 2 && std::abs(points[1].value - 0.5) < 0.03 && std::abs(points[1].beat - 8.0) < 1.0e-6,
            "D61 UI: Select drags a point");
        require(arrangement.automationSelection(track, "channel/volume") == std::set<size_t> { 1 }, "D61 UI: the dragged point stays selected");
        require(session.undo() && std::abs(session.automationPoints(track, "channel/volume")[1].value - 0.25) < 0.03 && session.redo(),
            "D61 UI: a drag is one undo step");

        // Bend: the handle in the segment's middle.
        arrangement.refresh();
        points = session.automationPoints(track, "channel/volume");
        const auto handle = automationLane::bendHandle(points, 0, frame);
        drag(handle, handle.translated(0, -14));
        points = session.automationPoints(track, "channel/volume");
        require(std::abs(points[0].curve) > 0.05 && std::abs(points[0].curve) <= automationLane::maximumBend + 1.0e-6,
            "D61 UI: dragging the handle bends the segment within the quadratic range");
        require(automationLane::bendHandle(points, 0, frame).y < handle.y, "D61 UI: the bend follows the pointer");

        // Segment: dragging the curve moves both ends.
        const auto before = points;
        const auto onCurve = juce::Point<float>(frame.x(5.0), frame.y(automationLane::valueAt(points, 5.0, false)));
        drag(onCurve, onCurve.translated(0, 6));
        points = session.automationPoints(track, "channel/volume");
        require(points[0].value < before[0].value - 0.05 && points[1].value < before[1].value - 0.05, "D61 UI: a segment drag moves both ends");

        // Delete: the selected point goes; Erase removes the one under the pointer.
        click({ frame.x(points[1].beat), frame.y(points[1].value) });
        require(timeline.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey)) && session.automationPoints(track, "channel/volume").size() == 1,
            "D61 UI: Delete removes the selected point");
        arrangement.setTool(Arrangement::Tool::erase);
        points = session.automationPoints(track, "channel/volume");
        click({ frame.x(points[0].beat), frame.y(points[0].value) });
        require(session.automationPoints(track, "channel/volume").empty(), "D61 UI: Erase removes the point under the pointer");

        // Paint: a stroke writes one point per grid line it crosses.
        arrangement.setTool(Arrangement::Tool::paint);
        timeline.mouseDown(event(&timeline, { frame.x(0.0) + 1.0f, frame.y(0.2) }));
        for (double beat = 0.5; beat <= 4.0; beat += 0.5) timeline.mouseDrag(event(&timeline, { frame.x(beat), frame.y(0.2 + beat * 0.1) }));
        timeline.mouseUp(event(&timeline, { frame.x(4.0), frame.y(0.6) }));
        points = session.automationPoints(track, "channel/volume");
        require(points.size() >= 4 && points.back().value > points.front().value, "D61 UI: Paint writes the stroke as a curve");
        require(session.undo() && session.automationPoints(track, "channel/volume").empty() && session.redo(), "D61 UI: a stroke is one undo step");

        // Discrete: a Draw click on the Mute lane snaps to on/off.
        require(session.addAutomationLane(track, "channel/mute").wasOk(), "D61 UI: open the mute lane");
        arrangement.refresh();
        arrangement.setTool(Arrangement::Tool::draw);
        row = laneRow("channel/mute"); frame = arrangement.automationFrame(row);
        click({ frame.x(2.0), frame.y(0.8) });
        points = session.automationPoints(track, "channel/mute");
        require(points.size() == 1 && points[0].value == 1.0, "D61 UI: a discrete lane writes held steps");

        // Header: R toggles read, ✕ hides the lane and keeps the curve.
        arrangement.refresh();
        auto* header = arrangement.automationHeader(track, "channel/volume");
        require(header != nullptr && header->onRead && header->onHide, "D61 UI: the volume lane has its header controls");
        header->onRead();
        require(!session.automationLaneRead(track, "channel/volume"), "D61 UI: R switches the lane's read off");
        snapshot(arrangement, "D61-Lanes");
        header = arrangement.automationHeader(track, "channel/volume");
        header->onHide();
        require(laneRow("channel/volume") < 0 && session.automationPoints(track, "channel/volume").size() >= 4, "D61 UI: hiding keeps the curve");

        // Resize: the lane's bottom seam.
        arrangement.setTool(Arrangement::Tool::select);
        row = laneRow("channel/mute");
        const float seam = static_cast<float>(arrangement.rowTop(row) + arrangement.rowHeight(row));
        require(arrangement.automationEdgeAt({ 400.0f, seam }) == row, "D61 UI: the lane's bottom seam is its resize handle");
        drag({ 400.0f, seam }, { 400.0f, seam + 30.0f });
        require(session.automationLanes(track).front().height == trackHeight::nearest(ProjectSession::automationLaneDefault + 30), "D61 UI: dragging the seam snaps the lane to the nearest preset");

        // Height presets and steps, exactly as for tracks, on the lane pressed last.
        row = laneRow("channel/mute"); frame = arrangement.automationFrame(row);
        click({ frame.x(30.0), frame.y(0.5) });
        arrangement.performCommand(command::trackJumbo);
        require(session.automationLanes(track).front().height == trackHeight::presets[4], "D61 UI: Track Height: Jumbo sizes the focused lane");
        arrangement.performCommand(command::trackHeightDecrease);
        require(session.automationLanes(track).front().height == trackHeight::stepped(trackHeight::presets[4], false), "D61 UI: Decrease steps the lane down one preset");
        arrangement.performCommand(command::trackMicro);
        arrangement.refresh();
        require(arrangement.rowHeight(laneRow("channel/mute")) == trackHeight::minimum + automationLane::gutter, "D61 UI: a lane goes down to Micro");
        arrangement.performCommand(command::trackNormal);

        // Colour: the curve's, undoable; hiding and reopening keeps colour and height.
        require(session.setAutomationLaneColour(track, "channel/mute", juce::Colour(0xffa8703a)).wasOk()
            && session.automationLaneColour(track, "channel/mute") == juce::Colour(0xffa8703a), "D61: a lane takes its own curve colour");
        require(session.undo() && session.automationLaneColour(track, "channel/mute").isTransparent() && session.redo(),
            "D61: the colour is one undo step");
        const int heightBefore = session.automationLanes(track).front().height;
        require(session.hideAutomationLane(track, "channel/mute").wasOk() && session.addAutomationLane(track, "channel/mute").wasOk()
            && session.automationLaneColour(track, "channel/mute") == juce::Colour(0xffa8703a)
            && session.automationLanes(track).back().height == heightBefore, "D61: a hidden lane comes back with its colour and height");
        require(session.setAutomationLaneColour(track, "channel/mute", {}).wasOk() && session.automationLaneColour(track, "channel/mute").isTransparent(),
            "D61: Reset colour follows the track again");
        arrangement.refresh();
        snapshot(arrangement, "D61-Lanes-Compact");

        // A pinned macro (track macro row, mixer column) reaches its own lane.
        require(session.addRack(track).wasOk(), "D61 UI: a rack for a pinned macro");
        const auto rackID = session.racks(track).front().id;
        const auto macro = session.macros(rackID).front();
        require(session.setMacroPinned(rackID, macro.id, true).wasOk() && session.hasPinnedMacros(track), "D61 UI: pin the macro in its track");
        const auto macroKey = session.macroAutomationKey(rackID, macro.id);
        const auto macroTarget = session.automationTarget(track, macroKey);
        require(macroKey.isNotEmpty() && macroTarget && macroTarget->name.contains(macro.name), "D61 UI: the pinned macro names its automation target");
        require(session.addAutomationLane(track, macroKey).wasOk(), "D61 UI: the pinned macro's menu opens its lane");
        arrangement.refresh();
        require(laneRow(macroKey) >= 0, "D61 UI: the macro lane row is shown under the track");

        // Picker: grouped, searchable, the lane opens for the choice.
        AutomationPicker picker(session.automationTargets(track), "channel/volume");
        require(picker.visibleRows()[0] == "#CHANNEL" && picker.visibleRows().contains("Volume"), "D61 UI: the picker groups the channel's parameters");
        picker.setSearch("pan");
        require(picker.visibleRows() == juce::StringArray { "#CHANNEL", "Pan" }, "D61 UI: the search narrows the list");
        juce::String chosen;
        picker.onChoose = [&](const juce::String& key) { chosen = key; };
        picker.choose(1);
        require(chosen == "channel/pan", "D61 UI: choosing a row names its parameter");
    }

    // D61.2: a Region lane in the arrangement (parts, refusal outside them) and in the piano roll.
    static void runRegion(const juce::File& directory)
    {
        ProjectSession session(directory.getChildFile("RegionUI"));
        std::vector<juce::ValueTree> existing;
        for (const auto& part : session.parts()) existing.push_back(part.identity);
        require(existing.empty() || session.deleteParts(existing).wasOk(), "D61.2 UI: start without parts");
        require(session.addPart(0, 8.0, 8.0).wasOk(), "D61.2 UI: a part at beats 8-16");
        const auto part = session.parts().front().identity;
        const auto track = session.trackIdentity(0);
        const juce::String volume { "channel/volume" };
        Arrangement arrangement(session);
        arrangement.setSize(1000, 600);
        juce::String error;
        arrangement.onChanged = [&] { arrangement.refresh(); };
        arrangement.onError = [&](const juce::String& message) { error = message; };
        arrangement.refresh();
        auto& timeline = arrangement.timelineView();
        const auto click = [&](juce::Point<float> at)
        {
            timeline.mouseDown(event(&timeline, at));
            timeline.mouseUp(event(&timeline, at));
        };
        require(session.addAutomationLane(track, volume).wasOk(), "D61.2 UI: open the volume lane");
        arrangement.refresh();
        auto* header = arrangement.automationHeader(track, volume);
        require(header != nullptr && header->onMode, "D61.2 UI: the header's Region | Track segments answer");
        header->onMode(true);
        require(session.automationLaneRegion(track, volume), "D61.2 UI: Region switches the lane");

        arrangement.setTool(Arrangement::Tool::draw);
        auto row = arrangement.automationRow(track, volume);
        auto frame = arrangement.automationFrame(row);
        click({ frame.x(10.0) + 1.0f, frame.y(0.7) });
        auto points = session.regionAutomationPoints(part, volume);
        require(points.size() == 1 && std::abs(points[0].beat - 2.0) < 1.0e-6 && std::abs(points[0].value - 0.7) < 0.03
            && session.automationPoints(track, volume).empty(), "D61.2 UI: Draw in a part writes a part-local Region point");
        click({ frame.x(2.0) + 1.0f, frame.y(0.5) });
        require(error.contains("no part at bar 1") && session.automationPoints(track, volume).empty()
            && session.regionAutomationPoints(part, volume).size() == 1, "D61.2 UI: Draw outside every part is refused with a status message");
        click({ frame.x(14.0) - 1.0f, frame.y(0.3) });
        require(session.regionAutomationPoints(part, volume).size() == 2, "D61.2 UI: a second Region point");

        // Select drags a Region point, kept inside its part.
        arrangement.setTool(Arrangement::Tool::select);
        points = session.regionAutomationPoints(part, volume);
        timeline.mouseDown(event(&timeline, { frame.x(8.0 + points[1].beat), frame.y(points[1].value) }));
        timeline.mouseDrag(event(&timeline, { frame.x(30.0), frame.y(points[1].value) }));
        timeline.mouseUp(event(&timeline, { frame.x(30.0), frame.y(points[1].value) }));
        points = session.regionAutomationPoints(part, volume);
        require(points.size() == 2 && std::abs(points[1].beat - 8.0) < 1.0e-6, "D61.2 UI: a dragged Region point stops at its part's end");

        // The Track curve shows outside the part as the dashed guide (snapshot), and plays there.
        require(session.setAutomationPoints(track, volume, { { 0.0, 0.4, 0.0 }, { 32.0, 0.4, 0.0 } }).wasOk(), "D61.2 UI: a Track curve");
        arrangement.refresh();
        snapshot(arrangement, "D61-Region");
        header = arrangement.automationHeader(track, volume);
        header->onMode(false);
        arrangement.setTool(Arrangement::Tool::draw);
        click({ frame.x(4.0) + 1.0f, frame.y(0.6) });
        require(session.automationPoints(track, volume).size() == 3 && session.regionAutomationPoints(part, volume).size() == 2,
            "D61.2 UI: back in Track mode Draw writes Track points over the part");
        {
            // D156: with Select, Cmd draws in a sequencer lane and shows the pencil there.
            arrangement.setTool(Arrangement::Tool::select);
            const juce::Point<float> at(frame.x(20.0) + 1.0f, frame.y(0.8));
            const auto now = juce::Time::getCurrentTime();
            const auto with = [&](int mods) { return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys(mods), 1.0f, 0, 0, 0, 0, &timeline, &timeline, now, at, now, 1, false); };
            timeline.mouseMove(with(juce::ModifierKeys::commandModifier));
            require(timeline.getMouseCursor() == style::toolCursor(style::Icon::draw), "D156: Cmd shows the pencil in an automation lane");
            const auto press = with(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::commandModifier);
            timeline.mouseDown(press);
            timeline.mouseUp(press);
            require(session.automationPoints(track, volume).size() == 4 && session.undo() && session.automationPoints(track, volume).size() == 3,
                "D156: Cmd draws an automation point in the sequencer");
            arrangement.refresh();
        }
        header = arrangement.automationHeader(track, volume);
        header->onMode(true);

        // The piano roll stacks the part's Region lanes under the controller lanes, with the same tools.
        PianoRoll roll(session);
        roll.setSize(1000, 760);
        require(session.selectPart(part), "D61.2 UI: show the part");
        roll.refresh();
        require(roll.regionLane(0) != nullptr && roll.regionLane(1) == nullptr && !roll.regionLaneBounds(0).isEmpty()
            && roll.regionLaneBounds(0).getY() > roll.velocityLaneBounds().getBottom(), "D61.2 UI: the roll shows the Region lane under velocity");
        auto& lane = *roll.regionLane(0);
        const auto rollFrame = roll.regionLaneFrame(0);
        roll.setTool(PianoRoll::Tool::draw);
        lane.mouseDown(event(&lane, { rollFrame.x(5.0) + 1.0f, rollFrame.y(0.9) }));
        lane.mouseUp(event(&lane, { rollFrame.x(5.0) + 1.0f, rollFrame.y(0.9) }));
        points = session.regionAutomationPoints(part, volume);
        require(points.size() == 3 && std::abs(points[1].beat - 5.0) < 1.0e-6 && std::abs(points[1].value - 0.9) < 0.04,
            "D61.2 UI: Draw in the roll's Region lane writes a part-local point");
        snapshot(roll, "D61-Region-Roll");
        // Draw keeps drawing while the button is held: one point per grid step, following the pointer.
        const auto before = session.regionAutomationPoints(part, volume).size();
        lane.mouseDown(event(&lane, { rollFrame.x(0.5), rollFrame.y(0.1) }));
        for (int i = 1; i <= 6; ++i) lane.mouseDrag(event(&lane, { rollFrame.x(0.5 + i * 0.5), rollFrame.y(0.1 + i * 0.1) }));
        lane.mouseUp(event(&lane, { rollFrame.x(3.5), rollFrame.y(0.7) }));
        points = session.regionAutomationPoints(part, volume);
        require(points.size() >= before + 4 && points.front().value < 0.2 && session.canUndo(), "D61.2 UI: a Draw drag writes a rising stroke");
        bool rising = true;
        for (size_t i = 1; i < points.size() && points[i].beat <= 3.5; ++i) rising = rising && points[i].value >= points[i - 1].value - 1.0e-6;
        require(rising, "D61.2 UI: the stroke follows the pointer");
        require(session.undo() && session.regionAutomationPoints(part, volume).size() == before, "D61.2 UI: the stroke is one undo step");
        roll.refresh();
        points = session.regionAutomationPoints(part, volume);
        roll.setTool(PianoRoll::Tool::select);
        auto& again = *roll.regionLane(0);
        again.mouseDown(event(&again, { rollFrame.x(5.0), rollFrame.y(points[1].value) }));
        again.mouseUp(event(&again, { rollFrame.x(5.0), rollFrame.y(points[1].value) }));
        require(roll.hasAutomationSelection(), "D61.2 UI: Select picks a Region point in the roll");
        {
            // D156: with Select, Cmd draws in the Region lane.
            const auto size = points.size();
            const juce::Point<float> at(rollFrame.x(3.0), rollFrame.y(0.2));
            const auto now = juce::Time::getCurrentTime();
            const juce::MouseEvent press(juce::Desktop::getInstance().getMainMouseSource(), at,
                juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::commandModifier), 1.0f, 0, 0, 0, 0,
                &again, &again, now, at, now, 1, false);
            again.mouseDown(press);
            again.mouseUp(press);
            require(session.regionAutomationPoints(part, volume).size() == size + 1 && session.undo(), "D156: Cmd draws a Region point");
            roll.refresh();
            again.mouseDown(event(&again, { rollFrame.x(5.0), rollFrame.y(points[1].value) }));
            again.mouseUp(event(&again, { rollFrame.x(5.0), rollFrame.y(points[1].value) }));
        }
        roll.deleteAutomationSelection();
        require(session.regionAutomationPoints(part, volume).size() == 2, "D61.2 UI: Delete removes it");
    }

    // D61.3: the Shape tool, a marquee across lanes, cut/copy/paste/duplicate in the arrangement and the roll.
    // D62: the chips and the writing lane in the real window, against board 16.
    static void runRecordModes(const juce::File& directory)
    {
        MainComponent main(directory.getChildFile("RecordModesUI"));
        main.setSize(1440, 900);
        auto& session = main.session;
        const auto track = session.selectedTrackIdentity();
        require(track.isValid(), "D62 UI: a selected channel");
        double clock = 0;
        session.automationClock = [&clock] { return clock; };
        const auto secondsAt = [&](double beat) { return beat * 60.0 / session.tempo(); };
        require(session.addAutomationLane(track, "channel/volume").wasOk()
            && session.setAutomationPoints(track, "channel/volume", { { 0.0, 0.6, 0.0 }, { 16.0, 0.6, 0.0 } }).wasOk()
            && session.setAutomationMode({ track }, tracktion::AutomationMode::touch).wasOk(), "D62 UI: a curve, Touch");
        main.refresh();
        main.strip.refresh();
        main.arrangement.updateTrackControls();
        auto* headerChip = dynamic_cast<AutomationModeChip*>(main.arrangement.automationModeChip(track));
        require(headerChip == nullptr || !headerChip->isVisible(), "D62 UI: track headers omit the automation mode chip");
        AutomationModeChip* chip = nullptr;
        for (auto* child : main.strip.getChildren())
            if (auto* found = dynamic_cast<AutomationModeChip*>(child)) chip = found;
        require(chip != nullptr && chip->mode() == tracktion::AutomationMode::touch && !chip->writing(), "D62 UI: the channel strip mode chip reads Touch, idle");
        require(session.play().wasOk(), "D62 UI: play");
        session.beginChannelGesture("Channel fader");
        for (int i = 0; i <= 64; ++i)
        {
            clock = secondsAt(2.0 + i / 16.0);
            require(session.setTrackGainDb(track, -2.0 - 10.0 * std::sin(i / 20.0)).wasOk(), "D62 UI: move the fader");
        }
        main.refresh(); // the window is not on screen, so its timers do not run
        main.strip.refresh();
        main.arrangement.updateTrackControls();
        main.arrangement.setPlayhead(6.0);
        require(chip->writing(), "D62 UI: the channel strip mode chip shows the writing dot while the hand writes");
        auto* header = main.arrangement.automationHeader(track, "channel/volume");
        require(header != nullptr, "D62 UI: the lane header");
        bool writingText = false;
        for (auto* child : header->getChildren())
            if (auto* label = dynamic_cast<juce::Label*>(child)) writingText |= label->getText().contains("writing");
        require(writingText, "D62 UI: the lane's value says writing");
        snapshot(main.arrangement, "D62-Arrangement-Writing");
        session.endChannelGesture();
        clock = secondsAt(8.0);
        session.stop();
        main.strip.refresh();
        main.arrangement.updateTrackControls();
        require(!chip->writing() && session.automationPoints(track, "channel/volume").size() > 2, "D62 UI: the pass lands and the dot goes");
        main.commands.invoke(command::showMixer);
        main.refresh();
        main.mixer.refresh();
        juce::MessageManager::getInstance()->runDispatchLoopUntil(80);
        snapshot(main.mixer, "D62-Mixer");
        snapshot(main.strip, "D62-Inspector");
    }
    static void runShapeAndClipboard(const juce::File& directory)
    {
        ProjectSession session(directory.getChildFile("ShapeUI"));
        std::vector<juce::ValueTree> existing;
        for (const auto& part : session.parts()) existing.push_back(part.identity);
        require(existing.empty() || session.deleteParts(existing).wasOk(), "D61.3 UI: start without parts");
        const auto track = session.trackIdentity(0);
        const juce::String volume { "channel/volume" }, pan { "channel/pan" }, mute { "channel/mute" };
        Arrangement arrangement(session);
        arrangement.setSize(1000, 700);
        juce::String error;
        arrangement.onChanged = [&] { arrangement.refresh(); };
        arrangement.onError = [&](const juce::String& message) { error = message; };
        for (const auto& key : { volume, pan, mute }) require(session.addAutomationLane(track, key).wasOk(), "D61.3 UI: open a lane");
        arrangement.refresh();
        auto& timeline = arrangement.timelineView();
        const auto frameOf = [&](const juce::String& key) { return arrangement.automationFrame(arrangement.automationRow(track, key)); };
        const auto drag = [&](juce::Point<float> from, juce::Point<float> to, bool shot = false)
        {
            timeline.mouseDown(event(&timeline, from));
            for (int i = 1; i <= 8; ++i) timeline.mouseDrag(event(&timeline, from + (to - from) * (i / 8.0f)));
            if (shot) snapshot(arrangement, "D61-Shape");
            timeline.mouseUp(event(&timeline, to));
        };

        // Shape: Sine from beat 4 to 12 around 0.5, amplitude 0.3, the grid's period; one undo step.
        auto frame = frameOf(volume);
        automationLane::currentShape() = automationLane::Shape::sine;
        arrangement.updateShape();
        {
            ShapeMenuButton button;
            int items = 0;
            bool sineTicked = false, glyphs = true;
            const auto menu = button.menu();
            int periods = 0;
            bool gridTicked = false;
            for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
            {
                const auto& item = it.getItem();
                if (item.itemID >= command::shapeLine && item.itemID <= command::shapeSaw)
                {
                    ++items;
                    sineTicked = sineTicked || (item.isTicked && item.text == "Sine");
                    glyphs = glyphs && item.image != nullptr;
                }
                if (item.itemID >= command::shapePeriodGrid && item.itemID <= command::shapePeriodTriplet) ++periods;
                gridTicked = gridTicked || (item.itemID == command::shapePeriodGrid && item.isTicked);
            }
            require(items == 6 && sineTicked && glyphs && periods == 7 && gridTicked
                && button.getButtonText().startsWith(juce::String::fromUTF8("Shape: Sine \xc2\xb7 Grid")),
                "D61.3 UI: the shape menu lists the six shapes with their glyphs and the periods, the current ones ticked");
        }
        arrangement.setTool(Arrangement::Tool::shape);
        drag({ frame.x(4.0) + 1.0f, frame.y(0.5) }, { frame.x(12.0) + 1.0f, frame.y(0.8) }, true);
        auto points = session.automationPoints(track, volume);
        double low = 1.0, high = 0.0;
        for (const auto& point : points) { low = std::min(low, point.value); high = std::max(high, point.value); }
        require(points.size() > 8 && std::abs(points.front().beat - 4.0) < 1.0e-6 && std::abs(points.back().beat - 12.0) < 1.0e-6
            && std::abs(high - 0.8) < 0.04 && std::abs(low - 0.2) < 0.04, "D61.3 UI: Shape draws a sine between the press and the pointer");
        require(session.undo() && session.automationPoints(track, volume).empty() && session.redo(), "D61.3 UI: a shape is one undo step");
        // Review: a period of its own, whatever the grid (here 1/4: four periods over four beats).
        require(session.undo(), "D61.3 UI: clear the sine");
        automationLane::currentShapePeriod() = { 4, false };
        drag({ frame.x(4.0) + 1.0f, frame.y(0.5) }, { frame.x(8.0) + 1.0f, frame.y(0.8) });
        points = session.automationPoints(track, volume);
        require(points.size() == 4 * 16 + 1, "D61.3 UI: Shape period 1/4 draws one sine per beat");
        require(session.undo() && session.redo(), "D61.3 UI: one undo step");
        require(session.undo(), "D61.3 UI: clear it");
        automationLane::currentShapePeriod() = {};
        drag({ frame.x(4.0) + 1.0f, frame.y(0.5) }, { frame.x(12.0) + 1.0f, frame.y(0.8) });
        require(session.setAutomationPoints(track, pan, { { 6.0, 0.3, 0.0 }, { 10.0, 0.7, 0.0 } }).wasOk(), "D61.3 UI: pan points");
        arrangement.refresh();

        // A marquee from the volume lane down into the pan lane selects the points of both.
        arrangement.setTool(Arrangement::Tool::select);
        frame = frameOf(volume);
        const auto panFrame = frameOf(pan);
        drag({ frame.x(5.0), frame.band.getY() + 1.0f }, { frame.x(11.0), panFrame.band.getBottom() - 1.0f });
        const auto volumeSelected = arrangement.automationSelection(track, volume).size();
        require(volumeSelected > 3 && arrangement.automationSelection(track, pan).size() == 2, "D61.3 UI: a marquee covers every lane it crosses");

        // Copy, then Paste at beat 20: each lane's points land in their own lane, one undo step.
        const auto volumeCount = session.automationPoints(track, volume).size();
        auto origin = 6.0;
        for (const auto i : arrangement.automationSelection(track, volume)) origin = std::min(origin, session.automationPoints(track, volume)[i].beat);
        require(arrangement.hasAutomationSelection(), "D61.3 UI: the lanes are the keyboard target");
        arrangement.performCommand(command::copy);
        require(session.seek(20.0).wasOk() && arrangement.canPasteAutomation(), "D61.3 UI: paste is available on the lanes");
        arrangement.performCommand(command::paste);
        points = session.automationPoints(track, pan);
        require(points.size() == 4 && std::abs(points[2].beat - (20.0 + 6.0 - origin)) < 1.0e-6 && session.automationPoints(track, volume).size() == volumeCount + volumeSelected,
            "D61.3 UI: Paste puts every lane's points at the playhead, each in its own lane");
        require(arrangement.automationSelection(track, pan).size() == 2, "D61.3 UI: the pasted points stay selected");
        require(session.undo() && session.automationPoints(track, pan).size() == 2 && session.automationPoints(track, volume).size() == volumeCount
            && session.redo(), "D61.3 UI: a paste across lanes is one undo step");
        arrangement.refresh();

        // Cut the pasted block (both lanes), one undo step; Duplicate puts a copy after the selection.
        drag({ frame.x(19.5), frame.band.getY() + 1.0f }, { frame.x(28.0), panFrame.band.getBottom() - 1.0f });
        arrangement.performCommand(command::cutSelection);
        require(session.automationPoints(track, pan).size() == 2 && session.automationPoints(track, volume).size() == volumeCount,
            "D61.3 UI: Cut removes the selected points of every lane");
        require(session.undo() && session.automationPoints(track, pan).size() == 4 && session.redo(), "D61.3 UI: a cut is one undo step");
        arrangement.refresh();
        drag({ panFrame.x(5.0), panFrame.band.getY() + 1.0f }, { panFrame.x(11.0), panFrame.band.getBottom() - 1.0f });
        require(arrangement.automationSelection(track, pan).size() == 2 && arrangement.automationSelection(track, volume).empty(),
            "D61.3 UI: a marquee inside one lane selects that lane only");
        arrangement.performCommand(command::duplicate);
        points = session.automationPoints(track, pan);
        require(points.size() == 4 && points[2].beat > 10.0 && points[2].beat < 20.0, "D61.3 UI: Duplicate puts the copy after the selection");

        // One copied lane pastes into the focused lane of the same kind; stepped and continuous do not mix.
        arrangement.performCommand(command::copy);
        timeline.mouseDown(event(&timeline, { frame.x(40.0), frame.y(0.5) }));
        timeline.mouseUp(event(&timeline, { frame.x(40.0), frame.y(0.5) }));
        require(session.seek(40.0).wasOk(), "D61.3 UI: the playhead at beat 40");
        arrangement.performCommand(command::paste);
        points = session.automationPoints(track, volume);
        require(std::abs(points[points.size() - 2].beat - 40.0) < 1.0e-6 && std::abs(points.back().beat - 44.0) < 1.0e-6,
            "D61.3 UI: pan points paste into the focused volume lane");
        const auto muteFrame = frameOf(mute);
        timeline.mouseDown(event(&timeline, { muteFrame.x(40.0), muteFrame.y(0.5) }));
        timeline.mouseUp(event(&timeline, { muteFrame.x(40.0), muteFrame.y(0.5) }));
        error.clear();
        arrangement.performCommand(command::paste);
        require(error.contains("same kind") && session.automationPoints(track, mute).empty(), "D61.3 UI: continuous points refuse a stepped lane");

        // Review: with every point selected, bending one segment bends every selected segment (one undo step).
        require(session.setAutomationPoints(track, volume, automationLane::shaped(automationLane::Shape::saw, 0.0, 8.0, 0.5, 0.4, 2.0, false)).wasOk(),
            "D61.3 UI: a saw to bend");
        arrangement.setTool(Arrangement::Tool::select);
        arrangement.refresh();
        frame = frameOf(volume);
        drag({ frame.x(0.0) + 2.0f, frame.band.getY() - 3.0f }, { frame.x(9.0), frame.band.getBottom() + 3.0f });
        points = session.automationPoints(track, volume);
        require(arrangement.automationSelection(track, volume).size() == points.size(), "D61.3 UI: a marquee selects every point");
        const auto handle = automationLane::bendHandle(points, 0, frame);
        drag(handle, handle.translated(0, -10));
        points = session.automationPoints(track, volume);
        bool same = std::abs(points[0].curve) > 0.05;
        int bent = 0;
        for (size_t i = 0; i + 1 < points.size(); ++i)
            if (automationLane::bendable(points, i)) { same = same && std::abs(points[i].curve - points[0].curve) < 1.0e-9; ++bent; }
        require(same && bent == 4, "D61.3 UI: one handle bends every selected segment alike");
        require(session.undo() && std::abs(session.automationPoints(track, volume)[0].curve) < 1.0e-9 && session.redo(), "D61.3 UI: the bend is one undo step");

        // The roll: Shape on a Region lane stays in its part; the clipboard pastes into it.
        require(session.addPart(0, 8.0, 8.0).wasOk(), "D61.3 UI: a part at beats 8-16");
        const auto part = session.parts().front().identity;
        require(session.setAutomationLaneRegion(track, pan, true).wasOk() && session.selectPart(part), "D61.3 UI: a Region pan lane");
        PianoRoll roll(session);
        roll.setSize(1000, 760);
        roll.refresh();
        require(roll.regionLane(0) != nullptr, "D61.3 UI: the roll shows the Region lane");
        auto& lane = *roll.regionLane(0);
        const auto rollFrame = roll.regionLaneFrame(0);
        automationLane::currentShape() = automationLane::Shape::square;
        roll.setTool(PianoRoll::Tool::shape);
        lane.mouseDown(event(&lane, { rollFrame.x(1.0) + 1.0f, rollFrame.y(0.5) }));
        for (int i = 1; i <= 8; ++i) lane.mouseDrag(event(&lane, { rollFrame.x(1.0 + i * 2.0), rollFrame.y(0.5 + i * 0.025) }));
        lane.mouseUp(event(&lane, { rollFrame.x(17.0), rollFrame.y(0.7) }));
        points = session.regionAutomationPoints(part, pan);
        require(points.size() > 4 && points.back().beat <= 8.0 + 1.0e-6 && std::abs(points.front().value - 0.7) < 0.04,
            "D61.3 UI: Shape in the roll draws a square inside the part");
        roll.refresh();
        require(session.seek(10.0).wasOk() && roll.canPasteAutomation(), "D61.3 UI: the roll's lane takes the clipboard");
        const auto before = session.regionAutomationPoints(part, pan).size();
        roll.automationClipboard(command::paste);
        require(session.regionAutomationPoints(part, pan).size() != before && roll.hasAutomationSelection(), "D61.3 UI: Paste into the roll's Region lane");
    }
};
}

namespace composer::AutomationChecks
{
// D61.2: Region curves in parts — playback against the Track curve, R and global read, parts carrying
// their points through move, duplicate, paste, split and delete, Delete automation, save and reopen.
inline void runRegion(const juce::File& directory)
{
    namespace te = tracktion;
    ProjectSession session(directory.getChildFile("RegionAutomation"));
    std::vector<juce::ValueTree> existing;
    for (const auto& part : session.parts()) existing.push_back(part.identity);
    require(existing.empty() || session.deleteParts(existing).wasOk(), "D61.2: start without parts");
    require(session.addPart(0, 8.0, 8.0).wasOk() && session.parts().size() == 1, "D61.2: one part, beats 8 to 16");
    auto part = session.parts().front().identity;
    auto track = session.trackIdentity(0);
    const juce::String volume { "channel/volume" };
    const auto live = [&]() -> te::AutomatableParameter&
    {
        auto& edit = *te::Engine::getEngines()[0]->getActiveEdits().getEdits()[0];
        for (auto* t : te::getAudioTracks(edit))
            if (t->state == track) return *t->getVolumePlugin()->volParam;
        require(false, "D61.2: the track's fader");
        return *te::getAudioTracks(edit)[0]->getVolumePlugin()->volParam;
    };
    // What plays at a beat: Tracktion's own evaluation of the parameter's curves.
    const auto at = [&](double beat)
    {
        auto& parameter = live();
        parameter.updateToFollowCurve(parameter.getEdit().tempoSequence.toTime(te::BeatPosition::fromBeats(beat)));
        return session.automationCurrentValue(track, volume);
    };

    require(session.addAutomationLane(track, volume).wasOk() && !session.automationLanes(track).front().region
        && !session.automationLaneRegion(track, volume), "D61.2: a new lane is Track");
    require(session.setAutomationLaneRegion(track, volume, true).wasOk() && session.automationLanes(track).front().region,
        "D61.2: the lane switches to Region");
    require(session.setAutomationPoints(track, volume, { { 0.0, 0.2, 0.0 }, { 64.0, 0.2, 0.0 } }).wasOk(), "D61.2: a flat Track curve");
    require(session.setRegionAutomationPoints(part, volume, { { 0.0, 0.0, 0.0 }, { 8.0, 1.0, 0.0 } }).wasOk(), "D61.2: a Region ramp in the part");
    auto points = session.regionAutomationPoints(part, volume);
    require(points.size() == 2 && near(points[0].beat, 0.0) && near(points[1].beat, 8.0) && near(points[1].value, 1.0),
        "D61.2: Region points read back part-local");
    require(session.automationPoints(track, volume).size() == 2, "D61.2: the Track curve is untouched");
    require(near(at(4.0), 0.2, 0.01) && near(at(12.0), 0.5, 0.02) && near(at(20.0), 0.2, 0.01),
        "D61.2: Region wins inside its part, Track plays outside");
    // The audio thread's path (stream iterator per block), not only the message-thread evaluation.
    const auto played = [&](double beat)
    {
        auto& parameter = live();
        parameter.updateStream();
        parameter.updateFromAutomationSources(parameter.getEdit().tempoSequence.toTime(te::BeatPosition::fromBeats(beat)));
        return session.automationCurrentValue(track, volume);
    };
    require(near(played(10.0), 0.25, 0.02) && near(played(12.0), 0.5, 0.02) && near(played(14.0), 0.75, 0.02),
        "D61.2: playback ramps between two points, not only at them");
    require(session.undo() && session.regionAutomationPoints(part, volume).empty() && near(at(12.0), 0.2, 0.01)
        && session.redo() && session.regionAutomationPoints(part, volume).size() == 2, "D61.2: a Region edit is one undo step");
    require(session.setRegionAutomationPoints(part, volume, { { 9.0, 0.5, 0.0 } }).failed()
        && session.regionAutomationPoints(part, volume).size() == 2, "D61.2: a point outside the part is refused");
    require(session.hasAutomation(track, volume), "D61.2: the parameter reads as automated");

    // R and global read gate the Region curve too.
    require(session.setAutomationLaneRead(track, volume, false).wasOk() && !session.automationLaneRead(track, volume)
        && near(at(12.0), at(4.0), 1.0e-4), "D61.2: R off ignores Track and Region curves");
    require(session.setAutomationLaneRead(track, volume, true).wasOk() && near(at(12.0), 0.5, 0.02), "D61.2: R on reads both again");
    session.setAutomationRead(false);
    require(near(at(12.0), at(4.0), 1.0e-4), "D61.2: global read off ignores Region curves");
    session.setAutomationRead(true);
    require(near(at(12.0), 0.5, 0.02), "D61.2: global read on plays them again");

    // Parts carry their points: move, duplicate, paste.
    require(session.moveParts({ part }, 0, 8.0).wasOk() && near(at(12.0), 0.2, 0.01) && near(at(20.0), 0.5, 0.02),
        "D61.2: a moved part takes its Region points");
    require(session.duplicatePart(part).wasOk() && session.parts().size() == 2 && near(at(28.0), 0.5, 0.02),
        "D61.2: a duplicate carries its own copy");
    juce::ValueTree copy;
    for (const auto& p : session.parts()) if (p.identity != part) copy = p.identity;
    require(session.setRegionAutomationPoints(copy, volume, { { 0.0, 0.9, 0.0 } }).wasOk()
        && session.regionAutomationPoints(part, volume).size() == 2 && near(at(20.0), 0.5, 0.02),
        "D61.2: editing the duplicate leaves the original alone");
    require(session.deleteParts({ copy }).wasOk() && near(at(28.0), 0.2, 0.01), "D61.2: a deleted part takes its points");
    require(session.undo() && near(at(28.0), 0.9, 0.01), "D61.2: undo brings them back");
    require(session.deleteParts({ copy }).wasOk(), "D61.2: delete the duplicate again");
    require(session.copyPart(part).wasOk() && session.pastePart(0, 32.0).wasOk() && near(at(36.0), 0.5, 0.02),
        "D61.2: a pasted part carries the points");
    for (const auto& p : session.parts()) if (p.identity != part) copy = p.identity;
    require(session.deleteParts({ copy }).wasOk(), "D61.2: drop the pasted part");

    // Split: each piece keeps the half of the ramp it plays.
    require(session.splitParts({ part }, { 20.0 }, false).wasOk() && session.parts().size() == 2, "D61.2: split at beat 20");
    juce::ValueTree left, right;
    for (const auto& p : session.parts()) (near(p.start, 16.0) ? left : right) = p.identity;
    const auto leftPoints = session.regionAutomationPoints(left, volume), rightPoints = session.regionAutomationPoints(right, volume);
    require(leftPoints.size() == 2 && near(leftPoints.back().beat, 4.0) && near(leftPoints.back().value, 0.5, 0.01),
        "D61.2: the left piece ends at the cut with the value it played");
    require(rightPoints.size() == 2 && near(rightPoints.front().beat, 0.0) && near(rightPoints.front().value, 0.5, 0.01)
        && near(rightPoints.back().beat, 4.0) && near(rightPoints.back().value, 1.0), "D61.2: the right piece starts at its own beat 0");
    require(near(at(18.0), 0.25, 0.02) && near(at(22.0), 0.75, 0.02), "D61.2: the split plays as before");

    // Discrete: Mute steps in a part.
    require(session.addAutomationLane(track, "channel/mute").wasOk()
        && session.setRegionAutomationPoints(right, "channel/mute", { { 0.0, 0.0, 0.0 }, { 2.0, 1.0, 0.4 } }).wasOk(), "D61.2: Region mute steps");
    points = session.regionAutomationPoints(right, "channel/mute");
    require(points.size() == 2 && near(points[1].value, 1.0) && near(points[1].curve, 0.0), "D61.2: Region steps hold, without bend");

    // Save and reopen keep Region points and the lane mode.
    const auto file = directory.getChildFile("RegionAutomation.composer");
    require(session.save(file).wasOk() && session.open(file).wasOk(), "D61.2: save and reopen");
    track = session.trackIdentity(0);
    for (const auto& p : session.parts()) (near(p.start, 16.0) ? left : right) = p.identity;
    require(session.automationLaneRegion(track, volume) && session.regionAutomationPoints(right, volume).size() == 2
        && near(at(22.0), 0.75, 0.02), "D61.2: Region points and the lane mode survive reopening");

    // Delete automation removes the Track and every Region curve in one step.
    require(session.deleteAutomation(track, volume).wasOk() && !session.hasAutomation(track, volume)
        && session.regionAutomationPoints(left, volume).empty(), "D61.2: Delete automation removes Track and Region curves");
    require(session.undo() && session.regionAutomationPoints(left, volume).size() == 2 && session.automationPoints(track, volume).size() == 2,
        "D61.2: undo restores both");
    require(session.resetAutomation(track, volume).wasOk() && !session.hasAutomation(track, volume), "D61.2: Reset lane clears Region curves too");

    // Simplify: collinear points go, a corner and a bend stay; one undo step; Region curves in Region mode.
    std::vector<ProjectSession::AutomationPoint> line;
    for (int i = 0; i <= 8; ++i) line.push_back({ i * 0.5, i * 0.1, 0.0 });
    line.push_back({ 5.0, 0.2, 0.0 });
    line.push_back({ 6.0, 0.6, 0.3 });
    line.push_back({ 7.0, 0.9, 0.0 });
    require(session.setAutomationPoints(track, volume, line).wasOk() && session.simplifyAutomation(track, volume, false).wasOk(), "D61.2: simplify");
    points = session.automationPoints(track, volume);
    require(points.size() == 5 && near(points[1].beat, 4.0) && near(points[3].curve, 0.3), "D61.2: simplify keeps ends, the corner and the bend");
    require(session.undo() && session.automationPoints(track, volume).size() == line.size() && session.redo(), "D61.2: simplify is one undo step");
    require(session.setRegionAutomationPoints(right, volume, { { 0.0, 0.2, 0.0 }, { 1.0, 0.3, 0.0 }, { 2.0, 0.4, 0.0 } }).wasOk()
        && session.simplifyAutomation(track, volume, true).wasOk() && session.regionAutomationPoints(right, volume).size() == 2
        && session.automationPoints(track, volume).size() == 5, "D61.2: Region simplify touches the parts' curves only");
}

// D61.3: the shapes, their readout, and several lanes written in one undo step.
inline void runShapes(const juce::File& directory)
{
    using automationLane::Shape;
    const auto near = [](double a, double b, double tolerance = 1.0e-6) { return std::abs(a - b) <= tolerance; };
    auto points = automationLane::shaped(Shape::sine, 0.0, 4.0, 0.5, 0.3, 2.0, false);
    require(near(points.front().beat, 0.0) && near(points.front().value, 0.5) && near(points.back().beat, 4.0) && near(points.back().value, 0.5, 1.0e-3)
        && near(automationLane::valueAt(points, 0.5, false), 0.8, 1.0e-3) && near(automationLane::valueAt(points, 1.5, false), 0.2, 1.0e-3),
        "D61.3: Sine repeats each period around the centre, ±amplitude");
    points = automationLane::shaped(Shape::square, 0.0, 2.0, 0.5, 0.25, 1.0, false);
    require(near(automationLane::valueAt(points, 0.25, false), 0.75) && near(automationLane::valueAt(points, 0.75, false), 0.25)
        && near(automationLane::valueAt(points, 1.25, false), 0.75), "D61.3: Square jumps every half period");
    points = automationLane::shaped(Shape::line, 1.0, 3.0, 0.2, 0.6, 1.0, false);
    require(points.size() == 2 && near(points[0].value, 0.2) && near(points[1].beat, 3.0) && near(points[1].value, 0.8), "D61.3: Line runs press to pointer");
    points = automationLane::shaped(Shape::saw, 0.0, 3.0, 0.5, 0.4, 1.0, true);
    bool held = true;
    for (const auto& point : points) held = held && (point.value == 0.0 || point.value == 1.0);
    require(held, "D61.3: a stepped lane's shape is quantised to steps");
    points = automationLane::shaped(Shape::ramp, 0.0, 2.0, 0.5, 0.4, 1.0, false);
    require(std::any_of(points.begin(), points.end(), [](const auto& p) { return p.curve != 0.0; }), "D61.3: Ramp bends its rises");
    points = automationLane::shaped(Shape::triangle, 0.0, 3.0, 0.5, 2.0, 1.0, false);
    require(std::all_of(points.begin(), points.end(), [](const auto& p) { return p.value >= 0.0 && p.value <= 1.0; }), "D61.3: shapes stay in range");
    ProjectSession periods(directory.getChildFile("ShapePeriod"));
    automationLane::currentShapePeriod() = { 4, false };
    require(near(automationLane::shapePeriod(periods, 0.0, 100.0).first, 1.0) && automationLane::shapePeriod(periods, 0.0, 100.0).second == "1/4",
        "D61.3: a period of its own ignores the grid");
    automationLane::currentShapePeriod() = { 4, true };
    require(near(automationLane::shapePeriod(periods, 0.0, 100.0).first, 2.0 / 3.0) && automationLane::shapePeriod(periods, 0.0, 100.0).second == "1/4T",
        "D61.3: a triplet period");
    automationLane::currentShapePeriod() = { grid::bar, true };
    require(near(automationLane::shapePeriod(periods, 0.0, 100.0).first, 4.0), "D61.3: Bar is one bar, never triplet");
    automationLane::currentShapePeriod() = {};
    require(automationLane::shapeReadout(Shape::sine, 12.0, 2.0, "1/2", 0.5, 0.27) == juce::String::fromUTF8("Sine \xc2\xb7 6 \xc3\x97 1/2 \xc2\xb7 \xc2\xb1" "27 %"),
        "D61.3: the board's readout");

    ProjectSession session(directory.getChildFile("ShapeModel"));
    const auto track = session.trackIdentity(0);
    const juce::String volume { "channel/volume" }, pan { "channel/pan" };
    require(session.setAutomationEdits({ { track, volume, {}, { { 0.0, 0.2, 0.0 } } }, { track, pan, {}, { { 1.0, 0.7, 0.0 } } } }, "Paste automation points").wasOk()
        && session.automationPoints(track, volume).size() == 1 && session.automationPoints(track, pan).size() == 1, "D61.3: two lanes written together");
    require(session.undo() && session.automationPoints(track, volume).empty() && session.automationPoints(track, pan).empty() && session.redo(),
        "D61.3: several lanes are one undo step");
    require(session.setAutomationEdits({ { track, volume, {}, {} }, { track, pan, {}, { { -1.0, 0.5, 0.0 } } } }, "Bad").failed()
        && session.automationPoints(track, volume).size() == 1 && session.automationPoints(track, pan).size() == 1, "D61.3: a failed edit changes nothing");
}

// D62: record modes. The pass reads its playhead from a test clock; moves come through the session's
// own setters inside channel gestures, as the controls send them.
inline void runRecordModes(const juce::File& directory)
{
    namespace te = tracktion;
    using Mode = te::AutomationMode;
    ProjectSession session(directory.getChildFile("RecordModes"));
    auto track = session.trackIdentity(0);
    const juce::String volume { "channel/volume" }, pan { "channel/pan" };
    double clock = 0;
    session.automationClock = [&clock] { return clock; };
    juce::StringArray messages;
    session.onAutomationStatus = [&messages](const juce::String& text) { messages.add(text); };
    const auto secondsAt = [&](double beat) { return beat * 60.0 / session.tempo(); };
    const auto play = [&](double beat) { clock = secondsAt(beat); require(session.play().wasOk(), "D62: the transport plays"); };
    const auto stop = [&](double beat) { clock = secondsAt(beat); session.stop(); };
    // A fader drag through beat → dB stops, moving every 1/32 beat as a hand does, released at the last.
    const auto drag = [&](const juce::ValueTree& t, std::vector<std::pair<double, double>> moves)
    {
        session.beginChannelGesture("Channel fader");
        for (size_t i = 0; i < moves.size(); ++i)
        {
            const auto [from, fromDb] = i == 0 ? moves[0] : moves[i - 1];
            const auto [to, toDb] = moves[i];
            const int steps = i == 0 ? 1 : std::max(1, static_cast<int>((to - from) * 32.0));
            for (int k = 1; k <= steps; ++k)
            {
                clock = secondsAt(from + (to - from) * k / steps);
                require(session.setTrackGainDb(t, fromDb + (toDb - fromDb) * k / steps).wasOk(), "D62: move the fader");
            }
        }
        session.endChannelGesture();
    };
    const auto normal = [&](const juce::ValueTree& t, double db)
    {
        const auto value = session.automationValueFromText(t, volume, juce::String(db) + " dB");
        require(value.has_value(), "D62: a dB value converts");
        return *value;
    };
    const auto valueAt = [](const std::vector<ProjectSession::AutomationPoint>& points, double beat)
    {
        for (size_t i = 1; i < points.size(); ++i)
            if (beat < points[i].beat)
            {
                const auto& a = points[i - 1];
                const auto& b = points[i];
                return b.beat - a.beat < 1.0e-9 ? b.value : a.value + (b.value - a.value) * (beat - a.beat) / (b.beat - a.beat);
            }
        return points.empty() ? -1.0 : points.back().value;
    };
    const auto glideBeats = [&] { return session.automationGlideMs() / 1000.0 * session.tempo() / 60.0; };

    // The mode: Read by default, one undo step, cycling, all to Read.
    require(session.automationMode(track) == Mode::read && session.automationGlideMs() == ProjectSession::automationGlideDefaultMs,
        "D62: a channel starts in Read, the glide at 250 ms");
    require(session.setAutomationMode({ track }, Mode::touch).wasOk() && session.automationMode(track) == Mode::touch
        && session.undo() && session.automationMode(track) == Mode::read && session.redo() && session.automationMode(track) == Mode::touch,
        "D62: setting the mode is one undo step");
    require(session.cycleAutomationMode({ track }).wasOk() && session.automationMode(track) == Mode::latch
        && session.cycleAutomationMode({ track }).wasOk() && session.cycleAutomationMode({ track }).wasOk() && session.automationMode(track) == Mode::read,
        "D62: cycle goes Read, Touch, Latch, Write, Read");
    require(session.setAutomationMode({ track }, Mode::latch).wasOk() && session.setAllAutomationRead().wasOk()
        && session.automationMode(track) == Mode::read, "D62: all channels to Read");
    require(session.setAutomationGlideMs(-1).failed() && session.setAutomationGlideMs(5000).failed(), "D62: the glide is bounded");

    // Read writes nothing.
    play(0); drag(track, { { 2.0, -6.0 }, { 3.0, -9.0 } }); stop(4);
    require(session.automationPoints(track, volume).empty() && session.automationLanes(track).empty(), "D62: Read writes no curve and opens no lane");
    require(session.setTrackGainDb(track, 0.0).wasOk(), "D62: fader back to 0 dB");
    const auto zero = normal(track, 0.0);

    // Touch on a fader without a curve: the lane opens, the run lands at stop, the glide returns to 0 dB.
    require(session.setAutomationMode({ track }, Mode::touch).wasOk(), "D62: Touch");
    play(0);
    drag(track, { { 4.0, -6.0 }, { 5.0, -8.0 }, { 6.0, -10.0 }, { 8.0, -12.0 } });
    require(session.automationLanes(track).size() == 1 && session.automationLanes(track).front().key == volume
        && session.automationPoints(track, volume).empty() && !session.automationWriting(track), "D62: the lane opens at the first move; nothing lands before stop");
    require(session.automationWriteRuns(track, volume).size() == 1 && session.automationWriteRuns(track, volume).front().size() >= 4,
        "D62: the pass shows its run for the lane's live stroke");
    stop(16);
    auto points = session.automationPoints(track, volume);
    require(points.size() >= 4 && std::abs(points.front().beat - 4.0) < 1.0e-3 && std::abs(points.front().value - zero) < 2.0e-3,
        "D62: Touch starts at the first move from the value it had");
    require(std::abs(valueAt(points, 7.999) - normal(track, -12.0)) < 0.02, "D62: the run follows the hand");
    require(std::abs(points.back().beat - (8.0 + glideBeats())) < 1.0e-3 && std::abs(points.back().value - zero) < 2.0e-3,
        "D62: on release the value glides back over 250 ms");
    require(session.undo() && session.automationPoints(track, volume).empty() && session.redo()
        && session.automationPoints(track, volume).size() == points.size(), "D62: the pass is one undo step");
    // A second touch writes over its own span only; with glide 0 it jumps back.
    require(session.setAutomationGlideMs(0).wasOk(), "D62: glide 0");
    play(0); drag(track, { { 10.0, -20.0 }, { 11.0, -20.0 } }); stop(12);
    points = session.automationPoints(track, volume);
    require(std::abs(valueAt(points, 7.0) - normal(track, -11.0)) < 0.03 && std::abs(valueAt(points, 10.5) - normal(track, -20.0)) < 0.01
        && std::abs(points.back().beat - 11.0) < 1.0e-3 && std::abs(points.back().value - zero) < 2.0e-3,
        "D62: a later touch keeps the earlier run and jumps back with glide 0");
    require(session.setAutomationGlideMs(ProjectSession::automationGlideDefaultMs).wasOk(), "D62: glide back to 250 ms");

    // Latch: from the first move to stop, then the curve resumes.
    require(session.setAutomationPoints(track, volume, { { 0.0, 0.5, 0.0 }, { 64.0, 0.5, 0.0 } }).wasOk()
        && session.setAutomationMode({ track }, Mode::latch).wasOk(), "D62: a flat curve, Latch");
    play(0); drag(track, { { 4.0, -6.0 }, { 6.0, -18.0 } }); stop(12);
    points = session.automationPoints(track, volume);
    require(std::abs(valueAt(points, 3.0) - 0.5) < 1.0e-3 && std::abs(valueAt(points, 11.0) - normal(track, -18.0)) < 0.01
        && std::abs(valueAt(points, 12.0 + glideBeats() + 1.0) - 0.5) < 1.0e-3, "D62: Latch holds the last value to stop, then resumes");

    // Loop: a second pass over the same span overwrites the first.
    play(0); drag(track, { { 2.0, -2.0 }, { 6.0, -4.0 } });
    drag(track, { { 1.0, -24.0 }, { 3.0, -25.0 } }); stop(4);
    points = session.automationPoints(track, volume);
    require(std::abs(valueAt(points, 2.0) - normal(track, -24.5)) < 0.01 && std::abs(valueAt(points, 5.0) - normal(track, -3.5)) < 0.01,
        "D62: after a wrap Latch writes again over the earlier pass");

    // Write: every lane from play to stop, untouched ones flat; then Latch; one undo step with the mode.
    require(session.setAutomationPoints(track, volume, { { 0.0, 0.2, 0.0 }, { 8.0, 0.8, 0.0 } }).wasOk()
        && session.addAutomationLane(track, pan).wasOk() && session.setAutomationPoints(track, pan, { { 0.0, 0.5, 0.0 } }).wasOk()
        && session.setAutomationMode({ track }, Mode::write).wasOk(), "D62: two lanes, Write");
    messages.clear();
    play(2);
    session.beginChannelGesture("Channel pan");
    clock = secondsAt(4.0); require(session.setTrackPan(track, -1.0).wasOk(), "D62: move pan");
    session.endChannelGesture();
    stop(6);
    points = session.automationPoints(track, volume);
    const auto startValue = 0.2 + 0.6 * 2.0 / 8.0;
    require(std::abs(valueAt(points, 3.0) - startValue) < 0.01 && std::abs(valueAt(points, 5.5) - startValue) < 0.01
        && std::abs(valueAt(points, 1.0) - (0.2 + 0.6 / 8.0)) < 0.01 && std::abs(valueAt(points, 7.9) - (0.2 + 0.6 * 7.9 / 8.0)) < 0.01,
        "D62: Write flattens an untouched lane from play to stop at its value, the curve kept around it");
    const auto panPoints = session.automationPoints(track, pan);
    require(std::abs(valueAt(panPoints, 5.0)) < 0.01, "D62: Write follows the moved control");
    require(session.automationMode(track) == Mode::latch && messages.joinIntoString("|").contains("now in Latch"), "D62: after the pass Write is Latch");
    require(session.undo() && session.automationMode(track) == Mode::write && session.automationPoints(track, volume).size() == 2
        && session.redo() && session.automationMode(track) == Mode::latch, "D62: curves and the mode change undo together");

    // R off: a write reads the lane again.
    require(session.setAutomationMode({ track }, Mode::touch).wasOk() && session.setAutomationLaneRead(track, pan, false).wasOk(), "D62: pan R off");
    play(0);
    session.beginChannelGesture("Channel pan");
    clock = secondsAt(1.0); require(session.setTrackPan(track, 0.5).wasOk(), "D62: move pan");
    session.endChannelGesture();
    stop(2);
    require(session.automationLaneRead(track, pan), "D62: writing turns the lane's R back on");

    // Global read off: nothing writes.
    const auto before = session.automationPoints(track, volume).size();
    session.setAutomationRead(false);
    messages.clear();
    play(0); drag(track, { { 20.0, -30.0 }, { 21.0, -30.0 } }); stop(22);
    require(session.automationPoints(track, volume).size() == before && messages.joinIntoString("|").contains("read is off"),
        "D62: global read off writes nothing and says so");
    session.setAutomationRead(true);

    // Region lane: the run lands in the part under it; outside parts it is refused.
    std::vector<juce::ValueTree> existing;
    for (const auto& part : session.parts()) existing.push_back(part.identity);
    require(existing.empty() || session.deleteParts(existing).wasOk(), "D62: start without parts");
    require(session.addPart(0, 8.0, 8.0).wasOk(), "D62: a part at beats 8-16");
    const auto part = session.parts().front().identity;
    const auto trackBefore = session.automationPoints(track, volume);
    require(session.setAutomationLaneRegion(track, volume, true).wasOk(), "D62: the volume lane is Region");
    messages.clear();
    play(0); drag(track, { { 6.0, -9.0 }, { 10.0, -9.0 }, { 12.0, -15.0 } }); stop(14);
    const auto region = session.regionAutomationPoints(part, volume);
    require(!region.empty() && std::abs(region.front().beat) < 1.0e-3 && std::abs(valueAt(region, 1.0) - normal(track, -9.0)) < 0.01
        && std::abs(valueAt(region, 3.99) - normal(track, -15.0)) < 0.02, "D62: a Region lane writes into the part, part-local");
    require(session.automationPoints(track, volume).size() == trackBefore.size() && messages.joinIntoString("|").contains("lives in a part"),
        "D62: the Track curve is untouched and the outside span is refused with a message");
    // Write on an untouched Region lane holds the value its curve has where playback starts, two beats into the part.
    require(session.setRegionAutomationPoints(part, volume, { { 0.0, 0.2, 0.0 }, { 8.0, 0.8, 0.0 } }).wasOk()
        && session.setAutomationMode({ track }, Mode::write).wasOk(), "D62: a Region curve, Write");
    play(10); stop(12);
    const auto flattened = session.regionAutomationPoints(part, volume);
    require(std::abs(valueAt(flattened, 2.1) - 0.35) < 0.01 && std::abs(valueAt(flattened, 3.9) - 0.35) < 0.01
        && std::abs(valueAt(flattened, 1.0) - 0.275) < 0.01 && std::abs(valueAt(flattened, 7.0) - 0.725) < 0.01,
        "D62: Write flattens an untouched Region lane at its value");
    require(session.setAutomationMode({ track }, Mode::touch).wasOk(), "D62: back to Touch");
    require(session.setAutomationLaneRegion(track, volume, false).wasOk(), "D62: the lane back to Track");

    // A rack macro moved by its knob writes its own lane (its parameter has no owner track in Tracktion).
    require(session.addRack(track).wasOk(), "D62: a rack");
    const auto rackID = session.racks(track).front().id;
    const auto macro = session.macros(rackID).front();
    const auto macroKey = session.macroAutomationKey(rackID, macro.id);
    play(0);
    session.beginChannelGesture("Macro " + macro.name);
    clock = secondsAt(1.0); require(session.setMacroValue(rackID, macro.id, 0.2).wasOk(), "D62: turn the macro");
    clock = secondsAt(2.0); require(session.setMacroValue(rackID, macro.id, 0.9).wasOk(), "D62: turn the macro");
    session.endChannelGesture();
    stop(4);
    const auto macroPoints = session.automationPoints(track, macroKey);
    require(macroPoints.size() >= 3 && std::any_of(macroPoints.begin(), macroPoints.end(), [](const auto& p) { return std::abs(p.value - 0.9) < 1.0e-3; })
        && std::abs(valueAt(macroPoints, 1.5) - 0.2) < 1.0e-3, "D62: a macro move writes its lane, a still knob holding its value");

    // Touch without a gesture (a MIDI controller, a typed value) ends 500 ms after its last move.
    play(0);
    clock = secondsAt(1.0);
    require(session.setMacroValue(rackID, macro.id, 0.5).wasOk() && session.automationWriting(track, macroKey), "D62: a move without a gesture writes");
    juce::MessageManager::getInstance()->runDispatchLoopUntil(250);
    require(session.automationWriting(track, macroKey), "D62: still writing 250 ms later");
    juce::MessageManager::getInstance()->runDispatchLoopUntil(450);
    require(!session.automationWriting(track, macroKey), "D62: Touch released 500 ms after the last move");
    stop(2);

    // The mode survives save and reopen, in schema 3.
    require(session.setAutomationMode({ track }, Mode::latch).wasOk(), "D62: Latch before saving");
    const auto file = directory.getChildFile("RecordModes.composer");
    require(session.save(file).wasOk() && session.open(file).wasOk(), "D62: save and reopen");
    track = session.trackIdentity(0);
    require(session.automationMode(track) == Mode::latch, "D62: the channel's mode survives reopening");
    const auto xml = juce::XmlDocument::parse(projectPackage::editFile(file));
    require(xml != nullptr && xml->getIntAttribute("composerSchemaVersion") == 3, "D62: still schema 3");
}

// A hand move on an automated parameter is one undo step: undo and redo bring back the base value and
// leave the curve as it was, with one point or several.
inline void runAutomatedParameterUndo(const juce::File& directory)
{
    const auto check = [](bool ok, const juce::String& what) { require(ok, what.toRawUTF8()); };
    ProjectSession session(directory.getChildFile("AutomatedUndo"));
    const auto track = session.trackIdentity(0);
    for (const auto points : { 1, 2 })
    {
        const auto where = juce::String(points) + (points == 1 ? " point" : " points");
        std::vector<ProjectSession::AutomationPoint> curve { { 0.0, 0.25, 0.0 } };
        if (points == 2) curve.push_back({ 8.0, 0.75, 0.0 });
        for (const auto* key : { "channel/width", "channel/volume", "channel/pan" })
        {
            check(session.addAutomationLane(track, key).wasOk() && session.setAutomationPoints(track, key, curve).wasOk(),
                    juce::String("Automate ") + key + " with " + where);
        }
        const double width = session.trackWidth(track), gain = session.trackGainDb(track), pan = session.trackPan(track);
        const auto before = [&](const char* key) { return session.automationPoints(track, key); };
        const auto widthCurve = before("channel/width"), volumeCurve = before("channel/volume"), panCurve = before("channel/pan");
        const auto sameCurves = [&]
        {
            const auto same = [&](const char* key, const std::vector<ProjectSession::AutomationPoint>& expected)
            {
                const auto now = session.automationPoints(track, key);
                if (now.size() != expected.size()) return false;
                for (size_t i = 0; i < now.size(); ++i)
                    if (!near(now[i].beat, expected[i].beat) || !near(now[i].value, expected[i].value)) return false;
                return true;
            };
            return same("channel/width", widthCurve) && same("channel/volume", volumeCurve) && same("channel/pan", panCurve);
        };

        check(session.setTrackWidth(track, 1.6).wasOk() && session.undo() && near(session.trackWidth(track), width) && sameCurves(),
                "Undo of an automated width move restores its base value and curve (" + where + ")");
        check(session.redo() && near(session.trackWidth(track), 1.6) && session.undo() && near(session.trackWidth(track), width) && sameCurves(),
                "Redo and undo of an automated width move (" + where + ")");
        check(session.setTrackGainDb(track, -9.0).wasOk() && session.undo() && near(session.trackGainDb(track), gain, 0.05) && sameCurves(),
                "Undo of an automated fader move restores its base value and curve (" + where + ")");
        check(session.redo() && near(session.trackGainDb(track), -9.0, 0.05) && session.undo() && sameCurves(),
                "Redo and undo of an automated fader move (" + where + ")");
        check(session.setTrackPan(track, -0.5).wasOk() && session.undo() && near(session.trackPan(track), pan) && sameCurves(),
                "Undo of an automated pan move restores its base value and curve (" + where + ")");
        check(session.redo() && near(session.trackPan(track), -0.5) && session.undo() && sameCurves(),
                "Redo and undo of an automated pan move (" + where + ")");
        for (const auto* key : { "channel/width", "channel/volume", "channel/pan" })
            check(session.deleteAutomation(track, key).wasOk(), "Clear the curve");
    }
}

inline void run(const juce::File& directory)
{
    runAutomatedParameterUndo(directory);
    runModel(directory);
    runRecordModes(directory);
    runRegion(directory);
    runShapes(directory);
    AutomationLaneChecks::run(directory);
    AutomationLaneChecks::runRegion(directory);
    AutomationLaneChecks::runShapeAndClipboard(directory);
    AutomationLaneChecks::runRecordModes(directory);
}
}
