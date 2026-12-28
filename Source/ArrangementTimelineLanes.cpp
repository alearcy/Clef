#include "ArrangementTimeline.h"


namespace composer
{
auto Arrangement::Timeline::laneContext(int r, float x) const -> std::optional<automationLane::Editor::Context>
{
    const auto& row = rows[static_cast<size_t>(r)];
    const auto track = owner.session.trackIdentity(row.laneOf);
    automationLane::Editor::Context context { track, row.automation, frameFor(r), laneSteps(track, row.automation),
        [this](double beat) { return owner.session.snapToGrid(beat, scale); },
        [this](double from, double to) { return owner.session.gridLines(from, to, scale); } };
    const auto beat = std::max(0.0, static_cast<double>(beatOfX(x)));
    std::tie(context.period, context.periodName) = automationLane::shapePeriod(owner.session, beat, scale);
    context.lanesIn = [this](juce::Rectangle<float> area) { return lanesIn(area); };
    if (!owner.session.automationLaneRegion(track, row.automation)) return context;
    const auto part = partAt(row.laneOf, x);
    if (!part) return std::nullopt;
    regionFrame(context, *part);
    return context;
}

auto Arrangement::Timeline::lanesIn(juce::Rectangle<float> area) const -> std::vector<automationLane::Editor::Context>
{
    std::vector<automationLane::Editor::Context> result;
    for (int r = 0; r < static_cast<int>(rows.size()); ++r)
    {
        const auto& row = rows[static_cast<size_t>(r)];
        if (!row.automationLane() || underStickyBlock(r)) continue;
        if (static_cast<float>(top(r) + height(r)) < area.getY() || static_cast<float>(top(r)) > area.getBottom()) continue;
        const auto track = owner.session.trackIdentity(row.laneOf);
        automationLane::Editor::Context context;
        context.track = track;
        context.key = row.automation;
        context.frame = frameFor(r);
        if (!owner.session.automationLaneRegion(track, row.automation)) { result.push_back(context); continue; }
        for (const auto& part : partsOn(row.laneOf))
        {
            auto inPart = context;
            regionFrame(inPart, part);
            result.push_back(inPart);
        }
    }
    return result;
}

auto Arrangement::Timeline::gainContext(const PartInfo& part) const -> automationLane::Editor::Context
{
    automationLane::Editor::Context context;
    context.track = owner.session.trackIdentity(part.track);
    context.key = ProjectSession::gainLaneKey;
    regionFrame(context, part);
    context.frame = gainFrame(part);
    std::tie(context.period, context.periodName) = automationLane::shapePeriod(owner.session, part.start, scale);
    // A marquee stays on the part it starts on.
    context.lanesIn = [this, part](juce::Rectangle<float>) { return std::vector<automationLane::Editor::Context> { gainContext(part) }; };
    return context;
}

auto Arrangement::Timeline::gainPositionAt(const PartInfo& part, bool stored) const -> std::function<double(double)>
{
    const auto gain = owner.session.partGainDb(part.identity);
    if (!stored && editingGain(part))
    {
        const auto lane = automationEditor.pointsFor(owner.session, owner.session.trackIdentity(part.track), ProjectSession::gainLaneKey, part.identity);
        if (!lane.empty())
            return [lane, start = part.start](double beat) { return automationLane::valueAt(lane, beat - start, false); };
    }
    const auto points = owner.session.gainCurvePoints(part.identity);
    const auto mapping = owner.session.gainCurveMapping(part.identity);
    if (points.empty() || !mapping) return [level = gainCurve::positionOf(gain)](double) { return level; };
    return [points, gain, map = *mapping, &session = owner.session](double beat)
    { return gainCurve::positionAt(points, gain, map.anchorOf(session.secondsAtBeat(beat))); };
}

auto Arrangement::Timeline::gainScale(const PartInfo& part) const -> std::pair<std::function<float(double)>, std::uint64_t>
{
    const auto points = owner.session.gainCurvePoints(part.identity);
    if (points.empty() && !editingGain(part)) return {};
    const auto mapping = owner.session.gainCurveMapping(part.identity);
    if (!mapping) return {};
    const auto gain = owner.session.partGainDb(part.identity);
    const auto at = gainPositionAt(part);
    std::uint64_t key = 1469598103934665603ull;
    const auto mix = [&key](double value) { key = (key ^ std::hash<double> {}(value)) * 1099511628211ull; };
    mix(gain);
    if (editingGain(part))
        for (const auto& p : automationEditor.pointsFor(owner.session, owner.session.trackIdentity(part.track), ProjectSession::gainLaneKey, part.identity))
        { mix(p.beat); mix(p.value); mix(p.curve); }
    else
        for (const auto& p : points) { mix(p.time); mix(p.db); mix(p.bend); }
    mix(mapping->origin);
    return { [at, map = *mapping, gain, &session = owner.session](double source)
             {
                 const auto total = gainCurve::dbOf(at(session.beatAtSeconds(map.editOf(source))));
                 return static_cast<float>(gainCurve::gainOf(total) / gainCurve::gainOf(gain));
             }, key };
}

void Arrangement::Timeline::paintGainLine(juce::Graphics& g, const PartInfo& part, juce::Rectangle<float> rect, juce::Colour ink, juce::Colour zero)
{
    const auto frame = gainFrame(part);
    const auto band = frame.band;
    if (band.getHeight() < 8 || rect.getWidth() < 4) return;
    const juce::Graphics::ScopedSaveState saved(g);
    g.reduceClipRegion(rect.toNearestInt());
    const bool live = owner.session.canEditGainCurve(part.identity);
    const auto zeroY = frame.y(gainCurve::unityPosition);
    {
        juce::Path unity;
        unity.startNewSubPath(rect.getX(), zeroY);
        unity.lineTo(rect.getRight(), zeroY);
        const float dashes[] { 3.0f, 3.0f };
        juce::Path dashed;
        juce::PathStrokeType(1.0f).createDashedStroke(dashed, unity, dashes, 2);
        g.setColour(zero.withAlpha(0.28f));
        g.fillPath(dashed);
    }
    const auto at = gainPositionAt(part);
    const auto clip = g.getClipBounds().toFloat().getIntersection(rect);
    const auto trace = [&](const std::function<double(double)>& position)
    {
        juce::Path path;
        for (float x = clip.getX(); ; x += 2.0f)
        {
            const auto px = std::min(x, clip.getRight());
            const auto y = frame.y(position(beatOfX(px)));
            if (x == clip.getX()) path.startNewSubPath(px, y); else path.lineTo(px, y);
            if (px >= clip.getRight()) break;
        }
        return path;
    };
    // Board 2: while a point moves, the line before the drag stays dashed until release.
    if (automationEditor.active() && editingGain(part))
    {
        const float dashes[] { 4.0f, 3.0f };
        juce::Path dashed;
        juce::PathStrokeType(1.0f).createDashedStroke(dashed, trace(gainPositionAt(part, true)), dashes, 2);
        g.setColour(ink.withAlpha(0.5f));
        g.fillPath(dashed);
    }
    const auto line = trace(at);
    g.setColour(live ? ink : palette::disabled);
    if (live) g.strokePath(line, juce::PathStrokeType(1.5f));
    else
    {
        const float dashes[] { 4.0f, 3.0f };
        juce::Path dashed;
        juce::PathStrokeType(1.5f).createDashedStroke(dashed, line, dashes, 2);
        g.fillPath(dashed);
    }
    const auto track = owner.session.trackIdentity(part.track);
    const auto lane = automationEditor.pointsFor(owner.session, track, ProjectSession::gainLaneKey, part.identity);
    const auto selected = automationEditor.selectionFor(track, ProjectSession::gainLaneKey, part.identity);
    const auto doomed = automationEditor.doomedFor(track, ProjectSession::gainLaneKey, part.identity);
    for (size_t i = 0; i + 1 < lane.size(); ++i)
        if (automationLane::bendable(lane, i) && std::abs(lane[i].curve) > 1.0e-6)
        {
            const auto handle = automationLane::bendHandle(lane, i, frame);
            g.setColour(ink.withAlpha(0.75f));
            g.drawEllipse(juce::Rectangle<float>(6, 6).withCentre(handle), 1.0f);
        }
    for (size_t i = 0; i < lane.size(); ++i)
    {
        const auto centre = juce::Point<float>(frame.x(lane[i].beat), frame.y(lane[i].value));
        const auto dot = juce::Rectangle<float>(8, 8).withCentre(centre);
        const bool chosen = selected.count(i) > 0;
        g.setColour(doomed.count(i) ? palette::danger : chosen ? palette::selection : palette::canvas);
        g.fillEllipse(dot);
        g.setColour(live ? ink : palette::disabled);
        g.drawEllipse(dot.reduced(0.75f), 1.5f);
    }
    // Readouts: the dragged (first selected) point, or the flat line's part gain.
    if (gainDrag && gainDrag->part == part.identity && gainDrag->moved)
        paintFadeChip(g, juce::jlimit(rect.getX() + 2, std::max(rect.getX() + 2, rect.getRight() - 110), clip.getCentreX() - 50),
                      std::max(band.getY() + 2, frame.y(gainCurve::positionOf(gainDrag->db)) - 26),
                      "Part gain " + ProjectSession::gainText(gainDrag->db));
    else if (automationEditor.active() && editingGain(part) && !selected.empty() && *selected.begin() < lane.size())
    {
        const auto& p = lane[*selected.begin()];
        const auto x = frame.x(p.beat), y = frame.y(p.value);
        paintFadeChip(g, x + 8, std::max(band.getY() + 2, y - 26),
                      ProjectSession::gainText(gainCurve::dbOf(p.value)) + juce::String::fromUTF8(" \xc2\xb7 ")
                      + owner.session.formatPosition(timecode::Format::bars, part.start + p.beat));
    }
}

bool Arrangement::Timeline::beginGainGesture(const juce::MouseEvent& e)
{
    if (!owner.session.showGainLines() || owner.tool == Arrangement::Tool::cut || owner.tool == Arrangement::Tool::glue || e.mods.isPopupMenu()) return false;
    const auto part = partAt(e.position);
    if (!part || !part->audio) return false;
    const auto frame = gainFrame(*part);
    if (e.position.y < frame.band.getY() - 3 || fadeHandleAt(e.position) || partStartAt(e.position) || partEndAt(e.position)) return false;
    const bool select = owner.tool != Arrangement::Tool::draw && owner.tool != Arrangement::Tool::paint
                     && owner.tool != Arrangement::Tool::erase && owner.tool != Arrangement::Tool::shape;
    const auto lane = owner.session.gainLanePoints(part->identity);
    const auto lineY = frame.y(gainPositionAt(*part)(beatOfX(e.position.x)));
    const bool near = std::abs(e.position.y - lineY) <= automationLane::hitRadius
                   || automationLane::pointAt(lane, frame, e.position).has_value()
                   || automationLane::bendAt(lane, frame, e.position, false).has_value();
    if (select && !near) return false;
    if (!owner.session.canEditGainCurve(part->identity))
    {
        owner.apply(juce::Result::fail(owner.session.isAraPart(part->identity)
            ? "Render the part's ARA edits to audio before drawing its gain."
            : part->missing ? "Relink the file to edit its gain curve." : "Stop recording to edit the gain curve."));
        return true;
    }
    // Selecting refreshes the timeline and cancels gestures: select first, then start.
    if (!owner.session.isPartSelected(part->identity))
    {
        partKeyboardTarget = true;
        owner.session.selectPart(part->identity);
        if (owner.onChanged) owner.onChanged();
    }
    if (select && lane.empty())
    {
        if (owner.session.isAudioTakePart(part->identity)) return true; // D76: a part with takes has no part gain
        const auto db = owner.session.partGainDb(part->identity);
        gainDrag = GainDrag { part->identity, db, db, e.position.y, frame.band };
        setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
        return true;
    }
    const auto tool = owner.tool == Arrangement::Tool::draw ? automationLane::Editor::Tool::draw
                    : owner.tool == Arrangement::Tool::paint ? automationLane::Editor::Tool::paint
                    : owner.tool == Arrangement::Tool::erase ? automationLane::Editor::Tool::erase
                    : owner.tool == Arrangement::Tool::shape ? automationLane::Editor::Tool::shape
                                                            : automationLane::Editor::Tool::select;
    automationEditor.press(owner.session, gainContext(*part), tool, e);
    repaint();
    return true;
}

void Arrangement::Timeline::dragGain(const juce::MouseEvent& e)
{
    auto& drag = *gainDrag;
    // ⇧ fine: a tenth of the travel.
    const auto fine = e.mods.isShiftDown() ? 0.1f : 1.0f;
    const auto y = drag.downY + (e.position.y - drag.downY) * fine;
    const auto startY = drag.band.getBottom() - static_cast<float>(gainCurve::positionOf(drag.startDb)) * drag.band.getHeight();
    const auto value = juce::jlimit(0.0, 1.0, static_cast<double>((drag.band.getBottom() - (startY + (y - drag.downY))) / std::max(1.0f, drag.band.getHeight())));
    const auto db = std::max(audioAnalysis::minimumGain, gainCurve::dbOf(value));
    if (std::abs(db - drag.db) < 1.0e-4) return;
    owner.apply(owner.session.changeAudioPartGains({ { drag.part, db } }, drag.moved));
    drag.db = db;
    drag.moved = true;
    repaint();
}

void Arrangement::Timeline::regionFrame(automationLane::Editor::Context& context, const PartInfo& part) const
{
    const auto origin = part.start;
    context.part = part.identity;
    context.frame.originX = xOfBeatExact(origin);
    context.lowest = 0.0;
    context.highest = part.length;
    // The grid is the project's: snap in arrangement beats, then back to the part's.
    context.snap = [this, origin](double beat) { return owner.session.snapToGrid(beat + origin, scale) - origin; };
    context.gridLines = [this, origin](double from, double to)
    {
        auto lines = owner.session.gridLines(from + origin, to + origin, scale);
        for (auto& line : lines) line -= origin;
        return lines;
    };
}

int Arrangement::Timeline::takeEdgeAt(juce::Point<float> point) const
{
    if (point.y < bodyTop()) return -1;
    for (int r = 0; r < static_cast<int>(rows.size()); ++r)
    {
        if (!rows[static_cast<size_t>(r)].takeLane() || underStickyBlock(r)) continue;
        if (std::abs(point.y - static_cast<float>(top(r) + height(r))) <= 3.0f) return r;
    }
    return -1;
}

auto Arrangement::Timeline::compCutAt(juce::Point<float> point) const -> std::optional<CompCut>
{
    if (owner.tool != Arrangement::Tool::select || point.x < owner.viewport.getViewPositionX() + labelWidth) return std::nullopt;
    const int r = rowAt(point.y);
    if (r < 0 || !rows[static_cast<size_t>(r)].takeLane() || point.y < top(r) + automationLane::gutter) return std::nullopt;
    const auto& row = rows[static_cast<size_t>(r)];
    for (const auto& part : partsOn(row.laneOf))
    {
        if (owner.session.partTakeCount(part.identity) <= row.take) continue;
        const auto cuts = owner.session.compBoundaries(part.identity);
        const auto ranges = owner.session.takeRanges(part.identity, row.take);
        for (size_t i = 0; i < cuts.size(); ++i)
        {
            const double beat = cuts[i];
            const bool edge = std::any_of(ranges.begin(), ranges.end(), [beat](const auto& range)
                { return std::abs(range.first - beat) < 1.0e-6 || std::abs(range.second - beat) < 1.0e-6; });
            if (!edge || std::abs(point.x - xOfBeat(beat)) > 4.0f) continue;
            return CompCut { part.identity, owner.session.trackIdentity(row.laneOf), beat,
                             i > 0 ? cuts[i - 1] : part.start, i + 1 < cuts.size() ? cuts[i + 1] : part.start + part.length, row.take };
        }
    }
    return std::nullopt;
}

auto Arrangement::Timeline::shownTakeRanges(const juce::ValueTree& part, int take) const -> std::vector<std::pair<double, double>>
{
    auto ranges = owner.session.takeRanges(part, take);
    if (draggingCut && draggingCut->part == part)
        for (auto& [a, b] : ranges)
        {
            if (std::abs(a - draggingCut->beat) < 1.0e-6) a = cutPreview;
            if (std::abs(b - draggingCut->beat) < 1.0e-6) b = cutPreview;
        }
    return ranges;
}

int Arrangement::Timeline::laneEdgeAt(juce::Point<float> point) const
{
    if (point.y < bodyTop()) return -1;
    for (int r = 0; r < static_cast<int>(rows.size()); ++r)
    {
        if (!rows[static_cast<size_t>(r)].automationLane() || underStickyBlock(r)) continue;
        if (std::abs(point.y - static_cast<float>(top(r) + height(r))) <= 3.0f) return r;
    }
    return -1;
}

void Arrangement::Timeline::paintAutomationLanes(juce::Graphics& g, juce::Rectangle<int> area)
{
    for (int r = 0; r < (paintingTopBlock ? topEnd : static_cast<int>(rows.size())); ++r)
    {
        const auto& row = rows[static_cast<size_t>(r)];
        if (!row.automationLane()) continue;
        const juce::Rectangle<int> laneArea(labelWidth, top(r) + automationLane::gutter, std::max(0, getWidth() - labelWidth),
                                            std::max(0, height(r) - automationLane::gutter));
        if (!laneArea.intersects(area)) continue;
        const juce::Graphics::ScopedSaveState saved(g);
        g.reduceClipRegion(laneArea);
        const auto track = owner.session.trackIdentity(row.laneOf);
        const auto frame = frameFor(r);
        const auto runs = owner.session.automationWriteRuns(track, row.automation);
        if (owner.session.automationLaneRegion(track, row.automation))
        {
            paintRegionLane(g, r, laneArea);
            paintWriting(g, runs, frame);
            continue;
        }
        const auto points = automationEditor.pointsFor(owner.session, track, row.automation);
        if (points.empty() && automationEditor.shapeFor(track, row.automation)) continue;
        if (points.empty())
        {
            if (runs.empty())
                automationLane::paintEmpty(g, frame.band.toNearestInt().getX() < area.getX()
                    ? automationLane::Frame { frame.band.withX(static_cast<float>(area.getX())), frame.originX, frame.pixelsPerBeat } : frame,
                    "No automation yet: draw with the Draw or Paint tool");
            paintWriting(g, runs, frame);
            continue;
        }
        automationLane::Look look;
        const auto custom = owner.session.automationLaneColour(track, row.automation);
        look.colour = custom.isTransparent() ? owner.session.trackColour(track) : custom;
        look.steps = laneSteps(track, row.automation);
        look.read = owner.session.automationLaneRead(track, row.automation) && owner.session.automationRead();
        look.selected = automationEditor.selectionFor(track, row.automation);
        look.doomed = automationEditor.doomedFor(track, row.automation);
        if (owner.session.automationWriting(track, row.automation))
        {
            // D62, the board: while the lane writes, the old curve ahead of the playhead is a dashed guide.
            const auto split = juce::roundToInt(frame.x(playheadBeat));
            {
                const juce::Graphics::ScopedSaveState left(g);
                g.reduceClipRegion(laneArea.withRight(std::max(laneArea.getX(), split)));
                automationLane::paint(g, points, frame, look);
            }
            const juce::Graphics::ScopedSaveState right(g);
            g.reduceClipRegion(laneArea.withLeft(std::min(laneArea.getRight(), split)));
            automationLane::paintGuide(g, points, frame, look.steps);
        }
        else automationLane::paint(g, points, frame, look);
        paintWriting(g, runs, frame);
    }
    paintShapePreview(g);
}

void Arrangement::Timeline::paintWriting(juce::Graphics& g, const std::vector<std::vector<ProjectSession::AutomationPoint>>& runs, const automationLane::Frame& frame)
{
    g.setColour(palette::danger);
    for (const auto& run : runs)
    {
        if (run.empty()) continue;
        juce::Path stroke;
        stroke.startNewSubPath(frame.x(run.front().beat), frame.y(run.front().value));
        for (const auto& point : run) stroke.lineTo(frame.x(point.beat), frame.y(point.value));
        g.strokePath(stroke, juce::PathStrokeType(2.0f, juce::PathStrokeType::mitered, juce::PathStrokeType::butt));
    }
}

void Arrangement::Timeline::repaintWritingLanes()
{
    std::set<int> now;
    for (int r = 0; r < static_cast<int>(rows.size()); ++r)
    {
        const auto& row = rows[static_cast<size_t>(r)];
        if (row.automationLane() && !owner.session.automationWriteRuns(owner.session.trackIdentity(row.laneOf), row.automation).empty())
            now.insert(r);
    }
    for (const auto r : now) repaint(0, top(r), getWidth(), height(r));
    for (const auto r : writingRows)
        if (now.count(r) == 0 && r < static_cast<int>(rows.size())) repaint(0, top(r), getWidth(), height(r));
    writingRows = std::move(now);
}

void Arrangement::Timeline::paintShapePreview(juce::Graphics& g)
{
    if (const auto area = automationEditor.marquee()) style::paintRangeOverlay(g, *area, true);
    for (int r = 0; r < static_cast<int>(rows.size()); ++r)
    {
        const auto& row = rows[static_cast<size_t>(r)];
        if (!row.automationLane()) continue;
        const auto track = owner.session.trackIdentity(row.laneOf);
        const auto steps = laneSteps(track, row.automation);
        if (const auto preview = automationEditor.shapeFor(track, row.automation))
            automationLane::paintShape(g, preview->points, frameFor(r), steps, preview->readout);
        for (const auto& part : partsOn(row.laneOf))
            if (const auto preview = automationEditor.shapeFor(track, row.automation, part.identity))
            {
                automationLane::Editor::Context context;
                context.frame = frameFor(r);
                regionFrame(context, part);
                automationLane::paintShape(g, preview->points, context.frame, steps, preview->readout);
            }
    }
}

void Arrangement::Timeline::paintRegionLane(juce::Graphics& g, int r, juce::Rectangle<int> laneArea)
{
    const auto& row = rows[static_cast<size_t>(r)];
    const auto track = owner.session.trackIdentity(row.laneOf);
    const auto frame = frameFor(r);
    const auto colour = owner.session.trackColour(track);
    struct PreviewPart { PartInfo part; juce::ValueTree sourceTrack; };
    std::vector<PreviewPart> parts;
    const auto isMoving = [&](const PartInfo& p)
    {
        return dragging && (p.identity == moving.identity || (groupDrag && owner.session.isPartSelected(p.identity)));
    };
    for (auto part : partsNow())
    {
        const auto sourceTrack = owner.session.trackIdentity(part.track);
        if (isMoving(part))
        {
            part.start += previewStart - moving.start;
            part.track += previewTrack - moving.track;
        }
        if (part.track == row.laneOf) parts.push_back({ part, sourceTrack });
    }
    juce::RectangleList<int> outside(laneArea), guide(laneArea);
    std::vector<std::tuple<PartInfo, juce::ValueTree, juce::Rectangle<int>>> curved;
    bool anyPoints = false;
    for (const auto& [part, sourceTrack] : parts)
    {
        const auto left = juce::roundToInt(frame.x(part.start)), right = juce::roundToInt(frame.x(part.start + part.length));
        const auto band = laneArea.withLeft(std::max(laneArea.getX(), left)).withRight(std::min(laneArea.getRight(), right));
        if (right <= laneArea.getX() || left >= laneArea.getRight()) continue;
        outside.subtract(band);
        g.setColour(colour.withAlpha(0.10f));
        g.fillRect(band);
        if (!automationEditor.pointsFor(owner.session, sourceTrack, row.automation, part.identity).empty())
        {
            guide.subtract(band);
            curved.push_back({ part, sourceTrack, band });
            anyPoints = true;
        }
    }
    g.setColour(style::colours::automationOutside);
    g.fillRectList(outside);
    {
        const juce::Graphics::ScopedSaveState saved(g);
        g.reduceClipRegion(guide);
        automationLane::paintGuide(g, owner.session.automationPoints(track, row.automation), frame, laneSteps(track, row.automation));
    }
    auto look = laneLook(track, row.automation);
    for (const auto& [part, sourceTrack, band] : curved)
    {
        const juce::Graphics::ScopedSaveState saved(g);
        g.reduceClipRegion(band);
        automationLane::Editor::Context context;
        context.frame = frame;
        regionFrame(context, part);
        look.selected = automationEditor.selectionFor(sourceTrack, row.automation, part.identity);
        look.doomed = automationEditor.doomedFor(sourceTrack, row.automation, part.identity);
        automationLane::paint(g, automationEditor.pointsFor(owner.session, sourceTrack, row.automation, part.identity), context.frame, look);
    }
    if (!anyPoints && owner.session.automationPoints(track, row.automation).empty())
        automationLane::paintEmpty(g, frame.band.toNearestInt().getX() < laneArea.getX()
            ? automationLane::Frame { frame.band.withX(static_cast<float>(laneArea.getX())), frame.originX, frame.pixelsPerBeat } : frame,
            parts.empty() ? "Region automation lives in parts: add a part to this track"
                          : "No Region automation yet: draw in a part with the Draw or Paint tool");
}

void Arrangement::Timeline::updateAutomationControls()
{
    juce::StringArray shown, gaps;
    for (int r = 0; r < static_cast<int>(rows.size()); ++r)
    {
        const auto& row = rows[static_cast<size_t>(r)];
        if (!row.automationLane() && !row.addLane) continue;
        const auto track = owner.session.trackIdentity(row.laneOf);
        const int indent = row.depth * indentStep;
        const juce::Rectangle<int> bounds(owner.viewport.getViewPositionX() + indent, top(r), labelWidth - indent, height(r));
        if (row.addLane)
        {
            const auto id = track[tracktion::IDs::id].toString();
            gaps.add(id);
            auto& button = addLaneButtons[id];
            if (button == nullptr)
            {
                button = std::make_unique<AddLaneButton>();
                addAndMakeVisible(*button);
            }
            button->setTitle(owner.session.trackName(track) + ": add an automation lane");
            button->setTooltip("Add an automation lane (Automation: add parameter" + juce::String::fromUTF8("\xe2\x80\xa6")
                               + withShortcut({}, owner.commandShortcut ? owner.commandShortcut(command::automationAddParameter) : juce::String(), ", ", {}) + ")");
            button->onClick = [this, track, id] { if (auto* b = addLaneButtons[id].get()) owner.showAutomationPicker(track, b); };
            // Alone in the 28 px gap, aligned with the lane names' indent.
            button->setBounds(bounds.getX() + 20, bounds.getY() + 4, 64, 20);
            button->setVisible(!underStickyBlock(r));
            continue;
        }
        const auto id = laneID(track, row.automation);
        shown.add(id);
        auto& header = automationHeaders[id];
        if (header == nullptr)
        {
            header = std::make_unique<AutomationLaneHeader>();
            addAndMakeVisible(*header);
        }
        const auto key = row.automation;
        const auto target = owner.session.automationTarget(track, key);
        const auto name = !target ? key : target->group == "Channel" ? target->name
                                            : target->group + juce::String::fromUTF8(" \xe2\x80\xba ") + target->name;
        const bool hasCurve = owner.session.hasAutomation(track, key);
        const auto stripe = (trackRole::usesTrackColour(owner.session.role(track)) || owner.session.trackHasColour(track))
                            ? owner.session.trackColour(track) : juce::Colour();
        header->show(track, key, name, stripe, owner.session.automationLaneRead(track, key), hasCurve,
                     owner.session.automationLaneRegion(track, key),
                     owner.session.automationValueText(track, key, owner.session.automationCurrentValue(track, key)));
        showValue(*header);
        header->setShortcuts(owner.commandShortcut ? owner.commandShortcut(command::automationLaneRead) : juce::String(),
                             owner.commandShortcut ? owner.commandShortcut(command::automationHideLane) : juce::String(),
                             owner.commandShortcut ? owner.commandShortcut(command::automationLaneRegion) : juce::String());
        header->onMode = [this, track, key](bool region)
        {
            focusLane(track, key);
            automationEditor.clearSelection();
            owner.apply(owner.session.setAutomationLaneRegion(track, key, region));
            owner.refresh();
        };
        header->onFocus = [this, track, key] { focusLane(track, key); };
        header->onMenu = [this, track, key](juce::Point<int> screen) { owner.showAutomationLaneMenu(track, key, screen); };
        header->onPicker = [this, track, key, id]
        {
            focusLane(track, key);
            if (auto* h = automationHeaders[id].get()) owner.showAutomationPicker(track, h);
        };
        header->onRead = [this, track, key]
        {
            focusLane(track, key);
            owner.apply(owner.session.setAutomationLaneRead(track, key, !owner.session.automationLaneRead(track, key)));
        };
        header->onHide = [this, track, key]
        {
            owner.apply(owner.session.hideAutomationLane(track, key));
            owner.refresh();
        };
        header->setBounds(bounds.withTrimmedTop(automationLane::gutter));
        header->setVisible(!underStickyBlock(r));
    }
    for (auto it = automationHeaders.begin(); it != automationHeaders.end();)
        it = shown.contains(it->first) ? std::next(it) : automationHeaders.erase(it);
    for (auto it = addLaneButtons.begin(); it != addLaneButtons.end();)
        it = gaps.contains(it->first) ? std::next(it) : addLaneButtons.erase(it);
}

juce::String Arrangement::Timeline::takeCaption(const juce::ValueTree& track, int take) const
{
    const auto at = [this](double beat)
    {
        const auto text = owner.session.formatPosition(timecode::Format::bars, beat);
        return text.upToLastOccurrenceOf(".", false, false).upToLastOccurrenceOf(".", false, false);
    };
    juce::StringArray spans;
    for (const auto& part : owner.session.partsWithTake(track, take))
        for (const auto& [a, b] : owner.session.takeRanges(part, take))
            spans.add(at(a) + juce::String::fromUTF8("\xe2\x80\x93") + at(b));
    if (spans.isEmpty()) return owner.session.trackTakeCount(track) > take ? "Not in the comp" : juce::String();
    if (spans.size() > 3) { spans.removeRange(3, spans.size()); spans.add(juce::String::fromUTF8("\xe2\x80\xa6")); }
    return "Plays " + spans.joinIntoString(", ");
}

void Arrangement::Timeline::updateTakeControls()
{
    juce::StringArray shown;
    for (int r = 0; r < static_cast<int>(rows.size()); ++r)
    {
        const auto& row = rows[static_cast<size_t>(r)];
        if (!row.takeLane()) continue;
        const auto track = owner.session.trackIdentity(row.laneOf);
        const int take = row.take;
        const auto id = laneID(track, "take:" + juce::String(take));
        shown.add(id);
        auto& header = takeHeaders[id];
        if (header == nullptr)
        {
            header = std::make_unique<TakeLaneHeader>();
            addAndMakeVisible(*header);
            // The id fixes track and take, so the callbacks are set once: a refresh they cause (selecting the
            // track) must not replace the function that is running.
            header->onUse = [this, track, take]
            {
                focusTake(track, take);
                owner.apply(owner.session.useWholeTake(owner.session.partsWithTake(track, take), take));
                owner.refresh();
            };
            header->pendingUse.fire = header->onUse;
            // D76: Solo take and the take gain (one undo step per drag or wheel step, none while dragging).
            header->solo.onClick = [this, track, take]
            {
                focusTake(track, take);
                owner.apply(owner.session.setSoloTake(track, owner.session.soloTake(track) == take ? std::nullopt : std::optional<int>(take)));
                owner.refresh();
            };
            auto& gain = header->gain;
            gain.setRange(audioTakes::minimumGain, audioTakes::maximumGain, 0.1);
            style::makeValueSlider(gain, 0, true);
            gain.textFromValueFunction = [](double v)
            {
                const auto text = juce::String(std::abs(v) < 0.05 ? 0.0 : v, 1) + " dB";
                return v > 0.05 ? "+" + text : text.replace("-", juce::String::fromUTF8("\xe2\x88\x92"));
            };
            gain.valueFromTextFunction = [](const juce::String& text) { return text.replace(juce::String::fromUTF8("\xe2\x88\x92"), "-").getDoubleValue(); };
            gain.updateText();
            gain.onValueChange = [this, track, take, &gain]
            {
                if (gain.isMouseButtonDown()) return;
                focusTake(track, take);
                owner.apply(owner.session.setTakeGain(track, take, gain.getValue()));
                owner.refresh();
            };
            gain.onDragEnd = [this, track, take, &gain]
            {
                owner.apply(owner.session.setTakeGain(track, take, gain.getValue()));
                owner.refresh();
            };
            header->onRename = [this, track, take] { focusTake(track, take); beginTakeRename(track, take); };
            header->menu.onClick = [this, track, take, id]
            {
                focusTake(track, take);
                if (auto* h = takeHeaders[id].get()) owner.showTakeLaneMenu(h->menu.getScreenBounds().getBottomLeft());
            };
        }
        const auto shortcut = [this](int command) { return owner.commandShortcut ? owner.commandShortcut(command) : juce::String(); };
        const auto name = owner.session.takeLaneName(track, take);
        header->colour = owner.session.trackColour(track);
        header->name = name;
        {
            bool audio = false;
            int linked = 0;
            for (const auto& part : owner.session.partsWithTake(track, take))
                if (owner.session.isAudioTakePart(part)) { audio = true; linked = std::max(linked, owner.session.takeGroupSize(part)); }
            header->audio = audio;
            header->linked = linked;
            header->solo.setToggleState(owner.session.soloTake(track) == take, juce::dontSendNotification);
            header->solo.setTitle(owner.session.trackName(track) + ": solo " + name);
            header->solo.setTooltip(withShortcut("Solo take: play " + name + " over the whole part instead of the comp", shortcut(command::takeSolo)));
            header->gain.setTitle(owner.session.trackName(track) + ": " + name + " gain");
            header->gain.setTooltip(name + juce::String::fromUTF8(" gain, −30…+12 dB; double-click resets"));
            if (!header->gain.isMouseButtonDown()) header->gain.setValue(owner.session.takeGain(track, take), juce::dontSendNotification);
        }
        header->caption = takeCaption(track, take);
        header->focused = focusedTakeTrack == track && focusedTakeIndex == take;
        header->setTitle(owner.session.trackName(track) + ": " + name + ", use the whole take");
        header->setTooltip("Use whole take: " + name + (shortcut(command::takeUseWhole).isNotEmpty() ? " (" + shortcut(command::takeUseWhole) + ")" : juce::String())
                           + juce::String::fromUTF8(" \xc2\xb7 double-click the name to rename"));
        header->menu.setTitle(owner.session.trackName(track) + ": " + name + " menu");
        const int indent = (row.depth + 1) * indentStep;
        header->setBounds(owner.viewport.getViewPositionX() + indent, top(r) + automationLane::gutter,
                          labelWidth - indent, height(r) - automationLane::gutter);
        header->setVisible(!underStickyBlock(r));
        header->repaint();
    }
    for (auto it = takeHeaders.begin(); it != takeHeaders.end();)
        it = shown.contains(it->first) ? std::next(it) : takeHeaders.erase(it);
}

void Arrangement::Timeline::focusTake(const juce::ValueTree& track, int take)
{
    focusedTakeTrack = track;
    focusedTakeIndex = take;
    partKeyboardTarget = false;
    laneKeyboardTarget = false;
    for (int i = 0; i < owner.session.trackNames().size(); ++i)
        if (owner.session.trackIdentity(i) == track)
        {
            const auto& selected = owner.session.selectedTrackIdentities();
            if (std::find(selected.begin(), selected.end(), track) == selected.end() && owner.session.selectTrack(i) && owner.onChanged)
                owner.onChanged();
            break;
        }
    const auto focusedID = laneID(track, "take:" + juce::String(take));
    for (auto& [id, header] : takeHeaders) { header->focused = id == focusedID; header->repaint(); }
}

void Arrangement::Timeline::paintTakeLanes(juce::Graphics& g, juce::Rectangle<int> area)
{
    const auto x = [this](double beat) { return static_cast<float>(xOfBeatExact(beat)); };
    for (int r = 0; r < (paintingTopBlock ? topEnd : static_cast<int>(rows.size())); ++r)
    {
        const auto& row = rows[static_cast<size_t>(r)];
        if (!row.takeLane() || underStickyBlock(r)) continue;
        const auto track = owner.session.trackIdentity(row.laneOf);
        const auto colour = owner.session.trackColour(track);
        const float bandTop = static_cast<float>(top(r) + automationLane::gutter + 2);
        const float bandHeight = static_cast<float>(height(r) - automationLane::gutter - 4);
        for (const auto& part : partsOn(row.laneOf))
        {
            const int takes = owner.session.partTakeCount(part.identity);
            if (row.take >= std::max(1, takes)) continue;
            const juce::Rectangle<float> band(x(part.start), bandTop, static_cast<float>(part.length * scale), bandHeight);
            if (!band.intersects(area.toFloat())) continue;
            const juce::Graphics::ScopedSaveState saved(g);
            g.reduceClipRegion(band.toNearestInt());
            g.setColour(colour.withAlpha(0.08f));
            g.fillRect(band);
            g.setColour(colour.withAlpha(0.24f));
            if (takes == 0) g.fillRect(band);
            const auto shown = shownTakeRanges(part.identity, row.take);
            for (const auto& [a, b] : shown)
                g.fillRect(juce::Rectangle<float>(x(a), bandTop, static_cast<float>((b - a) * scale), bandHeight));
            if (owner.session.isAudioTakePart(part.identity))
            {
                // D76: the take's audio, at full strength where the comp plays it and at 35 % elsewhere; while it
                // slips, the audio follows the drag and its former place stays as a faint outline.
                const double slipBeats = takeSlip && takeSlip->part == part.identity && takeSlip->take == row.take ? takeSlip->beats : 0.0;
                const auto wave = juce::Rectangle<float>(band.getX(), bandTop + 2, band.getWidth(), std::max(2.0f, bandHeight - 4));
                const auto ink = colour.brighter(0.35f);
                for (const auto& piece : owner.session.takeAudio(part.identity, row.take))
                {
                    const auto draw = [&](double shift, juce::Colour c)
                    {
                        const auto dx = static_cast<float>(shift * scale);
                        forEachTempoSpan(piece.start, piece.end, [&](float x0, float x1, double s0, double s1)
                        {
                            paintWaveform(g, wave.withLeft(x0 + dx).withRight(x1 + dx), piece.file, piece.fileOffset + s0, piece.fileOffset + s1, c, false,
                                          static_cast<float>(audioAnalysis::dbToGain(piece.gainDb)));
                        });
                    };
                    if (std::abs(slipBeats) > 1.0e-9) draw(0, ink.withAlpha(0.15f));
                    {
                        const juce::Graphics::ScopedSaveState dim(g);
                        draw(slipBeats, ink.withAlpha(0.35f));
                    }
                    for (const auto& [a, b] : shown)
                    {
                        const juce::Graphics::ScopedSaveState bright(g);
                        g.reduceClipRegion(juce::Rectangle<float>(x(a), bandTop, static_cast<float>((b - a) * scale), bandHeight).toNearestInt());
                        draw(slipBeats, ink);
                    }
                }
                if (const double db = owner.session.takeGain(track, row.take); std::abs(db) > 1.0e-9 && band.getWidth() > 80)
                {
                    const auto text = (db > 0 ? juce::String("+") : juce::String::fromUTF8("\xe2\x88\x92")) + juce::String(std::abs(db), 1) + " dB";
                    g.setFont(float(style::metrics::small));
                    const float w = juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), text) + 10;
                    const auto chip = juce::Rectangle<float>(std::min(band.getRight(), static_cast<float>(getWidth())) - w - 6, bandTop + 1, w, 14);
                    g.setColour(palette::field);
                    g.fillRoundedRectangle(chip, 2);
                    g.setColour(palette::text);
                    g.drawText(text, chip, juce::Justification::centred, false);
                }
                if (takeSlip && takeSlip->part == part.identity && takeSlip->take == row.take)
                {
                    const auto sign = takeSlip->beats > 1.0e-9 ? juce::String("+") : takeSlip->beats < -1.0e-9 ? juce::String::fromUTF8("\xe2\x88\x92") : juce::String();
                    const double ms = (owner.session.secondsAtBeat(takeSlip->downBeat + std::abs(takeSlip->beats)) - owner.session.secondsAtBeat(takeSlip->downBeat)) * 1000.0;
                    g.setFont(style::font(style::metrics::small));
                    paintFadeChip(g, std::max(band.getX(), x(takeSlip->downBeat + takeSlip->beats)) + 4, bandTop + 1,
                                  "Slip " + sign + barsLength(part.start, std::abs(takeSlip->beats)) + juce::String::fromUTF8(" \xc2\xb7 ") + sign
                                  + juce::String(juce::roundToInt(ms)) + " ms" + (takeSlip->snapped ? juce::String::fromUTF8(" \xc2\xb7 grid") : juce::String()));
                }
                continue;
            }
            auto notes = owner.session.takeNotes(part.identity, row.take);
            if (draggingCut && draggingCut->part == part.identity)
                for (auto& n : notes)
                    n.playing = std::any_of(shown.begin(), shown.end(), [&n](const auto& range) { return n.start >= range.first - 1.0e-9 && n.start < range.second - 1.0e-9; });
            int low = 127, high = 0;
            for (const auto& n : notes) { low = std::min(low, n.pitch); high = std::max(high, n.pitch); }
            const float spread = static_cast<float>(std::max(1, high - low));
            for (const auto& n : notes)
            {
                g.setColour(colour.withAlpha(n.playing ? 1.0f : 0.35f));
                g.fillRect(juce::Rectangle<float>(x(n.start), bandTop + 3.0f + (high - n.pitch) / spread * (bandHeight - 9.0f),
                                                  std::max(2.0f, static_cast<float>(n.length * scale) - 1.0f), 3.0f));
            }
        }
        if (const auto& cut = draggingCut ? draggingCut : hoverCut;
            cut && owner.session.trackIdentity(row.laneOf) == cut->track && owner.session.partTakeCount(cut->part) > row.take)
        {
            const double beat = draggingCut ? cutPreview : cut->beat;
            const auto ranges = shownTakeRanges(cut->part, row.take);
            if (std::any_of(ranges.begin(), ranges.end(), [beat](const auto& range)
                    { return std::abs(range.first - beat) < 1.0e-6 || std::abs(range.second - beat) < 1.0e-6; }))
            {
                g.setColour(palette::accent);
                g.fillRect(juce::Rectangle<float>(x(beat) - 1.0f, bandTop, 2.0f, bandHeight));
                if (draggingCut && row.take == draggingCut->take)
                {
                    const auto text = "Cut " + owner.session.formatPosition(timecode::Format::bars, beat);
                    g.setFont(float(style::metrics::small));
                    const auto chip = juce::Rectangle<float>(x(beat) + 4, bandTop + 1, juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), text) + 12, 16);
                    g.setColour(palette::field);
                    g.fillRoundedRectangle(chip, 2);
                    g.setColour(palette::accent);
                    g.drawText(text, chip, juce::Justification::centred, false);
                }
            }
        }
        if (r == compRow)
        {
            const double a = std::min(compAnchor, compEnd), b = std::max(compAnchor, compEnd);
            const juce::Rectangle<float> range(x(a), static_cast<float>(top(r) + automationLane::gutter),
                                               static_cast<float>((b - a) * scale), static_cast<float>(height(r) - automationLane::gutter));
            style::paintRangeOverlay(g, range, true);
            const auto text = owner.session.takeLaneName(owner.session.trackIdentity(row.laneOf), row.take) + juce::String::fromUTF8(" \xc2\xb7 ")
                + owner.session.formatPosition(timecode::Format::bars, a) + juce::String::fromUTF8(" \xe2\x86\x92 ")
                + owner.session.formatPosition(timecode::Format::bars, b);
            g.setFont(float(style::metrics::small));
            const auto chip = juce::Rectangle<float>(range.getX() + 4, range.getY() + 3, juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), text) + 12, 16);
            g.setColour(palette::field);
            g.fillRoundedRectangle(chip, 2);
            g.setColour(palette::accent);
            g.drawText(text, chip, juce::Justification::centred, false);
        }
    }
}

