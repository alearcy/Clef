#include "ArrangementTimeline.h"


namespace composer
{
void Arrangement::Timeline::paintDragIndicator(juce::Graphics& g, int left)
{
    if (browserDrop && browserTargetRow >= 0)
    {
        g.setColour(palette::accent.withAlpha(0.8f));
        g.drawRect(juce::Rectangle<int>(left, top(browserTargetRow), labelWidth, height(browserTargetRow)).toFloat().reduced(0.75f), 1.5f);
        return;
    }
    if ((!dragActive && !browserDrop) || dropRow < 0) return;
    if (dropIntoFolderRow >= 0 && dropIntoFolderRow < static_cast<int>(rows.size()))
    {
        const auto rowRect = juce::Rectangle<int>(left, top(dropIntoFolderRow), labelWidth, height(dropIntoFolderRow)).toFloat().reduced(1.0f);
        g.setColour(palette::accent.withAlpha(0.11f));
        g.fillRoundedRectangle(rowRect, 4.0f);
        g.setColour(palette::accent);
        g.drawRoundedRectangle(rowRect, 4.0f, 1.5f);
        const auto folderName = folderOf(rows[static_cast<size_t>(dropIntoFolderRow)].folderID).name;
        const auto pillText = "Into " + (folderName.isNotEmpty() ? folderName : juce::String("Folder"));
        const auto font = style::font(11.0f).boldened();
        g.setFont(font);
        const int pillWidth = std::min(labelWidth - 16, static_cast<int>(std::ceil(textWidth(font, pillText))) + 14);
        const int pillHeight = std::min(18, std::max(14, height(dropIntoFolderRow) - 6));
        const auto pill = juce::Rectangle<float>(rowRect.getRight() - static_cast<float>(pillWidth) - 6.0f,
                                                 rowRect.getCentreY() - static_cast<float>(pillHeight) * 0.5f,
                                                 static_cast<float>(pillWidth), static_cast<float>(pillHeight));
        g.setColour(palette::accent);
        g.fillRoundedRectangle(pill, static_cast<float>(pillHeight) * 0.5f);
        g.setColour(juce::Colours::white);
        g.drawText(pillText, pill.toNearestInt().reduced(5, 0), juce::Justification::centred, true);
        return;
    }
    const int y = dropRow >= pinnedStart ? std::min(normalContentBottom(), pinnedTop()) : top(dropRow);
    const int indent = dropDepth * indentStep;
    const int lineLeft = left + indent;
    const int lineWidth = std::max(12, labelWidth - indent);
    g.setColour(palette::accent);
    g.fillEllipse(static_cast<float>(lineLeft), static_cast<float>(y) - 3.5f, 7.0f, 7.0f);
    g.fillRect(lineLeft + 3, y - 1, lineWidth - 3, 2);
}

juce::Point<float> Arrangement::Timeline::scrollTrackDrag(juce::Point<float> point)
{
    constexpr float edge = 24.0f;
    // The sticky blocks cover the rows under them, so the scrolling rows show between the two.
    const auto rowsBottom = [this]
    {
        const int visible = owner.viewport.getViewPositionY() + owner.viewport.getMaximumVisibleHeight();
        return static_cast<float>(pinnedStart < static_cast<int>(rows.size()) ? std::min(visible, pinnedTop()) : visible);
    };
    const int view = owner.viewport.getViewPositionY();
    const int limit = std::max(0, getHeight() - owner.viewport.getMaximumVisibleHeight());
    const float above = static_cast<float>(topBlockBottom()) + edge - point.y, below = point.y - rowsBottom() + edge;
    const auto step = [](float past) { return std::clamp(juce::roundToInt(past * 0.3f), 2, 24); }; // faster further out
    const int next = below > 0 ? std::min(limit, view + step(below)) : above > 0 ? std::max(0, view - step(above)) : view;
    if (next == view) return point;
    owner.viewport.setViewPosition(owner.viewport.getViewPositionX(), next);
    point.y += static_cast<float>(next - view);
    if (below > 0 && next < limit) point.y = std::min(point.y, rowsBottom() - 1.0f);
    if (below <= 0 && next > 0) point.y = std::max(point.y, static_cast<float>(topBlockBottom()));
    return point;
}

void Arrangement::Timeline::finishTrackDrag()
{
    beginDragAutoRepeat(0);
    const bool active = dragActive;
    const auto target = draggedTrack;
    const auto movedFolder = draggedFolder;
    const int index = dropTrackIndex;
    const auto folder = dropFolder;
    const auto beforeFolder = dropBeforeFolder;
    dragArmed = dragActive = false;
    draggedTrack = {};
    draggedFolder.clear();
    dropRow = dropIntoFolderRow = -1;
    dropDepth = 0;
    dropBeforeFolder.clear();
    if (active && movedFolder.isNotEmpty() && index >= 0)
        owner.apply(owner.session.placeFolder(movedFolder, index, folder, beforeFolder));
    else if (active && target.isValid() && index >= 0)
    {
        // A track dragged from a multi-track selection carries every selected track with it.
        const auto& selected = owner.session.selectedTrackIdentities();
        const bool inSelection = std::find(selected.begin(), selected.end(), target) != selected.end();
        owner.apply(inSelection && selected.size() > 1 ? owner.session.placeTracks(selected, index, folder)
                                                       : owner.session.placeTrack(target, index, folder));
    }
    repaint();
}

bool Arrangement::Timeline::wheelInline(juce::Point<float> position, const juce::MouseWheelDetails& wheel)
{
    if (std::abs(wheel.deltaY) <= std::abs(wheel.deltaX)) return false;
    int track = -1;
    if (const auto part = inlineAreaAt(position)) track = part->track;
    else if (const int r = rowAt(position.y); r >= 0 && !rows[static_cast<size_t>(r)].isFolder
             && keybedWidthFor(rows[static_cast<size_t>(r)].track) > 0)
    {
        const auto right = static_cast<float>(owner.viewport.getViewPositionX() + labelWidth);
        if (position.x >= right - inlineKeybedWidth - 1 && position.x < right) track = rows[static_cast<size_t>(r)].track;
    }
    if (track < 0 || noteGesture != NoteGesture::none) return track >= 0;
    wheelRemainder += wheel.deltaY * 8.0f; // the same direction the rows scroll: down shows lower pitches
    const int steps = static_cast<int>(wheelRemainder);
    if (steps == 0) return true;
    wheelRemainder -= static_cast<float>(steps);
    const auto fitted = trackAxis(track);
    const auto moved = inlineNotes::scrolled(fitted, steps);
    const auto id = owner.session.trackIdentity(track);
    const auto offset = pitchOffset(track) + moved.low - fitted.low;
    std::erase_if(pitchOffsets, [&id](const auto& entry) { return entry.first == id; });
    if (offset != 0) pitchOffsets.emplace_back(id, offset);
    repaint();
    return true;
}

auto Arrangement::Timeline::trackAxis(int track) const -> inlineNotes::Axis
{
    if (noteGesture != NoteGesture::none && track == notePart.track) return noteAxis;
    std::vector<NoteEdit> notes;
    for (const auto& part : owner.session.parts())
        if (part.track == track)
            for (const auto& note : owner.session.notes(part.identity))
                if (note.value.start < part.length) notes.push_back(note);
    return inlineNotes::scrolled(inlineNotes::fit(notes), pitchOffset(track));
}

void Arrangement::Timeline::paintInlineKeybeds(juce::Graphics& g, int left)
{
    for (int r = 0; r < static_cast<int>(rows.size()); ++r)
    {
        const auto& row = rows[static_cast<size_t>(r)];
        if (row.isFolder || keybedWidthFor(row.track) == 0 || (paintingTopBlock && r >= topEnd)) continue;
        const auto layout = inlineNotes::layout(previewBounds({ 0.0f, top(r) + 3.0f, 1.0f, height(r) - 6.0f }), 1,
                                                trackAxis(row.track), velocityHeightFor(row.track));
        const juce::Rectangle<int> area(left + labelWidth - inlineKeybedWidth - 1, juce::roundToInt(layout.notes.getY()),
                                        inlineKeybedWidth, juce::roundToInt(layout.notes.getHeight()));
        style::paintKeybed(g, area, layout.axis.low, layout.axis.high, layout.rowPixels(), {}, palette::accent, -1, true);
        // D49: the velocity lane's range beside it, top to bottom.
        if (layout.velocity.getHeight() >= 22)
        {
            const auto lane = layout.velocity.withX(static_cast<float>(area.getX())).withWidth(static_cast<float>(area.getWidth()));
            g.setColour(palette::secondary);
            g.setFont(float(style::metrics::small));
            g.drawText("127", lane.withHeight(10), juce::Justification::centredRight, false);
            g.drawText("1", lane.withTrimmedTop(lane.getHeight() - 10), juce::Justification::centredRight, false);
        }
    }
}

auto Arrangement::Timeline::inlineNoteAt(const PartInfo& part, juce::Point<float> position) const -> std::optional<NoteHit>
{
    const auto layout = inlineLayout(part);
    if (!layout.notes.contains(position)) return {};
    const auto notes = inlineNotesOf(part);
    for (auto it = notes.rbegin(); it != notes.rend(); ++it)
    {
        const auto rect = layout.note(it->value);
        if (!rect.expanded(0, layout.row() < 4 ? 2.0f : 0.0f).contains(position)) continue;
        const auto handle = std::min(7.0f, rect.getWidth() * 0.4f);
        return NoteHit { *it, rect, position.x <= rect.getX() + handle, position.x >= rect.getRight() - handle };
    }
    return {};
}

auto Arrangement::Timeline::inlineNotesOf(const PartInfo& part) const -> std::vector<NoteEdit>
{
    auto notes = owner.session.notes(part.identity);
    if (noteGesture != NoteGesture::none && part.identity == notePart.identity)
        for (const auto& edit : notePreviewEdits)
        {
            // D156: a copy shows beside its original, as a note being drawn does.
            if (noteGesture == NoteGesture::copy) { notes.push_back({ {}, edit.value }); continue; }
            const auto at = std::find_if(notes.begin(), notes.end(), [&](const auto& n)
                                         { return edit.identity.isValid() && n.identity == edit.identity; });
            if (at != notes.end()) *at = edit; else notes.push_back(edit);
        }
    std::erase_if(notes, [&](const auto& n) { return n.value.start >= part.length || n.value.start + n.value.duration <= 0; });
    return notes;
}

void Arrangement::Timeline::paintInline(juce::Graphics& g, const PartInfo& part, juce::Colour colour)
{
    const auto layout = inlineLayout(part);
    const auto ink = foregroundOn(colour);
    const auto selection = noteSelection();
    const auto& area = layout.notes;
    // The piano-roll grid in miniature: black-key rows recessed, octave seams, grid and bar lines.
    for (int pitch = layout.axis.low; pitch <= layout.axis.high; ++pitch)
    {
        const auto y = area.getY() + (layout.axis.high - pitch) * layout.row();
        if (style::isBlackKey(pitch))
        {
            g.setColour(juce::Colours::black.withAlpha(0.12f));
            g.fillRect(area.getX(), y, area.getWidth(), layout.row());
        }
        if (pitch % 12 == 0 && layout.row() >= 3)
        {
            g.setColour(ink.withAlpha(0.18f));
            g.fillRect(area.getX(), y + layout.row() - 1, area.getWidth(), 1.0f);
        }
    }
    const auto end = part.start + part.length;
    if (owner.session.gridStep(part.start, scale) * scale >= 4)
    {
        g.setColour(ink.withAlpha(0.08f));
        for (const auto beat : owner.session.gridLines(part.start, end, scale))
            g.fillRect(layout.xOf(beat - part.start), area.getY(), 1.0f, area.getHeight());
    }
    g.setColour(ink.withAlpha(0.25f));
    for (const auto& bar : meter::thinned(owner.session.barsInRange(part.start, end), scale, 8))
        if (bar.start > part.start)
            g.fillRect(layout.xOf(bar.start - part.start), area.getY(), 1.0f, area.getHeight());
    // Notes as in the editor: the shared selection colour, names when there is room, edge handles.
    // Notes scrolled out of the rows stay out: they never spill into the velocity lane.
    const auto notes = inlineNotesOf(part);
    {
        juce::Graphics::ScopedSaveState rowsOnly(g);
        g.reduceClipRegion(area.getSmallestIntegerContainer());
        for (const auto& note : notes)
        {
            const auto rect = layout.note(note.value);
            if (contains(noteErase, note.identity) && noteGesture == NoteGesture::erase)
            {
                g.setColour(palette::danger);
                g.fillRect(rect);
                continue;
            }
            const bool selected = contains(selection, note.identity) || !note.identity.isValid();
            // Composer, 2026-11-13: white means selected, as the roll's outline; no oxblood on notes.
            // The other notes keep the part's ink a little dimmer so the white reads.
            const auto fill = selected ? style::colours::capLight : ink.withAlpha(0.6f);
            g.setColour(fill);
            g.fillRoundedRectangle(rect, layout.row() >= 6 ? static_cast<float>(style::metrics::controlRadius) : 0.0f);
            if (selected && foregroundOn(colour) == juce::Colours::black && layout.row() >= 3)
            {
                // White alone is lost on a pale ground, which every selected part has.
                g.setColour(ink);
                g.drawRoundedRectangle(rect.reduced(0.5f), layout.row() >= 6 ? static_cast<float>(style::metrics::controlRadius) : 0.0f, 1.0f);
            }
            const auto text = foregroundOn(selected ? style::colours::capLight : ink);
            if (rect.getWidth() > 28 && layout.row() >= 10) // lower rows have no room for the name
            {
                g.setColour(text);
                g.setFont(float(style::metrics::small));
                g.drawText(style::pitchName(note.value.pitch), rect.reduced(3, 0), juce::Justification::centredLeft, false);
            }
            if (selected && rect.getWidth() > 10 && layout.row() >= 6)
            {
                g.setColour(text.withAlpha(0.9f));
                g.fillRect(rect.getX() + 2.0f, rect.getY() + 2, 1.5f, rect.getHeight() - 4);
                g.fillRect(rect.getRight() - 3.5f, rect.getY() + 2, 1.5f, rect.getHeight() - 4);
            }
        }
    }
    if (!layout.velocity.isEmpty())
    {
        g.setColour(palette::background.withAlpha(0.3f));
        g.fillRect(layout.velocity);
        for (const auto& note : notes)
        {
            const auto x = layout.xOf(note.value.start), y = layout.velocityY(note.value.velocity);
            const bool selected = contains(selection, note.identity);
            g.setColour(selected ? palette::selection : ink.withAlpha(0.7f));
            g.fillRect(x, y, 2.0f, layout.velocity.getBottom() - y);
            g.fillEllipse(x - 2.0f, y - 3.0f, 6.0f, 6.0f);
        }
        for (const auto& note : notes)
            if (note.identity.isValid() && note.identity == shownVelocity && !velocityField.isVisible())
                velocity::paintBubble(g, { layout.xOf(note.value.start) + 1, layout.velocityY(note.value.velocity) },
                                      note.value.velocity, bounds(part).getIntersection(layout.velocity.withTop(layout.notes.getY())));
    }
    if (noteGesture == NoteGesture::lasso && part.identity == notePart.identity && !noteLasso.isEmpty())
        style::paintRangeOverlay(g, noteLasso, true);
}

auto Arrangement::Timeline::velocityDotAt(const PartInfo& part, juce::Point<float> position) const -> std::optional<NoteEdit>
{
    const auto layout = inlineLayout(part);
    if (layout.velocity.isEmpty() || !layout.velocity.expanded(0, 4).contains(position)) return {};
    float best = 8;
    std::optional<NoteEdit> found;
    for (const auto& note : inlineNotesOf(part))
        if (const auto d = position.getDistanceFrom({ layout.xOf(note.value.start), layout.velocityY(note.value.velocity) }); d < best)
        { best = d; found = note; }
    return found;
}

void Arrangement::Timeline::hoverVelocity(juce::Point<float> position)
{
    if (noteGesture != NoteGesture::none) return;
    const auto part = inlineAreaAt(position);
    const auto dot = part ? velocityDotAt(*part, position) : std::nullopt;
    const auto id = dot ? dot->identity : juce::ValueTree();
    if (id == shownVelocity) return;
    shownVelocity = id;
    if (dot && owner.onReadout) owner.onReadout(velocity::readout({}, { *dot }));
    repaint();
}

void Arrangement::Timeline::editVelocity(const PartInfo& part, const NoteEdit& note)
{
    cancelNoteGesture();
    if (!owner.session.setActivePart(part.identity)) owner.session.selectPart(part.identity);
    std::vector<NoteEdit> selected;
    const auto selection = noteSelection();
    for (const auto& n : inlineNotesOf(part)) if (contains(selection, n.identity)) selected.push_back(n);
    velocityEditing = velocity::targets(selected, note);
    velocityPart = part;
    std::vector<juce::ValueTree> ids;
    for (const auto& n : velocityEditing) ids.push_back(n.identity);
    selectNotes(ids);
    shownVelocity = {};
    const auto layout = inlineLayout(part);
    velocityField.open({ layout.xOf(note.value.start) + 1,
                         std::clamp(layout.velocityY(note.value.velocity), layout.velocity.getY() + 10, layout.velocity.getBottom() - 10) },
                       note.value.velocity);
}

void Arrangement::Timeline::beginNoteGesture(const PartInfo& part, const juce::MouseEvent& e)
{
    // The edited part becomes the active part, so the MIDI editor shows the same notes.
    if (!owner.session.setActivePart(part.identity)) owner.session.selectPart(part.identity);
    partKeyboardTarget = true;
    if (owner.onChanged) owner.onChanged();
    // Selecting refreshed the window and cancelled gestures; arm the note gesture afterwards.
    noteKeyboardTarget = true;
    notePart = part;
    noteAxis = trackAxis(part.track);
    noteDown = noteLast = e.position;
    noteStarting.clear(); notePreviewEdits.clear(); noteErase.clear(); noteLasso = {};
    const auto layout = inlineLayout(part);
    const auto notes = inlineNotesOf(part);
    auto selection = noteSelection();
    if (!layout.velocity.isEmpty() && std::abs(e.position.y - layout.velocity.getY()) <= 3.0f)
    {
        // The lane's top edge resizes it, like a lane header in the editor: up grows it.
        laneStart = lanePreview = juce::roundToInt(layout.velocity.getHeight());
        noteGesture = NoteGesture::laneResize;
        return;
    }
    if (layout.velocity.contains(e.position))
    {
        // As in the editor: grab the nearest dot; its note joins (or becomes) the selection and
        // the drag moves every selected velocity of the part by the same amount.
        const auto dot = velocityDotAt(part, e.position);
        if (!dot) return;
        const auto found = dot->identity;
        shownVelocity = found;
        if (!contains(selection, found)) { selection = { found }; selectNotes(selection); }
        for (const auto& note : notes) if (contains(selection, note.identity)) noteStarting.push_back(note);
        noteGesture = NoteGesture::velocity;
        return;
    }
    if (owner.tool == Arrangement::Tool::erase)
    {
        noteGesture = NoteGesture::erase;
        collectNoteErase(e.position);
        return;
    }
    if (const auto hit = owner.tool != Arrangement::Tool::paint ? inlineNoteAt(part, e.position) : std::nullopt)
    {
        const auto& id = hit->note.identity;
        if (quickModifier(e.mods))
        {
            // D156: a drag copies the note, or the selection it belongs to; a click toggles it on release.
            if (!contains(selection, id)) noteStarting = { hit->note };
            else for (const auto& note : notes) if (contains(selection, note.identity)) noteStarting.push_back(note);
            noteAnchor = hit->note.value;
            noteCopyPressed = id;
            noteCopyMoved = false;
            noteGesture = NoteGesture::copy;
            setMouseCursor(juce::MouseCursor::CopyingCursor);
            return;
        }
        if (e.mods.isShiftDown() && contains(selection, id))
        {
            std::erase(selection, id);
            selectNotes(selection);
            return;
        }
        if (!contains(selection, id))
        {
            if (!e.mods.isShiftDown()) selection.clear();
            selection.push_back(id);
            selectNotes(selection);
        }
        noteAnchor = hit->note.value;
        for (const auto& note : notes) if (contains(selection, note.identity)) noteStarting.push_back(note);
        noteGesture = hit->start ? NoteGesture::resizeStart : hit->end ? NoteGesture::resize : NoteGesture::move;
        return;
    }
    const int pitch = std::clamp(layout.pitchAt(e.position.y), layout.axis.low, layout.axis.high);
    if (owner.tool == Arrangement::Tool::paint && !e.mods.isShiftDown())
    {
        noteGesture = NoteGesture::paint;
        paintAnchor = cellAt(e.position.x, e.mods.isAltDown());
        paintPitchRow = pitch;
        extendNotePaint(e.position.x, e.mods.isAltDown());
        return;
    }
    if ((owner.tool == Arrangement::Tool::draw || quickModifier(e.mods)) && !e.mods.isShiftDown())
    {
        setMouseCursor(style::toolCursor(style::Icon::draw));
        // As in the editor: the press places the note, dragging before release sets its length.
        const auto length = owner.noteLength ? owner.noteLength(false) : 1.0;
        noteAnchor = { std::min(cellAt(e.position.x, e.mods.isAltDown()), part.length - 1.0 / 960.0), length, pitch, 80 };
        notePreviewEdits = { { {}, noteAnchor } };
        selectNotes({});
        noteGesture = NoteGesture::draw;
        return;
    }
    noteBase = e.mods.isShiftDown() ? selection : std::vector<juce::ValueTree>{};
    selectNotes(noteBase);
    noteGesture = NoteGesture::lasso;
}

void Arrangement::Timeline::extendNotePaint(float x, bool bypass)
{
    const auto length = owner.noteLength ? owner.noteLength(true) : 1.0;
    if (length <= 0) return;
    const auto start = paintStepStart(paintAnchor, cellAt(x, bypass), length);
    if (start < 0 || start >= notePart.length) return;
    for (const auto& note : notePreviewEdits)
        if (std::abs(note.value.start - start) < 1.0e-9) return;
    notePreviewEdits.push_back({ {}, { start, length, paintPitchRow, 80 } });
    repaint();
}

void Arrangement::Timeline::collectNoteErase(juce::Point<float> position)
{
    const auto layout = inlineLayout(notePart);
    if (!layout.notes.contains(position)) return;
    for (const auto& note : inlineNotesOf(notePart))
        if (layout.note(note.value).expanded(0, layout.row() < 4 ? 2.0f : 0.0f).contains(position)
            && !contains(noteErase, note.identity))
            noteErase.push_back(note.identity);
    repaint();
}

void Arrangement::Timeline::dragVelocity(juce::Point<float> position)
{
    const auto layout = inlineLayout(notePart);
    int low = 127, high = 1;
    for (const auto& note : noteStarting) { low = std::min(low, note.value.velocity); high = std::max(high, note.value.velocity); }
    const int delta = std::clamp(juce::roundToInt((noteDown.y - position.y) * 127 / std::max(1.0f, layout.velocity.getHeight() - 2)),
                                 1 - low, 127 - high);
    notePreviewEdits = noteStarting;
    for (auto& note : notePreviewEdits) note.value.velocity += delta;
    if (owner.onReadout) owner.onReadout(velocity::readout(noteStarting, notePreviewEdits));
    repaint();
}

void Arrangement::Timeline::dragNoteGesture(const juce::MouseEvent& e)
{
    const bool alt = e.mods.isAltDown();
    const auto dx = (e.position.x - noteDown.x) / scale;
    switch (noteGesture)
    {
        case NoteGesture::copy:
            if (!noteCopyMoved && e.position.getDistanceFrom(noteDown) <= 2.0f) return;
            noteCopyMoved = true;
            [[fallthrough]];
        case NoteGesture::move:
        {
            const auto layout = inlineLayout(notePart);
            const int target = inlineNotes::reach(noteAxis, layout.pitchAt(e.position.y));
            notePreviewEdits = movedNotes(noteStarting, notePart.length, snapLocal(noteAnchor.start + dx, alt) - noteAnchor.start,
                                          target - noteAnchor.pitch, notePart.start);
            break;
        }
        case NoteGesture::resize:
        {
            const auto end = noteAnchor.start + noteAnchor.duration;
            notePreviewEdits = resizedNotes(noteStarting, notePart.length, snapLocal(end + dx, alt) - end);
            break;
        }
        case NoteGesture::resizeStart:
            notePreviewEdits = resizedNotesFromStart(noteStarting, notePart.length,
                                                     snapLocal(noteAnchor.start + dx, alt) - noteAnchor.start, notePart.start);
            break;
        case NoteGesture::lasso:
        {
            const auto layout = inlineLayout(notePart);
            noteLasso = juce::Rectangle<float>(noteDown, e.position).getIntersection(layout.notes);
            auto selection = noteBase;
            for (const auto& note : inlineNotesOf(notePart))
                if (layout.note(note.value).intersects(noteLasso) && !contains(selection, note.identity))
                    selection.push_back(note.identity);
            selectNotes(selection);
            break;
        }
        case NoteGesture::paint: extendNotePaint(e.position.x, alt); break;
        case NoteGesture::draw:
        {
            // A jitter of a few pixels keeps the proposed length; past it the end follows the grid,
            // never shorter than one grid step (or one tick in Free/Alt).
            if (e.position.getDistanceFrom(noteDown) < 3.0f) break;
            const auto step = alt || owner.session.gridSetting().mode == grid::Mode::free
                ? 1.0 / 960.0 : owner.session.gridStep(notePart.start + noteAnchor.start, scale);
            notePreviewEdits.front().value.duration = std::max(step,
                snapLocal(inlineLayout(notePart).beatAt(e.position.x), alt) - noteAnchor.start);
            break;
        }
        case NoteGesture::erase: collectNoteErase(e.position); break;
        case NoteGesture::velocity: dragVelocity(e.position); break;
        case NoteGesture::laneResize:
            lanePreview = std::clamp(laneStart + juce::roundToInt(noteDown.y - e.position.y),
                                     ProjectSession::inlineVelocityMinimum, ProjectSession::inlineVelocityMaximum);
            break;
        case NoteGesture::none: break;
    }
    repaint();
}

void Arrangement::Timeline::commitNoteGesture()
{
    const auto gesture = noteGesture;
    const auto edits = toFrame(notePreviewEdits);
    const auto erased = noteErase;
    const auto lane = lanePreview;
    const auto pressed = noteCopyPressed;
    const bool placed = noteCopyMoved && !std::equal(notePreviewEdits.begin(), notePreviewEdits.end(), noteStarting.begin(), noteStarting.end(),
        [](const auto& a, const auto& b) { return a.value == b.value; });
    cancelNoteGesture();
    switch (gesture)
    {
        case NoteGesture::move: case NoteGesture::resize: case NoteGesture::resizeStart: case NoteGesture::velocity:
            if (!edits.empty()) owner.apply(owner.session.editNotes(edits));
            break;
        case NoteGesture::copy:
            if (!noteCopyMoved)
            {
                auto selection = noteSelection();
                if (contains(selection, pressed)) std::erase(selection, pressed); else selection.push_back(pressed);
                selectNotes(selection);
            }
            else if (placed)
            {
                std::vector<juce::ValueTree> added;
                const auto result = owner.session.duplicateNotes(edits, added);
                owner.apply(result);
                if (result.wasOk()) selectNotes(added);
            }
            break;
        case NoteGesture::draw:
        {
            std::vector<juce::ValueTree> added;
            const auto result = owner.session.addNotes({ edits.front().value }, added);
            owner.apply(result);
            if (result.wasOk())
            {
                if (owner.onDrawLength) owner.onDrawLength(edits.front().value.duration);
                selectNotes(added);
            }
            break;
        }
        case NoteGesture::paint:
        {
            std::vector<NoteValue> values;
            for (const auto& edit : edits) values.push_back(edit.value);
            std::vector<juce::ValueTree> added;
            const auto result = owner.session.addNotes(values, added);
            owner.apply(result);
            if (result.wasOk()) selectNotes(added);
            break;
        }
        case NoteGesture::erase:
            if (!erased.empty()) owner.apply(owner.session.deleteNotes(erased));
            break;
        case NoteGesture::laneResize:
            owner.session.setInlineVelocityHeight(owner.session.trackIdentity(notePart.track), lane);
            if (owner.onChanged) owner.onChanged();
            break;
        case NoteGesture::lasso: case NoteGesture::none: break;
    }
}

void Arrangement::Timeline::togglePart(const juce::ValueTree& identity)
{
    auto selection = owner.session.selectedArrangementParts();
    rangeAnchor = identity;
    if (const auto at = std::find(selection.begin(), selection.end(), identity); at != selection.end())
    {
        if (selection.size() == 1) return; // the selection never becomes empty
        selection.erase(at);
        const auto active = owner.session.selectedPart();
        owner.session.selectParts(selection, active == identity ? juce::ValueTree() : active);
        return;
    }
    selection.push_back(identity);
    owner.session.selectParts(selection, identity);
}

void Arrangement::Timeline::selectRange(const juce::ValueTree& identity)
{
    const auto parts = owner.session.parts();
    const auto find = [&parts](const juce::ValueTree& id) { return std::find_if(parts.begin(), parts.end(),
        [&id](const PartInfo& part) { return part.identity == id; }); };
    const auto from = find(rangeAnchor), to = find(identity);
    if (from == parts.end() || to == parts.end()) { owner.session.selectPart(identity); rangeAnchor = identity; return; }
    const auto start = std::min(from->start, to->start), end = std::max(from->start + from->length, to->start + to->length);
    const auto low = std::min(from->track, to->track), high = std::max(from->track, to->track);
    std::vector<juce::ValueTree> selection;
    for (const auto& part : parts)
        if (part.track >= low && part.track <= high && part.start < end && part.start + part.length > start)
            selection.push_back(part.identity);
    owner.session.selectParts(selection, identity);
}

auto Arrangement::Timeline::partEndAt(juce::Point<float> position) const -> std::optional<PartInfo>
{
    if (position.y < bodyTop()) return {};
    const auto parts = owner.session.parts();
    for (auto it = parts.rbegin(); it != parts.rend(); ++it)
    {
        const auto rect = bounds(*it);
        if (position.y < rect.getY() || position.y > rect.getBottom()) continue;
        if (position.x >= rect.getRight() - 6.0f && position.x <= rect.getRight() + 3.0f)
            return *it;
    }
    return {};
}

void Arrangement::Timeline::collectErase(juce::Point<float> position, bool begin)
{
    if (begin) eraseTargets.clear();
    if (const auto part = partAt(position))
        if (!isEraseTarget(part->identity))
        {
            eraseTargets.push_back(part->identity);
            repaint();
        }
}

std::vector<juce::ValueTree> Arrangement::Timeline::gestureParts(const PartInfo& pressed, Align align) const
{
    if (const auto selected = owner.session.selectedArrangementParts(); selected.size() > 1 && contains(selected, pressed.identity)) return selected;
    const auto& tracks = owner.session.selectedTrackIdentities();
    if (tracks.size() < 2 || !contains(tracks, owner.session.trackIdentity(pressed.track))) return { pressed.identity };
    const auto near = [](double a, double b) { return std::abs(a - b) < 1.0e-3; };
    std::vector<juce::ValueTree> result;
    for (const auto& part : owner.session.parts())
        if (contains(tracks, owner.session.trackIdentity(part.track)) && !owner.session.partFrozen(part.identity)
            && (align == Align::any || part.identity == pressed.identity
                || (align == Align::start ? near(part.start, pressed.start) : near(part.start + part.length, pressed.start + pressed.length))))
            result.push_back(part.identity);
    return result;
}

std::optional<ProjectSession::TrackSelection> Arrangement::Timeline::selectGestureParts(const PartInfo& pressed, const std::vector<juce::ValueTree>& parts)
{
    auto tracks = owner.session.trackSelectionState();
    const auto track = owner.session.trackIdentity(pressed.track);
    if (parts.size() > 1) owner.session.selectParts(parts, pressed.identity);
    else owner.session.selectPart(pressed.identity);
    if (tracks.tracks.size() < 2 || !contains(tracks.tracks, track)) return {};
    tracks.active = track;
    owner.session.restoreTrackSelection(tracks);
    return tracks;
}

void Arrangement::Timeline::beginCut(const juce::MouseEvent& e)
{
    partKeyboardTarget = true;
    cutTargets = cutTargetsAt(e.position);
    if (cutTargets.empty()) return;
    cutBeats = { cutBeatAt(e.position, e.mods.isAltDown()) };
    cutPointerX = e.position.x;
    cutting = true;
    repaint();
}

void Arrangement::Timeline::extendCut(const juce::MouseEvent& e)
{
    const bool alt = e.mods.isAltDown();
    const auto beat = cutBeatAt(e.position, alt), last = cutBeats.back();
    cutPointerX = e.position.x;
    const auto add = [this](double value)
    {
        if (cutBeats.size() < 512 && std::none_of(cutBeats.begin(), cutBeats.end(), [&](double b) { return std::abs(b - value) < 1.0e-6; }))
            cutBeats.push_back(value);
    };
    if (alt || owner.session.gridSetting().mode == grid::Mode::free || (atSampleDepth(beat) && cutsAudio(e.position)))
    { if (std::abs(beat - last) * scale >= 4.0) add(beat); }
    else
        for (const auto line : owner.session.gridLines(std::min(last, beat), std::max(last, beat), scale))
            if (line >= std::min(last, beat) - 1.0e-6 && line <= std::max(last, beat) + 1.0e-6) add(line);
    repaint();
}

void Arrangement::Timeline::paintCuts(juce::Graphics& g)
{
    if (owner.tool != Arrangement::Tool::cut) return;
    auto targets = cutTargets;
    auto beats = cutBeats;
    if (!cutting)
    {
        const auto point = getMouseXYRelative().toFloat();
        if (!isMouseOver()) return;
        targets = cutTargetsAt(point);
        beats = { cutBeatAt(point, juce::ModifierKeys::currentModifiers.isAltDown()) };
    }
    g.setColour(palette::accent);
    std::optional<std::pair<double, juce::Rectangle<float>>> chip;
    for (const auto& part : owner.session.parts())
    {
        if (!contains(targets, part.identity)) continue;
        const auto rect = bounds(part);
        for (const auto beat : beats)
            if (beat > part.start + 1.0e-6 && beat < part.start + part.length - 1.0e-6)
            {
                g.drawLine(xOfBeat(beat), rect.getY() - 1, xOfBeat(beat), rect.getBottom() + 1, 1.5f);
                if (part.audio && !chip && atSampleDepth(beat)) chip = std::pair { beat, rect };
            }
    }
    // D105 (mockup board 2): at sample depth the pointer shows as a dashed line beside the sample the cut lands
    // on, with the split position and its sample number in a chip.
    if (!chip || beats.empty()) return;
    const auto [beat, rect] = *chip;
    const auto pointer = cutting ? cutPointerX : getMouseXYRelative().toFloat().x;
    if (std::abs(pointer - xOfBeat(beat)) >= 1.0f)
    {
        const float dashes[] { 3.0f, 3.0f };
        g.setColour(palette::text.withAlpha(0.35f));
        g.drawDashedLine({ pointer, rect.getY(), pointer, rect.getBottom() }, dashes, 2, 1.0f);
    }
    paintFadeChip(g, xOfBeat(beat) + 8.0f, chipTop(rect, 21.0f),
        juce::String::fromUTF8("Split · ") + clockText(owner.session.secondsAtBeat(beat), 4) + juce::String::fromUTF8(" · ") + sampleText(beat));
}

void Arrangement::Timeline::beginGlue(juce::Point<float> at)
{
    partKeyboardTarget = true;
    glueCrossed.clear();
    glueStroke = { at };
    const auto part = partAt(at);
    glueWithSelection = part && contains(owner.session.selectedArrangementParts(), part->identity);
    gluing = true;
    collectGlue(at);
    repaint();
}

void Arrangement::Timeline::collectGlue(juce::Point<float> at)
{
    const auto top = partAt(at);
    if (!top) return;
    const auto add = [&](const PartInfo& part) { if (!contains(glueCrossed, part.identity)) glueCrossed.push_back(part.identity); };
    // The visible part first: of parts that start together, the first gives the glued part its name and colour.
    add(*top);
    // Covered muted pieces (what a recording replaced, D106) stay out: they do not sound, and gluing would lose them.
    const auto parts = owner.session.parts();
    for (auto it = parts.rbegin(); it != parts.rend(); ++it)
        if (it->track == top->track && !it->muted && bounds(*it).contains(at)) add(*it);
}

auto Arrangement::Timeline::glueTargets() const -> std::vector<juce::ValueTree>
{
    auto targets = glueCrossed;
    const auto parts = owner.session.parts();
    const auto infoOf = [&](const juce::ValueTree& id) { return std::find_if(parts.begin(), parts.end(), [&](const auto& p) { return p.identity == id; }); };
    if (glueWithSelection)
    {
        std::set<int> tracks;
        for (const auto& id : glueCrossed) if (const auto it = infoOf(id); it != parts.end()) tracks.insert(it->track);
        for (const auto& id : owner.session.selectedArrangementParts())
            if (const auto it = infoOf(id); it != parts.end() && tracks.count(it->track) && !contains(targets, id)) targets.push_back(id);
    }
    if (targets.size() == 1)
        if (const auto it = infoOf(targets.front()); it != parts.end())
        {
            // A click: the next part on the track, the one starting soonest at or after this one's start.
            const PartInfo* next = nullptr;
            for (const auto& p : parts)
                if (p.track == it->track && p.identity != it->identity && p.start > it->start + 1.0e-9 && (!next || p.start < next->start)) next = &p;
            if (next) targets.push_back(next->identity);
        }
    return targets;
}

void Arrangement::Timeline::paintGlue(juce::Graphics& g)
{
    if (!gluing) return;
    const auto targets = glueTargets();
    const auto parts = owner.session.parts();
    std::map<int, std::pair<juce::Rectangle<float>, int>> perTrack; // union of the crossed parts' bounds, count
    for (const auto& p : parts)
        if (contains(targets, p.identity))
        {
            auto& [box, count] = perTrack[p.track];
            box = count == 0 ? bounds(p) : box.getUnion(bounds(p));
            ++count;
        }
    const auto groups = owner.session.glueGroups(targets);
    const auto kindOf = [&](int track) -> std::optional<ProjectSession::GlueKind>
    {
        for (const auto& group : groups)
            if (group.track == owner.session.trackIdentity(track)) return group.kind;
        return std::nullopt;
    };
    g.setFont(style::font(11.0f));
    for (const auto& [track, entry] : perTrack)
    {
        const auto& [box, count] = entry;
        const auto kind = kindOf(track);
        if (kind)
        {
            // The span: what the glued part will cover, gaps included.
            const auto band = box.expanded(0, 3.0f);
            g.setColour(palette::accent.withAlpha(0.12f));
            g.fillRect(band);
            g.setColour(palette::accent);
            g.fillRect(band.withHeight(1.0f));
            g.fillRect(band.withTop(band.getBottom() - 1.0f));
        }
        const juce::String text = !kind ? juce::String("1 part crossed") + juce::String::fromUTF8(" \xc2\xb7 nothing to glue")
            : *kind == ProjectSession::GlueKind::midi ? juce::String::fromUTF8("\xe2\x86\x92 1 MIDI part")
            : *kind == ProjectSession::GlueKind::audio ? juce::String::fromUTF8("\xe2\x86\x92 1 audio part \xc2\xb7 rendered")
            : juce::String::fromUTF8("\xe2\x86\x92 asks \xc2\xb7 MIDI rendered with the audio");
        const auto width = static_cast<float>(juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), text)) + 16.0f;
        const auto chip = juce::Rectangle<float>(box.getRight() + 8.0f, box.getBottom() - 23.0f, width, 20.0f);
        g.setColour(palette::surface);
        g.fillRoundedRectangle(chip, 2.0f);
        g.setColour(kind ? palette::accent : palette::divider);
        g.drawRoundedRectangle(chip.reduced(0.5f), 2.0f, 1.0f);
        g.setColour(kind ? palette::text : palette::secondary);
        g.drawText(text, chip.toNearestInt(), juce::Justification::centred, false);
    }
    // The crossed parts, outlined.
    g.setColour(style::colours::capLight);
    for (const auto& p : parts)
        if (contains(targets, p.identity)) g.drawRoundedRectangle(bounds(p).reduced(0.75f), style::metrics::controlRadius, 1.5f);
    // The stroke and its start.
    if (glueStroke.empty()) return;
    juce::Path stroke;
    stroke.startNewSubPath(glueStroke.front());
    for (size_t i = 1; i < glueStroke.size(); ++i) stroke.lineTo(glueStroke[i]);
    g.setColour(palette::accent);
    g.strokePath(stroke, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.fillEllipse(juce::Rectangle<float>(7.0f, 7.0f).withCentre(glueStroke.front()));
}

