#include "MarkerLanes.h"
#include "Commands.h"

namespace composer
{
namespace
{
constexpr int labelHeight = 15, edgeGrab = 4;
// Local menu actions; registry commands use their own IDs, which never collide with these.
enum Action { convertAction = 1, addHereAction, renameLaneAction, deleteLaneAction, collapseAction };
juce::String labelOf(const marker::Marker& m) { return juce::String(m.id) + "  " + m.name; }
}

MarkerLanes::Editor::Editor(MarkerLanes& l) : lanes(l)
{
    setTitle("Marker name");
    setDescription("Enter commits; Escape cancels.");
    setFont(juce::Font(juce::FontOptions(12.0f)));
    setMultiLine(false);
    setSelectAllWhenFocused(true);
    setIndents(3, 1);
    setBorder(juce::BorderSize<int>(1));
    setColour(backgroundColourId, palette::field);
    setColour(textColourId, palette::text);
    setColour(focusedOutlineColourId, palette::accent);
    setColour(highlightColourId, palette::content);
    setColour(highlightedTextColourId, juce::Colours::white);
}
void MarkerLanes::Editor::focusLost(FocusChangeType cause)
{
    juce::TextEditor::focusLost(cause);
    if (isVisible()) lanes.finishEdit(false);
}
bool MarkerLanes::Editor::keyPressed(const juce::KeyPress& key)
{
    if (key.getKeyCode() == juce::KeyPress::escapeKey) { lanes.finishEdit(false); return true; }
    if (key.getKeyCode() == juce::KeyPress::returnKey) { lanes.finishEdit(true); return true; }
    if (key.getKeyCode() == juce::KeyPress::tabKey) { lanes.renameNext(key.getModifiers().isShiftDown() ? -1 : 1); return true; }
    return juce::TextEditor::keyPressed(key);
}

MarkerLanes::MarkerLanes(ProjectSession& s, double pixelsPerBeat) : session(s), scale(pixelsPerBeat)
{
    setTitle("Marker tracks");
    setDescription("Click empty lane space to add a point marker, drag to add a range; the Draw tool does the same. "
                   "Select tool: click a marker to select it, Shift adds; drag to move on the grid, Alt bypasses the grid; "
                   "drag a range edge to resize it. Erase removes the markers it crosses. Double-click a marker or a lane "
                   "name to rename it. Right-click for colour, lock to timecode, loop, convert and delete. The chevron "
                   "collapses a lane; drag its lower edge to resize. Escape cancels a gesture.");
    setWantsKeyboardFocus(true);
    addChildComponent(editor);
}

juce::Colour MarkerLanes::laneColour(int index)
{
    return style::colours::tracks[static_cast<size_t>(index) % style::colours::tracks.size()];
}
juce::Colour MarkerLanes::laneColourOf(const ProjectSession& session, const juce::String& lane)
{
    const auto lanes = session.markerLanes();
    for (size_t i = 0; i < lanes.size(); ++i)
        if (lanes[i].id == lane) return lanes[i].colour.isTransparent() ? laneColour(static_cast<int>(i)) : lanes[i].colour;
    return laneColour(0);
}
juce::Colour MarkerLanes::colourOf(const ProjectSession& session, const marker::Marker& m)
{
    return m.colour.isTransparent() ? laneColourOf(session, m.lane) : m.colour;
}

std::vector<MarkerLanes::Row> MarkerLanes::rows() const
{
    std::vector<Row> result;
    int top = 0, index = 0;
    for (const auto& lane : session.markerLanes())
    {
        const bool collapsed = session.markerLaneCollapsed(lane.id);
        const int height = collapsed ? marker::collapsedHeight : session.markerLaneHeight(lane.id);
        result.push_back({ lane, index++, top, height, collapsed });
        top += height;
    }
    return result;
}
int MarkerLanes::totalHeight() const
{
    int total = 0;
    for (const auto& row : rows()) total += row.height;
    return total;
}
std::optional<MarkerLanes::Row> MarkerLanes::rowAt(float y) const
{
    for (const auto& row : rows())
        if (y >= row.top && y < row.top + row.height) return row;
    return {};
}
void MarkerLanes::setScale(double pixelsPerBeat)
{
    if (scale == pixelsPerBeat) return;
    scale = pixelsPerBeat;
    if (editor.isVisible()) finishEdit(false);
    repaint();
}
void MarkerLanes::setView(int width, int x, double offset)
{
    if (labelWidth == width && viewX == x && axisOffset == offset) return;
    labelWidth = width;
    viewX = x;
    axisOffset = offset;
    if (editor.isVisible()) finishEdit(false);
    repaint();
}
void MarkerLanes::setPlayhead(double beat)
{
    if (beat == playheadBeat) return;
    const auto invalidate = [this](double position)
    { repaint(juce::Rectangle<float>(xOf(position) - 5, 0, 10, static_cast<float>(getHeight())).getSmallestIntegerContainer()); };
    invalidate(playheadBeat);
    playheadBeat = beat;
    invalidate(playheadBeat);
}
void MarkerLanes::setTool(Tool value)
{
    cancelGesture();
    tool = value;
}
void MarkerLanes::refresh()
{
    cancelGesture();
    const auto all = session.markers();
    std::erase_if(selection, [&all](int id)
    { return std::none_of(all.begin(), all.end(), [id](const marker::Marker& m) { return m.id == id; }); });
    repaint();
}
void MarkerLanes::select(std::vector<int> ids)
{
    selection = std::move(ids);
    repaint();
}
juce::String MarkerLanes::targetLane() const
{
    const auto lanes = session.markerLanes();
    for (const auto& lane : lanes)
        if (lane.id == focusedLane) return lane.id;
    return lanes.empty() ? juce::String() : lanes.front().id;
}

std::vector<marker::Marker> MarkerLanes::shown() const { return preview ? *preview : session.markers(); }

juce::Rectangle<float> MarkerLanes::boundsOf(const marker::Marker& m, const Row& row) const
{
    const auto x = xOf(m.start);
    const auto top = static_cast<float>(row.top + 2), height = static_cast<float>(row.height - 4);
    if (m.range) return { x, top, std::max(2.0f, xOf(m.end) - x), height };
    // A point owns its line and, when the lane is open, its label.
    const auto width = juce::GlyphArrangement::getStringWidth(juce::Font(juce::FontOptions(11.0f)), labelOf(m)) + 12;
    return { x - 3, top, width + 3, height };
}

std::optional<marker::Marker> MarkerLanes::markerAt(juce::Point<float> p, const Row& row) const
{
    const auto all = shown();
    for (auto it = all.rbegin(); it != all.rend(); ++it)
        if (it->lane == row.lane.id && boundsOf(*it, row).expanded(it->range ? 2.0f : 0.0f, 0).contains(p)) return *it;
    return {};
}

void MarkerLanes::commit(const juce::Result& result)
{
    if (result.failed()) { if (onError) onError(result.getErrorMessage()); repaint(); return; }
    if (onChanged) onChanged();
    repaint();
}
void MarkerLanes::cancelGesture()
{
    if (gesture == Gesture::resizeLane) { session.setMarkerLaneHeight(gestureLane, resizeOriginal); if (onLayout) onLayout(); }
    gesture = Gesture::none;
    const bool hadPreview = preview.has_value();
    preview.reset();
    erased.clear();
    repaint();
    if (hadPreview && onPreview) onPreview();
}

void MarkerLanes::paint(juce::Graphics& g)
{
    const int laneX = viewX + labelWidth;
    const auto all = shown();
    for (const auto& row : rows())
    {
        g.setColour(palette::globalLane);
        g.fillRect(laneX, row.top, std::max(0, getWidth() - laneX), row.height);
        for (const auto& bar : meter::thinned(session.barsInRange(beatOf(static_cast<float>(laneX)) - 1.0, beatOf(static_cast<float>(getWidth())) + 1.0), scale, 28))
        {
            g.setColour(palette::grid);
            g.drawVerticalLine(juce::roundToInt(xOf(bar.start)), static_cast<float>(row.top), static_cast<float>(row.top + row.height));
        }
        {
            const juce::Graphics::ScopedSaveState saved(g);
            g.reduceClipRegion(laneX, row.top, std::max(0, getWidth() - laneX), row.height);
            g.setFont(11.0f);
            for (const auto& m : all)
            {
                if (m.lane != row.lane.id) continue;
                const auto colour = colourOf(session, m);
                const bool selected = std::find(selection.begin(), selection.end(), m.id) != selection.end();
                const bool doomed = std::find(erased.begin(), erased.end(), m.id) != erased.end();
                const auto box = boundsOf(m, row);
                const auto outline = doomed ? palette::danger : selected ? palette::accent : colour;
                if (m.range)
                {
                    g.setColour(colour.withAlpha(m.id == 0 ? 0.2f : 0.35f));
                    g.fillRect(box);
                    g.setColour(outline);
                    g.drawRect(box, selected || doomed ? 1.5f : 1.0f);
                }
                else
                {
                    g.setColour(outline);
                    g.fillRect(xOf(m.start) - 1.0f, box.getY(), 2.0f, box.getHeight());
                }
                // A collapsed lane keeps the label: its 15 px fit the 20 px strip.
                if (m.id == 0) continue;
                const auto text = labelOf(m);
                const auto width = juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), text) + 8 + (m.locked ? 10.0f : 0.0f);
                const juce::Rectangle<float> label(xOf(m.start), static_cast<float>(row.top + 2), width, labelHeight);
                g.setColour(colour);
                g.fillRect(label);
                g.setColour(foregroundOn(colour));
                g.drawText(text, label.reduced(4, 0), juce::Justification::centredLeft, false);
                if (m.locked)
                {
                    // A padlock: the marker keeps its time when the tempo changes.
                    const auto lock = juce::Rectangle<float>(label.getRight() - 10, label.getY() + 7, 6, 5);
                    g.fillRect(lock);
                    juce::Path shackle;
                    shackle.addCentredArc(lock.getCentreX(), lock.getY(), 2.0f, 2.5f, 0, -juce::MathConstants<float>::halfPi,
                                          juce::MathConstants<float>::halfPi, true);
                    g.strokePath(shackle, juce::PathStrokeType(1.0f));
                }
                if (selected || doomed)
                {
                    g.setColour(outline);
                    g.drawRect(label, 1.0f);
                }
            }
        }
        // Header in the track column, painted last so markers never show through it. Like a track
        // header (D22): a colour strip, and a light wash when the lane has a colour of its own.
        style::paintGlobalHeader(g, { viewX, row.top, labelWidth, row.height }, style::Icon::marker, row.lane.name);
        const auto hue = laneColourOf(session, row.lane.id);
        if (!row.lane.colour.isTransparent())
        {
            g.setColour(hue.withAlpha(0.1f));
            g.fillRect(viewX, row.top, labelWidth, row.height);
        }
        g.setColour(hue);
        g.fillRect(viewX, row.top, 4, row.height);
        juce::Path chevron;
        const float cx = static_cast<float>(viewX + 12), cy = row.top + std::min(row.height, 20) * 0.5f;
        if (row.collapsed) chevron.addTriangle(cx - 3, cy - 4, cx + 4, cy, cx - 3, cy + 4);
        else chevron.addTriangle(cx - 4, cy - 3, cx + 4, cy - 3, cx, cy + 4);
        g.setColour(hasKeyboardFocus(true) && row.lane.id == focusedLane ? palette::accent : palette::text);
        g.fillPath(chevron);
        style::drawIcon(g, style::Icon::plus, addButtonOf(row).toFloat().withSizeKeepingCentre(12, 12), palette::secondary);
        g.setColour(palette::divider);
        g.drawHorizontalLine(row.top + row.height - 1, static_cast<float>(viewX), static_cast<float>(getWidth()));
        g.drawVerticalLine(viewX + labelWidth - 1, static_cast<float>(row.top), static_cast<float>(row.top + row.height));
    }
    if (gesture == Gesture::moveLane)
    {
        // Where the dragged lane will land: a line between headers, as for track rows.
        const auto all = rows();
        const auto index = laneDropIndex(last.y);
        const int y = index < static_cast<int>(all.size()) ? all[static_cast<size_t>(index)].top : totalHeight();
        g.setColour(palette::accent);
        g.fillRect(viewX, std::clamp(y - 1, 0, std::max(0, getHeight() - 2)), labelWidth, 2);
    }
}

