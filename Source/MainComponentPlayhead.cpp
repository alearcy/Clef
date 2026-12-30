#include "MainComponent.h"

// D143: the playhead and the views that follow it, on every display frame.
namespace composer
{
void MainComponent::updatePlayheads(double frame)
{
    if (!session.isFront()) return;
    const bool rolling = session.isPlaying() || session.isRecording();
    const auto reading = playheadClock.at(frame, session.playheadSeconds(), rolling);
    double beat = rolling ? session.beatAtSeconds(reading.seconds) : session.displayPositionInBeats();
    if (rolling != std::exchange(playheadRolling, rolling)) scrollFollow.restart();
    if (!rolling)
    {
        editorFollowWaitRange.reset();
        followPausedByUserScroll = false;
    }
    else if (session.followPlayhead())
    {
        if (session.continuousScrolling())
        {
            auto jump = ScrollFollow::Jump::none;
            if (reading.jumpedFrom)
            {
                // A pass of the loop: from its end to its start, a slow frame or a long block apart.
                constexpr double near = 0.25;
                const auto loop = session.loopRangeInBeats();
                const bool wrap = session.isLooping()
                               && std::abs(*reading.jumpedFrom - session.secondsAtBeat(loop.endBeats)) < near
                               && std::abs(reading.seconds - session.secondsAtBeat(loop.startBeats)) < near;
                jump = wrap ? ScrollFollow::Jump::wrap : ScrollFollow::Jump::locate;
            }
            beat = followContinuously(beat, frame, jump);
        }
        else followPlayhead(beat);
    }
    shownBeat = beat;
    shownFrame = frame;
    roll.movePlayhead(beat);
    arrangement.movePlayhead(beat);
    if (audioPanel.isVisible()) audioPanel.movePlayhead(session.secondsAtBeat(beat));
    orchestraView->movePlayhead(beat); // D154
    projectOverview.setPlayhead(beat);
}
// Follow playhead, Page: the view jumps when the playhead leaves it. Also a locate while stopped.
void MainComponent::followPlayhead(double beat)
{
    if (!session.followPlayhead()) return;
    if (arrangement.isGliding()) return;
    if (editorOpen && editorFollowWaitRange)
    {
        if (beat >= editorFollowWaitRange->first && beat <= editorFollowWaitRange->second)
            editorFollowWaitRange.reset();
        else
            return;
    }
    // While recording the composer must see the take grow: a scroll the view made itself must not pause the follow.
    if (session.isRecording()) followPausedByUserScroll = false;
    if (followPausedByUserScroll)
    {
        if (arrangement.isBeatVisible(beat))
            followPausedByUserScroll = false;
        else
            return;
    }
    const juce::ScopedValueSetter<bool> following(inFollowPlayhead, true);
    arrangement.revealPlayhead(beat);
    if (editorOpen) roll.revealPlayhead(beat);
}
// Follow playhead, Continuous: scrolls the shown view and returns the beat to draw the playhead at. While the
// playhead stands at the centre that is a whole pixel, as the view's position is, so it does not tremble.
double MainComponent::followContinuously(double beat, double frame, ScrollFollow::Jump jump)
{
    if (arrangement.isGliding() && !scrollFollow.pinned()) return beat;
    if (editorOpen && editorFollowWaitRange)
    {
        if (beat < editorFollowWaitRange->first || beat > editorFollowWaitRange->second) return beat;
        editorFollowWaitRange.reset();
    }
    const auto& mouse = juce::Desktop::getInstance().getMainMouseSource();
    const auto* pressed = mouse.isDragging() ? mouse.getComponentUnderMouse() : nullptr;
    const auto on = [pressed](const juce::Component& c) { return pressed != nullptr && (pressed == &c || c.isParentOf(pressed)); };
    const bool held = on(arrangement) || on(roll) || on(audioPanel);
    const auto glide = style::motion::duration(style::motion::slow) * 0.001;
    const auto loop = session.loopRangeInBeats();
    const bool inLoop = session.isLooping() && beat >= loop.startBeats && beat <= loop.endBeats;
    const juce::ScopedValueSetter<bool> following(inFollowPlayhead, true);

    if (audioEditorShown())
    {
        // The audio editor has its own time axis and shows only its parts: it waits while the playhead is elsewhere.
        const auto seconds = session.secondsAtBeat(beat);
        if (!audioPanel.showsTime(seconds)) { if (!scrollFollow.paused()) scrollFollow.restart(); return beat; }
        auto axis = audioPanel.followAxis(seconds);
        const auto scale = audioPanel.timeScale();
        if (inLoop) axis.loop = { session.secondsAtBeat(loop.startBeats) * scale, session.secondsAtBeat(loop.endBeats) * scale };
        if (const auto view = scrollFollow.next(axis, frame, glide, style::motion::easeOut, jump, held)) audioPanel.followTo(*view);
        return scrollFollow.pinned() ? session.beatAtSeconds(std::round(axis.playhead) / scale) : beat;
    }
    const bool inRoll = roll.timelineLocked();
    const int left = inRoll ? roll.getX() + roll.keybedRight() - arrangement.getX() : arrangement.timeAreaX();
    const int width = inRoll ? roll.getWidth() - roll.keybedRight() - ZoomScrollBars::thickness : arrangement.timeAreaWidth();
    if (width <= 0) return beat;
    // Along the axis, from the visible area's left edge.
    const auto view = arrangement.viewX();
    const auto along = [&](double b) { return arrangement.localXOfBeatExact(b) - left + view; };
    ScrollFollow::Axis axis { along(beat), view, width, 0.0, {} };
    if (inLoop) axis.loop = { along(loop.startBeats), along(loop.endBeats) };
    // A project that fits in the view has nowhere to scroll until the playhead leaves it.
    else if (arrangement.maxViewX() <= 0 && axis.playhead >= 0 && axis.playhead < width) axis.loop = { 0.0, static_cast<double>(width) };
    if (const auto to = scrollFollow.next(axis, frame, glide, style::motion::easeOut, jump, held); to && *to != view) arrangement.followTo(*to);
    return scrollFollow.pinned() ? beat + (std::round(axis.playhead) - axis.playhead) / arrangement.viewScale() : beat;
}
// The shared time axis moved: by the following itself, by a zoom or a refresh, or by hand.
void MainComponent::timelineViewMoved()
{
    const auto view = arrangement.viewX();
    const bool moved = view != std::exchange(lastTimelineView, view);
    if (!(session.isPlaying() || session.isRecording()) || inFollowPlayhead || inEditorTransition) return;
    if (!session.continuousScrolling())
    {
        if (!arrangement.isGliding() && !arrangement.isBeatVisible(shownBeat)) followPausedByUserScroll = true;
        return;
    }
    if (!session.followPlayhead()) return;
    if (arrangement.isSettingView())
    {
        // A zoom keeps a centred playhead at the centre, in the same frame.
        if (scrollFollow.pinned()) followContinuously(shownBeat, shownFrame, ScrollFollow::Jump::none);
    }
    // While recording the composer must see the take grow, as in Page.
    else if (moved && !session.isRecording() && !audioEditorShown()) scrollFollow.pause();
}
}
