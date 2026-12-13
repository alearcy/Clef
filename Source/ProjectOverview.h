#pragma once
#include "ComposerTheme.h"
#include "ProjectSession.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <utility>
#include <vector>

namespace composer
{
// D125: always-visible footer project overview minimap.
// Shows all parts in their track colours, the active loop range, the live playhead, and the
// arrangement's visible viewport window. Click/drag pans, dragging the left/right viewport edges
// zooms horizontally, and double-clicking fits the whole project.
class ProjectOverview final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit ProjectOverview(ProjectSession& owner) : session(owner)
    {
        setTitle("Project overview");
        setTooltip("Project overview: drag to scroll, drag edges to zoom, double-click to fit project");
        setMouseClickGrabsKeyboardFocus(false);
    }

    std::function<std::pair<double, double>()> visibleRange;
    std::function<void(double startBeat)> onScrollToBeat;
    std::function<void(double startBeat, double endBeat)> onZoomRange;
    std::function<void()> onFitProject;

    void setPlayhead(double beat)
    {
        const bool rec = session.isRecording();
        const int oldPx = juce::roundToInt(xOfBeat(playheadBeat));
        playheadBeat = std::max(0.0, beat);
        const int newPx = juce::roundToInt(xOfBeat(playheadBeat));
        if (newPx != oldPx || rec != wasRecording)
        {
            wasRecording = rec;
            repaint();
        }
    }

    void refresh()
    {
        bars.clear();
        musicalTracks = std::max(1, session.musicalTrackCount());
        double endBeat = 64.0; // minimum 16 bars (4/4) so an empty project still shows a usable strip
        const auto parts = session.parts();
        bars.reserve(parts.size());
        for (const auto& part : parts)
        {
            if (part.track < 0) continue;
            const auto trackId = session.trackIdentity(part.track);
            bars.push_back({ part.track, part.start, part.length, session.trackColour(trackId), part.muted });
            endBeat = std::max(endBeat, part.start + part.length);
        }
        loopActive = session.isLooping();
        const auto loop = session.loopRangeInBeats();
        loopStart = loop.startBeats;
        loopEnd = loop.endBeats;
        if (loopActive && loopEnd > loopStart) endBeat = std::max(endBeat, loopEnd);
        endBeat = std::max(endBeat, playheadBeat);
        if (visibleRange)
        {
            const auto [visStart, visEnd] = visibleRange();
            endBeat = std::max(endBeat, visEnd);
        }
        overviewEnd = std::max(64.0, endBeat * 1.04);
        repaint();
    }

    double spanBeats() const { return overviewEnd; }

    void paint(juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat();
        if (area.getWidth() < 8.0f || area.getHeight() < 6.0f) return;

        g.setColour(palette::canvas);
        g.fillRoundedRectangle(area, style::metrics::controlRadius);
        g.setColour(palette::divider);
        g.drawRoundedRectangle(area.reduced(0.5f), style::metrics::controlRadius, 1.0f);

        const auto inner = area.reduced(2.0f, 2.0f);
        const juce::Graphics::ScopedSaveState clip(g);
        g.reduceClipRegion(inner.toNearestInt());

        // Loop band (when active)
        if (loopActive && loopEnd > loopStart)
        {
            const float lx = xOfBeat(loopStart);
            const float rx = xOfBeat(loopEnd);
            if (rx > lx)
            {
                g.setColour(palette::accent.withAlpha(0.13f));
                g.fillRect(lx, inner.getY(), rx - lx, inner.getHeight());
                g.setColour(palette::accent.withAlpha(0.65f));
                g.fillRect(lx, inner.getY(), rx - lx, 2.0f);
            }
        }

        // Part bars distributed vertically by musical track index
        const float rowStep = inner.getHeight() / static_cast<float>(std::max(1, musicalTracks));
        const float barH = std::clamp(rowStep - 0.5f, 1.0f, 3.0f);
        for (const auto& bar : bars)
        {
            const float x0 = xOfBeat(bar.start);
            const float x1 = std::max(x0 + 1.5f, xOfBeat(bar.start + bar.length));
            const float y = inner.getY() + (static_cast<float>(bar.track) + 0.5f) * rowStep - barH * 0.5f;
            g.setColour(bar.colour.withAlpha(bar.muted ? 0.28f : 0.85f));
            g.fillRect(x0, std::clamp(y, inner.getY(), inner.getBottom() - barH), x1 - x0, barH);
        }

        // Visible viewport rectangle
        const auto vp = viewportRect(inner);
        if (!vp.isEmpty())
        {
            const bool active = dragMode != DragMode::none || hoverEdge != HoverEdge::none;
            g.setColour(palette::text.withAlpha(style::isLightTheme() ? 0.08f : 0.09f));
            g.fillRoundedRectangle(vp, 1.5f);
            g.setColour(active ? palette::accent : palette::secondary.withAlpha(0.8f));
            g.drawRoundedRectangle(vp.reduced(0.5f), 1.5f, 1.0f);
        }

        // Live playhead
        const float px = xOfBeat(playheadBeat);
        g.setColour(session.isRecording() ? palette::danger : palette::text);
        g.fillRect(px - 0.75f, inner.getY(), 1.5f, inner.getHeight());
    }