int MarkerLanes::laneDropIndex(float y) const
{
    // The index the dragged lane takes among the other lanes, from the pointer's row half.
    const auto all = rows();
    int index = 0;
    for (const auto& row : all)
        if (y > row.top + row.height * 0.5f) ++index;
    int from = 0;
    for (const auto& row : all) if (row.lane.id == gestureLane) from = row.index;
    return index > from ? index - 1 : index;
}

void MarkerLanes::mouseMove(const juce::MouseEvent& e)
{
    const auto row = rowAt(e.position.y);
    auto cursor = row && !inHeader(e.position) ? toolCursor : juce::MouseCursor(juce::MouseCursor::NormalCursor);
    if (row && !row->collapsed && e.position.y >= row->top + row->height - 4) cursor = juce::MouseCursor::UpDownResizeCursor;
    else if (row && !inHeader(e.position) && tool != Tool::erase)
        if (const auto hit = markerAt(e.position, *row))
            cursor = hit->range && (std::abs(e.position.x - xOf(hit->start)) <= edgeGrab || std::abs(e.position.x - xOf(hit->end)) <= edgeGrab)
                ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::DraggingHandCursor;
    setMouseCursor(cursor);
}

void MarkerLanes::mouseDown(const juce::MouseEvent& e)
{
    if (editor.isVisible()) finishEdit(false);
    if (isShowing()) grabKeyboardFocus();
    cancelGesture();
    down = last = e.position;
    const auto found = rowAt(e.position.y);
    if (!found) return;
    const auto row = *found;
    focusedLane = row.lane.id;
    // The lower edge resizes the lane from the header too, like a track row.
    if (!row.collapsed && e.position.y >= row.top + row.height - 4 && e.mods.isLeftButtonDown() && !e.mods.isPopupMenu())
    {
        gesture = Gesture::resizeLane;
        gestureLane = row.lane.id;
        resizeOriginal = session.markerLaneHeight(row.lane.id);
        return;
    }
    if (inHeader(e.position))
    {
        if (e.mods.isPopupMenu()) showLaneMenu(row, e.getScreenPosition());
        else if (e.position.x < viewX + 22) { session.setMarkerLaneCollapsed(row.lane.id, !row.collapsed); if (onLayout) onLayout(); }
        else if (addButtonOf(row).contains(e.getPosition())) addAtPlayhead();
        else if (e.mods.isLeftButtonDown()) { gesture = Gesture::pendingLane; gestureLane = row.lane.id; }
        repaint();
        return;
    }
    original = session.markers();
    const auto hit = markerAt(e.position, row);
    if (e.mods.isPopupMenu())
    {
        if (hit)
        {
            if (std::find(selection.begin(), selection.end(), hit->id) == selection.end()) selection = { hit->id };
            repaint();
            showMarkerMenu(*hit, e.getScreenPosition());
        }
        else showEmptyMenu(row, snap(beatOf(e.position.x), false), e.getScreenPosition());
        return;
    }
    if (!e.mods.isLeftButtonDown()) return;
    if (tool == Tool::erase) { gesture = Gesture::erase; mouseDrag(e); return; }
    if (!hit)
    {
        if (!e.mods.isShiftDown()) selection.clear();
        gesture = Gesture::create;
        gestureLane = row.lane.id;
        repaint();
        return;
    }
    const bool selected = std::find(selection.begin(), selection.end(), hit->id) != selection.end();
    if (e.mods.isShiftDown() && selected)
    {
        std::erase(selection, hit->id);
        repaint();
        return;
    }
    if (!selected)
    {
        if (!e.mods.isShiftDown()) selection.clear();
        selection.push_back(hit->id);
    }
    grabbed = hit->id;
    gesture = Gesture::move;
    if (hit->range && std::abs(e.position.x - xOf(hit->start)) <= edgeGrab) gesture = Gesture::resizeStart;
    else if (hit->range && std::abs(e.position.x - xOf(hit->end)) <= edgeGrab) gesture = Gesture::resizeEnd;
    repaint();
}

