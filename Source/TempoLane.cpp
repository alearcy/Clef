#include "TempoLane.h"
#include "Commands.h"

namespace composer
{
namespace
{
constexpr int pointRadius = 4;
constexpr int insertHereAction = 1;
juce::String bpmText(double bpm) { return juce::String(bpm, 2) + " BPM"; }
}

TempoLane::Editor::Editor(TempoLane& l) : lane(l)
{
    setTitle("Tempo point BPM");
    setDescription("Type a tempo between 20 and 300 BPM. Enter commits; Escape cancels.");
    setFont(juce::Font(juce::FontOptions(12.0f)));
    setMultiLine(false);
    setSelectAllWhenFocused(true);
    setInputRestrictions(7, "0123456789.");
    setIndents(3, 1);
    setBorder(juce::BorderSize<int>(1));
    setColour(backgroundColourId, palette::field);
    setColour(textColourId, palette::text);
    setColour(focusedOutlineColourId, palette::accent);
    setColour(highlightColourId, palette::content);
    setColour(highlightedTextColourId, juce::Colours::white);
}
void TempoLane::Editor::focusLost(FocusChangeType cause)
{
    juce::TextEditor::focusLost(cause);
    if (isVisible()) lane.finishEdit(false);
}
bool TempoLane::Editor::keyPressed(const juce::KeyPress& key)
{
    if (key.getKeyCode() == juce::KeyPress::escapeKey) { lane.finishEdit(false); return true; }
    if (key.getKeyCode() == juce::KeyPress::returnKey) { lane.finishEdit(true); return true; }
    return juce::TextEditor::keyPressed(key);
}

TempoLane::TempoLane(ProjectSession& s, double pixelsPerBeat, int ruler)
    : session(s), scale(pixelsPerBeat), rulerBase(ruler)
{
    setTitle("Tempo track");
    setDescription("Select tool: click a point to select it, Shift adds; drag to move the selection on the grid, Alt bypasses "
                   "the grid, Shift adjusts BPM finely; drag on empty space to select with a marquee; click empty space to "
                   "add a point. Draw and Paint tools draw one point per grid step, Alt draws finer; Shift-drag draws a "
                   "straight line. Erase removes the points it crosses. Double-click a point to type its BPM. Escape "
                   "cancels a gesture. The chevron collapses the row; drag its lower edge to resize.");
    setWantsKeyboardFocus(true);
    addChildComponent(editor);
}

int TempoLane::laneHeight() const
{
    return session.tempoTrackCollapsed() ? collapsedHeight : session.tempoTrackHeight();
}
void TempoLane::setScale(double pixelsPerBeat)
{
    if (scale == pixelsPerBeat) return;
    scale = pixelsPerBeat;
    if (editor.isVisible()) finishEdit(false);
    repaint();
}
void TempoLane::setView(int width, int x, double offset)
{
    if (labelWidth == width && viewX == x && axisOffset == offset) return;
    labelWidth = width;
    viewX = x;
    axisOffset = offset;
    if (editor.isVisible()) finishEdit(false);
    repaint();
}
void TempoLane::setPlayhead(double beat)
{
    // A Conductor pass rewrites the map while playing: repaint the curve as it changes.
    if (const auto map = session.tempoPoints(); map != painted) repaint();
    if (beat == playheadBeat) return;
    const auto invalidate = [this](double position)
    {
        repaint(juce::Rectangle<float>(xOf(position) - 5, 0, 10, static_cast<float>(getHeight())).getSmallestIntegerContainer());
    };
    invalidate(playheadBeat);
    playheadBeat = beat;
    invalidate(playheadBeat);
    // The header reads the BPM at the playhead.
    repaint(viewX, rulerHeight(), labelWidth, laneHeight());
}
void TempoLane::setTool(Tool value)
{
    cancelGesture();
    tool = value;
}
void TempoLane::refresh()
{
    cancelGesture();
    const auto map = session.tempoPoints();
    std::erase_if(selection, [&map](double beat)
    { return std::none_of(map.begin(), map.end(), [beat](const Point& p) { return std::abs(p.beat - beat) < 1.0e-9; }); });
    repaint();
}

std::vector<TempoLane::Point> TempoLane::shown() const { return preview ? *preview : session.tempoPoints(); }
tempo::Range TempoLane::range() const { return frozen ? *frozen : tempo::scale(session.tempoPoints()); }
juce::Rectangle<float> TempoLane::curveArea() const
{
    const auto top = static_cast<float>(rulerHeight());
    if (session.tempoTrackCollapsed()) return { 0, top + 3, static_cast<float>(getWidth()), collapsedHeight - 6.0f };
    return { 0, top + 6, static_cast<float>(getWidth()), std::max(1.0f, laneHeight() - 12.0f) };
}
float TempoLane::yOf(double bpm) const
{
    const auto r = range();
    const auto area = curveArea();
    return area.getY() + static_cast<float>((r.high - bpm) / std::max(1.0e-6, r.high - r.low)) * area.getHeight();
}
double TempoLane::bpmOf(float y) const
{
    const auto r = range();
    const auto area = curveArea();
    return tempo::clampBpm(r.high - (y - area.getY()) / area.getHeight() * (r.high - r.low));
}
double TempoLane::snap(double beat, bool bypass) const
{
    return std::max(0.0, bypass ? beat : session.snapToGrid(beat, scale));
}
double TempoLane::strokeStep(double beat, bool fine) const
{
    // One point per grid step; Free grid draws per sixteenth, Alt four times finer.
    auto step = session.gridStep(beat, scale);
    if (step <= 0) step = 0.25;
    return fine ? step / 4 : step;
}
int TempoLane::pointAt(juce::Point<float> p) const
{
    if (session.tempoTrackCollapsed()) return -1;
    const auto map = shown();
    int best = -1;
    float bestDistance = pointRadius + 3.0f;
    for (size_t i = 0; i < map.size(); ++i)
    {
        const auto d = p.getDistanceFrom({ xOf(map[i].beat), yOf(map[i].bpm) });
        if (d <= bestDistance) { best = static_cast<int>(i); bestDistance = d; }
    }
    return best;
}

void TempoLane::commit(const std::vector<Point>& map, const juce::String& undoName)
{
    const auto result = session.setTempoPoints(map, undoName);
    if (result.failed()) { if (onError) onError(result.getErrorMessage()); repaint(); return; }
    if (onChanged) onChanged();
    repaint();
}
void TempoLane::cancelGesture()
{
    if (gesture == Gesture::resize) { session.setTempoTrackHeight(resizeOriginal); if (onLayout) onLayout(); }
    gesture = Gesture::none;
    preview.reset();
    frozen.reset();
    stroke.clear();
    erased.clear();
    label.clear();
    repaint();
}

void TempoLane::paintCurve(juce::Graphics& g, const std::vector<Point>& map, juce::Rectangle<float> area,
                           tempo::Range r, bool points)
{
    if (map.empty()) return;
    const auto y = [&](double bpm)
    { return area.getY() + static_cast<float>((r.high - bpm) / std::max(1.0e-6, r.high - r.low)) * area.getHeight(); };
    const auto right = static_cast<float>(getWidth());
    juce::Path line;
    line.startNewSubPath(xOf(0), y(map.front().bpm));
    for (size_t i = 0; i + 1 < map.size(); ++i)
    {
        const auto x1 = xOf(map[i + 1].beat);
        if (map[i].curve == 0) line.lineTo(x1, y(map[i + 1].bpm));
        else { line.lineTo(x1, y(map[i].bpm)); line.lineTo(x1, y(map[i + 1].bpm)); }
    }
    line.lineTo(right, y(map.back().bpm));
    auto fill = line;
    fill.lineTo(right, area.getBottom());
    fill.lineTo(xOf(0), area.getBottom());
    fill.closeSubPath();
    g.setColour(palette::content.withAlpha(0.18f));
    g.fillPath(fill);
    g.setColour(palette::content);
    g.strokePath(line, juce::PathStrokeType(1.5f));
    if (!points) return;
    for (const auto& p : map)
    {
        const bool selected = tempo::isSelected(gesture == Gesture::move ? grabbed : selection, p.beat)
            || (gesture == Gesture::marquee && juce::Rectangle<float>(down, last).contains(xOf(p.beat), y(p.bpm)));
        const bool doomed = tempo::isSelected(erased, p.beat);
        const auto box = juce::Rectangle<float>(pointRadius * 2.0f, pointRadius * 2.0f).withCentre({ xOf(p.beat), y(p.bpm) });
        g.setColour(doomed ? palette::danger : selected ? palette::accent : palette::content);
        g.fillRect(box);
        g.setColour(palette::canvas);
        g.drawRect(box, 1.0f);
    }
}

void TempoLane::paint(juce::Graphics& g)
{
    if (paintRuler) paintRuler(g);
    const int top = rulerHeight(), height = laneHeight();
    const int laneX = viewX + labelWidth;
    g.setColour(palette::globalLane);
    g.fillRect(laneX, top, std::max(0, getWidth() - laneX), height);
    g.setColour(palette::grid);
    for (const auto& bar : meter::thinned(session.barsInRange(beatOf(static_cast<float>(laneX)) - 1.0, beatOf(static_cast<float>(getWidth())) + 1.0), scale, 28))
        g.drawVerticalLine(juce::roundToInt(xOf(bar.start)), static_cast<float>(top), static_cast<float>(top + height));
    painted = session.tempoPoints();
    const auto map = shown();
    {
        const juce::Graphics::ScopedSaveState saved(g);
        g.reduceClipRegion(laneX, top, std::max(0, getWidth() - laneX), height);
        paintCurve(g, map, curveArea(), range(), !session.tempoTrackCollapsed());
        if (gesture == Gesture::marquee)
        {
            g.setColour(palette::accent.withAlpha(0.15f));
            g.fillRect(juce::Rectangle<float>(down, last));
            g.setColour(palette::accent);
            g.drawRect(juce::Rectangle<float>(down, last), 1.0f);
        }
        if (label.isNotEmpty())
        {
            g.setFont(11.0f);
            const auto box = juce::Rectangle<float>(last.x + 10, std::max(static_cast<float>(top), last.y - 18), 74, 14);
            g.setColour(palette::surface);
            g.fillRoundedRectangle(box, 2);
            g.setColour(palette::text);
            g.drawText(label, box, juce::Justification::centred);
        }
        // The tempo of the hovered point and of the selected ones (up to six), in a badge beside each, so a point
        // is never just a dot. While a drag shows its own label, only that one is on screen.
        if (!session.tempoTrackCollapsed() && label.isEmpty())
        {
            std::vector<double> badges;
            if (selection.size() <= 6) badges = selection;
            if (hoveredBeat) badges.push_back(*hoveredBeat);
            std::vector<double> done;
            g.setFont(11.0f);
            for (const auto beat : badges)
            {
                if (std::any_of(done.begin(), done.end(), [beat](double d) { return std::abs(d - beat) < 1.0e-9; })) continue;
                done.push_back(beat);
                const auto found = std::find_if(map.begin(), map.end(), [beat](const Point& p) { return std::abs(p.beat - beat) < 1.0e-9; });
                if (found == map.end()) continue;
                const auto text = bpmText(found->bpm);
                const auto width = static_cast<float>(juce::GlyphArrangement::getStringWidth(style::font(11.0f), text)) + 10.0f;
                const auto px = xOf(found->beat), py = yOf(found->bpm);
                const auto x = px + 10.0f + width > static_cast<float>(getWidth()) ? px - 10.0f - width : px + 10.0f;
                const auto box = juce::Rectangle<float>(x, std::clamp(py - 8.0f, static_cast<float>(top), static_cast<float>(top + height) - 14.0f), width, 14.0f);
                g.setColour(palette::surface);
                g.fillRoundedRectangle(box, 2);
                g.setColour(palette::text);
                g.drawText(text, box, juce::Justification::centred);
            }
        }
    }
    // Header in the track column, painted last so the curve never shows through it.
    style::paintGlobalHeader(g, { viewX, top, labelWidth, height }, style::Icon::metronome, "Tempo");
    juce::Path chevron;
    const float cx = static_cast<float>(viewX + 10), cy = top + std::min(height, 20) * 0.5f;
    if (session.tempoTrackCollapsed()) chevron.addTriangle(cx - 3, cy - 4, cx + 4, cy, cx - 3, cy + 4);
    else chevron.addTriangle(cx - 4, cy - 3, cx + 4, cy - 3, cx, cy + 4);
    g.setColour(hasKeyboardFocus(true) ? palette::accent : palette::text);
    g.fillPath(chevron);
    g.setColour(palette::secondary);
    g.setFont(11.0f);
    g.drawText(bpmText(conductor::bpmAt(map, playheadBeat)), viewX + 80, top, std::max(0, labelWidth - 90),
               std::min(height, 20), juce::Justification::centredRight);
    if (!session.tempoTrackCollapsed())
    {
        const auto r = range();
        g.setFont(10.0f);
        g.drawText(juce::String(r.high, 0), viewX + 20, top + 20, labelWidth - 30, 12, juce::Justification::centredRight);
        g.drawText(juce::String(r.low, 0), viewX + 20, top + height - 14, labelWidth - 30, 12, juce::Justification::centredRight);
    }
    g.setColour(palette::divider);
    g.drawHorizontalLine(top + height - 1, static_cast<float>(viewX), static_cast<float>(getWidth()));
    g.drawVerticalLine(viewX + labelWidth - 1, static_cast<float>(top), static_cast<float>(top + height));
}

bool TempoLane::hitTest(int, int y) { return y >= rulerHeight(); }

void TempoLane::mouseExit(const juce::MouseEvent&)
{
    if (hoveredBeat) { hoveredBeat.reset(); repaint(); }
}

void TempoLane::mouseMove(const juce::MouseEvent& e)
{
    std::optional<double> over;
    if (!inHeader(e.position))
        if (const int hit = pointAt(e.position); hit >= 0) over = shown()[static_cast<size_t>(hit)].beat;
    if (over != hoveredBeat) { hoveredBeat = over; repaint(); }
    const bool edge = !session.tempoTrackCollapsed() && e.position.y >= getHeight() - 4;
    setMouseCursor(edge ? juce::MouseCursor(juce::MouseCursor::UpDownResizeCursor)
                   : inHeader(e.position) ? juce::MouseCursor(juce::MouseCursor::NormalCursor)
                   : pointAt(e.position) >= 0 && tool == Tool::select ? juce::MouseCursor(juce::MouseCursor::DraggingHandCursor)
                   : toolCursor);
}

void TempoLane::mouseDown(const juce::MouseEvent& e)
{
    if (editor.isVisible()) finishEdit(false);
    if (isShowing()) grabKeyboardFocus();
    cancelGesture();
    down = last = e.position;
    // The lower edge resizes the row from the header too, like a track row.
    if (!session.tempoTrackCollapsed() && e.position.y >= getHeight() - 4 && e.mods.isLeftButtonDown() && !e.mods.isPopupMenu())
    {
        gesture = Gesture::resize;
        resizeOriginal = session.tempoTrackHeight();
        return;
    }
    // Collapsing is the chevron's left click or the header menu's explicit Collapse/Expand, never a
    // bare right-click.
    if (inHeader(e.position) || (session.tempoTrackCollapsed() && e.mods.isPopupMenu()))
    {
        if (e.mods.isPopupMenu()) showHeaderMenu(e.getScreenPosition());
        else if (e.mods.isLeftButtonDown() && e.position.x < viewX + 20) toggleCollapsed();
        return;
    }
    if (session.tempoTrackCollapsed()) return;
    original = session.tempoPoints();
    frozen = tempo::scale(original);
    if (e.mods.isPopupMenu()) { showMenu(e.position, e.getScreenPosition()); return; }
    if (!e.mods.isLeftButtonDown()) return;
    if (tool == Tool::erase) { gesture = Gesture::erase; collectErase(e.position); return; }
    if (tool == Tool::draw)
    {
        gesture = e.mods.isShiftDown() ? Gesture::line : Gesture::draw;
        addStroke(e.position, e.mods.isAltDown());
        return;
    }
    if (const int hit = pointAt(e.position); hit >= 0)
    {
        const auto& p = original[static_cast<size_t>(hit)];
        if (e.mods.isShiftDown() && tempo::isSelected(selection, p.beat))
        {
            std::erase_if(selection, [&p](double b) { return std::abs(b - p.beat) < 1.0e-9; });
            frozen.reset();
            repaint();
            return;
        }
        if (!tempo::isSelected(selection, p.beat))
        {
            if (!e.mods.isShiftDown()) selection.clear();
            selection.push_back(p.beat);
        }
        gesture = Gesture::move;
        grabbed = selection;
        grabbedBeat = p.beat;
        grabbedBpm = p.bpm;
        repaint();
        return;
    }
    gesture = Gesture::pending;
}

void TempoLane::addStroke(juce::Point<float> p, bool fine)
{
    const auto beat = beatOf(p.x), bpm = bpmOf(p.y);
    if (gesture == Gesture::line)
    {
        // The line runs from the press to the pointer, one point per grid step.
        stroke.clear();
        const auto from = snap(beatOf(down.x), fine), to = snap(beat, fine);
        const auto a = std::min(from, to), b = std::max(from, to);
        const auto bpmA = from <= to ? bpmOf(down.y) : bpm, bpmB = from <= to ? bpm : bpmOf(down.y);
        stroke[a] = bpmA;
        if (b > a) stroke[b] = bpmB;
    }
    else
    {
        // Fill every grid step between the last pointer position and this one.
        const auto lastBeat = beatOf(last.x), lastBpm = bpmOf(last.y);
        const auto step = strokeStep(beat, fine);
        const auto a = std::min(lastBeat, beat), b = std::max(lastBeat, beat);
        for (auto x = std::round(a / step) * step; x <= std::round(b / step) * step + 1.0e-9; x += step)
        {
            const auto t = b > a ? std::clamp((x - lastBeat) / (beat - lastBeat), 0.0, 1.0) : 1.0;
            stroke[std::max(0.0, x)] = tempo::clampBpm(lastBpm + (bpm - lastBpm) * t);
        }
    }
    std::vector<Point> drawn;
    for (const auto& [b, v] : stroke) drawn.push_back({ b, v });
    preview = tempo::replaceRange(original, drawn);
    label = bpmText(bpm);
    last = p;
    repaint();
}

void TempoLane::collectErase(juce::Point<float> p)
{
    const auto map = original;
    const juce::Line<float> path(last, p);
    for (size_t i = 1; i < map.size(); ++i)
    {
        juce::Point<float> nearest;
        const auto centre = juce::Point<float>(xOf(map[i].beat), yOf(map[i].bpm));
        if (path.getDistanceFromPoint(centre, nearest) <= pointRadius + 3.0f && !tempo::isSelected(erased, map[i].beat))
            erased.push_back(map[i].beat);
    }
    last = p;
    repaint();
}

void TempoLane::mouseDrag(const juce::MouseEvent& e)
{
    switch (gesture)
    {
        case Gesture::resize:
            session.setTempoTrackHeight(resizeOriginal + juce::roundToInt(e.position.y - down.y));
            if (onLayout) onLayout();
            return;
        case Gesture::pending:
            if (e.position.getDistanceFrom(down) < 4) return;
            gesture = Gesture::marquee;
            [[fallthrough]];
        case Gesture::marquee:
            last = e.position;
            repaint();
            return;
        case Gesture::move:
        {
            // The grabbed point snaps to the grid; the selection moves by the same amount.
            const auto deltaBeat = snap(grabbedBeat + (e.position.x - down.x) / scale, e.mods.isAltDown()) - grabbedBeat;
            const auto r = range();
            auto deltaBpm = -(e.position.y - down.y) / curveArea().getHeight() * (r.high - r.low);
            if (e.mods.isShiftDown()) deltaBpm *= 0.1;
            const auto moved = tempo::move(original, selection, deltaBeat, deltaBpm, 1.0 / 16);
            preview = moved.map;
            grabbed = moved.selection;
            label = bpmText(tempo::clampBpm(grabbedBpm + deltaBpm));
            last = e.position;
            repaint();
            return;
        }
        case Gesture::draw: case Gesture::line: addStroke(e.position, e.mods.isAltDown()); return;
        case Gesture::erase: collectErase(e.position); return;
        case Gesture::none: return;
    }
}

void TempoLane::mouseUp(const juce::MouseEvent& e)
{
    const auto finished = std::exchange(gesture, Gesture::none);
    const auto map = preview;
    const auto doomed = erased;
    preview.reset();
    frozen.reset();
    label.clear();
    erased.clear();
    switch (finished)
    {
        case Gesture::pending:
        {
            const auto beat = snap(beatOf(e.position.x), e.mods.isAltDown());
            selection = { beat };
            commit(tempo::insert(original, beat, bpmOf(e.position.y)), "Add tempo point");
            break;
        }
        case Gesture::marquee:
        {
            if (!e.mods.isShiftDown()) selection.clear();
            const juce::Rectangle<float> box(down, last);
            for (const auto& p : original)
                if (box.contains(xOf(p.beat), yOf(p.bpm)) && !tempo::isSelected(selection, p.beat)) selection.push_back(p.beat);
            break;
        }
        case Gesture::move:
            if (map && *map != original) { selection = grabbed; commit(*map, "Move tempo points"); }
            break;
        case Gesture::draw: case Gesture::line:
            // A single click with the pencil adds one point and keeps the segment's curve.
            if (stroke.size() == 1) commit(tempo::insert(original, stroke.begin()->first, stroke.begin()->second), "Add tempo point");
            else if (map) commit(*map, finished == Gesture::line ? "Draw tempo line" : "Draw tempo");
            break;
        case Gesture::erase:
            if (!doomed.empty()) commit(tempo::remove(original, doomed), "Delete tempo points");
            break;
        case Gesture::resize: case Gesture::none: break;
    }
    stroke.clear();
    repaint();
}

void TempoLane::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (inHeader(e.position)) return;
    if (const int hit = pointAt(e.position); hit >= 0)
    {
        cancelGesture();
        const auto beat = session.tempoPoints()[static_cast<size_t>(hit)].beat;
        selection = { beat };
        openEditor(beat);
    }
}