    void mouseMove(const juce::MouseEvent& e) override { updateHover(e.position); }
    void mouseExit(const juce::MouseEvent&) override
    {
        if (hoverEdge != HoverEdge::none) { hoverEdge = HoverEdge::none; repaint(); }
        setMouseCursor(juce::MouseCursor::NormalCursor);
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) return;
        const auto inner = getLocalBounds().toFloat().reduced(2.0f, 2.0f);
        const auto vp = viewportRect(inner);
        const auto [visStart, visEnd] = currentVisible();
        const double visSpan = std::max(0.25, visEnd - visStart);
        dragStartBeat = visStart;
        dragEndBeat = visEnd;
        dragSpanBeat = visSpan;

        constexpr float edgeHit = 5.0f;
        if (!vp.isEmpty() && std::abs(e.position.x - vp.getX()) <= edgeHit)
        {
            dragMode = DragMode::zoomLeft;
            setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
        }
        else if (!vp.isEmpty() && std::abs(e.position.x - vp.getRight()) <= edgeHit)
        {
            dragMode = DragMode::zoomRight;
            setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
        }
        else if (!vp.isEmpty() && vp.contains(e.position))
        {
            dragMode = DragMode::pan;
            dragOffsetBeat = beatOfX(e.position.x) - visStart;
            setMouseCursor(juce::MouseCursor::DraggingHandCursor);
        }
        else
        {
            // Click outside the viewport window: centre immediately and allow dragging smoothly.
            dragMode = DragMode::pan;
            dragOffsetBeat = visSpan * 0.5;
            const double target = std::max(0.0, beatOfX(e.position.x) - dragOffsetBeat);
            if (onScrollToBeat) onScrollToBeat(target);
            setMouseCursor(juce::MouseCursor::DraggingHandCursor);
        }
        repaint();
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (dragMode == DragMode::none) return;
        const double beat = beatOfX(e.position.x);
        constexpr double minZoomBeats = 0.5;
        if (dragMode == DragMode::pan)
        {
            const double target = std::clamp(beat - dragOffsetBeat, 0.0, std::max(0.0, overviewEnd - dragSpanBeat * 0.25));
            if (onScrollToBeat) onScrollToBeat(target);
        }
        else if (dragMode == DragMode::zoomLeft)
        {
            const double nextLeft = std::clamp(beat, 0.0, std::max(0.0, dragEndBeat - minZoomBeats));
            if (onZoomRange && dragEndBeat > nextLeft) onZoomRange(nextLeft, dragEndBeat);
        }
        else if (dragMode == DragMode::zoomRight)
        {
            const double nextRight = std::clamp(beat, dragStartBeat + minZoomBeats, overviewEnd);
            if (onZoomRange && nextRight > dragStartBeat) onZoomRange(dragStartBeat, nextRight);
        }
        repaint();
    }

    void mouseUp(const juce::MouseEvent& e) override
    {
        dragMode = DragMode::none;
        updateHover(e.position);
        repaint();
    }

    void mouseDoubleClick(const juce::MouseEvent&) override
    {
        dragMode = DragMode::none;
        if (onFitProject) onFitProject();
    }