void Arrangement::Timeline::beginPaint(juce::Point<float> position)
{
    const int track = trackAt(position.y);
    if (track < 0 || track >= owner.session.trackNames().size()
        || !owner.session.canAcceptMidiParts(owner.session.trackIdentity(track))) return;
    // Parts are painted bar-aligned and contiguous, so a stroke reads as one musical run.
    paintTrack = track;
    paintPreview = { { track, std::floor(beatAt(position.x) / barLength) * barLength, paintedLength } };
    painting = true;
    partKeyboardTarget = true;
}

void Arrangement::Timeline::extendPaint(float x)
{
    if (!painting || paintPreview.empty()) return;
    const auto beat = beatAt(x);
    bool changed = false;
    while (paintPreview.size() < 512 && paintPreview.back().start + paintPreview.back().length <= beat)
    {
        const auto end = paintPreview.back().start + paintPreview.back().length;
        paintPreview.push_back({ paintTrack, end, paintedLength });
        changed = true;
    }
    if (changed) repaint();
}

void Arrangement::Timeline::paintPendingParts(juce::Graphics& g) const
{
    for (const auto& spec : paintPreview)
    {
        PartInfo info;
        info.track = spec.track;
        info.start = spec.start;
        info.length = spec.length;
        const auto rect = bounds(info);
        g.setColour(palette::accent.withAlpha(0.20f));
        g.fillRoundedRectangle(rect, style::metrics::controlRadius);
        g.setColour(palette::accent);
        g.drawRoundedRectangle(rect.reduced(0.5f), style::metrics::controlRadius, 1);
    }
}

