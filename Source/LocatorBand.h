#pragma once
#include "ComposerTheme.h"
#include "ProjectSession.h"

namespace composer::locatorBand
{
// D90: the band under the timeline rows of both rulers: a Loop, a Punch and a Project row. Each
// surface maps beats to its own x; the gesture, the drawing and the commit are shared here.
using XOf = std::function<float(double)>;
using Snap = std::function<double(double)>;

inline std::optional<locator::Range> current(const ProjectSession& session, locator::Kind kind)
{
    if (kind == locator::Kind::loop) return session.loopLocators();
    if (kind == locator::Kind::punch) return session.punchRange();
    return session.projectRange();
}

struct Gesture
{
    locator::Kind kind = locator::Kind::loop;
    locator::Grip grip = locator::Grip::none;
    std::optional<locator::Range> original;
    double downBeat = 0;
    locator::Range preview;
    bool moved = false;
};

// The grip a press at `x` in the row of `kind` takes. The project row has only its two edges; an
// empty project end (no parts) has only its start.
inline locator::Grip gripAt(const ProjectSession& session, locator::Kind kind, float x, const XOf& xOf)
{
    const auto range = current(session, kind);
    if (kind != locator::Kind::project) return locator::gripAt(range, x, xOf);
    const auto toStart = std::abs(x - xOf(range->start));
    const auto toEnd = range->end > range->start ? std::abs(x - xOf(range->end)) : 1.0e9f;
    if (std::min(toStart, toEnd) > locator::edgeTolerance) return locator::Grip::none;
    return toEnd < toStart ? locator::Grip::end : locator::Grip::start;
}

// `y` is relative to the band's top. A project-row press away from its edges starts nothing.
inline std::optional<Gesture> begin(const ProjectSession& session, int y, float x, double beat, const XOf& xOf)
{
    Gesture gesture;
    gesture.kind = locator::kindAtRow(y);
    gesture.grip = gripAt(session, gesture.kind, x, xOf);
    if (gesture.kind == locator::Kind::project && gesture.grip == locator::Grip::none) return {};
    gesture.original = current(session, gesture.kind);
    gesture.downBeat = beat;
    gesture.preview = gesture.original.value_or(locator::Range { beat, beat });
    return gesture;
}

inline void update(Gesture& gesture, double beat, const Snap& snap)
{
    gesture.moved = true;
    gesture.preview = locator::dragged(gesture.original, gesture.grip, gesture.downBeat, beat, snap);
}

// A press that never moved changes nothing; an empty or reversed range is refused.
inline juce::Result commit(ProjectSession& session, const Gesture& gesture)
{
    if (!gesture.moved) return juce::Result::ok();
    if (gesture.kind == locator::Kind::project)
        return gesture.grip == locator::Grip::start ? session.setProjectStart(gesture.preview.start)
                                                    : session.setProjectEnd(gesture.preview.end);
    if (!gesture.preview.valid())
        return juce::Result::fail(gesture.kind == locator::Kind::loop ? "The loop end must come after its start."
                                                                      : "Punch out must come after punch in.");
    return session.setLocators(gesture.kind, gesture.preview);
}

inline juce::MouseCursor cursor(const ProjectSession& session, int y, float x, const XOf& xOf)
{
    const auto grip = gripAt(session, locator::kindAtRow(y), x, xOf);
    return grip == locator::Grip::start || grip == locator::Grip::end ? juce::MouseCursor::LeftRightResizeCursor
                                                                      : juce::MouseCursor::NormalCursor;
}

// `band` is the band's area in the surface's coordinates.
inline void paint(juce::Graphics& g, const ProjectSession& session, juce::Rectangle<int> band, const XOf& xOf,
                  const std::optional<Gesture>& gesture)
{
    const juce::Graphics::ScopedSaveState saved(g);
    g.reduceClipRegion(band);
    g.setColour(palette::divider);
    g.drawHorizontalLine(band.getY(), static_cast<float>(band.getX()), static_cast<float>(band.getRight()));
    const auto shown = [&](locator::Kind kind) -> std::optional<locator::Range>
    {
        if (gesture && gesture->kind == kind && gesture->moved) return gesture->preview;
        return current(session, kind);
    };
    const auto row = [&](locator::Kind kind, double from, double to)
    {
        // D105: an edge far outside the band (sample zoom) is held just past it, where the clip hides it.
        const auto left = std::max(xOf(from), static_cast<float>(band.getX() - 8)), right = std::min(xOf(to), static_cast<float>(band.getRight() + 8));
        return juce::Rectangle<float>(left, static_cast<float>(band.getY() + locator::rowTop(kind) + 2),
                                      std::max(1.0f, right - left), static_cast<float>(locator::rowHeight - 3));
    };
    // Loop and punch: a lit fill while the toggle is on, a dim one while it is off.
    const auto range = [&](locator::Kind kind, juce::Colour colour, bool on)
    {
        if (const auto r = shown(kind))
        {
            const auto area = row(kind, r->start, r->end);
            g.setColour(colour.withAlpha(on ? 0.6f : 0.25f));
            g.fillRect(area);
            g.setColour(colour);
            g.fillRect(area.withWidth(2.0f));
            g.fillRect(area.withLeft(area.getRight() - 2.0f));
        }
    };
    range(locator::Kind::loop, style::colours::solo, session.isLooping());
    // The automatic loop (no locators) is outlined only while it plays.
    if (!shown(locator::Kind::loop) && session.isLooping())
    {
        const auto automatic = session.loopRangeInBeats();
        g.setColour(style::colours::solo.withAlpha(0.6f));
        g.drawRect(row(locator::Kind::loop, automatic.startBeats, automatic.endBeats), 1.0f);
    }
    range(locator::Kind::punch, palette::danger, session.punchEnabled());
    // Project: a faint span with a grip at each end; an end that follows the content is softer.
    const auto project = *shown(locator::Kind::project);
    const bool followsContent = session.projectEndFollowsContent()
        && !(gesture && gesture->kind == locator::Kind::project && gesture->grip == locator::Grip::end && gesture->moved);
    const auto span = row(locator::Kind::project, project.start, std::max(project.start, project.end));
    g.setColour(palette::secondary.withAlpha(0.18f));
    g.fillRect(span);
    g.setColour(palette::text);
    g.fillRect(span.withWidth(2.0f));
    if (project.end > project.start)
    {
        g.setColour(followsContent ? palette::secondary : palette::text);
        g.fillRect(span.withLeft(span.getRight() - 2.0f));
    }
}

inline void paintCaptions(juce::Graphics& g, juce::Rectangle<int> column)
{
    g.setColour(palette::secondary);
    g.setFont(float(style::metrics::small));
    const char* names[] { "Loop", "Punch", "Project" };
    for (int i = 0; i < 3; ++i)
        g.drawText(names[i], column.getX() + 8, column.getY() + i * locator::rowHeight, std::max(0, column.getWidth() - 14),
                   locator::rowHeight, juce::Justification::centredRight);
}
}
