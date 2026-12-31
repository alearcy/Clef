#include "AutomationLane.h"
#include "ComposerTheme.h"

namespace composer::automationLane
{
namespace
{
using Segment = curve::Segment;
Segment segmentOf(const Point& a, const Point& b) { return curve::segment(a.beat, a.value, b.beat, b.value, a.curve); }
float distanceToPath(const juce::Path& path, juce::Point<float> p)
{
    juce::Point<float> nearest;
    path.getNearestPoint(p, nearest);
    return nearest.getDistanceFrom(p);
}
juce::Path segmentPath(const std::vector<Point>& points, size_t i, const Frame& frame, bool steps)
{
    juce::Path path;
    const auto& a = points[i];
    const auto& b = points[i + 1];
    path.startNewSubPath(frame.x(a.beat), frame.y(a.value));
    if (steps)
    {
        path.lineTo(frame.x(b.beat), frame.y(a.value));
        path.lineTo(frame.x(b.beat), frame.y(b.value));
        return path;
    }
    const auto s = segmentOf(a, b);
    if (s.curved) path.quadraticTo(frame.x(s.xb), frame.y(s.yb), frame.x(s.x2), frame.y(s.y2));
    else path.lineTo(frame.x(b.beat), frame.y(b.value));
    return path;
}
}

bool selectedSegment(const std::set<size_t>& selected, size_t i) { return selected.count(i) > 0 && selected.count(i + 1) > 0; }
bool bendable(const std::vector<Point>& points, size_t i)
{
    return i + 1 < points.size() && points[i + 1].beat - points[i].beat > 1.0e-9 && std::abs(points[i + 1].value - points[i].value) > 1.0e-6;
}

double valueAt(const std::vector<Point>& points, double beat, bool steps)
{
    if (points.empty()) return 0.0;
    if (beat <= points.front().beat) return points.front().value;
    if (beat >= points.back().beat) return points.back().value;
    for (size_t i = 0; i + 1 < points.size(); ++i)
    {
        const auto& a = points[i];
        const auto& b = points[i + 1];
        if (beat < a.beat || beat > b.beat) continue;
        if (steps) return beat < b.beat ? a.value : b.value;
        return b.beat - a.beat <= 0.0 ? b.value : curve::valueAt(segmentOf(a, b), beat);
    }
    return points.back().value;
}

juce::Point<float> bendHandle(const std::vector<Point>& points, size_t i, const Frame& frame)
{
    const auto [x, y] = curve::middle(segmentOf(points[i], points[i + 1]));
    return { frame.x(x), frame.y(y) };
}

std::optional<size_t> pointAt(const std::vector<Point>& points, const Frame& frame, juce::Point<float> p)
{
    std::optional<size_t> best;
    float bestDistance = hitRadius;
    for (size_t i = 0; i < points.size(); ++i)
    {
        const auto d = juce::Point<float>(frame.x(points[i].beat), frame.y(points[i].value)).getDistanceFrom(p);
        if (d <= bestDistance) { bestDistance = d; best = i; }
    }
    return best;
}

std::optional<size_t> bendAt(const std::vector<Point>& points, const Frame& frame, juce::Point<float> p, bool steps)
{
    if (steps) return {};
    for (size_t i = 0; i + 1 < points.size(); ++i)
    {
        // A segment too short or too flat to bend shows no handle.
        if (frame.x(points[i + 1].beat) - frame.x(points[i].beat) < 18.0f || std::abs(points[i + 1].value - points[i].value) < 1.0e-6) continue;
        if (bendHandle(points, i, frame).getDistanceFrom(p) <= hitRadius) return i;
    }
    return {};
}

std::optional<size_t> segmentAt(const std::vector<Point>& points, const Frame& frame, juce::Point<float> p, bool steps)
{
    for (size_t i = 0; i + 1 < points.size(); ++i)
    {
        if (p.x < frame.x(points[i].beat) || p.x > frame.x(points[i + 1].beat)) continue;
        if (distanceToPath(segmentPath(points, i, frame, steps), p) <= hitRadius) return i;
    }
    return {};
}

// The whole curve, held flat from `left` to the first point and from the last point to `right`.
static juce::Path curvePath(const std::vector<Point>& points, const Frame& frame, bool steps, float left, float right)
{
    juce::Path curve;
    curve.startNewSubPath(left, frame.y(points.front().value));
    curve.lineTo(frame.x(points.front().beat), frame.y(points.front().value));
    for (size_t i = 0; i + 1 < points.size(); ++i)
    {
        const auto& a = points[i];
        const auto& b = points[i + 1];
        if (steps)
        {
            curve.lineTo(frame.x(b.beat), frame.y(a.value));
            curve.lineTo(frame.x(b.beat), frame.y(b.value));
            continue;
        }
        const auto s = segmentOf(a, b);
        if (s.curved) curve.quadraticTo(frame.x(s.xb), frame.y(s.yb), frame.x(s.x2), frame.y(s.y2));
        else curve.lineTo(frame.x(b.beat), frame.y(b.value));
    }
    curve.lineTo(right, frame.y(points.back().value));
    return curve;
}

void paintGuide(juce::Graphics& g, const std::vector<Point>& points, const Frame& frame, bool steps)
{
    if (points.empty()) return;
    const auto clip = g.getClipBounds().toFloat();
    const auto curve = curvePath(points, frame, steps, std::min(clip.getX(), frame.x(points.front().beat)),
                                 std::max(clip.getRight(), frame.x(points.back().beat)));
    juce::Path dashed;
    const float dashes[] { 4.0f, 3.0f };
    juce::PathStrokeType(1.2f).createDashedStroke(dashed, curve, dashes, 2);
    g.setColour(palette::disabled);
    g.fillPath(dashed);
}

void paint(juce::Graphics& g, const std::vector<Point>& points, const Frame& frame, const Look& look)
{
    if (points.empty()) return;
    const auto clip = g.getClipBounds().toFloat();
    const auto colour = look.read ? look.colour : palette::disabled;
    const auto left = std::min(clip.getX(), frame.x(points.front().beat));
    const auto right = std::max(clip.getRight(), frame.x(points.back().beat));
    const auto curve = curvePath(points, frame, look.steps, left, right);
    juce::Path fill(curve);
    fill.lineTo(right, frame.band.getBottom());
    fill.lineTo(left, frame.band.getBottom());
    fill.closeSubPath();
    g.setColour(colour.withAlpha(0.22f));
    g.fillPath(fill);
    g.setColour(colour);
    g.strokePath(curve, juce::PathStrokeType(1.5f));
    // Bend handles: a hollow ring at each bendable segment's middle, smaller than a point.
    if (!look.steps && look.read)
        for (size_t i = 0; i + 1 < points.size(); ++i)
        {
            if (frame.x(points[i + 1].beat) - frame.x(points[i].beat) < 18.0f || std::abs(points[i + 1].value - points[i].value) < 1.0e-6) continue;
            const auto handle = bendHandle(points, i, frame);
            if (!clip.expanded(8).contains(handle)) continue;
            // A segment between two selected points is selected too: its handle takes the selection fill.
            g.setColour(selectedSegment(look.selected, i) ? palette::selection : palette::canvas);
            g.fillEllipse(juce::Rectangle<float>(4.0f, 4.0f).withCentre(handle));
            g.setColour(selectedSegment(look.selected, i) ? palette::text : palette::secondary);
            g.drawEllipse(juce::Rectangle<float>(4.0f, 4.0f).withCentre(handle), 1.2f);
        }
    for (size_t i = 0; i < points.size(); ++i)
    {
        const juce::Point<float> centre(frame.x(points[i].beat), frame.y(points[i].value));
        if (!clip.expanded(8).contains(centre)) continue;
        const bool selected = look.selected.count(i) > 0, doomed = look.doomed.count(i) > 0;
        const auto r = selected ? pointRadius + 0.5f : pointRadius;
        const auto dot = juce::Rectangle<float>(r * 2, r * 2).withCentre(centre);
        // A selected point takes the notes' oxblood selection fill; an erase target turns danger.
        g.setColour(doomed ? palette::background : selected ? palette::selection : colour);
        g.fillEllipse(dot);
        g.setColour(doomed ? palette::danger : palette::text);
        g.drawEllipse(dot, selected ? 1.5f : 1.0f);
    }
}

void paintEmpty(juce::Graphics& g, const Frame& frame, const juce::String& text)
{
    g.setColour(palette::disabled);
    g.setFont(style::font(11.0f));
    g.drawText(text, frame.band.reduced(8, 0).toNearestInt(), juce::Justification::centredLeft, true);
}

std::vector<Point> sorted(std::vector<Point> points)
{
    std::stable_sort(points.begin(), points.end(), [](const Point& a, const Point& b) { return a.beat < b.beat; });
    return points;
}

std::vector<Point> painted(const std::vector<Point>& base, double from, double to, const std::vector<Point>& stroke)
{
    std::vector<Point> result;
    for (const auto& point : base)
        if (point.beat < from - 1.0e-9 || point.beat > to + 1.0e-9) result.push_back(point);
    result.insert(result.end(), stroke.begin(), stroke.end());
    return sorted(std::move(result));
}

Shape& currentShape()
{
    static Shape shape = Shape::sine;
    return shape;
}

std::vector<Point> shaped(Shape shape, double from, double to, double centre, double amplitude, double period, bool steps)
{
    if (to < from) std::swap(from, to);
    std::vector<Point> out;
    const auto put = [&](double beat, double value, double curve)
    {
        value = juce::jlimit(0.0, 1.0, value);
        out.push_back({ beat, steps ? std::round(value) : value, steps ? 0.0 : curve });
    };
    if (shape == Shape::line || to - from < 1.0e-9)
    {
        put(from, centre, 0.0);
        if (to - from >= 1.0e-9) put(to, centre + amplitude, 0.0);
        return out;
    }
    // One period's breakpoints: phase, value in -1..1, bend of the segment it starts. A point at phase 1
    // followed by the next period's phase 0 is a jump.
    struct Breakpoint { double phase, value, curve; };
    std::vector<Breakpoint> cycle;
    switch (shape)
    {
        case Shape::sine:
            for (int i = 0; i < 16; ++i) cycle.push_back({ i / 16.0, std::sin(juce::MathConstants<double>::twoPi * i / 16.0), 0.0 });
            break;
        case Shape::triangle: cycle = { { 0.0, 0.0, 0.0 }, { 0.25, 1.0, 0.0 }, { 0.75, -1.0, 0.0 } }; break;
        case Shape::square: cycle = { { 0.0, 1.0, 0.0 }, { 0.5, 1.0, 0.0 }, { 0.5, -1.0, 0.0 }, { 1.0, -1.0, 0.0 } }; break;
        case Shape::saw: cycle = { { 0.0, -1.0, 0.0 }, { 1.0, 1.0, 0.0 } }; break;
        case Shape::ramp: cycle = { { 0.0, -1.0, maximumBend * 0.8 }, { 1.0, 1.0, 0.0 } }; break;
        case Shape::line: break;
    }
    period = std::max(period, 1.0e-3);
    // Whole periods past the end, then cut at the end with the value the shape has there.
    int k = 0;
    for (; from + k * period < to - 1.0e-9 && out.size() < 8192; ++k)
        for (const auto& b : cycle) put(from + (k + b.phase) * period, centre + amplitude * b.value, b.curve);
    if (cycle.back().phase < 1.0) put(from + k * period, centre + amplitude * cycle.front().value, 0.0);
    const auto end = valueAt(out, to, steps);
    out.erase(std::remove_if(out.begin(), out.end(), [to](const Point& p) { return p.beat > to - 1.0e-9; }), out.end());
    put(to, end, 0.0);
    return out;
}

ShapePeriod& currentShapePeriod()
{
    static ShapePeriod period;
    return period;
}

juce::String shapePeriodName(const ShapePeriod& period)
{
    if (period.value < 0) return "Grid";
    if (period.value == grid::bar) return "Bar";
    return grid::name(period.value, period.triplet ? grid::Feel::triplet : grid::Feel::straight);
}

std::pair<double, juce::String> shapePeriod(const ProjectSession& session, double beat, double pixelsPerBeat)
{
    if (const auto& chosen = currentShapePeriod(); chosen.value >= 0)
    {
        meter::Bar containing;
        const auto barLength = meter::barAt(session.timeSignatures(), beat, containing) ? containing.length : 4.0;
        const auto feel = chosen.value != grid::bar && chosen.triplet ? grid::Feel::triplet : grid::Feel::straight;
        return { grid::step(chosen.value, feel, barLength), chosen.value == grid::bar ? juce::String("bar") : grid::name(chosen.value, feel) };
    }
    const auto step = session.gridStep(beat, pixelsPerBeat);
    if (step <= 0.0) return { 0.25, "1/16" };
    const auto value = session.gridValue(beat, pixelsPerBeat);
    return { step, value == grid::bar ? juce::String("bar") : grid::name(value, session.gridSetting().feel) };
}

juce::String shapeReadout(Shape shape, double length, double period, const juce::String& periodName, double centre, double amplitude)
{
    const auto count = length / std::max(1.0e-3, period);
    const auto periods = juce::String(count, std::abs(count - std::round(count)) < 0.05 ? 0 : 1);
    const auto percent = [](double v) { return juce::String(juce::roundToInt(juce::jlimit(0.0, 1.0, v) * 100.0)); };
    const auto head = juce::String(shapeNames[static_cast<size_t>(shape)]) + juce::String::fromUTF8(" \xc2\xb7 ") + periods
                    + juce::String::fromUTF8(" \xc3\x97 ") + periodName + juce::String::fromUTF8(" \xc2\xb7 ");
    if (shape == Shape::line) return head + percent(centre) + juce::String::fromUTF8(" \xe2\x86\x92 ") + percent(centre + amplitude) + " %";
    return head + juce::String::fromUTF8("\xc2\xb1") + juce::String(juce::roundToInt(std::abs(amplitude) * 100.0)) + " %";
}

void paintShape(juce::Graphics& g, const std::vector<Point>& points, const Frame& frame, bool steps, const juce::String& readout)
{
    if (points.size() < 2) return;
    const auto left = frame.x(points.front().beat), right = frame.x(points.back().beat);
    const auto curve = curvePath(points, frame, steps, left, right);
    juce::Path dashed;
    const float dashes[] { 4.0f, 2.0f };
    juce::PathStrokeType(1.5f).createDashedStroke(dashed, curve, dashes, 2);
    g.setColour(palette::accent);
    g.fillPath(dashed);
    g.setColour(palette::accent.withAlpha(0.6f));
    for (const auto x : { left, right }) g.drawVerticalLine(juce::roundToInt(x), frame.band.getY() - 1.0f, frame.band.getBottom() + 1.0f);
    g.setFont(style::font(style::metrics::small));
    const auto width = static_cast<float>(juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), readout) + 6);
    const juce::Rectangle<float> label(std::max(left + 2.0f, right - width - 4.0f), frame.band.getY() - 2.0f, width, 13.0f);
    g.setColour(style::colours::automationLane);
    g.fillRect(label);
    g.setColour(palette::accent);
    g.drawText(readout, label, juce::Justification::centred, false);
}