void MarkerLanes::mouseDrag(const juce::MouseEvent& e)
{
    const bool bypass = e.mods.isAltDown();
    const auto grabbedMarker = [this]() -> std::optional<marker::Marker>
    {
        for (const auto& m : original) if (m.id == grabbed) return m;
        return {};
    };
    switch (gesture)
    {
        case Gesture::resizeLane:
            session.setMarkerLaneHeight(gestureLane, resizeOriginal + juce::roundToInt(e.position.y - down.y));
            if (onLayout) onLayout();
            return;
        case Gesture::pendingLane:
            if (std::abs(e.position.y - down.y) < 4) return;
            gesture = Gesture::moveLane;
            break;
        case Gesture::moveLane: break;
        case Gesture::create:
        {
            // The ghost (id 0) shows the marker the release will add.
            marker::Marker ghost;
            ghost.lane = gestureLane;
            ghost.start = snap(beatOf(std::min(down.x, e.position.x)), bypass);
            ghost.range = std::abs(e.position.x - down.x) >= 4;
            ghost.end = ghost.range ? std::max(snap(beatOf(std::max(down.x, e.position.x)), bypass), ghost.start + 1.0e-3) : ghost.start;
            ghost.colour = palette::secondary;
            auto shownMarkers = original;
            shownMarkers.push_back(ghost);
            preview = shownMarkers;
            break;
        }
        case Gesture::move:
        {
            const auto g = grabbedMarker();
            if (!g) return;
            auto delta = snap(g->start + (e.position.x - down.x) / scale, bypass) - g->start;
            for (const auto& m : original)
                if (std::find(selection.begin(), selection.end(), m.id) != selection.end()) delta = std::max(delta, -m.start);
            auto moved = original;
            for (auto& m : moved)
                if (std::find(selection.begin(), selection.end(), m.id) != selection.end()) { m.start += delta; m.end += delta; }
            preview = moved;
            break;
        }
        case Gesture::resizeStart: case Gesture::resizeEnd:
        {
            auto moved = original;
            for (auto& m : moved)
            {
                if (m.id != grabbed) continue;
                const auto beat = snap(beatOf(e.position.x), bypass);
                const auto minimum = std::max(1.0e-3, session.gridStep(beat, scale));
                if (gesture == Gesture::resizeStart) m.start = std::clamp(beat, 0.0, m.end - minimum);
                else m.end = std::max(beat, m.start + minimum);
            }
            preview = moved;
            break;
        }
        case Gesture::erase:
        {
            const juce::Line<float> path(last, e.position);
            for (const auto& row : rows())
                for (const auto& m : original)
                    if (m.lane == row.lane.id && boundsOf(m, row).intersects(path)
                        && std::find(erased.begin(), erased.end(), m.id) == erased.end())
                        erased.push_back(m.id);
            break;
        }
        case Gesture::none: return;
    }
    last = e.position;
    repaint();
    if (preview && onPreview) onPreview();
}

