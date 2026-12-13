#include "TransposeLane.h"
#include "AppClipboard.h"
#include "Commands.h"

namespace composer
{
bool TransposeLane::canPaste() const { return !session.engineHost().clipboard->transpositions.empty(); }
namespace
{
// Local menu actions; registry commands use their own IDs, which never collide with these.
enum Action { addHereAction = 1, collapseAction, pasteHereAction };
bool holds(const std::vector<int>& ids, int id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); }

// Board 2: the call-out on one event. A value slider −12…+12 commits when a drag ends (one undo step per drag; a
// typed value or a wheel step is one); the line under it names the sounding key.
class TranspositionEditor final : public juce::Component
{
public:
    TranspositionEditor(ProjectSession& s, transpose::Event e, int bar) : session(s), event(e)
    {
        title.setText("Transposition", juce::dontSendNotification);
        title.setFont(style::font(style::metrics::heading).boldened());
        title.setColour(juce::Label::textColourId, palette::text);
        where.setText("Bar " + juce::String(bar), juce::dontSendNotification);
        where.setFont(style::font(style::metrics::small));
        where.setColour(juce::Label::textColourId, palette::secondary);
        where.setJustificationType(juce::Justification::centredRight);
        style::makeValueSlider(slider, 0, true);
        slider.setRange(transpose::minimum, transpose::maximum, 1);
        slider.setValue(e.semitones, juce::dontSendNotification);
        slider.setTitle("Transposition in semitones");
        slider.textFromValueFunction = [](double v) { return transpose::offsetText(juce::roundToInt(v)) + " st"; };
        slider.valueFromTextFunction = [](const juce::String& text) { return text.retainCharacters("-0123456789").getDoubleValue(); };
        slider.updateText();
        slider.onValueChange = [this] { describe(); if (!slider.isMouseButtonDown()) commit(); };
        slider.onDragEnd = [this] { commit(); };
        for (auto* range : { &low, &zero, &high })
        {
            range->setFont(style::font(10.0f));
            range->setColour(juce::Label::textColourId, palette::secondary);
            addAndMakeVisible(*range);
        }
        low.setText(transpose::offsetText(transpose::minimum), juce::dontSendNotification);
        zero.setText("0", juce::dontSendNotification);
        zero.setJustificationType(juce::Justification::centred);
        high.setText(transpose::offsetText(transpose::maximum), juce::dontSendNotification);
        high.setJustificationType(juce::Justification::centredRight);
        help.setFont(style::font(style::metrics::small));
        help.setColour(juce::Label::textColourId, palette::secondary);
        help.setJustificationType(juce::Justification::topLeft);
        for (auto* c : std::initializer_list<juce::Component*> { &title, &where, &slider, &help }) addAndMakeVisible(c);
        describe();
        setSize(260, 150);
    }
    void resized() override
    {
        auto area = getLocalBounds().reduced(12);
        auto top = area.removeFromTop(22);
        title.setBounds(top.removeFromLeft(150));
        where.setBounds(top);
        area.removeFromTop(8);
        slider.setBounds(area.removeFromTop(22));
        auto ranges = area.removeFromTop(14).withTrimmedRight(style::valueSliderTextWidth + 4);
        low.setBounds(ranges.removeFromLeft(40));
        high.setBounds(ranges.removeFromRight(40));
        zero.setBounds(ranges);
        area.removeFromTop(6);
        help.setBounds(area);
    }
    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::returnKey || key == juce::KeyPress::escapeKey)
        {
            if (auto* box = findParentComponentOfClass<juce::CallOutBox>()) box->dismiss();
            return true;
        }
        return false;
    }
    std::function<void(const juce::Result&)> onCommit;

private:
    void describe()
    {
        const int value = juce::roundToInt(slider.getValue());
        const auto written = session.scaleAt(event.start);
        help.setText(value == 0 ? "Sounds as written (" + chord::scaleName(written) + ")."
                                : "Sounds in " + chord::scaleName(transpose::sounding(written, value)) + " (written " + chord::scaleName(written) + ").",
                     juce::dontSendNotification);
    }
    void commit()
    {
        const int value = juce::roundToInt(slider.getValue());
        if (value == event.semitones) return;
        event.semitones = value;
        if (onCommit) onCommit(session.updateTranspositions({ event }, "Edit transposition"));
    }
    ProjectSession& session;
    transpose::Event event;
    juce::Label title, where, low, zero, high, help;
    juce::Slider slider;
};
}