//==============================================================================
std::vector<Point> Editor::load(const ProjectSession& session, const juce::ValueTree& t, const juce::String& k, const juce::ValueTree& part)
{
    if (k == ProjectSession::gainLaneKey || k == ProjectSession::gainLaneSecondsKey) // D77: an audio part's gain line
        return session.gainLanePoints(part, k == ProjectSession::gainLaneSecondsKey);
    return part.isValid() ? session.regionAutomationPoints(part, k) : session.automationPoints(t, k);
}

juce::Result Editor::store(ProjectSession& session, const juce::ValueTree& t, const juce::String& k, const juce::ValueTree& part,
                           const std::vector<Point>& points, const juce::String& undoName)
{
    if (k == ProjectSession::gainLaneKey || k == ProjectSession::gainLaneSecondsKey)
        return session.setGainLanePoints(part, points, undoName.replace("automation", "gain curve"), k == ProjectSession::gainLaneSecondsKey);
    return part.isValid() ? session.setRegionAutomationPoints(part, k, points, undoName) : session.setAutomationPoints(t, k, points, undoName);
}

std::vector<Point> Editor::pointsFor(const ProjectSession& session, const juce::ValueTree& t, const juce::String& k, const juce::ValueTree& p) const
{
    if (editing(t, k, p) && kind != Kind::idle) return points;
    return load(session, t, k, p);
}