void MarkerLanes::mouseUp(const juce::MouseEvent& e)
{
    const auto finished = std::exchange(gesture, Gesture::none);
    const auto shownMarkers = preview;
    const auto doomed = std::exchange(erased, {});
    preview.reset();
    switch (finished)
    {
        case Gesture::create:
        {
            const bool range = std::abs(e.position.x - down.x) >= 4;
            const auto start = snap(beatOf(std::min(down.x, e.position.x)), e.mods.isAltDown());
            const auto end = snap(beatOf(std::max(down.x, e.position.x)), e.mods.isAltDown());
            int id = 0;
            const auto result = session.addMarker(gestureLane, start, end, range && end > start, &id);
            if (result.wasOk()) selection = { id };
            commit(result);
            break;
        }
        case Gesture::move: case Gesture::resizeStart: case Gesture::resizeEnd:
        {
            if (!shownMarkers) break;
            std::vector<marker::Marker> changed;
            for (const auto& m : *shownMarkers)
                if (std::find(original.begin(), original.end(), m) == original.end()) changed.push_back(m);
            if (!changed.empty())
                commit(session.updateMarkers(changed, finished == Gesture::move ? "Move markers" : "Resize marker"));
            break;
        }
        case Gesture::erase:
            if (!doomed.empty())
            {
                std::erase_if(selection, [&doomed](int id) { return std::find(doomed.begin(), doomed.end(), id) != doomed.end(); });
                commit(session.removeMarkers(doomed));
            }
            break;
        case Gesture::moveLane:
        {
            int from = 0;
            for (const auto& row : rows()) if (row.lane.id == gestureLane) from = row.index;
            if (const auto to = laneDropIndex(e.position.y); to != from)
            {
                const auto result = session.moveMarkerLane(gestureLane, to - from);
                commit(result);
                if (onLayout) onLayout();
            }
            break;
        }
        case Gesture::resizeLane: case Gesture::pendingLane: case Gesture::none: break;
    }
    repaint();
}