void Arrangement::Timeline::paintCompMarks(juce::Graphics& g, const juce::ValueTree& identity, double partStart, juce::Rectangle<float> rect, juce::Colour ink)
{
    const int takes = owner.session.partTakeCount(identity);
    if (takes < 2) return;
    std::vector<std::pair<double, int>> sections;
    for (int take = 0; take < takes; ++take)
        for (const auto& [a, b] : shownTakeRanges(identity, take)) sections.emplace_back(a, take);
    std::sort(sections.begin(), sections.end());
    g.setFont(float(style::metrics::small));
    const float dashes[] { 3.0f, 3.0f };
    for (const auto& [beat, take] : sections)
    {
        juce::ignoreUnused(partStart);
        const float sx = static_cast<float>(std::clamp(xOfBeatExact(beat), -farEdge, getWidth() + farEdge));
        g.setColour(ink.withAlpha(0.55f));
        if (sx > rect.getX() + 1.0f) g.drawDashedLine({ sx, rect.getY() + 16.0f, sx, rect.getBottom() - 2.0f }, dashes, 2, 1.0f);
        g.setColour(ink.withAlpha(0.9f));
        // Captions only where they clear the note marks: a compact part keeps its dashed edges alone.
        if (rect.getHeight() >= 48)
            g.drawText(owner.session.takeLaneName(identity.getParent(), take),
                       juce::Rectangle<float>(sx + 5, rect.getBottom() - 14, 90, 12).toNearestInt(), juce::Justification::centredLeft, true);
    }
}

