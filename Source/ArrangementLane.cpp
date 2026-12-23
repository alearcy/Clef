#include "ArrangementLane.h"
#include "Commands.h"

namespace composer
{
using arrangementTrack::Block;
namespace
{
// A block without a colour of its own takes the kit's track hue of its id, like a marker lane.
juce::Colour colourOf(const Block& b)
{
    return b.colour.getAlpha() > 0 ? b.colour : style::colours::tracks[static_cast<size_t>(b.id) % style::colours::tracks.size()];
}
// Four bars of the meter map from `beat`: the length a new or inserted block takes.
double fourBarsFrom(const ProjectSession& session, double beat)
{
    const auto bars = session.barsInRange(beat, beat + 256);
    int counted = 0;
    for (const auto& bar : bars)
        if (bar.start > beat + 1.0e-6 && ++counted == 4) return bar.start - beat;
    return 16;
}
}

ArrangementLane::ArrangementLane(ProjectSession& s, double pixelsPerBeat) : session(s), scale(pixelsPerBeat)
{
    setTitle("Arrangement track");
    setDescription("Song-form blocks. Drag empty space to draw a block; drag a block to move it, with Alt to copy it; "
                   "drag an edge to resize; double-click to rename; right-click for colour, duplicate, delete and the playlist. "
                   "Welded blocks carry the parts inside them; loose blocks move alone.");
    setWantsKeyboardFocus(true);
}
void ArrangementLane::setView(int width, int x, double offset)
{
    if (labelWidth == width && viewX == x && axisOffset == offset) return;
    labelWidth = width;
    viewX = x;
    axisOffset = offset;
    positionEditor();
    repaint();
}
void ArrangementLane::setScale(double pixelsPerBeat) { scale = pixelsPerBeat; repaint(); }
void ArrangementLane::setPlayhead(double beat)
{
    if (beat == playheadBeat) return;
    repaint(juce::Rectangle<float>(xOf(playheadBeat) - 5, 0, 10, static_cast<float>(getHeight())).getSmallestIntegerContainer());
    playheadBeat = beat;
    repaint(juce::Rectangle<float>(xOf(playheadBeat) - 5, 0, 10, static_cast<float>(getHeight())).getSmallestIntegerContainer());
}
void ArrangementLane::refresh()
{
    gesture = Gesture::none;
    const auto blocks = session.arrangementBlocks();
    if (std::none_of(blocks.begin(), blocks.end(), [this](const auto& b) { return b.id == selected; })) selected = 0;
    positionEditor();
    repaint();
}
void ArrangementLane::select(int id) { selected = id; repaint(); }
void ArrangementLane::apply(const juce::Result& result)
{
    if (result.failed()) { if (onError) onError(result.getErrorMessage()); refresh(); return; }
    refresh();
    if (onChanged) onChanged();
}
std::optional<Block> ArrangementLane::blockAt(float x) const
{
    for (const auto& b : session.arrangementBlocks())
        if (x >= xOf(b.start) && x < xOf(b.end)) return b;
    return {};
}
ArrangementLane::Gesture ArrangementLane::edgeAt(const Block& b, float x) const
{
    if (std::abs(x - xOf(b.start)) <= 4) return Gesture::resizeStart;
    if (std::abs(x - xOf(b.end)) <= 4) return Gesture::resizeEnd;
    return Gesture::move;
}
juce::Rectangle<float> ArrangementLane::boundsOf(const Block& b) const
{
    return { xOf(b.start), 2.0f, static_cast<float>(std::max(2.0, b.length() * scale)), height - 4.0f };
}

void ArrangementLane::paint(juce::Graphics& g)
{
    const int laneX = viewX + labelWidth;
    g.setColour(palette::globalLane);
    g.fillRect(laneX, 0, std::max(0, getWidth() - laneX), height);
    {
        const juce::Graphics::ScopedSaveState saved(g);
        g.reduceClipRegion(laneX, 0, std::max(0, getWidth() - laneX), height);
        auto blocks = session.arrangementBlocks();
        if (gesture != Gesture::none && ghost.end > ghost.start)
        {
            if (gesture == Gesture::create || copying) blocks.push_back(ghost);
            else for (auto& b : blocks) if (b.id == ghost.id) b = ghost;
        }
        g.setFont(11.0f);
        for (const auto& b : blocks)
        {
            const auto box = boundsOf(b);
            const auto colour = colourOf(b);
            g.setColour(colour.withAlpha(b.id == 0 || (copying && b.id == ghost.id && b == ghost) ? 0.45f : 0.85f));
            g.fillRoundedRectangle(box, 2);
            g.setColour(foregroundOn(colour));
            g.drawText(b.name, box.reduced(5, 0), juce::Justification::centredLeft, true);
            if (b.id == selected && b.id != 0)
            {
                g.setColour(palette::accent);
                g.drawRoundedRectangle(box.reduced(0.5f), 2, 1.5f);
            }
        }
    }
    // Header in the track column, like the marker lanes: name, then the weld and playlist switches
    // and the add button, right-aligned.
    // The kit centres a header's caption on its first 20 px; this lane is 24 high, so the caption
    // starts 2 px down to sit on the lane's centre line with the chips and the "+".
    g.setColour(palette::globalHeader);
    g.fillRect(viewX, 0, labelWidth, height);
    style::paintGlobalHeader(g, { viewX, (height - 20) / 2, labelWidth - 88, 20 }, style::Icon::arrangement, "Arrangement");
    const auto chip = [&](juce::Rectangle<int> area, bool on)
    {
        if (on) { g.setColour(palette::accent); g.fillRoundedRectangle(style::controlBody(area).toFloat(), 3); }
        else style::paintControlBody(g, area, palette::field);
        return on ? foregroundOn(palette::accent) : palette::secondary;
    };
    const bool welded = session.arrangementWelded();
    const auto weldInk = chip(weldButton(), welded);
    style::drawIcon(g, welded ? style::Icon::chain : style::Icon::chainBroken,
                    style::controlBody(weldButton()).toFloat().withSizeKeepingCentre(16, 16), weldInk);
    g.setColour(chip(playlistButton(), playlistShown));
    g.setFont(float(style::metrics::small));
    g.drawText("LIST", style::captionBody(playlistButton()), juce::Justification::centred);
    style::drawIcon(g, style::Icon::plus, addButton().toFloat().withSizeKeepingCentre(12, 12), palette::secondary);
}

void ArrangementLane::mouseMove(const juce::MouseEvent& e)
{
    const auto b = e.position.x >= viewX + labelWidth ? blockAt(e.position.x) : std::nullopt;
    const auto edge = b ? edgeAt(*b, e.position.x) : Gesture::none;
    setMouseCursor(edge == Gesture::resizeStart || edge == Gesture::resizeEnd ? juce::MouseCursor::LeftRightResizeCursor
                   : e.position.x >= viewX + labelWidth ? toolCursor : juce::MouseCursor::NormalCursor);
}
void ArrangementLane::mouseDown(const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    gesture = Gesture::none;
    copying = false;
    down = e.position;
    if (e.position.x < viewX + labelWidth)
    {
        if (addButton().contains(e.getPosition()) && onCommand) onCommand(command::addArrangementBlock);
        else if (weldButton().contains(e.getPosition()) && onCommand) onCommand(command::toggleArrangementWeld);
        else if (playlistButton().contains(e.getPosition()) && onCommand) onCommand(command::togglePlaylistPanel);
        return;
    }
    const auto b = blockAt(e.position.x);
    if (e.mods.isPopupMenu())
    {
        if (b) { select(b->id); showBlockMenu(b->id, e.getScreenPosition()); }
        return;
    }
    if (b)
    {
        select(b->id);
        original = ghost = *b;
        gesture = edgeAt(*b, e.position.x);
        copying = gesture == Gesture::move && e.mods.isAltDown();
        return;
    }
    select(0);
    ghost = { 0, "Block " + juce::String(session.arrangementBlocks().size() + 1), {}, snap(beatOf(e.position.x), false), 0 };
    gesture = Gesture::create;
}
void ArrangementLane::mouseDrag(const juce::MouseEvent& e)
{
    const bool bypass = e.mods.isCommandDown();
    switch (gesture)
    {
        case Gesture::create:
        {
            const auto a = snap(beatOf(std::min(down.x, e.position.x)), bypass), b = snap(beatOf(std::max(down.x, e.position.x)), bypass);
            ghost.start = a;
            ghost.end = b;
            break;
        }
        case Gesture::move:
        {
            // Pulled out of the lane, the block becomes a playlist entry dragged to the panel.
            if (!copying && (e.position.y < -12 || e.position.y > height + 12))
                if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor(this))
                {
                    gesture = Gesture::none;
                    repaint();
                    container->startDragging(juce::String("arrangementBlock:") + juce::String(original.id), this);
                    return;
                }
            const auto start = snap(original.start + (e.position.x - down.x) / scale, bypass);
            ghost.start = start;
            ghost.end = start + original.length();
            break;
        }
        case Gesture::resizeStart: ghost.start = std::min(snap(beatOf(e.position.x), bypass), original.end - 1.0e-3); break;
        case Gesture::resizeEnd: ghost.end = std::max(snap(beatOf(e.position.x), bypass), original.start + 1.0e-3); break;
        case Gesture::none: return;
    }
    repaint();
}
void ArrangementLane::mouseUp(const juce::MouseEvent&)
{
    const auto done = gesture;
    gesture = Gesture::none;
    if (done == Gesture::none) return;
    if (done == Gesture::create)
    {
        if (ghost.end - ghost.start < 1.0e-3) { repaint(); return; }
        int created = 0;
        const auto result = session.addArrangementBlock(ghost.start, ghost.end, ghost.name, &created);
        if (result.wasOk()) selected = created;
        apply(result);
        return;
    }
    if (ghost == original) { repaint(); return; }
    if (done == Gesture::move) apply(session.moveArrangementBlock(original.id, ghost.start, copying));
    else apply(session.resizeArrangementBlock(original.id, ghost.start, ghost.end));
}
void ArrangementLane::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (e.position.x >= viewX + labelWidth && blockAt(e.position.x)) renameSelected();
}
bool ArrangementLane::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey && gesture != Gesture::none) { refresh(); return true; }
    if ((key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey) && selected != 0)
    {
        apply(session.deleteArrangementBlock(selected));
        return true;
    }
    return onCommandKey && onCommandKey(key);
}