void MarkerLanes::mouseDoubleClick(const juce::MouseEvent& e)
{
    const auto found = rowAt(e.position.y);
    if (!found) return;
    const auto row = *found;
    if (inHeader(e.position))
    {
        if (e.position.x >= viewX + 22) { cancelGesture(); openEditor(0, row.lane.id); }
        return;
    }
    if (const auto hit = markerAt(e.position, row))
    {
        cancelGesture();
        selection = { hit->id };
        openEditor(hit->id, {});
    }
}

bool MarkerLanes::keyPressed(const juce::KeyPress& key)
{
    if (editor.isVisible()) return false;
    if (gesture != Gesture::none)
    {
        if (key == juce::KeyPress(juce::KeyPress::escapeKey)) cancelGesture();
        return true; // no command mutates the markers mid-gesture
    }
    return onCommandKey && onCommandKey(key);
}

void MarkerLanes::addMenuItem(juce::PopupMenu& menu, int id, const juce::String& text, bool enabled, bool ticked) const
{
    juce::PopupMenu::Item item(text);
    item.itemID = id;
    item.isEnabled = enabled;
    item.isTicked = ticked;
    // Registry IDs carry their live keystroke; local actions have none.
    if (id >= command::palette && commandShortcut) item.shortcutKeyDescription = commandShortcut(id);
    menu.addItem(item);
}

