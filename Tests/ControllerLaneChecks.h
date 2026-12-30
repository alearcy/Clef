#pragma once
// D28 — controller lanes: model checks. Pointer gestures and listening stay the composer's evidence.
#include "ControllerCurve.h"
#include "ControllerRamps.h"

static void checkControllerLanes (const juce::File& directory)
{
    composer::ProjectSession session (directory.getChildFile ("ControllerLanes"));
    auto part = session.selectedPart();
    require (part.isValid(), "A composition starts with a part to edit");
    require (session.controllerLanes (part).empty(), "No controller lane is open on a new part");

    // Lane view state: per part, deduplicated, never an undo step.
    require (session.addControllerLane (part, 1).wasOk(), "Add a modulation lane");
    require (session.addControllerLane (part, 1).wasOk() && session.controllerLanes (part).size() == 1,
             "Adding the same controller twice focuses the existing lane");
    require (session.addControllerLane (part, 999).failed() && session.addControllerLane (part, 6).failed(),
             "Unsupported controller types are rejected before mutation");
    require (! session.canUndo(), "Lane membership is view state and creates no undo step");
    require (session.addControllerLane (part, composer::controller::pitchBendType).wasOk()
             && session.addControllerLane (part, composer::controller::channelPressureType).wasOk(),
             "Pitch bend and channel pressure lanes are supported");
    const auto lanes = session.controllerLanes (part);
    require (lanes.size() == 3 && lanes[0].type == 1 && lanes[1].type == composer::controller::pitchBendType,
             "Lanes keep their add order, nearest velocity first");
    require (session.setControllerLaneHeight (part, 1, 96).wasOk() && session.controllerLanes (part)[0].height == 96,
             "A lane height is stored");
    require (session.setControllerLaneHeight (part, 1, 12).failed() && session.setControllerLaneHeight (part, 1, 400).failed(),
             "Lane heights are clamped to the design range");
    require (session.setControllerLaneCollapsed (part, 1, true).wasOk() && session.controllerLanes (part)[0].collapsed,
             "A lane can be collapsed");
    require (session.setControllerLaneCollapsed (part, 1, false).wasOk(), "A lane can be expanded again");
    require (session.renameControllerLane (part, 1, "  Mod Wheel  ").wasOk() && session.controllerLanes (part)[0].name == "Mod Wheel",
             "A lane accepts a custom name, trimmed");
    require (session.renameControllerLane (part, 1, juce::String::charToString (7)).failed(),
             "A lane name with a control character is rejected");
    require (session.renameControllerLane (part, 1, "").wasOk() && session.controllerLanes (part)[0].name.isEmpty(),
             "An empty name returns the lane to its controller name");
    require (session.setVelocityLaneHeight (part, 120).wasOk() && session.velocityLaneHeight (part) == 120,
             "The velocity lane height is part of the lane view state");
    require (session.setVelocityLaneHeight (part, 12).failed() && session.setVelocityLaneHeight (part, 400).failed()
             && session.velocityLaneHeight (part) == 120, "Velocity heights are clamped to the design range");

    // Points: 7-bit controllers and the 14-bit wheel, ordered, inside the part.
    const std::vector<composer::controller::Point> modulation { { 1.0, 32 }, { 2.0, 96 }, { 3.5, 64 } };
    require (session.setControllerPoints (part, 1, modulation).wasOk(), "Write modulation points");
    const auto stored = session.controllerPoints (part, 1);
    require (stored == modulation, "Points round-trip through the part's controller events");
    require (session.setControllerPoints (part, 1, { { 1.0, 32 }, { 2.0, 96 }, { 3.5, 64 } }).wasOk()
             && session.canUndo(), "A different batch is one undoable transaction");
    require (session.undo() && session.controllerPoints (part, 1).empty(), "Undo restores the previous controller state");
    require (session.redo() && session.controllerPoints (part, 1) == modulation, "Redo restores the drawn points");
    require (session.setControllerPoints (part, 1, { { -1.0, 10 } }).failed()
             && session.setControllerPoints (part, 1, { { 1.0, 200 } }).failed()
             && session.setControllerPoints (part, 1, { { 1.0, 10 }, { 1.0, 20 } }).failed()
             && session.setControllerPoints (part, 1, { { session.lengthInBeats() + 1, 10 } }).failed(),
             "Invalid batches are rejected before mutation");
    require (session.controllerPoints (part, 1) == modulation, "A rejected batch leaves the lane untouched");

    const std::vector<composer::controller::Point> bend { { 0.5, 0 }, { 1.5, 16383 }, { 2.5, 8192 } };
    require (session.setControllerPoints (part, composer::controller::pitchBendType, bend).wasOk()
             && session.controllerPoints (part, composer::controller::pitchBendType) == bend,
             "Pitch bend keeps its full 14-bit range");
    require (session.setControllerPoints (part, composer::controller::pitchBendType, { { 1.0, 16384 } }).failed(),
             "A bend beyond 14 bits is rejected");

    // Simplify: fewer points, same endpoints, shape kept within the tolerance.
    std::vector<composer::controller::Point> dense;
    for (int i = 0; i <= 64; ++i) dense.push_back ({ i * 0.125, juce::jlimit (0, 127, 64 + juce::roundToInt (40.0 * std::sin (i * 0.1))) });
    require (session.setControllerPoints (part, 1, dense).wasOk(), "Write a dense modwheel ride");
    require (session.simplifyControllerLane (part, 1).wasOk(), "Simplify the dense ride");
    const auto simplified = session.controllerPoints (part, 1);
    require (simplified.size() < dense.size() && simplified.size() >= 3, "Simplify keeps fewer points than it found");
    require (simplified.front() == dense.front() && simplified.back() == dense.back(), "Simplify keeps both endpoints");
    const auto tolerance = composer::controller::maximumValue (1) * 0.05;
    for (const auto& point : simplified)
    {
        auto nearest = dense.front();
        for (const auto& candidate : dense)
            if (std::abs (candidate.beat - point.beat) < std::abs (nearest.beat - point.beat)) nearest = candidate;
        require (std::abs (nearest.value - point.value) <= tolerance, "Simplify keeps every kept point on the original shape");
    }
    require (session.simplifyControllerLane (part, 1).wasOk() && session.controllerPoints (part, 1) == simplified,
             "Simplifying an already simple lane changes nothing");

    // The pedal question: state written in an earlier part is visible as the inherited value, while the
    // data itself stays in the part that owns it.
    require (session.setControllerPoints (part, 64, { { 2.0, 127 } }).wasOk(), "Press the pedal in the first part");
    require (session.addPart (0, 16, 8).wasOk(), "Create a following part");
    const auto second = session.selectedPart();
    require (second != part && session.controllerPoints (second, 64).empty(), "The following part owns no pedal data");
    const auto inherited = session.inheritedControllerValue (second, 64);
    require (inherited.has_value() && *inherited == 127, "The following part reports the pedal inherited from the earlier part");
    require (! session.inheritedControllerValue (part, 64).has_value(), "The first part inherits nothing");

    // Save and reopen: view state and data belong to the document.
    const auto file = directory.getChildFile ("ControllerLanes.composer");
    require (session.save (file).wasOk() && session.open (file).wasOk(), "Save and reopen controller lanes");
    // F03 restores the part that was selected at save time, so the check opens the part that owns the
    // lanes again before reading its view state back.
    require (session.selectPart (session.parts().front().identity), "Reopen the part that owns the lanes");
    part = session.selectedPart();
    const auto reopened = session.controllerLanes (part);
    require (reopened.size() == 3 && reopened[0].height == 96, "Lane membership and height reopen with the document");
    require (session.velocityLaneHeight (part) == 120, "The velocity lane height reopens with the document");
    require (! session.canUndo(), "Reopening leaves a clean history");
}