bool TempoLane::keyPressed(const juce::KeyPress& key)
{
    if (editor.isVisible()) return false;
    if (gesture != Gesture::none)
    {
        if (key == juce::KeyPress(juce::KeyPress::escapeKey)) cancelGesture();
        return true; // no command mutates the map mid-gesture
    }
    return onCommandKey && onCommandKey(key);
}

void TempoLane::showMenu(juce::Point<float> position, juce::Point<int> screen)
{
    const auto shortcut = [this](int id) { return commandShortcut ? commandShortcut(id) : juce::String(); };
    juce::PopupMenu menu;
    const int hit = pointAt(position);
    const auto addItem = [&](int id, const juce::String& text, bool enabled, bool ticked)
    {
        juce::PopupMenu::Item item(text);
        item.itemID = id;
        item.isEnabled = enabled;
        item.isTicked = ticked;
        item.shortcutKeyDescription = shortcut(id);
        menu.addItem(item);
    };
    if (hit >= 0)
    {
        const auto& p = original[static_cast<size_t>(hit)];
        if (!tempo::isSelected(selection, p.beat)) selection = { p.beat };
        repaint();
        addItem(command::tempoPointRamp, "Ramp to Next", true, p.curve == 0);
        addItem(command::editTempoPoint, "Edit Value...", true, false);
        addItem(command::deleteSelection, "Delete", hit > 0, false);
    }
    else
    {
        juce::PopupMenu::Item item("Insert Tempo Point Here");
        item.itemID = insertHereAction;
        menu.addItem(item);
    }
    const auto beat = snap(beatOf(position.x), false);
    const auto bpm = bpmOf(position.y);
    juce::Component::SafePointer<TempoLane> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea({ screen.x, screen.y, 1, 1 }),
        [safe, beat, bpm](int choice)
        {
            if (safe == nullptr) return;
            auto& lane = *safe;
            lane.frozen.reset();
            switch (choice)
            {
                case insertHereAction:
                    lane.selection = { beat };
                    lane.commit(tempo::insert(lane.session.tempoPoints(), beat, bpm), "Add tempo point");
                    break;
                case command::tempoPointRamp: lane.toggleRamp(); break;
                case command::editTempoPoint: lane.editSelected(); break;
                case command::deleteSelection: lane.deleteSelection(); break;
                default: lane.repaint(); break;
            }
        });
}