void MarkerLanes::showMarkerMenu(const marker::Marker& m, juce::Point<int> screen)
{
    juce::PopupMenu menu;
    addMenuItem(menu, command::renameMarker, "Rename");
    addMenuItem(menu, command::chooseMarkerColour, "Marker Colour...", true, !m.colour.isTransparent());
    addMenuItem(menu, command::resetMarkerColour, "Use Marker Track Colour", true, m.colour.isTransparent());
    addMenuItem(menu, command::toggleMarkerLock, "Lock to Timecode", true, m.locked);
    addMenuItem(menu, command::setLoopToMarkerRange, "Set Loop to Range", m.range);
    addMenuItem(menu, convertAction, m.range ? "Convert to Point" : "Convert to Range");
    menu.addSeparator();
    addMenuItem(menu, command::deleteSelection, "Delete");
    juce::Component::SafePointer<MarkerLanes> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea({ screen.x, screen.y, 1, 1 }), [safe](int choice)
    {
        if (safe == nullptr || choice == 0) return;
        if (choice == convertAction) safe->convertSelected();
        else if (safe->onCommand) safe->onCommand(choice);
    });
}

void MarkerLanes::showEmptyMenu(const Row& row, double beat, juce::Point<int> screen)
{
    juce::PopupMenu menu;
    addMenuItem(menu, addHereAction, "Add Marker Here");
    juce::Component::SafePointer<MarkerLanes> safe(this);
    const auto lane = row.lane.id;
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea({ screen.x, screen.y, 1, 1 }), [safe, lane, beat](int choice)
    {
        if (safe == nullptr || choice != addHereAction) return;
        int id = 0;
        const auto result = safe->session.addMarker(lane, beat, beat, false, &id);
        if (result.wasOk()) safe->selection = { id };
        safe->commit(result);
    });
}