TransposeLane::TransposeLane(ProjectSession& s, double pixelsPerBeat) : session(s), scale(pixelsPerBeat)
{
    setTitle("Transpose track");
    setDescription("The global transposition: each event moves every following track by semitones from its bar until the next. "
                   "Select tool: click an event to select it, Shift adds; drag to move it on the grid, Alt bypasses the grid. "
                   "The Draw tool clicks to add an event carrying the offset in force there. Erase removes the events it crosses. "
                   "Double-click an event to set its offset with a slider. Written notes never change. Escape cancels a gesture.");
    setWantsKeyboardFocus(true);
}
TransposeLane::~TransposeLane()
{
    if (callout) callout->dismiss();
}

int TransposeLane::totalHeight() const
{
    if (!session.transposeLaneShown()) return 0;
    return session.transposeLaneCollapsed() ? transpose::collapsedHeight : session.transposeLaneHeight();
}
juce::Rectangle<int> TransposeLane::eventRow() const
{
    return { viewX + labelWidth, 0, std::max(0, getWidth() - viewX - labelWidth), totalHeight() };
}
void TransposeLane::setScale(double pixelsPerBeat)
{
    if (scale == pixelsPerBeat) return;
    scale = pixelsPerBeat;
    repaint();
}
void TransposeLane::setView(int width, int x, double offset)
{
    if (labelWidth == width && viewX == x && axisOffset == offset) return;
    labelWidth = width;
    viewX = x;
    axisOffset = offset;
    repaint();
}
void TransposeLane::setPlayhead(double beat)
{
    if (beat == playheadBeat) return;
    const auto invalidate = [this](double position)
    { repaint(juce::Rectangle<float>(xOf(position) - 5, 0, 10, static_cast<float>(getHeight())).getSmallestIntegerContainer()); };
    invalidate(playheadBeat);
    playheadBeat = beat;
    invalidate(playheadBeat);
}
void TransposeLane::setTool(Tool value) { cancelGesture(); tool = value; }
void TransposeLane::refresh()
{
    cancelGesture();
    const auto all = session.transpositions();
    std::erase_if(selection, [&all](int id) { return std::none_of(all.begin(), all.end(), [id](const transpose::Event& e) { return e.id == id; }); });
    repaint();
}
void TransposeLane::select(std::vector<int> ids) { selection = std::move(ids); repaint(); }
std::vector<transpose::Event> TransposeLane::shown() const { return preview ? *preview : session.transpositions(); }

juce::String TransposeLane::keyText(const transpose::Event& e) const
{
    return chord::scaleName(transpose::sounding(session.scaleAt(e.start), e.semitones));
}
juce::Rectangle<float> TransposeLane::boundsOf(const transpose::Event& e) const
{
    const auto row = eventRow().toFloat();
    const auto x = xOf(e.start);
    const auto width = 18.0f + juce::GlyphArrangement::getStringWidth(juce::Font(juce::FontOptions(12.0f, juce::Font::bold)), transpose::offsetText(e.semitones))
                     + juce::GlyphArrangement::getStringWidth(juce::Font(juce::FontOptions(10.0f)), keyText(e));
    const auto height = std::min(24.0f, std::max(4.0f, row.getHeight() - 6));
    return { x, row.getCentreY() - height / 2, width, height };
}
std::optional<transpose::Event> TransposeLane::eventAt(juce::Point<float> p) const
{
    if (!eventRow().toFloat().contains(p)) return {};
    std::optional<transpose::Event> found;
    // The later event wins where two labels overlap, as it is drawn on top.
    for (const auto& e : shown())
        if (boundsOf(e).expanded(static_cast<float>(edgeGrab), 0).contains(p)) found = e;
    return found;
}

void TransposeLane::countOutOfRange()
{
    const auto from = beatOf(static_cast<float>(viewX + labelWidth)), to = beatOf(static_cast<float>(getWidth()));
    outOfRange = session.notesOutOfTranspositionRange(from, to);
}

void TransposeLane::commit(const juce::Result& result)
{
    if (result.failed()) { if (onError) onError(result.getErrorMessage()); repaint(); return; }
    if (onChanged) onChanged();
    repaint();
}
void TransposeLane::cancelGesture()
{
    if (gesture == Gesture::resizeLane) { session.setTransposeLaneHeight(resizeOriginal); if (onLayout) onLayout(); }
    gesture = Gesture::none;
    preview.reset();
    erased.clear();
    repaint();
}