std::set<size_t> Editor::selectionFor(const juce::ValueTree& t, const juce::String& k, const juce::ValueTree& p) const
{
    for (const auto& lane : picked)
        if (lane.track == t && lane.key == k && lane.part == p) return lane.indices;
    return {};
}

void Editor::select(const std::set<size_t>& indices, bool keep)
{
    if (!keep) picked.clear();
    picked.erase(std::remove_if(picked.begin(), picked.end(), [this](const Picked& lane)
                 { return lane.track == context.track && lane.key == context.key && lane.part == context.part; }), picked.end());
    if (!indices.empty()) picked.push_back({ context.track, context.key, context.part, indices });
}

std::optional<juce::Rectangle<float>> Editor::marquee() const
{
    if (kind != Kind::marquee) return {};
    return juce::Rectangle<float>(start, corner);
}

std::vector<Point> Editor::shapePoints() const
{
    return shaped(shape, std::min(shapeFrom, shapeTo), std::max(shapeFrom, shapeTo), centre, amplitude, context.period, context.steps);
}

std::optional<Editor::ShapePreview> Editor::shapeFor(const juce::ValueTree& t, const juce::String& k, const juce::ValueTree& p) const
{
    if (kind != Kind::shape || !editing(t, k, p) || std::abs(shapeTo - shapeFrom) < 1.0e-9) return {};
    return ShapePreview { shapePoints(), shapeReadout(shape, std::abs(shapeTo - shapeFrom), context.period, context.periodName, centre, amplitude) };
}