void Arrangement::Timeline::focusLane(const juce::ValueTree& track, const juce::String& key)
{
    focusedLaneTrack = track;
    focusedLaneKey = key;
    partKeyboardTarget = false;
    laneKeyboardTarget = true;
    for (int i = 0; i < owner.session.trackNames().size(); ++i)
        if (owner.session.trackIdentity(i) == track)
        {
            const auto& selected = owner.session.selectedTrackIdentities();
            if (std::find(selected.begin(), selected.end(), track) == selected.end() && owner.session.selectTrack(i) && owner.onChanged)
                owner.onChanged();
            break;
        }
}

void Arrangement::Timeline::rebuildRows()
{
    rows.clear();
    shortenedNames.clear();
    // D61: a channel's open automation lanes, then the "+ Lane" gap, while its lanes are shown.
    const auto emitAutomation = [this](int channel, int depth, bool pinned)
    {
        const auto identity = owner.session.trackIdentity(channel);
        if (!owner.session.automationLanesShown(identity)) return;
        const auto lanes = owner.session.automationLanes(identity);
        if (lanes.empty()) return;
        for (const auto& open : lanes)
        {
            Row lane;
            lane.laneOf = channel;
            lane.depth = depth;
            lane.pinned = pinned;
            lane.automation = open.key;
            lane.automationHeight = identity == resizingLaneTrack && open.key == resizingLaneKey ? resizePreview : open.height;
            rows.push_back(lane);
        }
        Row add;
        add.laneOf = channel;
        add.depth = depth;
        add.pinned = pinned;
        add.addLane = true;
        rows.push_back(add);
    };
    const int count = owner.session.trackNames().size();
    const auto folders = owner.session.folders();
    const auto folderByID = [&folders](const juce::String& id)
    {
        for (const auto& candidate : folders) if (candidate.id == id) return candidate;
        return ProjectSession::FolderInfo();
    };
    const auto depthOf = [&](juce::String id)
    {
        int depth = 0;
        for (auto parent = folderByID(id).parent; parent.isNotEmpty(); parent = folderByID(parent).parent) ++depth;
        return depth;
    };
    const auto hiddenByAncestor = [&](const juce::String& id)
    {
        for (auto parent = folderByID(id).parent; parent.isNotEmpty(); parent = folderByID(parent).parent)
            if (owner.session.folderCollapsed(parent)) return true;
        return false;
    };
    const auto busRowOf = [&](const juce::String& id)
    {
        const auto definition = folderByID(id);
        if (!definition.hasBus()) return -1;
        for (int i = 0; i < count; ++i)
            if (owner.session.trackIdentity(i) == definition.bus) return i;
        return -1;
    };
    // D101: a search keeps the matching channels (a D54-hidden match included) and every folder that
    // encloses one, shown open; the bottom block is never filtered.
    const bool filtering = filter.isNotEmpty();
    juce::StringArray nonEmptyFolders;
    for (int i = 0; i < count; ++i)
    {
        const auto id = owner.session.trackIdentity(i);
        if (trackRole::isPinned(owner.session.role(id))) continue;
        for (auto f = owner.session.trackFolder(id); f.isNotEmpty() && !nonEmptyFolders.contains(f); f = folderByID(f).parent)
            nonEmptyFolders.add(f);
    }
    std::map<juce::String, int> outputsOf; // D150: output channels by instrument track ID
    for (int i = 0; i < count; ++i)
        if (const auto id = owner.session.trackIdentity(i); owner.session.role(id) == ProjectSession::TrackRole::output)
            ++outputsOf[id[outputChannel::instrumentID].toString()];
    outputArrows = !outputsOf.empty();
    juce::StringArray emitted;
    std::function<void(const juce::String&)> emitFolder = [&](const juce::String& id)
    {
        if (id.isEmpty() || emitted.contains(id) || !folderByID(id).id.isNotEmpty()) return;
        const auto definition = folderByID(id);
        if (definition.parent.isNotEmpty()) emitFolder(definition.parent);
        emitted.add(id);
        if (!filtering && hiddenByAncestor(id)) return;
        Row row;
        row.isFolder = true;
        row.folderID = id;
        row.track = busRowOf(id);
        row.depth = depthOf(id);
        rows.push_back(row);
    };
    for (int i = 0; i < count; ++i)
    {
        // A bus folder is drawn by its folder row, so its channel is not a separate row.
        bool folderBus = false;
        for (const auto& definition : folders)
            if (definition.hasBus() && owner.session.trackIdentity(i) == definition.bus) folderBus = true;
        if (folderBus) continue;
        // A pinned channel (bus, FX, master) is drawn in the fixed bottom block instead of
        // scrolling with the music; a folder's bus channel keeps its folder row position.
        if (trackRole::isPinned(owner.session.role(owner.session.trackIdentity(i)))) continue;
        const auto identity = owner.session.trackIdentity(i);
        // D54: a hidden channel keeps playing but has no row (unless a search matches it).
        if (filtering ? !trackFilter::matches(owner.session.trackName(identity), filter) : owner.session.trackHidden(identity)) continue;
        if (!filtering)
        {
            const auto trackID = identity[tracktion::IDs::id].toString();
            for (const auto& definition : folders)
                if (!nonEmptyFolders.contains(definition.id) && definition.beforeTrack == trackID)
                    emitFolder(definition.id);
        }
        const auto folderID = owner.session.trackFolder(identity);
        if (folderID.isNotEmpty())
        {
            emitFolder(folderID);
            if (!filtering && (owner.session.folderCollapsed(folderID) || hiddenByAncestor(folderID))) continue;
        }
        // D150: an output channel is a row under its instrument, one step in, while the instrument's arrow is open.
        const bool output = owner.session.role(identity) == ProjectSession::TrackRole::output;
        if (output && !filtering && owner.session.outputsCollapsed(owner.session.outputInstrument(identity), false)) continue;
        Row row;
        row.track = i;
        row.depth = (folderID.isEmpty() ? 0 : depthOf(folderID) + 1) + (output ? 1 : 0);
        if (const auto found = outputsOf.find(identity[tracktion::IDs::id].toString()); found != outputsOf.end()) row.outputs = found->second;
        rows.push_back(row);
        // D66: the open take lanes, one per take index, right under the track.
        if (owner.session.takeLanesShown(identity))
            for (int take = 0; take < owner.session.trackTakeCount(identity); ++take)
            {
                Row lane;
                lane.laneOf = i;
                lane.depth = row.depth;
                lane.take = take;
                rows.push_back(lane);
            }
        if (hasMacroLane(identity))
        {
            Row lane;
            lane.laneOf = i;
            lane.depth = row.depth;
            rows.push_back(lane);
        }
        emitAutomation(i, row.depth, false);
    }
    // Folders without member channels still need a header row (not under a search).
    if (!filtering) for (const auto& definition : folders) emitFolder(definition.id);
    // D50: a row is pinned when its root folder, or its own root channel, is pinned to the top.
    const auto pinnedRow = [&](const Row& row)
    {
        auto folderID = row.isFolder ? row.folderID
            : owner.session.trackFolder(owner.session.trackIdentity(row.owner()));
        if (folderID.isEmpty()) return owner.session.pinnedTop(owner.session.trackIdentity(row.owner()));
        while (folderByID(folderID).parent.isNotEmpty()) folderID = folderByID(folderID).parent;
        return owner.session.folderPinnedTop(folderID);
    };
    topEnd = static_cast<int>(std::stable_partition(rows.begin(), rows.end(), pinnedRow) - rows.begin());
    pinnedStart = static_cast<int>(rows.size());
    // D29: pinned channels close the list in role order (bus, FX, master). A bus channel that
    // stands for a folder is drawn by its folder row and keeps its place among the music.
    std::vector<std::pair<int, int>> pinned; // rank, track index
    for (int i = 0; i < count; ++i)
    {
        const auto identity = owner.session.trackIdentity(i);
        const auto role = owner.session.role(identity);
        if (!trackRole::isPinned(role) || owner.session.trackHidden(identity)) continue;
        bool folderBus = false;
        for (const auto& definition : folders)
            if (definition.hasBus() && identity == definition.bus) folderBus = true;
        if (folderBus) continue;
        pinned.emplace_back(trackRole::pinnedRank(role), i);
    }
    std::stable_sort(pinned.begin(), pinned.end(),
        [](const auto& a, const auto& b) { return a.first < b.first; });
    for (const auto& entry : pinned)
    {
        Row row;
        row.track = entry.second;
        row.pinned = true;
        rows.push_back(row);
        if (hasMacroLane(owner.session.trackIdentity(entry.second)))
        {
            Row lane;
            lane.laneOf = entry.second;
            lane.pinned = true;
            rows.push_back(lane);
        }
        emitAutomation(entry.second, 0, true);
    }

    rowTops.assign(1, headerHeight());
    for (const auto& row : rows)
    {
        int value = row.isFolder ? (row.folderID == resizingFolder ? resizePreview : owner.session.folderHeight(row.folderID))
                  : row.automationLane() ? row.automationHeight + automationLane::gutter
                  : row.addLane ? automationLane::addRowHeight
                  : row.takeLane() ? takeLaneHeightOf(row) + automationLane::gutter
                  : row.laneOf >= 0 ? laneHeightFor(row.laneOf, row.depth) : 26;
        if (row.track >= 0)
        {
            const auto identity = owner.session.trackIdentity(row.track);
            value = identity == resizingTrack ? resizePreview : owner.session.trackHeight(identity);
            if (row.isFolder) value = std::max(value, 26);
        }
        rowTops.push_back(rowTops.back() + value);
    }
}