void TransposeLane::paint(juce::Graphics& g)
{
    const int laneX = viewX + labelWidth, height = totalHeight();
    g.setColour(palette::globalLane);
    g.fillRect(laneX, 0, std::max(0, getWidth() - laneX), height);
    for (const auto& bar : meter::thinned(session.barsInRange(beatOf(static_cast<float>(laneX)) - 1.0, beatOf(static_cast<float>(getWidth())) + 1.0), scale, 28))
    {
        g.setColour(palette::grid);
        g.drawVerticalLine(juce::roundToInt(xOf(bar.start)), 0.0f, static_cast<float>(height));
    }
    const auto events = shown();
    {
        const juce::Graphics::ScopedSaveState saved(g);
        g.reduceClipRegion(laneX, 0, std::max(0, getWidth() - laneX), height);
        // A non-zero range is tinted: up in accent, down in the MIDI hue, so a transposed passage reads at a glance.
        for (size_t i = 0; i < events.size(); ++i)
        {
            if (events[i].semitones == 0) continue;
            const auto x = xOf(events[i].start);
            const auto end = i + 1 < events.size() ? xOf(events[i + 1].start) : static_cast<float>(getWidth());
            g.setColour((events[i].semitones > 0 ? palette::accent : palette::midi).withAlpha(0.08f));
            g.fillRect(x, 0.0f, std::max(0.0f, end - x), static_cast<float>(height));
        }
        if (!session.transposeLaneCollapsed())
            for (const auto& e : events)
            {
                const auto box = boundsOf(e);
                const bool selected = holds(selection, e.id);
                const bool doomed = holds(erased, e.id);
                if (selected)
                {
                    g.setColour(palette::field);
                    g.fillRoundedRectangle(box, 2);
                }
                if (selected || doomed)
                {
                    g.setColour(doomed ? palette::danger : palette::text);
                    g.drawRoundedRectangle(box.reduced(0.5f), 2, doomed ? 1.5f : 1.0f);
                }
                g.setColour(palette::accent);
                g.fillRect(box.withWidth(2.0f));
                const auto offset = transpose::offsetText(e.semitones);
                const juce::Font bold(juce::FontOptions(12.0f, juce::Font::bold));
                const auto offsetWidth = juce::GlyphArrangement::getStringWidth(bold, offset);
                g.setColour(palette::text);
                g.setFont(bold);
                g.drawText(offset, box.withTrimmedLeft(7).withWidth(offsetWidth + 2), juce::Justification::centredLeft, false);
                g.setColour(palette::secondary);
                g.setFont(10.0f);
                g.drawText(keyText(e), box.withTrimmedLeft(7 + offsetWidth + 6), juce::Justification::centredLeft, false);
            }
        else
            for (const auto& e : events)
            {
                g.setColour(palette::accent);
                g.fillRect(xOf(e.start), 2.0f, 2.0f, static_cast<float>(height - 4));
            }
    }
    // Header in the track column, painted last so events never show through it.
    style::paintGlobalHeader(g, { viewX, 0, labelWidth, height }, style::Icon::transpose, "Transpose");
    juce::Path chevron;
    const float cx = static_cast<float>(viewX + 12), cy = std::min(height, 20) * 0.5f;
    if (session.transposeLaneCollapsed()) chevron.addTriangle(cx - 3, cy - 4, cx + 4, cy, cx - 3, cy + 4);
    else chevron.addTriangle(cx - 4, cy - 3, cx + 4, cy - 3, cx, cy + 4);
    g.setColour(hasKeyboardFocus(true) ? palette::accent : palette::text);
    g.fillPath(chevron);
    countOutOfRange();
    if (outOfRange > 0)
    {
        // Rule 5: sounding pitches outside 0–127 are not played; the header says how many are in view.
        g.setColour(palette::danger);
        g.setFont(style::font(style::metrics::small));
        g.drawText(juce::String(outOfRange) + (outOfRange == 1 ? " note" : " notes") + " out of range",
                   viewX + 110, 0, std::max(0, labelWidth - 118), std::min(height, 24), juce::Justification::centredRight, true);
    }
    g.setColour(palette::divider);
    g.drawHorizontalLine(height - 1, static_cast<float>(viewX), static_cast<float>(getWidth()));
    g.drawVerticalLine(viewX + labelWidth - 1, 0.0f, static_cast<float>(height));
}