void MarkerLanes::showLaneMenu(const Row& row, juce::Point<int> screen)
{
    const auto count = static_cast<int>(session.markerLanes().size());
    juce::PopupMenu menu;
    addMenuItem(menu, renameLaneAction, "Rename Marker Track");
    addMenuItem(menu, command::chooseMarkerTrackColour, "Marker Track Colour...");
    addMenuItem(menu, command::resetMarkerTrackColour, "Reset Marker Track Colour", !row.lane.colour.isTransparent());
    addMenuItem(menu, command::moveMarkerTrackUp, "Move Up", row.index > 0);
    addMenuItem(menu, command::moveMarkerTrackDown, "Move Down", row.index + 1 < count);
    addMenuItem(menu, collapseAction, "Collapse", true, row.collapsed);
    menu.addSeparator();
    addMenuItem(menu, command::addMarkerTrack, "Add Marker Track");
    addMenuItem(menu, deleteLaneAction, "Delete Marker Track");
    juce::Component::SafePointer<MarkerLanes> safe(this);
    const auto lane = row.lane.id;
    const bool collapsed = row.collapsed;
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea({ screen.x, screen.y, 1, 1 }), [safe, lane, collapsed](int choice)
    {
        if (safe == nullptr) return;
        auto& self = *safe;
        switch (choice)
        {
            case renameLaneAction: self.openEditor(0, lane); break;
            case collapseAction: self.session.setMarkerLaneCollapsed(lane, !collapsed); if (self.onLayout) self.onLayout(); break;
            case deleteLaneAction: self.commit(self.session.removeMarkerLane(lane)); if (self.onLayout) self.onLayout(); break;
            case 0: break;
            default: if (self.onCommand) self.onCommand(choice); break;
        }
    });
}

void MarkerLanes::openEditor(int markerId, const juce::String& laneId)
{
    const auto all = rows();
    for (const auto& row : all)
    {
        if (markerId == 0 && row.lane.id != laneId) continue;
        if (markerId == 0)
        {
            editedMarker = 0;
            editedLane = laneId;
            editor.setBounds(viewX + 20, row.top + 1, std::max(60, labelWidth - 26), 18);
            editor.setText(row.lane.name, false);
        }
        else
        {
            const auto m = session.markerById(markerId);
            if (!m || m->lane != row.lane.id) continue;
            if (row.collapsed)
            {
                session.setMarkerLaneCollapsed(row.lane.id, false);
                if (onLayout) onLayout();
                openEditor(markerId, laneId);
                return;
            }
            editedMarker = markerId;
            const auto x = juce::jlimit(viewX + labelWidth, std::max(viewX + labelWidth, getWidth() - 140), juce::roundToInt(xOf(m->start)));
            editor.setBounds(x, row.top + 1, 140, 18);
            editor.setText(m->name, false);
        }
        editor.setVisible(true);
        if (editor.isShowing()) editor.grabKeyboardFocus();
        return;
    }
}

void MarkerLanes::finishEdit(bool commitValue)
{
    if (!editor.isVisible()) return;
    const auto text = editor.getText().trim();
    const bool focused = editor.hasKeyboardFocus(true);
    editor.setVisible(false);
    if (focused && isShowing()) grabKeyboardFocus();
    if (!commitValue) return;
    if (editedMarker == 0) { commit(session.renameMarkerLane(editedLane, text)); return; }
    if (auto m = session.markerById(editedMarker))
    {
        m->name = text;
        commit(session.updateMarker(editedMarker, *m, "Rename marker"));
    }
}

void MarkerLanes::renameNext(int direction)
{
    // Tab commits and renames the next marker of the same lane, wrapping round; Shift-Tab goes back.
    const auto current = editedMarker;
    if (current == 0) { finishEdit(true); return; }
    const auto lane = session.markerById(current) ? session.markerById(current)->lane : juce::String();
    finishEdit(true);
    std::vector<int> ids;
    for (const auto& m : session.markers()) if (m.lane == lane) ids.push_back(m.id);
    const auto it = std::find(ids.begin(), ids.end(), current);
    if (ids.empty() || it == ids.end()) return;
    const auto n = static_cast<int>(ids.size());
    const auto next = ids[static_cast<size_t>(((it - ids.begin()) + direction + n) % n)];
    selection = { next };
    openEditor(next, {});
}