// Points behave like notes: the Select tool selects them and the shared commands delete, copy, paste
// and duplicate that selection. Pointer gestures are simulated on the lane component, listening is not.
static void checkControllerPointEditing (const juce::File& directory)
{
    composer::ProjectSession session (directory.getChildFile ("ControllerPointEditing"));
    const auto part = session.selectedPart();
    require (session.addControllerLane (part, 1).wasOk(), "Open a modulation lane");
    require (session.setControllerPoints (part, 1, { { 1.0, 40 }, { 3.0, 90 } }).wasOk(), "Two modulation points");
    composer::PianoRoll roll (session);
    roll.setSize (900, 620);
    roll.refresh();
    roll.setTool (composer::PianoRoll::Tool::select);
    juce::Component* lane = nullptr;
    for (auto* child : roll.getChildren())
        if (child->getTitle() == composer::controller::name (1) + " controller lane") lane = child;
    require (lane != nullptr, "The lane component is reachable");
    const auto height = static_cast<float> (lane->getHeight());
    const auto yFor = [height] (int value) { return 5.0f + (1.0f - static_cast<float> (value) / 127.0f) * (height - 10.0f); };
    const auto click = [lane] (juce::Point<float> point)
    {
        const auto now = juce::Time::getCurrentTime();
        juce::MouseEvent event (juce::Desktop::getInstance().getMainMouseSource(), point,
            juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier), 1.0f, 0, 0, 0, 0,
            lane, lane, now, point, now, 1, false);
        lane->mouseDown (event);
        lane->mouseUp (event);
    };
    {
        // D156: with Select, Cmd off every point draws; on a point it toggles the point.
        const auto cmdClick = [lane] (juce::Point<float> point)
        {
            const auto now = juce::Time::getCurrentTime();
            juce::MouseEvent event (juce::Desktop::getInstance().getMainMouseSource(), point,
                juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::commandModifier), 1.0f, 0, 0, 0, 0,
                lane, lane, now, point, now, 1, false);
            lane->mouseDown (event);
            lane->mouseUp (event);
        };
        cmdClick ({ 176.0f, yFor (100) });
        require (session.controllerPoints (part, 1).size() == 3 && session.undo(), "D156: Cmd draws a controller point");
        roll.refresh();
        cmdClick ({ 88.0f, yFor (40) });
        require (roll.hasControllerSelection() && session.controllerPoints (part, 1).size() == 2, "D156: Cmd on a point selects it");
        cmdClick ({ 88.0f, yFor (40) });
    }
    require (! roll.hasControllerSelection(), "A lane starts without a point selection");
    click ({ 88.0f, yFor (40) });                       // beat 1 at the default 88 px per quarter
    require (roll.hasControllerSelection(), "Clicking a point with the Select tool selects it");

    // Dragging the selected point moves it: time snaps to the grid, value follows the pointer.
    {
        const auto now = juce::Time::getCurrentTime();
        const auto position = juce::Point<float> (88.0f, yFor (40));
        const auto dragged = position.translated (88.0f, -12.0f);
        juce::MouseEvent down (juce::Desktop::getInstance().getMainMouseSource(), position,
            juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier), 1.0f, 0, 0, 0, 0,
            lane, lane, now, position, now, 1, true);
        juce::MouseEvent move (juce::Desktop::getInstance().getMainMouseSource(), dragged,
            juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier), 1.0f, 0, 0, 0, 0,
            lane, lane, now, position, now, 1, true);
        juce::MouseEvent up (juce::Desktop::getInstance().getMainMouseSource(), dragged,
            juce::ModifierKeys(), 1.0f, 0, 0, 0, 0, lane, lane, now, position, now, 1, false);
        lane->mouseDown (down);
        lane->mouseDrag (move);
        lane->mouseUp (up);
    }
    {
        const auto moved = session.controllerPoints (part, 1);
        require (moved.size() == 2 && std::abs (moved[0].beat - 2.0) < 1e-6 && moved[0].value > 40,
                 "Dragging a selected point moves it in time and value");
        require (roll.hasControllerSelection(), "The moved points stay selected");
    }

    const auto selectedPoint = session.controllerPoints (part, 1).front();
    const auto countBefore = session.controllerPoints (part, 1).size();
    roll.copyControllerSelection();
    require (roll.canPasteControllerPoints(), "The selected point is on the clipboard");
    // Paste on top of an existing point: it must overwrite that automation, not add a second point.
    require (session.seek (3).wasOk(), "Park the playhead on the existing point");
    roll.pasteControllerPoints();
    const auto pasted = session.controllerPoints (part, 1);
    require (pasted.size() == countBefore, "Paste overwrites instead of adding a point");
    require (std::any_of (pasted.begin(), pasted.end(), [selectedPoint] (const auto& point)
                          { return std::abs (point.beat - 3.0) < 1.0e-6 && point.value == selectedPoint.value; }),
             "Paste lands the copied point on the playhead over the automation it covers");
    require (roll.hasControllerSelection(), "The pasted points become the selection");

    {
        // A lane is resized by its header's bottom border, like a track: the boundary follows the
        // pointer, so dragging down makes it taller.
        juce::Component* headers = nullptr;
        for (auto* child : roll.getChildren())
            if (child->getTitle() == "Controller lane headers") headers = child;
        require (headers != nullptr, "The lane header column exists");
        const auto event = [headers] (juce::Point<float> point, bool down, bool up)
        {
            const auto now = juce::Time::getCurrentTime();
            const juce::ModifierKeys mods (down ? juce::ModifierKeys::leftButtonModifier : 0);
            juce::MouseEvent result (juce::Desktop::getInstance().getMainMouseSource(), point, mods, 1.0f,
                                     0, 0, 0, 0, headers, headers, now, point, now, 1, ! up);
            juce::ignoreUnused (down);
            return result;
        };
        const auto laneRect = roll.controllerLaneBounds (0);
        const auto border = juce::Point<float> (60.0f, static_cast<float> (laneRect.getY() - headers->getY()));
        const auto before = session.controllerLanes (part)[0].height;
        headers->mouseDown (event (border, true, false));
        headers->mouseDrag (event (border.translated (0.0f, -20.0f), true, false));
        headers->mouseUp (event (border.translated (0.0f, -20.0f), false, true));
        require (session.controllerLanes (part)[0].height == trackHeight::nearest (before + 20),
                 "Dragging a lane's top border upwards snaps the lane taller");
        const auto taller = session.controllerLanes (part)[0].height;
        const auto lowered = juce::Point<float> (60.0f, static_cast<float> (
            roll.controllerLaneBounds (0).getY() - headers->getY()));
        headers->mouseDown (event (lowered, true, false));
        headers->mouseDrag (event (lowered.translated (0.0f, 20.0f), true, false));
        headers->mouseUp (event (lowered.translated (0.0f, 20.0f), false, true));
        require (session.controllerLanes (part)[0].height == trackHeight::nearest (taller - 20),
                 "Dragging the top border downwards snaps the lane smaller");

        // Velocity is part of the same stack and resizes the same way.
        const auto velocityBefore = session.velocityLaneHeight (part);
        const auto velocityBorder = juce::Point<float> (60.0f, 1.0f);
        headers->mouseDown (event (velocityBorder, true, false));
        headers->mouseDrag (event (velocityBorder.translated (0.0f, -20.0f), true, false));
        headers->mouseUp (event (velocityBorder.translated (0.0f, -20.0f), false, true));
        require (session.velocityLaneHeight (part) == trackHeight::nearest (velocityBefore + 20),
                 "The velocity lane snaps to the nearest preset height from its top border");

        // The add affordance is the last strip of the stack, below the last lane.
        int addRequests = 0;
        roll.onAddControllerLane = [&] { ++addRequests; };
        const auto add = juce::Point<float> (40.0f, static_cast<float> (headers->getHeight() - 10));
        headers->mouseDown (event (add, true, false));
        headers->mouseUp (event (add, false, true));
        require (addRequests == 1, "The add affordance after the last lane asks for a new lane");
        roll.onAddControllerLane = {};

        // D28 follow-up: the lane answers the context menu from its header as well as from its curve,
        // and the close target the header paints is the one that removes the lane.
        int menuRequests = 0, menuLane = -1;
        roll.onControllerLaneMenu = [&menuRequests, &menuLane] (int index) { ++menuRequests; menuLane = index; };
        const auto popupEvent = [headers] (juce::Point<float> point)
        {
            const auto now = juce::Time::getCurrentTime();
            return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), point,
                                     juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier), 1.0f,
                                     0, 0, 0, 0, headers, headers, now, point, now, 1, false);
        };
        const auto laneCount = static_cast<int> (session.controllerLanes (part).size());
        require (laneCount == 1, "One lane is open for the menu and removal checks");
        const auto lastLaneType = session.controllerLanes (part).back().type;
        const auto lastLaneBounds = roll.controllerLaneBounds (laneCount - 1);
        const auto headerPoint = juce::Point<float> (60.0f, static_cast<float> (lastLaneBounds.getCentreY() - headers->getY()));
        headers->mouseDown (popupEvent (headerPoint));
        require (menuRequests == 1 && menuLane == laneCount - 1,
                 "Right-clicking a lane header opens the lane menu for that lane");
        juce::Component* curve = nullptr;
        for (auto* child : roll.getChildren())
            if (child->getTitle().endsWith (" controller lane") && child->getBounds() == lastLaneBounds) curve = child;
        require (curve != nullptr, "The last lane's curve exists");
        curve->mouseDown (popupEvent (juce::Point<float> (20.0f, static_cast<float> (curve->getHeight()) * 0.5f)));
        require (menuRequests == 2 && menuLane == laneCount - 1,
                 "Right-clicking a lane curve opens the same lane menu");
        roll.onControllerLaneMenu = {};
        const auto pointsBefore = session.controllerPoints (part, lastLaneType);
        const auto removeTarget = composer::style::layoutLaneHeader (
            juce::Rectangle<int> (0, lastLaneBounds.getY() - headers->getY(), lastLaneBounds.getX(),
                                  lastLaneBounds.getHeight()), true).remove.getCentre().toFloat();
        headers->mouseDown (event (removeTarget, true, false));
        headers->mouseUp (event (removeTarget, false, true));
        require (static_cast<int> (session.controllerLanes (part).size()) == laneCount - 1,
                 "Clicking the close target in a lane header removes that lane");
        require (session.controllerPoints (part, lastLaneType) == pointsBefore,
                 "Removing a lane keeps its controller data in the part");
        require (session.addControllerLane (part, lastLaneType).wasOk(), "Reopen the removed lane");
        roll.refresh();
        require (static_cast<int> (session.controllerLanes (part).size()) == laneCount,
                 "The reopened lane returns to the stack");

        // Only the chevron collapses; clicking the name just focuses the lane.
        const auto header = juce::Rectangle<int> (0, laneRect.getY() - headers->getY(),
                                                  roll.controllerLaneBounds (0).getX(), laneRect.getHeight());
        const auto rects = composer::style::layoutLaneHeader (header, true);
        const auto namePoint = rects.name.getCentre().toFloat();
        headers->mouseDown (event (namePoint, true, false));
        headers->mouseUp (event (namePoint, false, true));
        require (! session.controllerLanes (part)[0].collapsed, "Clicking a lane name does not collapse it");
        const auto chevron = rects.collapse.getCentre().toFloat();
        headers->mouseDown (event (chevron, true, false));
        headers->mouseUp (event (chevron, false, true));
        require (session.controllerLanes (part)[0].collapsed, "The chevron collapses the lane");

        // A collapsed lane keeps a preview of its curve instead of an empty strip.
        roll.refresh();
        juce::Component* collapsedLane = nullptr;
        for (auto* child : roll.getChildren())
            if (child->getTitle() == composer::controller::name (1) + " controller lane") collapsedLane = child;
        require (collapsedLane != nullptr && collapsedLane->getHeight() < 40, "The collapsed lane is a strip");
        {
            const auto image = collapsedLane->createComponentSnapshot (collapsedLane->getLocalBounds());
            bool painted = false;
            for (int y = 0; y < image.getHeight() && ! painted; ++y)
                for (int x = 0; x < image.getWidth() && ! painted; ++x)
                {
                    const auto pixel = image.getPixelAt (x, y);
                    painted = pixel.getAlpha() > 0 && (pixel.getRed() > 20 || pixel.getGreen() > 20);
                }
            require (painted, "A collapsed lane still shows its curve");
        }
        headers->mouseDown (event (chevron, true, false));
        headers->mouseUp (event (chevron, false, true));
        roll.refresh();

        // Inline rename: the command opens the editor, Enter commits and Tab moves to the next lane.
        require (session.addControllerLane (part, 11).wasOk(), "Open a second lane for the rename walk");
        roll.refresh();
        roll.focusControllerLane (0);
        roll.renameControllerLane();
        juce::TextEditor* editor = nullptr;
        for (auto* child : headers->getChildren())
            if (auto* text = dynamic_cast<juce::TextEditor*> (child); text && text->isVisible()) editor = text;
        require (editor != nullptr, "Renaming a lane opens an inline editor");
        editor->setText ("Pedal", false);
        {
            const auto now = juce::Time::getCurrentTime();
            const juce::KeyPress enter (juce::KeyPress::returnKey);
            juce::ignoreUnused (now);
            require (editor->keyPressed (enter), "Enter commits the lane rename");
        }
        require (session.controllerLanes (part)[0].name == "Pedal", "The lane keeps the typed name");
    }

    roll.selectAllControllerPoints();
    const auto before = session.controllerPoints (part, 1).size();
    require (before >= 2, "Every point is selected");
    roll.deleteControllerSelection();
    require (session.controllerPoints (part, 1).empty(), "Delete removes every selected point");
    require (session.undo() && session.controllerPoints (part, 1).size() == before, "Deleting points is one undo step");

    roll.refresh();
    roll.selectAllControllerPoints();
    roll.duplicateControllerSelection();
    require (session.controllerPoints (part, 1).size() > before, "Duplicate adds a shifted copy of the selection");
}