void TransposeLane::mouseMove(const juce::MouseEvent& e)
{
    auto cursor = !inHeader(e.position) ? toolCursor : juce::MouseCursor(juce::MouseCursor::NormalCursor);
    if (!session.transposeLaneCollapsed() && e.position.y >= totalHeight() - 4) cursor = juce::MouseCursor::UpDownResizeCursor;
    else if (!inHeader(e.position) && tool == Tool::select && eventAt(e.position)) cursor = juce::MouseCursor::DraggingHandCursor;
    setMouseCursor(cursor);
    if (inHeader(e.position) && outOfRange > 0)
        setTooltip("Notes whose sounding pitch falls outside 0" + juce::String::fromUTF8("\xe2\x80\x93") + "127 are not played");
    else setTooltip({});
}

void TransposeLane::mouseDown(const juce::MouseEvent& e)
{
    if (isShowing()) grabKeyboardFocus();
    cancelGesture();
    down = last = e.position;
    if (!session.transposeLaneCollapsed() && e.position.y >= totalHeight() - 4 && e.mods.isLeftButtonDown() && !e.mods.isPopupMenu())
    {
        gesture = Gesture::resizeLane;
        resizeOriginal = session.transposeLaneHeight();
        return;
    }
    if (inHeader(e.position))
    {
        if (e.mods.isPopupMenu()) showHeaderMenu(e.getScreenPosition());
        else if (e.position.x < viewX + 22) toggleCollapsed();
        repaint();
        return;
    }
    original = session.transpositions();
    const auto hit = eventAt(e.position);
    if (e.mods.isPopupMenu())
    {
        if (hit)
        {
            if (!holds(selection, hit->id)) selection = { hit->id };
            repaint();
            showEventMenu(e.getScreenPosition());
        }
        else showEmptyMenu(snap(beatOf(e.position.x), false), e.getScreenPosition());
        return;
    }
    if (!e.mods.isLeftButtonDown()) return;
    if (tool == Tool::erase) { gesture = Gesture::erase; mouseDrag(e); return; }
    if (!hit)
    {
        if (!e.mods.isShiftDown()) selection.clear();
        // The Draw tool adds an event where it clicks, carrying the offset in force there.
        if (tool == Tool::draw) addAt(snap(beatOf(e.position.x), e.mods.isAltDown()));
        repaint();
        return;
    }
    const bool selected = holds(selection, hit->id);
    if (e.mods.isShiftDown() && selected) { std::erase(selection, hit->id); repaint(); return; }
    if (!selected)
    {
        if (!e.mods.isShiftDown()) selection.clear();
        selection.push_back(hit->id);
    }
    grabbed = hit->id;
    gesture = Gesture::move;
    repaint();
}

void TransposeLane::mouseDrag(const juce::MouseEvent& e)
{
    switch (gesture)
    {
        case Gesture::resizeLane:
            session.setTransposeLaneHeight(resizeOriginal + juce::roundToInt(e.position.y - down.y));
            if (onLayout) onLayout();
            return;
        case Gesture::move:
        {
            const auto grabbedEvent = std::find_if(original.begin(), original.end(), [this](const transpose::Event& ev) { return ev.id == grabbed; });
            if (grabbedEvent == original.end()) return;
            auto delta = snap(grabbedEvent->start + (e.position.x - down.x) / scale, e.mods.isAltDown()) - grabbedEvent->start;
            for (const auto& ev : original)
                if (holds(selection, ev.id)) delta = std::max(delta, -ev.start);
            auto moved = original;
            for (auto& ev : moved) if (holds(selection, ev.id)) ev.start += delta;
            transpose::sort(moved);
            preview = moved;
            break;
        }
        case Gesture::erase:
        {
            const juce::Line<float> path(last, e.position);
            for (const auto& ev : original)
                if ((boundsOf(ev).intersects(path) || boundsOf(ev).contains(e.position)) && !holds(erased, ev.id)) erased.push_back(ev.id);
            break;
        }
        case Gesture::none: return;
    }
    last = e.position;
    repaint();
}

void TransposeLane::mouseUp(const juce::MouseEvent&)
{
    const auto finished = std::exchange(gesture, Gesture::none);
    const auto moved = std::exchange(preview, std::nullopt);
    const auto doomed = std::exchange(erased, {});
    switch (finished)
    {
        case Gesture::move:
        {
            if (!moved) break;
            std::vector<transpose::Event> changed;
            for (const auto& ev : *moved)
                if (holds(selection, ev.id) && std::find(original.begin(), original.end(), ev) == original.end()) changed.push_back(ev);
            if (!changed.empty()) commit(session.updateTranspositions(changed, "Move transposition"));
            refresh();
            break;
        }
        case Gesture::erase:
            if (!doomed.empty())
            {
                std::erase_if(selection, [&doomed](int id) { return holds(doomed, id); });
                commit(session.removeTranspositions(doomed));
            }
            break;
        case Gesture::resizeLane: case Gesture::none: break;
    }
    repaint();
}