void MarkerLanes::setColour(juce::Colour colour)
{
    std::vector<marker::Marker> changed;
    for (auto m : session.markers())
        if (std::find(selection.begin(), selection.end(), m.id) != selection.end()) { m.colour = colour; changed.push_back(m); }
    commit(session.updateMarkers(changed, "Marker colour"));
}

void MarkerLanes::convertSelected()
{
    std::vector<marker::Marker> changed;
    for (auto m : session.markers())
        if (std::find(selection.begin(), selection.end(), m.id) != selection.end())
        {
            // A new range spans one bar of the meter where it starts.
            m.end = m.range ? m.start : m.start + meter::barLength(session.timeSignatureAt(m.start));
            m.range = !m.range;
            changed.push_back(m);
        }
    commit(session.updateMarkers(changed, "Convert marker"));
}

void MarkerLanes::addAtPlayhead()
{
    int id = 0;
    const auto result = session.addMarker(targetLane(), session.positionInBeats(), 0, false, &id);
    if (result.wasOk()) selection = { id };
    commit(result);
    if (onLayout) onLayout();
}
void MarkerLanes::renameSelected()
{
    if (selection.empty()) { if (onError) onError("Select a marker first."); return; }
    openEditor(selection.front(), {});
}
void MarkerLanes::toggleLockSelected()
{
    std::vector<marker::Marker> chosen;
    for (const auto& m : session.markers())
        if (std::find(selection.begin(), selection.end(), m.id) != selection.end()) chosen.push_back(m);
    if (chosen.empty()) { if (onError) onError("Select a marker first."); return; }
    // Mixed selections lock; an all-locked selection unlocks.
    const bool lock = std::any_of(chosen.begin(), chosen.end(), [](const marker::Marker& m) { return !m.locked; });
    for (auto& m : chosen) m.locked = lock;
    commit(session.updateMarkers(chosen, lock ? "Lock markers to timecode" : "Unlock markers"));
}
void MarkerLanes::loopSelected()
{
    for (const auto id : selection)
        if (const auto m = session.markerById(id); m && m->range) { commit(session.setLoopToMarkerRange(id)); return; }
    if (onError) onError("Choose a range marker to loop.");
}
void MarkerLanes::deleteSelection()
{
    const auto doomed = std::exchange(selection, {});
    commit(session.removeMarkers(doomed));
}
void MarkerLanes::chooseLaneColour()
{
    const auto lane = targetLane();
    if (lane.isEmpty()) { if (onError) onError("Add a marker track first."); return; }
    if (!onChooseColour) return;
    juce::Component::SafePointer<MarkerLanes> safe(this);
    onChooseColour("Marker Track", laneColourOf(session, lane), [safe, lane](juce::Colour colour)
    { if (safe) safe->commit(safe->session.setMarkerLaneColour(lane, colour)); });
}
void MarkerLanes::resetLaneColour()
{
    const auto lane = targetLane();
    if (lane.isEmpty()) { if (onError) onError("Add a marker track first."); return; }
    commit(session.setMarkerLaneColour(lane, {}));
}
void MarkerLanes::moveLane(int delta)
{
    const auto lane = targetLane();
    if (lane.isEmpty()) { if (onError) onError("Add a marker track first."); return; }
    focusedLane = lane;
    commit(session.moveMarkerLane(lane, delta));
    if (onLayout) onLayout();
}
void MarkerLanes::chooseMarkerColour()
{
    if (selection.empty()) { if (onError) onError("Select a marker first."); return; }
    const auto first = session.markerById(selection.front());
    if (!first || !onChooseColour) return;
    juce::Component::SafePointer<MarkerLanes> safe(this);
    onChooseColour("Marker", colourOf(session, *first), [safe](juce::Colour colour) { if (safe) safe->setColour(colour); });
}
void MarkerLanes::resetMarkerColour()
{
    if (selection.empty()) { if (onError) onError("Select a marker first."); return; }
    setColour({});
}
void MarkerLanes::addLane()
{
    juce::String id;
    const auto result = session.addMarkerLane("Markers " + juce::String(session.markerLanes().size() + 1), &id);
    if (result.wasOk()) focusedLane = id;
    commit(result);
    if (onLayout) onLayout();
}
}