std::optional<size_t> Editor::pointUnder(const ProjectSession& session, const Context& c, juce::Point<float> p) const
{
    return pointAt(load(session, c.track, c.key, c.part), c.frame, p);
}

bool Editor::quickDraw(const ProjectSession& session, const Context& c, juce::Point<float> position, juce::ModifierKeys mods) const
{
    return mods.isCommandDown() && !mods.isShiftDown() && !pointUnder(session, c, position);
}

bool Editor::press(ProjectSession& session, const Context& c, Tool tool, const juce::MouseEvent& e)
{
    cancel();
    context = c;
    points = original = load(session, c.track, c.key, c.part);
    start = e.position;
    changed = false;
    doomed.clear();
    owner = &session;
    const auto& frame = c.frame;
    if (tool == Tool::cut) { kind = Kind::idle; return true; }
    if (tool == Tool::shape)
    {
        // D61.3: the press sets the start and the centre; the drag the end and the amplitude.
        kind = Kind::shape;
        shape = currentShape();
        shapeFrom = shapeTo = snapped(frame.beat(e.position.x), e.mods.isAltDown());
        centre = frame.value(e.position.y);
        amplitude = 0;
        select({});
        return true;
    }
    if (tool == Tool::erase)
    {
        kind = Kind::erase;
        if (const auto hit = pointAt(points, frame, e.position)) doomed.insert(*hit);
        return true;
    }
    if (tool == Tool::paint)
    {
        kind = Kind::paint;
        const auto beat = snapped(frame.beat(e.position.x), e.mods.isAltDown());
        stroke = { { beat, stepped(frame.value(e.position.y)), 0.0 } };
        strokeFrom = strokeTo = beat;
        points = painted(original, strokeFrom, strokeTo, stroke);
        changed = true;
        return true;
    }
    if (const auto hit = pointAt(points, frame, e.position))
    {
        auto own = selectionFor(c.track, c.key, c.part);
        if (e.mods.isShiftDown() || e.mods.isCommandDown())
        {
            if (!own.erase(*hit)) own.insert(*hit);
            select(own, true);
            kind = Kind::idle;
            return true;
        }
        // A press on a selected point keeps every lane's selection; the drag moves this lane's points.
        if (own.count(*hit) == 0) select({ *hit });
        moving = selectionFor(c.track, c.key, c.part);
        kind = Kind::movePoints;
        index = *hit;
        return true;
    }
    if (const auto bend = bendAt(points, frame, e.position, c.steps); bend && tool == Tool::select)
    {
        // Review 2026-11-05: a segment between two selected points bends every such segment of the lane.
        kind = Kind::bend;
        index = *bend;
        moving = selectionFor(c.track, c.key, c.part);
        return true;
    }
    if (const auto segment = segmentAt(points, frame, e.position, c.steps); segment && tool == Tool::select)
    {
        select({});
        kind = Kind::segment;
        index = *segment;
        return true;
    }
    if (tool == Tool::draw)
    {
        // A click writes one point; a drag keeps drawing, one point per grid step the pointer crosses
        // (every few pixels with Alt or Free), its values following the pointer, as a controller lane does.
        const auto beat = snapped(frame.beat(e.position.x), e.mods.isAltDown());
        stroke = { { beat, stepped(frame.value(e.position.y)), 0.0 } };
        strokeFrom = strokeTo = beat;
        points = painted(original, strokeFrom, strokeTo, stroke);
        select({});
        kind = Kind::draw;
        changed = true;
        return true;
    }
    // Select on empty space: a marquee over this lane (and the lanes it crosses); Shift or Cmd adds to the selection.
    const bool extend = e.mods.isShiftDown() || e.mods.isCommandDown();
    base = extend ? picked : std::vector<Picked> {};
    picked = base;
    corner = e.position;
    kind = Kind::marquee;
    return true;
}