void TempoLane::showHeaderMenu(juce::Point<int> screen)
{
    juce::PopupMenu menu;
    juce::PopupMenu::Item item(session.tempoTrackCollapsed() ? "Expand" : "Collapse");
    item.itemID = command::collapseTempoTrack;
    if (commandShortcut) item.shortcutKeyDescription = commandShortcut(command::collapseTempoTrack);
    menu.addItem(item);
    juce::Component::SafePointer<TempoLane> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea({ screen.x, screen.y, 1, 1 }),
        [safe](int choice) { if (safe && choice == command::collapseTempoTrack) safe->toggleCollapsed(); });
}

void TempoLane::openEditor(double beat)
{
    if (session.tempoTrackCollapsed()) toggleCollapsed();
    const auto map = session.tempoPoints();
    const auto it = std::find_if(map.begin(), map.end(), [beat](const Point& p) { return std::abs(p.beat - beat) < 1.0e-9; });
    if (it == map.end()) return;
    editedBeat = beat;
    const auto x = juce::jlimit(viewX + labelWidth, std::max(viewX + labelWidth, getWidth() - 64), juce::roundToInt(xOf(beat)) + 6);
    const auto y = juce::jlimit(rulerHeight(), std::max(rulerHeight(), getHeight() - 20), juce::roundToInt(yOf(it->bpm)) - 10);
    editor.setBounds(x, y, 60, 20);
    editor.setText(juce::String(it->bpm, 2), false);
    editor.setVisible(true);
    if (editor.isShowing()) editor.grabKeyboardFocus();
}