juce::AudioThumbnailBase* Arrangement::Timeline::thumbnailFor(const juce::File& file)
{
    const auto key = file.getFullPathName();
    if (auto found = thumbnails.find(key); found != thumbnails.end())
    {
        if (!thumbnailsOfMissingFiles.count(key) || !file.existsAsFile()) return found->second.get();
        thumbnails.erase(found);
        thumbnailsOfMissingFiles.erase(key);
    }
    if (!file.existsAsFile()) thumbnailsOfMissingFiles.insert(key);
    return thumbnails.emplace(key, owner.session.createWaveformThumbnail(file, *this)).first->second.get();
}

void Arrangement::Timeline::paintOverChildren(juce::Graphics& g)
{
    const auto view = owner.viewport.getViewArea();
    const int globalHeight = headerHeight() - style::trackBandHeight;
    style::paintPanelCorners(g, view.withHeight(globalHeight));
    style::paintPanelCorners(g, view.withTrimmedTop(globalHeight + style::timelineGap));
    // One playhead, over the sticky header lanes, the track band, the rows and the pinned block; it never
    // crosses the header column. The lanes draw none of their own.
    {
        const juce::Graphics::ScopedSaveState saved(g);
        const int laneX = owner.viewport.getViewPositionX() + labelWidth;
        g.reduceClipRegion(laneX, 0, std::max(0, getWidth() - laneX), getHeight());
        paintTimeline(g); // D113
        // D45: a marker's line runs unbroken from its marker lane through the chord, transpose and block lanes
        // and the track band to the rows below, where paintContent draws it under the overlays.
        if (markers.totalHeight() > 0)
        {
            const juce::Graphics::ScopedSaveState header(g);
            g.reduceClipRegion(0, markers.getY(), getWidth(), std::max(0, bodyTop() - markers.getY()));
            paintMarkerLines(g, static_cast<float>(markers.getY()), static_cast<float>(bodyTop()));
        }
        drawPlayhead(g, static_cast<float>(xOfBeatExact(playheadBeat)), static_cast<float>(owner.viewport.getViewPositionY()),
                     static_cast<float>(getHeight()), palette::accent);
    }
    const juce::Graphics::ScopedSaveState saved(g);
    g.reduceClipRegion(0, bodyTop(), getWidth(), std::max(0, getHeight() - bodyTop()));
    paintPendingImport(g);
    paintAudioDrop(g);
    paintTrimReadout(g);
    paintFadeOverlay(g); // D70
    paintStretchOverlay(g); // D71
    paintSlipOverlay(g); // D104
}

void Arrangement::Timeline::paintTrimReadout(juce::Graphics& g)
{
    if (!trimmingPart.isValid() || trimReadout.isEmpty()) return;
    for (auto part : owner.session.parts())
        if (part.identity == trimmingPart)
        {
            part.length = part.start + part.length - trimPreview;
            part.start = trimPreview;
            const auto rect = bounds(part);
            g.setFont(style::font(style::metrics::small));
            const int w = juce::roundToInt(juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), trimReadout)) + 12;
            const auto chip = juce::Rectangle<float>(rect.getX() + 6, rect.getY() - 21, static_cast<float>(w), 18.0f);
            g.setColour(palette::content);
            g.fillRoundedRectangle(chip, 2.0f);
            g.setColour(foregroundOn(palette::content));
            g.drawText(trimReadout, chip.toNearestInt(), juce::Justification::centred, false);
        }
}
}