void Editor::drag(const juce::MouseEvent& e)
{
    const auto& frame = context.frame;
    const bool alt = e.mods.isAltDown();
    switch (kind)
    {
        case Kind::movePoints:
        {
            if (e.position.getDistanceFrom(start) < 2.0f && !changed) return;
            const auto& anchor = original[index];
            const auto targetBeat = snapped(std::max(0.0, anchor.beat + (e.position.x - start.x) / frame.pixelsPerBeat), alt);
            const auto deltaBeat = targetBeat - anchor.beat;
            const auto deltaValue = static_cast<double>(start.y - e.position.y) / std::max(1.0f, frame.band.getHeight());
            points = original;
            for (const auto i : moving)
            {
                if (i >= points.size()) continue;
                // A point never passes an unselected neighbour, so the order is kept.
                double low = context.lowest, high = context.highest;
                for (size_t j = i; j-- > 0;) if (moving.count(j) == 0) { low = original[j].beat; break; }
                for (size_t j = i + 1; j < original.size(); ++j) if (moving.count(j) == 0) { high = original[j].beat; break; }
                points[i].beat = juce::jlimit(low, high, original[i].beat + deltaBeat);
                points[i].value = stepped(juce::jlimit(0.0, 1.0, original[i].value + deltaValue));
            }
            changed = true;
            break;
        }
        case Kind::bend:
        {
            if (index + 1 >= points.size()) return;
            // The bend whose handle sits closest to the pointer: robust to Tracktion's sign convention.
            auto best = original[index].curve;
            float bestDistance = std::numeric_limits<float>::max();
            auto candidate = original;
            for (int step = -20; step <= 20; ++step)
            {
                candidate[index].curve = maximumBend * step / 20.0;
                const auto d = std::abs(bendHandle(candidate, index, frame).y - e.position.y);
                if (d < bestDistance) { bestDistance = d; best = candidate[index].curve; }
            }
            points = original;
            points[index].curve = best;
            if (selectedSegment(moving, index))
                for (size_t i = 0; i + 1 < points.size(); ++i)
                    if (selectedSegment(moving, i) && bendable(points, i)) points[i].curve = best;
            changed = std::abs(best - original[index].curve) > 1.0e-6;
            break;
        }
        case Kind::segment:
        {
            if (index + 1 >= points.size()) return;
            const auto delta = static_cast<double>(start.y - e.position.y) / std::max(1.0f, frame.band.getHeight());
            points = original;
            for (const auto i : { index, index + 1 })
                points[i].value = stepped(juce::jlimit(0.0, 1.0, original[i].value + delta));
            changed = std::abs(delta) > 1.0e-6;
            break;
        }
        case Kind::paint:
        {
            const auto beat = bounded(frame.beat(e.position.x));
            const auto value = stepped(frame.value(e.position.y));
            const auto add = [&](double b)
            {
                stroke.erase(std::remove_if(stroke.begin(), stroke.end(), [b](const Point& p) { return std::abs(p.beat - b) < 1.0e-6; }), stroke.end());
                stroke.push_back({ b, value, 0.0 });
            };
            // Free strokes sample every few pixels; otherwise each grid line crossed takes the value.
            if (alt || !context.gridLines) { if (std::abs(beat - stroke.back().beat) * frame.pixelsPerBeat >= 4.0) add(beat); }
            else
            {
                const auto last = stroke.back().beat;
                for (const auto line : context.gridLines(std::min(last, beat), std::max(last, beat)))
                    if (line >= std::min(last, beat) - 1.0e-6 && line <= std::max(last, beat) + 1.0e-6) add(line);
            }
            if (stroke.size() > 4096) stroke.erase(stroke.begin());
            strokeFrom = std::min(strokeFrom, beat);
            strokeTo = std::max(strokeTo, beat);
            for (const auto& p : stroke) { strokeFrom = std::min(strokeFrom, p.beat); strokeTo = std::max(strokeTo, p.beat); }
            points = painted(original, strokeFrom, strokeTo, stroke);
            break;
        }
        case Kind::draw:
        {
            if (e.position.getDistanceFrom(start) < 2.0f && stroke.size() == 1) return;
            const auto beat = snapped(frame.beat(e.position.x), alt);
            const auto value = stepped(frame.value(e.position.y));
            const auto last = stroke.back();
            const auto put = [&](double b, double v)
            {
                stroke.erase(std::remove_if(stroke.begin(), stroke.end(), [b](const Point& p) { return std::abs(p.beat - b) < 1.0e-6; }), stroke.end());
                stroke.push_back({ b, v, 0.0 });
            };
            const auto span = beat - last.beat;
            if (std::abs(span) < 1.0e-9) put(beat, value);
            else if (alt || !context.gridLines) { if (std::abs(span) * frame.pixelsPerBeat >= 4.0) put(beat, value); }
            else
            {
                for (const auto line : context.gridLines(std::min(last.beat, beat), std::max(last.beat, beat)))
                    if (line > std::min(last.beat, beat) + 1.0e-6 && line < std::max(last.beat, beat) - 1.0e-6)
                        put(line, stepped(last.value + (value - last.value) * (line - last.beat) / span));
                put(beat, value);
            }
            if (stroke.size() > 4096) stroke.erase(stroke.begin());
            for (const auto& p : stroke) { strokeFrom = std::min(strokeFrom, p.beat); strokeTo = std::max(strokeTo, p.beat); }
            points = painted(original, strokeFrom, strokeTo, stroke);
            break;
        }
        case Kind::erase:
            if (const auto hit = pointAt(points, frame, e.position)) doomed.insert(*hit);
            break;
        case Kind::marquee:
        {
            corner = e.position;
            const juce::Rectangle<float> area(start, corner);
            picked = base;
            for (const auto& lane : context.lanesIn ? context.lanesIn(area) : std::vector<Context> { context })
            {
                const auto all = load(*owner, lane.track, lane.key, lane.part);
                std::set<size_t> hits;
                for (size_t i = 0; i < all.size(); ++i)
                    // Touching a dot is enough, so a point at the lane's edge (beat 0) can be reached too.
                    if (area.expanded(pointRadius).contains(lane.frame.x(all[i].beat), lane.frame.y(all[i].value))) hits.insert(i);
                if (hits.empty()) continue;
                const auto same = std::find_if(picked.begin(), picked.end(), [&lane](const Picked& p)
                                               { return p.track == lane.track && p.key == lane.key && p.part == lane.part; });
                if (same == picked.end()) picked.push_back({ lane.track, lane.key, lane.part, hits });
                else same->indices.insert(hits.begin(), hits.end());
            }
            break;
        }
        case Kind::shape:
            shapeTo = snapped(frame.beat(e.position.x), alt);
            amplitude = frame.value(e.position.y) - centre;
            break;
        case Kind::none: case Kind::idle: break;
    }
}