void TempoLane::finishEdit(bool commitValue)
{
    if (!editor.isVisible()) return;
    const auto text = editor.getText().trim();
    const bool focused = editor.hasKeyboardFocus(true);
    editor.setVisible(false);
    if (focused && isShowing()) grabKeyboardFocus();
    if (!commitValue) return;
    const auto bpm = text.getDoubleValue();
    if (text.isEmpty() || bpm < tempo::minBpm || bpm > tempo::maxBpm)
    {
        if (onError) onError("Tempo must be between 20 and 300 BPM.");
        return;
    }
    auto map = session.tempoPoints();
    for (auto& p : map)
        if (std::abs(p.beat - editedBeat) < 1.0e-9) p.bpm = tempo::clampBpm(bpm);
    commit(map, "Change tempo point");
}

void TempoLane::insertAtPlayhead()
{
    const auto beat = session.positionInBeats();
    const auto map = session.tempoPoints();
    selection = { beat };
    commit(tempo::insert(map, beat, conductor::bpmAt(map, beat)), "Add tempo point");
}
void TempoLane::editSelected()
{
    if (selection.empty()) { if (onError) onError("Select a tempo point first."); return; }
    openEditor(*std::min_element(selection.begin(), selection.end()));
}
void TempoLane::toggleRamp()
{
    if (selection.empty()) { if (onError) onError("Select a tempo point first."); return; }
    commit(tempo::toggleRamp(session.tempoPoints(), selection), "Tempo ramp");
}
void TempoLane::deleteSelection()
{
    const auto map = session.tempoPoints();
    const auto kept = tempo::remove(map, selection);
    if (kept.size() == map.size()) { if (onError) onError("The first tempo point cannot be deleted."); return; }
    selection.clear();
    commit(kept, "Delete tempo points");
}
void TempoLane::toggleCollapsed()
{
    cancelGesture();
    if (editor.isVisible()) finishEdit(false);
    session.setTempoTrackCollapsed(!session.tempoTrackCollapsed());
    if (onLayout) onLayout();
}
}