void ArrangementLane::renameSelected() { beginRename(selected); }
void ArrangementLane::beginRename(int id)
{
    const auto blocks = session.arrangementBlocks();
    const auto found = std::find_if(blocks.begin(), blocks.end(), [id](const auto& b) { return b.id == id; });
    if (found == blocks.end()) return;
    select(id);
    renaming = id;
    if (onReveal) onReveal(found->start, found->end);
    editor.setText(found->name, false);
    editor.setDescription("Block name. Enter commits, Escape cancels, Tab moves to the next block.");
    addAndMakeVisible(editor);
    positionEditor();
    if (isShowing()) editor.grabKeyboardFocus();
    editor.selectAll();
}
void ArrangementLane::positionEditor()
{
    if (!editor.isVisible()) return;
    const auto blocks = session.arrangementBlocks();
    const auto found = std::find_if(blocks.begin(), blocks.end(), [this](const auto& b) { return b.id == renaming; });
    if (found == blocks.end()) { editor.setVisible(false); renaming = 0; return; }
    const auto box = boundsOf(*found).getSmallestIntegerContainer();
    editor.setBounds(box.withWidth(std::max(box.getWidth(), 80)));
}
void ArrangementLane::finishRename(bool commit, int step)
{
    if (!editor.isVisible()) return;
    const auto id = renaming;
    const auto text = editor.getText();
    editor.setVisible(false);
    renaming = 0;
    auto blocks = session.arrangementBlocks();
    if (commit && text.trim().isNotEmpty())
    {
        const auto found = std::find_if(blocks.begin(), blocks.end(), [id](const auto& b) { return b.id == id; });
        if (found != blocks.end() && found->name != text.trim()) apply(session.renameArrangementBlock(id, text));
    }
    if (step == 0) { grabKeyboardFocus(); return; }
    const auto at = std::find_if(blocks.begin(), blocks.end(), [id](const auto& b) { return b.id == id; });
    if (at == blocks.end()) return;
    const auto index = static_cast<int>(at - blocks.begin()) + step;
    if (juce::isPositiveAndBelow(index, static_cast<int>(blocks.size()))) beginRename(blocks[static_cast<size_t>(index)].id);
    else grabKeyboardFocus();
}
bool ArrangementLane::Editor::keyPressed(const juce::KeyPress& key)
{
    if (key.getKeyCode() == juce::KeyPress::tabKey) { lane.finishRename(true, key.getModifiers().isShiftDown() ? -1 : 1); return true; }
    if (key == juce::KeyPress::returnKey) { lane.finishRename(true, 0); return true; }
    if (key == juce::KeyPress::escapeKey) { lane.finishRename(false, 0); return true; }
    return juce::TextEditor::keyPressed(key);
}
void ArrangementLane::showBlockMenu(int id, juce::Point<int> screen)
{
    juce::PopupMenu menu;
    menu.setLookAndFeel(&getLookAndFeel());
    const auto add = [&](int commandID, const juce::String& label)
    {
        juce::PopupMenu::Item item(label);
        item.itemID = commandID;
        if (commandShortcut) item.shortcutKeyDescription = commandShortcut(commandID);
        menu.addItem(std::move(item));
    };
    add(command::renameArrangementBlock, "Rename Block...");
    menu.addItem(98, "Block Colour...");
    menu.addItem(99, "Reset Block Colour");
    add(command::duplicateArrangementBlock, "Duplicate Block");
    add(command::insertArrangementBlock, "Insert Block at Playhead");
    add(command::appendBlockToPlaylist, "Add to Playlist");
    menu.addSeparator();
    add(command::deleteArrangementBlock, "Delete Block");
    juce::Component::SafePointer<ArrangementLane> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea({ screen.x, screen.y, 1, 1 }), [safe, id](int result)
    {
        if (!safe || result == 0) return;
        if (result == 99) { safe->apply(safe->session.setArrangementBlockColour(id, {})); return; }
        if (result == 98)
        {
            const auto blocks = safe->session.arrangementBlocks();
            const auto found = std::find_if(blocks.begin(), blocks.end(), [id](const auto& b) { return b.id == id; });
            if (found != blocks.end() && safe->onChooseColour)
                safe->onChooseColour("Block", colourOf(*found), [safe, id](juce::Colour colour)
                    { if (safe) safe->apply(safe->session.setArrangementBlockColour(id, colour)); });
            return;
        }
        safe->select(id);
        if (safe->onCommand) safe->onCommand(result);
    });
}
double arrangementBlockLength(const ProjectSession& session, double beat) { return fourBarsFrom(session, beat); }
}