juce::Result Editor::release(ProjectSession& session)
{
    const auto finished = kind;
    kind = Kind::none;
    auto result = points;
    if (finished == Kind::erase)
    {
        if (doomed.empty()) return juce::Result::ok();
        result.clear();
        for (size_t i = 0; i < points.size(); ++i) if (doomed.count(i) == 0) result.push_back(points[i]);
        doomed.clear();
        select({});
        changed = true;
    }
    if (finished == Kind::shape && std::abs(shapeTo - shapeFrom) > 1.0e-9)
    {
        const auto stroke = shapePoints();
        result = painted(original, stroke.front().beat, stroke.back().beat, stroke);
        changed = true;
    }
    if (!changed || finished == Kind::idle || finished == Kind::none || finished == Kind::marquee) return juce::Result::ok();
    changed = false;
    // Keep the selected points selected across the commit (the order is preserved by the drag).
    std::vector<Point> kept;
    for (const auto i : selectionFor(context.track, context.key, context.part)) if (i < result.size()) kept.push_back(result[i]);
    // A Draw click leaves its one point selected, ready for Delete or the fields.
    if (finished == Kind::draw && stroke.size() == 1) kept = stroke;
    const auto name = finished == Kind::paint ? "Paint automation" : finished == Kind::draw ? "Draw automation"
                    : finished == Kind::shape ? "Shape automation"
                    : finished == Kind::erase ? "Erase automation"
                    : finished == Kind::bend ? "Bend automation" : "Edit automation";
    const auto outcome = store(session, context.track, context.key, context.part, result, name);
    if (outcome.wasOk() && !kept.empty())
    {
        const auto stored = load(session, context.track, context.key, context.part);
        std::set<size_t> next;
        for (const auto& point : kept)
            for (size_t i = 0; i < stored.size(); ++i)
                if (std::abs(stored[i].beat - point.beat) < 1.0e-6 && std::abs(stored[i].value - point.value) < 2.0e-3) { next.insert(i); break; }
        select(next, true);
    }
    return outcome;
}