void TransposeLane::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (inHeader(e.position)) return;
    cancelGesture();
    if (const auto hit = eventAt(e.position)) { selection = { hit->id }; openEditor(hit->id); return; }
    addAt(snap(beatOf(e.position.x), e.mods.isAltDown()));
}

bool TransposeLane::keyPressed(const juce::KeyPress& key)
{
    if (gesture != Gesture::none && key == juce::KeyPress::escapeKey) { cancelGesture(); return true; }
    if (key == juce::KeyPress::escapeKey && !selection.empty()) { selection.clear(); repaint(); return true; }
    return onCommandKey && onCommandKey(key);
}

void TransposeLane::addAt(double beat)
{
    int id = 0;
    const auto result = session.addTransposition(beat, session.transpositionAt(beat), &id);
    if (result.wasOk()) selection = { id };
    commit(result);
}
void TransposeLane::addAtPlayhead()
{
    if (!session.transposeLaneShown()) { session.setTransposeLaneShown(true); if (onLayout) onLayout(); }
    addAt(std::max(0.0, playheadBeat));
}
void TransposeLane::editSelected()
{
    if (selection.size() != 1) { if (onError) onError("Select one transposition event first."); return; }
    openEditor(selection.front());
}
void TransposeLane::nudge(int delta)
{
    commit(session.nudgeTranspositions(selection, delta, playheadBeat));
    refresh();
}
void TransposeLane::deleteSelection()
{
    if (selection.empty()) { if (onError) onError("Select a transposition event first."); return; }
    const auto doomed = std::exchange(selection, {});
    commit(session.removeTranspositions(doomed));
}
void TransposeLane::toggleCollapsed()
{
    cancelGesture();
    session.setTransposeLaneCollapsed(!session.transposeLaneCollapsed());
    if (onLayout) onLayout();
    repaint();
}
void TransposeLane::toggleShown()
{
    cancelGesture();
    session.setTransposeLaneShown(!session.transposeLaneShown());
    if (onLayout) onLayout();
    if (onChanged) onChanged();
}
void TransposeLane::copySelection(bool cut)
{
    std::vector<transpose::Event> chosen;
    for (const auto& e : session.transpositions()) if (holds(selection, e.id)) chosen.push_back(e);
    if (chosen.empty()) { if (onError) onError("Select a transposition event first."); return; }
    const auto first = chosen.front().start;
    for (auto& e : chosen) e.start -= first;
    session.engineHost().clipboard->transpositions = chosen;
    if (cut) deleteSelection();
}
void TransposeLane::duplicateSelection()
{
    std::vector<transpose::Event> chosen;
    for (const auto& e : session.transpositions()) if (holds(selection, e.id)) chosen.push_back(e);
    if (chosen.empty()) { if (onError) onError("Select a transposition event first."); return; }
    // The copies follow the last selected event by the span of the selection (at least one grid step).
    const auto span = std::max(chosen.back().start - chosen.front().start, session.gridStep(chosen.back().start, scale));
    int next = 1;
    for (const auto& e : session.transpositions()) next = std::max(next, e.id + 1);
    std::vector<transpose::Event> added;
    std::vector<int> created;
    for (auto e : chosen) { e.start += span; e.id = next++; created.push_back(e.id); added.push_back(e); }
    const auto result = session.updateTranspositions(added, "Duplicate transposition");
    if (result.wasOk()) selection = created;
    commit(result);
}
void TransposeLane::pasteAtPlayhead()
{
    const auto& clipboard = session.engineHost().clipboard->transpositions;
    if (clipboard.empty()) return;
    int next = 1;
    for (const auto& e : session.transpositions()) next = std::max(next, e.id + 1);
    std::vector<transpose::Event> added;
    std::vector<int> created;
    for (auto e : clipboard) { e.start += std::max(0.0, playheadBeat); e.id = next++; created.push_back(e.id); added.push_back(e); }
    const auto result = session.updateTranspositions(added, "Paste transposition");
    if (result.wasOk()) selection = created;
    commit(result);
}

std::unique_ptr<juce::Component> TransposeLane::makeEditor(ProjectSession& s, const transpose::Event& e, int bar)
{
    return std::make_unique<TranspositionEditor>(s, e, bar);
}