// D28 follow-up: bends are part data (persistent, undoable, preserved by simplify); ramps are playback
// data generated into every sequence Tracktion builds, never saved as points. Switches, RPN data entry
// and program changes stay discrete; loop repetitions are never joined; the chase resumes on a ramp.
static void checkControllerCurvature (const juce::File& directory)
{
    namespace controller = composer::controller;
    composer::ProjectSession session (directory.getChildFile ("ControllerCurvature"));
    auto part = session.selectedPart();
    auto& edit = *te::Engine::getEngines()[0]->getActiveEdits().getEdits()[0];
    const auto clipOf = [&edit] (const juce::ValueTree& identity) -> te::MidiClip*
    {
        for (auto* track : te::getAudioTracks (edit))
            for (auto* item : track->getClips())
                if (item->state == identity) return dynamic_cast<te::MidiClip*> (item);
        return nullptr;
    };
    auto* clip = clipOf (part);
    require (clip != nullptr && session.lengthInBeats() >= 8, "D28 curvature: the part's clip");

    // Model: the bend belongs to the segment's first point, bounded, undoable, absent on switches.
    require (session.setControllerPoints (part, 1, { { 1.0, 0, 0.3 }, { 3.0, 127, 0.4 } }).wasOk(), "Write a bent CC1 segment");
    auto stored = session.controllerPoints (part, 1);
    require (stored.size() == 2 && std::abs (stored[0].curve - 0.3) < 1.0e-9 && stored[1].curve == 0.0,
             "A bend is stored on the segment's first point; the last point has no segment");
    require (session.setControllerPoints (part, 1, { { 1.0, 0, 0.3 }, { 3.0, 127 } }).wasOk() && session.undo()
             && session.controllerPoints (part, 1).empty() && session.redo(),
             "An identical bend is no new step; the bent batch is one undo step");
    require (session.setControllerPoints (part, 1, { { 1.0, 0, 0.0 }, { 3.0, 127 } }).wasOk()
             && session.controllerPoints (part, 1)[0].curve == 0.0 && session.undo()
             && std::abs (session.controllerPoints (part, 1)[0].curve - 0.3) < 1.0e-9 && session.redo(),
             "Resetting a bend is one undo step");
    require (session.setControllerPoints (part, 1, { { 1.0, 0, 9.0 }, { 3.0, 127 } }).wasOk()
             && std::abs (session.controllerPoints (part, 1)[0].curve - composer::curve::maximumBend) < 1.0e-9,
             "A bend is clamped to Tracktion's quadratic range");
    require (session.setControllerPoints (part, 1, { { 1.0, 0, std::nan ("") }, { 3.0, 127 } }).failed(),
             "A bend that is not a number is rejected");
    require (session.setControllerPoints (part, 64, { { 1.0, 0, 0.4 }, { 3.0, 127 } }).wasOk()
             && session.controllerPoints (part, 64)[0].curve == 0.0, "A switch never bends");
    require (session.setControllerPoints (part, 1, { { 1.0, 0 }, { 3.0, 127 } }).wasOk(), "Straighten CC1");

    // Playback sequence: the values between authored points, discrete types untouched.
    require (session.setControllerPoints (part, controller::pitchBendType, { { 1.0, 0 }, { 3.0, 16383 } }).wasOk()
             && session.setControllerPoints (part, 7, { { 1.0, 100 }, { 3.0, 100 } }).wasOk(), "Write a bend ramp and a flat volume");
    clip->getSequence().addControllerEvent (te::BeatPosition::fromBeats (1.0), 6, 10 << 7, nullptr);
    clip->getSequence().addControllerEvent (te::BeatPosition::fromBeats (3.0), 6, 90 << 7, nullptr);
    clip->getSequence().addControllerEvent (te::BeatPosition::fromBeats (1.0), te::MidiControllerEvent::programChangeType, 1 << 7, nullptr);
    clip->getSequence().addControllerEvent (te::BeatPosition::fromBeats (3.0), te::MidiControllerEvent::programChangeType, 9 << 7, nullptr);
    const auto count = [] (const juce::MidiMessageSequence& sequence, const std::function<bool (const juce::MidiMessage&)>& wanted)
    {
        int found = 0;
        for (int i = 0; i < sequence.getNumEvents(); ++i) found += wanted (sequence.getEventPointer (i)->message) ? 1 : 0;
        return found;
    };
    const auto cc = [] (int number) { return [number] (const juce::MidiMessage& m) { return m.isController() && m.getControllerNumber() == number; }; };
    const auto raw = clip->getSequence().exportToPlaybackMidiSequence (*clip, te::MidiList::TimeBase::beatsRaw, false);
    std::vector<int> modulation;
    for (int i = 0; i < raw.getNumEvents(); ++i)
        if (const auto& m = raw.getEventPointer (i)->message; m.isController() && m.getControllerNumber() == 1) modulation.push_back (m.getControllerValue());
    require (modulation.size() == 128 && std::is_sorted (modulation.begin(), modulation.end()) && modulation.front() == 0 && modulation.back() == 127,
             "The playback sequence passes through every CC1 value once, in order");
    require (count (raw, [] (const juce::MidiMessage& m) { return m.isPitchWheel(); }) > 200, "Pitch bend ramps in 14-bit steps");
    require (count (raw, cc (64)) == 2 && count (raw, cc (7)) == 2 && count (raw, cc (6)) == 2
             && count (raw, [] (const juce::MidiMessage& m) { return m.isProgramChange(); }) == 2,
             "Switches, flat segments, RPN data entry and program changes get no invented ramp");
    require (session.controllerPoints (part, 1).size() == 2, "Ramps are playback data, never saved as points");

    // F07: a part's playback sequence is kept between graph rebuilds; any change it is made of gives a new one.
    {
        const auto fresh = [&] (te::MidiList::TimeBase timeBase)
        {
            return controller::withRamps (clip->getSequence(), *clip, timeBase,
                                          te::MidiList::createDefaultPlaybackMidiSequence (clip->getSequence(), *clip, timeBase, false));
        };
        const auto matches = [&] (te::MidiList::TimeBase timeBase)
        {
            const auto played = clip->getSequence().exportToPlaybackMidiSequence (*clip, timeBase, false);
            const auto expected = fresh (timeBase);
            if (played.getNumEvents() != expected.getNumEvents()) return false;
            for (int i = 0; i < played.getNumEvents(); ++i)
            {
                const auto& a = played.getEventPointer (i)->message;
                const auto& b = expected.getEventPointer (i)->message;
                if (std::abs (a.getTimeStamp() - b.getTimeStamp()) > 1.0e-9 || a.getRawDataSize() != b.getRawDataSize()
                    || std::memcmp (a.getRawData(), b.getRawData(), static_cast<size_t> (a.getRawDataSize())) != 0) return false;
            }
            return true;
        };
        const auto both = [&] { return matches (te::MidiList::TimeBase::beatsRaw) && matches (te::MidiList::TimeBase::seconds); };
        require (both(), "F07: the kept sequence is the generated one");
        require (session.setControllerPoints (part, 1, { { 1.0, 20 }, { 2.0, 90 } }).wasOk() && both(), "F07: a controller edit gives a new sequence");
        require (session.undo() && both(), "F07: undo gives the previous sequence back");
        const auto parts = session.parts();
        const auto self = std::find_if (parts.begin(), parts.end(), [&] (const auto& p) { return p.identity == part; });
        require (self != parts.end() && session.movePart (part, self->track, self->start + 2).wasOk() && both(), "F07: moving the part gives a new sequence");
        require (session.undo() && both(), "F07: undoing the move");
        edit.tempoSequence.getTempo (0)->setBpm (97.0);
        require (both(), "F07: a tempo change gives a new sequence");
        clip->getTrack()->setName ("F07 unrelated");
        require (both(), "F07: an unrelated change keeps a correct sequence");
    }

    // A looped clip: each repetition ramps, a repetition is never joined to the next.
    require (session.setControllerPoints (part, 11, { { 1.0, 0 }, { 3.0, 127 } }).wasOk(), "Write a CC11 ramp inside the loop");
    clip->setLoopRangeBeats ({ te::BeatPosition(), te::BeatPosition::fromBeats (4.0) });
    const auto looped = clip->getSequenceLooped().exportToPlaybackMidiSequence (*clip, te::MidiList::TimeBase::seconds, false);
    const auto secondsOf = [&edit] (double beat) { return edit.tempoSequence.toTime (te::BeatPosition::fromBeats (beat)).inSeconds(); };
    const auto between = [&] (double from, double to)
    {
        return count (looped, [&] (const juce::MidiMessage& m)
        { return m.isController() && m.getControllerNumber() == 11 && m.getTimeStamp() > secondsOf (from) + 1.0e-6 && m.getTimeStamp() < secondsOf (to) - 1.0e-6; });
    };
    require (between (1.0, 3.0) > 100 && between (5.0, 7.0) > 100, "Every loop repetition plays its ramp");
    require (between (3.0, 5.0) == 0, "The end of one repetition is not ramped into the next");
    clip->disableLooping();

    // Chase: a locate inside a ramp of an earlier part's pressure resumes on its value.
    require (session.setControllerPoints (part, controller::channelPressureType, { { 1.0, 0 }, { 3.0, 127 } }).wasOk(), "Write a pressure ramp");
    const auto snapshot = composer::chase::build ({ clip });
    std::optional<int> pressure;
    composer::chase::resolve (*snapshot, secondsOf (2.0), [&] (const composer::chase::Event& event)
    { if (event.kind == composer::chase::Kind::channelPressure) pressure = event.value; });
    require (pressure && std::abs (*pressure - 64) <= 1, "The chase resumes a pressure ramp on its evaluated value");

    // MIDI export writes the played curve; save and reopen keep the bend, not the generated values.
    require (session.setControllerPoints (part, 1, { { 1.0, 0, -0.4 }, { 3.0, 127 } }).wasOk(), "Bend CC1 before export");
    const auto midiFile = directory.getChildFile ("ControllerCurvature.mid");
    require (session.exportMidi (midiFile).wasOk(), "Export the bent ramp");
    juce::MidiFile exported;
    juce::FileInputStream input (midiFile);
    require (input.openedOk() && exported.readFrom (input), "Read the exported file back");
    int exportedModulation = 0;
    for (int t = 0; t < exported.getNumTracks(); ++t)
        for (const auto* event : *exported.getTrack (t))
            exportedModulation += event->message.isController() && event->message.getControllerNumber() == 1 ? 1 : 0;
    const auto played = count (clip->getSequence().exportToPlaybackMidiSequence (*clip, te::MidiList::TimeBase::beatsRaw, false), cc (1));
    require (played > 60 && exportedModulation == played, "MIDI export represents the played curve as events");
    const auto file = directory.getChildFile ("ControllerCurvature.composer");
    require (session.save (file).wasOk() && session.open (file).wasOk()
             && session.selectPart (session.parts().front().identity), "Save and reopen the bent lane");
    part = session.selectedPart();
    stored = session.controllerPoints (part, 1);
    require (stored.size() == 2 && std::abs (stored[0].curve + 0.4) < 1.0e-9, "The bend reopens with the document, without densified points");

    // Simplify decimates straight runs only: a bent segment keeps its ends and its bend.
    std::vector<controller::Point> ride;
    for (int i = 0; i <= 32; ++i) ride.push_back ({ i * 0.0625, i * 2 });
    ride.back().curve = 0.4;
    ride.push_back ({ 3.0, 120 });
    require (session.setControllerPoints (part, 1, ride).wasOk() && session.simplifyControllerLane (part, 1).wasOk(), "Simplify a ride ending in a bend");
    const auto simple = session.controllerPoints (part, 1);
    require (simple.size() < ride.size() && simple.size() >= 3 && std::abs (simple[simple.size() - 2].beat - 2.0) < 1.0e-9
             && std::abs (simple[simple.size() - 2].curve - 0.4) < 1.0e-9 && std::abs (simple.back().beat - 3.0) < 1.0e-9,
             "Simplify keeps a bent segment whole");
}