void Editor::cancel()
{
    kind = Kind::none;
    doomed.clear();
    stroke.clear();
    changed = false;
}

juce::Result Editor::deleteSelection(ProjectSession& session, const juce::String& undoName)
{
    if (picked.empty()) return juce::Result::ok();
    std::vector<ProjectSession::AutomationEdit> edits;
    for (const auto& lane : picked)
    {
        const auto all = load(session, lane.track, lane.key, lane.part);
        std::vector<Point> kept;
        for (size_t i = 0; i < all.size(); ++i) if (lane.indices.count(i) == 0) kept.push_back(all[i]);
        edits.push_back({ lane.track, lane.key, lane.part, kept });
    }
    clearSelection();
    return session.setAutomationEdits(edits, undoName);
}

namespace
{
// Tracks by their Tracktion ID: the clipboard outlives a document's trees. Another document (D111: another
// project tab) matches them by name, since its IDs mean other tracks.
struct ClipLane
{
    juce::String track, key; bool steps = false; std::vector<Point> points;
    juce::String name;
    const ProjectSession* source = nullptr;
    unsigned document = 0;
};
std::vector<ClipLane>& clipboard()
{
    static std::vector<ClipLane> lanes;
    return lanes;
}
int trackIndex(const ProjectSession& session, const ClipLane& lane)
{
    if (lane.source != &session || lane.document != session.documentNumber()) return session.trackNames().indexOf(lane.name);
    for (int i = 0; i < session.trackNames().size(); ++i)
        if (session.trackIdentity(i)[tracktion::IDs::id].toString() == lane.track) return i;
    return -1;
}
double partStart(const ProjectSession& session, const juce::ValueTree& part)
{
    for (const auto& info : session.parts()) if (info.identity == part) return info.start;
    return 0.0;
}
bool discreteLane(const ProjectSession& session, const juce::ValueTree& track, const juce::String& key)
{
    const auto target = session.automationTarget(track, key);
    return target && target->discrete;
}
}

bool Editor::canPaste() { return !clipboard().empty(); }

double Editor::copySelection(const ProjectSession& session)
{
    std::vector<ClipLane> lanes;
    for (const auto& lane : picked)
    {
        const auto all = load(session, lane.track, lane.key, lane.part);
        const auto origin = lane.part.isValid() ? partStart(session, lane.part) : 0.0;
        const auto id = lane.track[tracktion::IDs::id].toString();
        auto same = std::find_if(lanes.begin(), lanes.end(), [&](const ClipLane& c) { return c.track == id && c.key == lane.key; });
        if (same == lanes.end())
        {
            lanes.push_back({ id, lane.key, discreteLane(session, lane.track, lane.key), {},
                              session.trackName(lane.track), &session, session.documentNumber() });
            same = std::prev(lanes.end());
        }
        for (const auto i : lane.indices)
            if (i < all.size()) { auto point = all[i]; point.beat += origin; same->points.push_back(point); }
    }
    auto first = std::numeric_limits<double>::max();
    for (const auto& lane : lanes) for (const auto& point : lane.points) first = std::min(first, point.beat);
    lanes.erase(std::remove_if(lanes.begin(), lanes.end(), [](const ClipLane& c) { return c.points.empty(); }), lanes.end());
    if (lanes.empty()) return 0.0;
    for (auto& lane : lanes)
    {
        for (auto& point : lane.points) point.beat -= first;
        lane.points = sorted(std::move(lane.points));
    }
    clipboard() = std::move(lanes);
    return first;
}