void TransposeLane::openEditor(int id)
{
    const auto events = session.transpositions();
    const auto found = std::find_if(events.begin(), events.end(), [id](const transpose::Event& e) { return e.id == id; });
    if (found == events.end()) { if (onError) onError("Select a transposition event first."); return; }
    if (callout) callout->dismiss();
    const auto bars = session.barsInRange(found->start, found->start + 1.0e-3);
    auto editor = std::make_unique<TranspositionEditor>(session, *found, bars.empty() ? 1 : bars.front().number);
    juce::Component::SafePointer<TransposeLane> safe(this);
    editor->onCommit = [safe](const juce::Result& result) { if (safe) safe->commit(result); };
    const auto x = juce::roundToInt(xOf(found->start));
    const auto anchor = localAreaToGlobal(juce::Rectangle<int>(std::clamp(x, viewX + labelWidth, std::max(viewX + labelWidth, getWidth() - 20)),
                                                               0, 30, std::max(1, totalHeight())));
    auto* raw = editor.get();
    auto& box = juce::CallOutBox::launchAsynchronously(std::move(editor), anchor, nullptr);
    box.setLookAndFeel(&getLookAndFeel());
    callout = &box;
    raw->grabKeyboardFocus();
}

void TransposeLane::addMenuItem(juce::PopupMenu& menu, int id, const juce::String& text, bool enabled, bool ticked) const
{
    juce::PopupMenu::Item item(text);
    item.itemID = id;
    item.isEnabled = enabled;
    item.isTicked = ticked;
    if (text.startsWith("Delete") || text.startsWith("Reset")) item.colour = palette::danger;
    if (commandShortcut && id >= 1000) item.shortcutKeyDescription = commandShortcut(id);
    menu.addItem(std::move(item));
}
void TransposeLane::showEventMenu(juce::Point<int> screen)
{
    juce::PopupMenu menu;
    addMenuItem(menu, command::editTransposition, juce::String::fromUTF8("Edit Transposition…"), selection.size() == 1);
    addMenuItem(menu, command::transpositionUp, "Transpose Up a Semitone");
    addMenuItem(menu, command::transpositionDown, "Transpose Down a Semitone");
    menu.addSeparator();
    addMenuItem(menu, command::copy, "Copy");
    addMenuItem(menu, command::cutSelection, "Cut");
    addMenuItem(menu, command::duplicate, "Duplicate");
    addMenuItem(menu, command::deleteTransposition, "Delete Transposition Event");
    menu.setLookAndFeel(&getLookAndFeel());
    juce::Component::SafePointer<TransposeLane> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea({ screen.x, screen.y, 1, 1 }),
                       [safe](int choice) { if (safe && choice > 0 && safe->onCommand) safe->onCommand(choice); });
}
void TransposeLane::showEmptyMenu(double beat, juce::Point<int> screen)
{
    juce::PopupMenu menu;
    addMenuItem(menu, addHereAction, "Add Transposition Event Here");
    addMenuItem(menu, pasteHereAction, "Paste", canPaste());
    menu.setLookAndFeel(&getLookAndFeel());
    juce::Component::SafePointer<TransposeLane> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea({ screen.x, screen.y, 1, 1 }), [safe, beat](int choice)
    {
        if (!safe) return;
        if (choice == addHereAction) safe->addAt(beat);
        else if (choice == pasteHereAction)
        {
            const auto saved = safe->playheadBeat;
            safe->playheadBeat = beat;
            safe->pasteAtPlayhead();
            safe->playheadBeat = saved;
        }
    });
}
void TransposeLane::showHeaderMenu(juce::Point<int> screen)
{
    juce::PopupMenu menu;
    addMenuItem(menu, command::addTranspositionAtPlayhead, "Add Transposition Event at Playhead");
    addMenuItem(menu, command::collapseTransposeLane, "Collapse", true, session.transposeLaneCollapsed());
    addMenuItem(menu, command::showTransposeTrack, "Hide Transposition Lane");
    addMenuItem(menu, command::resetTransposition, juce::String::fromUTF8("Reset Transposition…"), !session.transpositions().empty());
    menu.setLookAndFeel(&getLookAndFeel());
    juce::Component::SafePointer<TransposeLane> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea({ screen.x, screen.y, 1, 1 }),
                       [safe](int choice) { if (safe && choice > 0 && safe->onCommand) safe->onCommand(choice); });
}
}