int Arrangement::Timeline::rowAt(float y) const
{
    if (y < bodyTop()) return -1;
    if (y < topBlockBottom())
    {
        for (int r = 0; r < topEnd; ++r)
            if (y < top(r) + height(r)) return r;
        return -1;
    }
    if (pinnedStart < static_cast<int>(rows.size()) && y >= pinnedTop())
    {
        for (int r = pinnedStart; r < static_cast<int>(rows.size()); ++r)
            if (y >= top(r) && y < top(r + 1)) return r;
        return -1;
    }
    if (y >= normalContentBottom()) return -1;
    return static_cast<int>(std::upper_bound(rowTops.begin(), rowTops.end(), y) - rowTops.begin()) - 1;
}

int Arrangement::Timeline::edgeAt(juce::Point<float> point) const
{
    if (point.y < bodyTop()) return -1;
    for (int r = 0; r < static_cast<int>(rows.size()); ++r)
    {
        const auto& row = rows[static_cast<size_t>(r)];
        // Pinned rows keep their fixed block: no resize handle above or below them.
        if ((row.track < 0 && !row.isFolder) || row.pinned) continue;
        // The last musical row ends where the scrolling content ends, not where the pinned
        // block happens to float: its seam stays grabbable unless the footer covers it.
        const bool lastScrollingRow = r + 1 == pinnedStart;
        const auto boundary = lastScrollingRow ? normalContentBottom() : top(r) + height(r);
        // A seam scrolled under the sticky top block belongs to the block, not to the row.
        if (r >= topEnd && boundary < topBlockBottom() + 3) continue;
        if (lastScrollingRow && pinnedStart < static_cast<int>(rows.size()) && pinnedTop() < boundary - 3)
            continue;
        if (std::abs(point.y - boundary) <= 3) return r;
    }
    return -1;
}
}