juce::Result Editor::cutSelection(ProjectSession& session)
{
    if (picked.empty()) return juce::Result::ok();
    copySelection(session);
    return deleteSelection(session, "Cut automation points");
}

juce::Result Editor::paste(ProjectSession& session, std::optional<std::pair<juce::ValueTree, juce::String>> focused, double beat,
                           const juce::String& undoName)
{
    const auto lanes = clipboard();
    if (lanes.empty()) return juce::Result::ok();
    std::vector<ProjectSession::AutomationEdit> edits;
    std::vector<std::vector<Point>> pasted;
    for (const auto& lane : lanes)
    {
        const bool intoFocus = lanes.size() == 1 && focused.has_value();
        const auto index = intoFocus ? -1 : trackIndex(session, lane);
        const auto track = intoFocus ? focused->first : index >= 0 ? session.trackIdentity(index) : juce::ValueTree();
        const auto key = intoFocus ? focused->second : lane.key;
        if (!track.isValid()) continue;
        if (discreteLane(session, track, key) != lane.steps)
            return juce::Result::fail(juce::String("The copied points are ") + (lane.steps ? "stepped" : "continuous")
                                      + ": paste them into a lane of the same kind.");
        auto shifted = lane.points;
        for (auto& point : shifted) point.beat += beat;
        if (!session.automationLaneRegion(track, key))
        {
            edits.push_back({ track, key, {}, painted(session.automationPoints(track, key), shifted.front().beat, shifted.back().beat, shifted) });
            pasted.push_back(shifted);
            continue;
        }
        // A Region lane: each part on the track takes the points that land in it.
        int channel = -1;
        for (int i = 0; i < session.trackNames().size(); ++i) if (session.trackIdentity(i) == track) channel = i;
        for (const auto& part : session.parts())
        {
            if (part.track != channel) continue;
            std::vector<Point> inside;
            for (auto point : shifted)
                if (point.beat >= part.start - 1.0e-9 && point.beat <= part.start + part.length + 1.0e-9)
                {
                    point.beat = juce::jlimit(0.0, part.length, point.beat - part.start);
                    inside.push_back(point);
                }
            if (inside.empty()) continue;
            edits.push_back({ track, key, part.identity,
                              painted(session.regionAutomationPoints(part.identity, key), inside.front().beat, inside.back().beat, inside) });
            pasted.push_back(inside);
        }
    }
    if (edits.empty())
        return juce::Result::fail(juce::String::fromUTF8("Region automation lives in a part \xe2\x80\x94 there is no part where these points land."));
    const auto result = session.setAutomationEdits(edits, undoName);
    if (result.failed()) return result;
    picked.clear();
    for (size_t e = 0; e < edits.size(); ++e)
    {
        const auto stored = load(session, edits[e].track, edits[e].key, edits[e].part);
        std::set<size_t> indices;
        for (const auto& point : pasted[e])
            for (size_t i = 0; i < stored.size(); ++i)
                if (indices.count(i) == 0 && std::abs(stored[i].beat - point.beat) < 1.0e-6 && std::abs(stored[i].value - point.value) < 2.0e-3)
                { indices.insert(i); break; }
        if (!indices.empty()) picked.push_back({ edits[e].track, edits[e].key, edits[e].part, indices });
    }
    return result;
}

juce::Result Editor::duplicateSelection(ProjectSession& session, double gridStep)
{
    if (picked.empty()) return juce::Result::ok();
    const auto saved = clipboard();
    const auto first = copySelection(session);
    double span = 0;
    for (const auto& lane : clipboard()) for (const auto& point : lane.points) span = std::max(span, point.beat);
    const auto result = paste(session, {}, first + span + std::max(1.0 / 64.0, gridStep), "Duplicate automation points");
    clipboard() = saved;
    return result;
}

juce::Result Editor::setPoint(ProjectSession& session, const juce::ValueTree& t, const juce::String& k, size_t i, double beat, double value,
                              const juce::ValueTree& part)
{
    auto all = load(session, t, k, part);
    if (i >= all.size()) return juce::Result::fail("The point no longer exists.");
    if (!std::isfinite(beat) || beat < 0.0) return juce::Result::fail("The position must be at or after the project start.");
    all[i].beat = beat;
    all[i].value = juce::jlimit(0.0, 1.0, value);
    const auto moved = all[i];
    auto outcome = store(session, t, k, part, sorted(std::move(all)), "Edit automation point");
    if (outcome.wasOk())
    {
        const auto stored = load(session, t, k, part);
        for (size_t j = 0; j < stored.size(); ++j)
            if (std::abs(stored[j].beat - moved.beat) < 1.0e-6) { picked = { Picked { t, k, part, { j } } }; break; }
    }
    return outcome;
}
}