private:
    struct PartBar { int track = 0; double start = 0, length = 0; juce::Colour colour; bool muted = false; };
    enum class DragMode { none, pan, zoomLeft, zoomRight };
    enum class HoverEdge { none, left, right, body };

    float xOfBeat(double beat) const
    {
        const auto inner = getLocalBounds().toFloat().reduced(2.0f, 2.0f);
        if (inner.getWidth() <= 0.0f || overviewEnd <= 0.0) return inner.getX();
        return inner.getX() + static_cast<float>(std::clamp(beat / overviewEnd, 0.0, 1.0)) * inner.getWidth();
    }

    double beatOfX(float x) const
    {
        const auto inner = getLocalBounds().toFloat().reduced(2.0f, 2.0f);
        if (inner.getWidth() <= 0.0f) return 0.0;
        return std::clamp(static_cast<double>((x - inner.getX()) / inner.getWidth()), 0.0, 1.0) * overviewEnd;
    }

    std::pair<double, double> currentVisible() const
    {
        return visibleRange ? visibleRange() : std::pair<double, double>(0.0, overviewEnd);
    }

    juce::Rectangle<float> viewportRect(juce::Rectangle<float> inner) const
    {
        if (inner.getWidth() <= 0.0f || overviewEnd <= 0.0) return {};
        const auto [visStart, visEnd] = currentVisible();
        float x0 = xOfBeat(visStart);
        float x1 = xOfBeat(visEnd);
        constexpr float minW = 12.0f;
        if (x1 - x0 < minW)
        {
            const float mid = (x0 + x1) * 0.5f;
            x0 = std::clamp(mid - minW * 0.5f, inner.getX(), std::max(inner.getX(), inner.getRight() - minW));
            x1 = std::min(inner.getRight(), x0 + minW);
        }
        return { x0, inner.getY(), std::max(1.0f, x1 - x0), inner.getHeight() };
    }

    void updateHover(juce::Point<float> pos)
    {
        const auto inner = getLocalBounds().toFloat().reduced(2.0f, 2.0f);
        const auto vp = viewportRect(inner);
        constexpr float edgeHit = 5.0f;
        HoverEdge next = HoverEdge::none;
        if (!vp.isEmpty() && std::abs(pos.x - vp.getX()) <= edgeHit) next = HoverEdge::left;
        else if (!vp.isEmpty() && std::abs(pos.x - vp.getRight()) <= edgeHit) next = HoverEdge::right;
        else if (!vp.isEmpty() && vp.contains(pos)) next = HoverEdge::body;
        if (next != hoverEdge) { hoverEdge = next; repaint(); }
        if (next == HoverEdge::left || next == HoverEdge::right) setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
        else if (next == HoverEdge::body) setMouseCursor(juce::MouseCursor::DraggingHandCursor);
        else setMouseCursor(juce::MouseCursor::NormalCursor);
    }

    ProjectSession& session;
    std::vector<PartBar> bars;
    int musicalTracks = 1;
    bool loopActive = false, wasRecording = false;
    double loopStart = 0.0, loopEnd = 0.0;
    double playheadBeat = 0.0, overviewEnd = 64.0;
    DragMode dragMode = DragMode::none;
    HoverEdge hoverEdge = HoverEdge::none;
    double dragStartBeat = 0.0, dragEndBeat = 0.0, dragSpanBeat = 0.0, dragOffsetBeat = 0.0;
};
}
