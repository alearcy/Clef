#pragma once
#include "AudioFadeUIChecks.h"

namespace composer
{
// D113 in the real window: a click on the ruler locates the playhead, a drag selects timeline time without moving it,
// a drag from the playhead's grip still scrubs, the pointer shows which, the existing edit keys act on the selection,
// Escape clears it, and a real-component snapshot to compare with the approved mockup.
struct TimelineSelectionUIChecks
{
    using UI = AudioEditingUIChecks;
    static juce::ModifierKeys mods(int flags) { return juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | flags); }

    static void run(const juce::File& directory, const juce::File& renders)
    {
        directory.createDirectory();
        MainComponent main(directory.getChildFile("TimelineUI"));
        main.setSize(1600, 900);
        auto& session = main.session;
        require(session.newComposition().wasOk() && session.addTrack().wasOk(), "D113 UI fixture");
        std::vector<juce::ValueTree> existing;
        for (const auto& p : session.parts()) existing.push_back(p.identity);
        require(session.deleteParts(existing).wasOk() && session.addPart(0, 0, 16).wasOk() && session.addPart(1, 4, 8).wasOk(), "D113 UI: parts");
        main.refresh();
        UI::settle(main);
        auto& timeline = main.arrangement.timelineView();
        auto& arrangement = main.arrangement;
        const auto onRuler = [&](double beat) { return juce::Point<float>(arrangement.timelineX(beat), 5.0f); };
        const auto drag = [&](juce::Point<float> from, juce::Point<float> to)
        {
            timeline.mouseDown(UI::event(timeline, from, mods(0)));
            timeline.mouseDrag(UI::event(timeline, to, mods(0)));
            timeline.mouseUp(UI::event(timeline, to, juce::ModifierKeys()));
        };

        // A click locates the playhead on release and selects nothing.
        require(session.seek(2).wasOk(), "D113 UI: the playhead");
        timeline.mouseDown(UI::event(timeline, onRuler(8), mods(0)));
        require(std::abs(session.positionInBeats() - 2.0) < 1.0e-6, "D113 UI: the press alone does not move the playhead");
        timeline.mouseUp(UI::event(timeline, onRuler(8), juce::ModifierKeys()));
        require(std::abs(session.positionInBeats() - 8.0) < 0.26 && !session.timelineSelection(), "D113 UI: a click on the ruler locates the playhead");

        // The pointer: the Range glyph over the ruler, a hand at the playhead.
        timeline.mouseMove(UI::event(timeline, onRuler(4), {}));
        require(timeline.getMouseCursor() == style::toolCursor(style::Icon::range), "D113 UI: the Range pointer over the ruler");
        timeline.mouseMove(UI::event(timeline, onRuler(session.positionInBeats()).translated(3.0f, 0), {}));
        require(timeline.getMouseCursor() == juce::MouseCursor::PointingHandCursor, "D113 UI: a hand within 5 pixels of the playhead");
        arrangement.setTool(Arrangement::Tool::cut);
        // The middle of the first track row: a fixed y can land on a row seam once the header layout changes.
        timeline.mouseMove(UI::event(timeline, { 40.0f, static_cast<float>(arrangement.rowTop(0) + arrangement.rowHeight(0) / 2) }, {}));
        require(timeline.getMouseCursor() == juce::MouseCursor::NormalCursor, "The tool pointer is hidden over the track headers");
        arrangement.setTool(Arrangement::Tool::select);

        // A drag selects, snapped, without moving the playhead.
        const auto playhead = session.positionInBeats();
        drag(onRuler(4), onRuler(10));
        const auto selection = session.timelineSelection();
        require(selection && std::abs(selection->start - 4.0) < 0.26 && std::abs(selection->end - 10.0) < 0.26 && !session.rangeSelection()
                && std::abs(session.positionInBeats() - playhead) < 1.0e-6, "D113 UI: a drag on the ruler selects time and leaves the playhead");

        // A drag from the playhead's grip scrubs and keeps the selection.
        drag(onRuler(playhead), onRuler(12));
        require(std::abs(session.positionInBeats() - 12.0) < 0.26 && session.timelineSelection(), "D113 UI: dragging the playhead still scrubs");

        // The existing commands act on it.
        for (const auto id : { command::setLoopFromSelection, command::setPunchFromSelection, command::copy, command::duplicate,
                               command::deleteSelection, command::rangeDeleteCloseGap, command::rangeCutCloseGap })
            require(main.commands.enabled(id), "D113 UI: the existing commands are enabled on the selection");
        const auto press = [&](const juce::KeyPress& key) { return timeline.keyPressed(key); };
        const auto parts = session.parts().size();
        require(press(juce::KeyPress(juce::KeyPress::backspaceKey)) && session.parts().size() == parts + 1 && session.timelineSelection(),
                "D113 UI: Backspace deletes the selected time and keeps the selection");
        require(session.undo() && session.parts().size() == parts, "D113 UI: one undo step");
        main.refresh();
        require(press(juce::KeyPress(juce::KeyPress::escapeKey)) && !session.timelineSelection(), "D113 UI: Escape clears the selection");

        // Escape also cancels a drag in progress.
        timeline.mouseDown(UI::event(timeline, onRuler(4), mods(0)));
        timeline.mouseDrag(UI::event(timeline, onRuler(10), mods(0)));
        require(session.timelineSelection() && press(juce::KeyPress(juce::KeyPress::escapeKey)) && !session.timelineSelection(), "D113 UI: Escape cancels the drag");
        timeline.mouseUp(UI::event(timeline, onRuler(10), juce::ModifierKeys()));
        require(!session.timelineSelection(), "D113 UI: and the release selects nothing");

        if (renders != juce::File())
        {
            renders.createDirectory();
            drag(onRuler(4), onRuler(10));
            UI::write(main.createComponentSnapshot(main.getLocalBounds()), renders.getChildFile("timeline-selection.png"));
        }
        std::cout << "PASS: D113 timeline selection (window)\n";
    }
};
}