// D28 follow-up gestures: Select drags a segment's hollow bend handle (one undo step), the curvature
// commands read and write the focused segment, out-of-range values are refused, switches show no handle.
// COMPOSER_D28_SNAPSHOT=<dir> writes the bent lane as a PNG for the visual comparison.
static void checkControllerCurvatureGestures (const juce::File& directory)
{
    composer::ProjectSession session (directory.getChildFile ("ControllerCurvatureGestures"));
    const auto part = session.selectedPart();
    require (session.addControllerLane (part, 1).wasOk() && session.addControllerLane (part, 64).wasOk(), "Open modulation and sustain lanes");
    require (session.setControllerPoints (part, 1, { { 0.5, 10 }, { 2.5, 120 } }).wasOk()
             && session.setControllerPoints (part, 64, { { 0.5, 0 }, { 2.5, 127 } }).wasOk(), "A ramp and a switch");
    composer::PianoRoll roll (session);
    roll.setSize (900, 620);
    roll.refresh();
    roll.setTool (composer::PianoRoll::Tool::select);
    const auto laneFor = [&roll] (int type)
    {
        juce::Component* found = nullptr;
        for (auto* child : roll.getChildren())
            if (child->getTitle() == composer::controller::name (type) + " controller lane") found = child;
        return found;
    };
    auto* lane = laneFor (1);
    auto* pedal = laneFor (64);
    require (lane != nullptr && pedal != nullptr, "Both lane components are reachable");
    const auto handleOf = [] (juce::Component& component, int maximum, const composer::controller::Point& a, const composer::controller::Point& b)
    {
        const auto [beat, value] = composer::curve::middle (composer::controller::segment (a, b));
        return composer::style::controllerLanePosition (component.getLocalBounds(), beat, static_cast<float> (value / maximum),
                                                       0.0, component.getWidth() / 88.0);
    };
    const auto drag = [] (juce::Component& component, juce::Point<float> from, juce::Point<float> to)
    {
        const auto now = juce::Time::getCurrentTime();
        const auto event = [&] (juce::Point<float> at, bool held)
        {
            return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at,
                held ? juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier) : juce::ModifierKeys(), 1.0f, 0, 0, 0, 0,
                &component, &component, now, from, now, 1, held);
        };
        component.mouseDown (event (from, true));
        if (to != from) component.mouseDrag (event (to, true));
        component.mouseUp (event (to, false));
    };
    const auto straight = session.controllerPoints (part, 1);
    const auto handle = handleOf (*lane, 127, straight[0], straight[1]);
    juce::Image before = lane->createComponentSnapshot (lane->getLocalBounds());
    require (! roll.hasControllerCurveTarget(), "No segment is focused before a handle is pressed");
    drag (*lane, handle, handle);
    require (roll.hasControllerCurveTarget() && std::abs (roll.controllerCurvature()) < 1.0e-9 && session.controllerPoints (part, 1) == straight,
             "Pressing a bend handle focuses its segment without editing it");
    drag (*lane, handle, handle.translated (0.0f, 14.0f));
    const auto bent = session.controllerPoints (part, 1);
    require (bent.size() == 2 && bent[0].curve > 0.0 && roll.controllerCurvature() < 0.0
             && bent[0].beat == straight[0].beat && bent[0].value == straight[0].value && bent[1] == straight[1],
             "Dragging the handle down bends the segment below its straight join, ends unchanged");
    juce::Image after = lane->createComponentSnapshot (lane->getLocalBounds());
    bool repainted = false;
    for (int y = 0; y < after.getHeight() && ! repainted; ++y)
        for (int x = 0; x < after.getWidth() && ! repainted; ++x) repainted = after.getPixelAt (x, y) != before.getPixelAt (x, y);
    require (repainted, "The lane paints the bent curve");
    if (const auto snapshots = juce::SystemStats::getEnvironmentVariable ("COMPOSER_D28_SNAPSHOT", {}); snapshots.isNotEmpty())
    {
        juce::Image wide = roll.createComponentSnapshot (roll.getLocalBounds());
        juce::FileOutputStream out (juce::File (snapshots).getChildFile ("D28-controller-curvature.png"));
        out.setPosition (0); out.truncate();
        juce::PNGImageFormat().writeImageToStream (wide, out);
    }
    require (session.undo() && session.controllerPoints (part, 1) == straight && session.redo()
             && session.controllerPoints (part, 1) == bent, "A bend drag is one undo step");

    require (roll.setControllerCurvature (50).wasOk() && std::abs (roll.controllerCurvature() - 50.0) < 1.0e-6
             && session.controllerPoints (part, 1)[0].curve < 0.0, "Typed positive curvature bows the segment upward");
    require (roll.setControllerCurvature (150).failed() && std::abs (roll.controllerCurvature() - 50.0) < 1.0e-6,
             "Out-of-range curvature is refused and changes nothing");
    require (roll.setControllerCurvature (0).wasOk() && session.controllerPoints (part, 1) == straight,
             "Reset returns the segment to a straight ramp");

    const auto switches = session.controllerPoints (part, 64);
    drag (*pedal, handleOf (*pedal, 127, switches[0], switches[1]), handleOf (*pedal, 127, switches[0], switches[1]).translated (0.0f, 14.0f));
    require (session.controllerPoints (part, 64) == switches, "A switch lane has no bend handle");
}
