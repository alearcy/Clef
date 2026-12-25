#include "ArrangementTimeline.h"


namespace composer
{
Arrangement::Timeline::Timeline(Arrangement& a) : lane(a.session, a.session.viewZoom().arrangementPixelsPerBeat, rulerBase),
      markers(a.session, a.session.viewZoom().arrangementPixelsPerBeat),
      chords(a.session, a.session.viewZoom().arrangementPixelsPerBeat),
      transposition(a.session, a.session.viewZoom().arrangementPixelsPerBeat),
      blocks(a.session, a.session.viewZoom().arrangementPixelsPerBeat), scale(a.session.viewZoom().arrangementPixelsPerBeat), owner(a)
{
    setTitle("MIDI arrangement");
    setWantsKeyboardFocus(true);
    startTimerHz(25);
    setDescription("Select, Draw, Paint and Erase tools. Draw creates one part per click; Paint continues the run of parts while dragging; Erase removes every part the pointer crosses in one undoable step. Drag a track lower edge to resize; Escape cancels. Track Height presets and Increase/Decrease Track Height commands are keyboard-accessible via Commands and Keyboard. Click or drag the ruler to move the playhead; playback continues from the new position. Double-click a track name to edit inline; Enter commits, Escape cancels, Tab/Shift-Tab edits the next/previous track. Double-click empty track-column space to add a track. Shift-click headers to select a range; Delete removes selected tracks. Click a part for Copy, Rename Part, Open in Piano Roll, Duplicate and Delete shortcuts shown in its context menu. Rename Part edits the part name over its label; Enter commits, Escape cancels. Paste inserts on the selected track at the playhead.");
    addAndMakeVisible(divider);
    addAndMakeVisible(lane);
    lane.paintRuler = [this](juce::Graphics& g) { paintRuler(g); };
    lane.onLayout = [this] { updateHeight(); };
    lane.onChanged = [this] { if (owner.onChanged) owner.onChanged(); };
    lane.onError = [this](juce::String text) { if (owner.onError) owner.onError(text); };
    lane.onCommandKey = [this](const juce::KeyPress& key) { return owner.onCommandKey && owner.onCommandKey(key, false); };
    lane.commandShortcut = [this](int id) { return owner.commandShortcut ? owner.commandShortcut(id) : juce::String(); };
    addAndMakeVisible(markers);
    addChildComponent(blocks);
    blocks.onChanged = [this] { if (owner.onChanged) owner.onChanged(); };
    blocks.onError = [this](juce::String text) { if (owner.onError) owner.onError(text); };
    blocks.onCommand = [this](int id) { if (owner.onCommand) owner.onCommand(id); };
    blocks.onCommandKey = [this](const juce::KeyPress& key) { return owner.onCommandKey && owner.onCommandKey(key, false); };
    blocks.commandShortcut = [this](int id) { return owner.commandShortcut ? owner.commandShortcut(id) : juce::String(); };
    blocks.onReveal = [this](double start, double)
    {
        const auto x = xOfBeatExact(start);
        const int viewX = owner.viewport.getViewPositionX();
        if (x < viewX + labelWidth || x + 80 > viewX + owner.viewport.getMaximumVisibleWidth())
            owner.layoutAxis(x + axisOffset - labelWidth - 24);
    };
    blocks.onChooseColour = [this](const juce::String& what, juce::Colour initial, std::function<void(juce::Colour)> apply)
    { owner.chooseColour(what, initial, std::move(apply)); };
    // D06.1: the chord lane follows the marker lanes in the sticky header.
    addAndMakeVisible(chords);
    chords.onLayout = [this] { updateHeight(); };
    chords.onChanged = [this] { if (owner.onChanged) owner.onChanged(); };
    chords.onError = [this](juce::String text) { if (owner.onError) owner.onError(text); };
    chords.onCommandKey = [this](const juce::KeyPress& key) { return owner.onCommandKey && owner.onCommandKey(key, false); };
    chords.commandShortcut = [this](int id) { return owner.commandShortcut ? owner.commandShortcut(id) : juce::String(); };
    chords.onCommand = [this](int id) { if (owner.onCommand) owner.onCommand(id); };
    chords.onPreview = [this] { repaint(); };
    // D78: the Transpose lane follows the chord lane.
    addAndMakeVisible(transposition);
    transposition.onLayout = [this] { updateHeight(); };
    transposition.onChanged = [this] { chords.repaint(); repaint(); if (owner.onChanged) owner.onChanged(); };
    transposition.onError = [this](juce::String text) { if (owner.onError) owner.onError(text); };
    transposition.onCommandKey = [this](const juce::KeyPress& key) { return owner.onCommandKey && owner.onCommandKey(key, false); };
    transposition.commandShortcut = [this](int id) { return owner.commandShortcut ? owner.commandShortcut(id) : juce::String(); };
    transposition.onCommand = [this](int id) { if (owner.onCommand) owner.onCommand(id); };
    markers.onLayout = [this] { updateHeight(); };
    markers.onChanged = [this] { if (owner.onChanged) owner.onChanged(); };
    markers.onError = [this](juce::String text) { if (owner.onError) owner.onError(text); };
    markers.onCommandKey = [this](const juce::KeyPress& key) { return owner.onCommandKey && owner.onCommandKey(key, false); };
    markers.commandShortcut = [this](int id) { return owner.commandShortcut ? owner.commandShortcut(id) : juce::String(); };
    markers.onCommand = [this](int id) { if (owner.onCommand) owner.onCommand(id); };
    markers.onPreview = [this] { repaint(); };
    markers.onChooseColour = [this](const juce::String& what, juce::Colour initial, std::function<void(juce::Colour)> apply)
    { owner.chooseColour(what, initial, std::move(apply)); };
    // D101: the track band: search first, then the "+" creation menu.
    addAndMakeVisible(band);
    search.setTitle("Find track by name");
    search.onTextChange = [this] { applySearch(); };
    search.onEscape = [this] { grabKeyboardFocus(); };
    addAndMakeVisible(search);
    addButton.setTitle("Add track");
    addButton.setRestColour(style::colours::create);
    addButton.setWantsKeyboardFocus(false);
    addButton.onClick = [this] { owner.showAddTrackMenu(); };
    addAndMakeVisible(addButton);
    addChildComponent(nameEditor);
    addChildComponent(partNameEditor);
    addChildComponent(velocityField);
    velocityField.onCommit = [this](int value) { applyVelocityEntry(value); };
    velocityField.onClose = [this] { if (isShowing()) grabKeyboardFocus(); };
}

int Arrangement::Timeline::renameRow() const
{
    if (folderRenameTarget.isNotEmpty()) return rowOfFolder(folderRenameTarget);
    if (renameTake >= 0)
    {
        for (int r = 0; r < static_cast<int>(rows.size()); ++r)
            if (const auto& row = rows[static_cast<size_t>(r)]; row.takeLane() && row.take == renameTake
                && owner.session.trackIdentity(row.laneOf) == renameTarget)
                return r;
        return -1;
    }
    for (int i = 0; i < owner.session.trackNames().size(); ++i)
        if (owner.session.trackIdentity(i) == renameTarget) return rowOfTrack(i);
    return -1;
}

void Arrangement::Timeline::keepInFront()
{
    std::vector<juce::Component*> front { &lane, &blocks, &markers, &chords, &transposition, &band, &search, &addButton, &divider };
    if (nameEditor.isVisible()) front.push_back(&nameEditor);
    if (partNameEditor.isVisible()) front.push_back(&partNameEditor);
    const int first = getNumChildComponents() - static_cast<int>(front.size());
    bool held = first >= 0;
    for (size_t i = 0; held && i < front.size(); ++i) held = getChildComponent(first + static_cast<int>(i)) == front[i];
    if (!held) for (auto* child : front) child->toFront(false);
}

juce::String Arrangement::Timeline::shownHeaderIcon(int r) const
{
    if (!juce::isPositiveAndBelow(r, static_cast<int>(rows.size()))) return {};
    const auto& row = rows[static_cast<size_t>(r)];
    if (row.automationLane() || row.addLane || row.laneOf >= 0 || (!row.isFolder && row.track < 0)) return {};
    if (!trackIcons::shown(owner.session.applicationSettings(), row.isFolder ? trackIcons::folders : trackIcons::headers)) return {};
    // Read for every visible row on every paint: a folder's definition directly, not the whole folder list.
    const auto folder = row.isFolder ? owner.session.iconTargets({}, row.folderID) : std::vector<juce::ValueTree>();
    const auto icon = trackIcons::read(!row.isFolder ? owner.session.trackIdentity(row.track) : folder.empty() ? juce::ValueTree() : folder.front());
    return style::trackIcon::find(icon) != nullptr ? icon : juce::String();
}
juce::Rectangle<float> Arrangement::Timeline::headerIconArea(int r) const
{
    if (!juce::isPositiveAndBelow(r, static_cast<int>(rows.size()))) return {};
    const auto& row = rows[static_cast<size_t>(r)];
    if (row.automationLane() || row.addLane || row.laneOf >= 0) return {};
    const int indent = row.depth * indentStep, x = owner.viewport.getViewPositionX() + indent, y = top(r), rowHeight = height(r);
    if (row.isFolder)
    {
        const auto layout = headerLayout(labelWidth - indent, rowHeight, style::HeaderRowKind::folder);
        const bool subtitle = row.track < 0 && rowHeight >= 34 && rowHeight < 70;
        const int lineY = subtitle ? y + 3 : y + layout.line.getY(), line = subtitle ? 20 : layout.line.getHeight();
        const float glyph = shownHeaderIcon(r).isNotEmpty() ? 16.0f : rowHeight < 30 ? 13.0f : 14.0f;
        return { static_cast<float>(x + 21), static_cast<float>(lineY) + (static_cast<float>(line) - glyph) * 0.5f, glyph, glyph };
    }
    const auto identity = owner.session.trackIdentity(row.track);
    const auto role = owner.session.role(identity);
    if (!identity.isValid() || !trackRole::usesTrackColour(role)) return {};
    const auto layout = headerLayout(labelWidth - indent - keybedWidthFor(row.track), rowHeight, headerKind(role, false));
    const float glyph = rowHeight < 30 ? 14.0f : 16.0f;
    return { static_cast<float>(x + 10 + arrowRoom(role)), static_cast<float>(y + layout.line.getY()) + (static_cast<float>(layout.line.getHeight()) - glyph) * 0.5f, glyph, glyph };
}
juce::Rectangle<float> Arrangement::Timeline::outputArrowArea(int r) const
{
    if (!juce::isPositiveAndBelow(r, static_cast<int>(rows.size())) || rows[static_cast<size_t>(r)].outputs == 0) return {};
    const auto icon = headerIconArea(r);
    return icon.isEmpty() ? icon : juce::Rectangle<float>(16.0f, 16.0f).withCentre({ icon.getX() - 11.0f, icon.getCentreY() });
}
std::optional<juce::Rectangle<int>> Arrangement::Timeline::headerIconScreenArea(const juce::ValueTree& target) const
{
    for (int r = 0; r < static_cast<int>(rows.size()); ++r)
    {
        const auto& row = rows[static_cast<size_t>(r)];
        const bool match = target.hasType(trackFolder::folder) ? row.isFolder && row.folderID == target[trackFolder::id].toString()
                                                               : !row.isFolder && row.laneOf < 0 && row.track >= 0 && owner.session.trackIdentity(row.track) == target;
        if (!match) continue;
        const auto area = headerIconArea(r).getSmallestIntegerContainer();
        if (area.isEmpty() || !owner.viewport.getViewArea().intersects(area)) return {};
        return localAreaToGlobal(area);
    }
    return {};
}

void Arrangement::Timeline::positionNameEditor()
{
    if (!renameTarget.isValid() && folderRenameTarget.isEmpty()) return;
    const int row = renameRow();
    if (row < 0) { closeRename(); return; }
    if (renameTake >= 0)
    {
        // Over the lane header's name, clear of its ▾.
        const int indent = (rows[static_cast<size_t>(row)].depth + 1) * indentStep;
        const int laneTop = top(row) + automationLane::gutter, laneHeight = height(row) - automationLane::gutter;
        nameEditor.setBounds(owner.viewport.getViewPositionX() + indent + 6,
                             laneHeight >= 34 ? laneTop + 3 : laneTop + (laneHeight - 18) / 2, labelWidth - indent - 40, 18);
        keepInFront();
        return;
    }
    const auto role = renameTarget.isValid() ? owner.session.role(renameTarget) : ProjectSession::TrackRole::hybrid;
    const int indent = rows[static_cast<size_t>(row)].depth * indentStep;
    const auto layout = headerLayout(labelWidth - indent, height(row), headerKind(role, rows[static_cast<size_t>(row)].isFolder));
    const int editorHeight = std::min(22, std::max(16, layout.line.getHeight() - 2));
    const int editorY = top(row) + layout.line.getCentreY() - editorHeight / 2;
    nameEditor.setBounds(owner.viewport.getViewPositionX() + 4 + indent, editorY,
        std::max(20, layout.nameRight - 6), editorHeight);
    keepInFront();
}

void Arrangement::Timeline::beginRename(const juce::ValueTree& target)
{
    if (owner.session.role(target) == ProjectSession::TrackRole::master) return;
    if (renameTarget == target && renameTake < 0 && nameEditor.isVisible()) return;
    if (renameTarget.isValid() && !finishRename()) return;
    folderRenameTarget.clear();
    renameTarget = target;
    renameTake = -1;
    const int row = renameRow();
    if (row < 0) { closeRename(); return; }
    cancel();
    partKeyboardTarget = false;
    const int viewY = owner.viewport.getViewPositionY();
    const int visibleHeight = owner.viewport.getMaximumVisibleHeight();
    if (top(row) < viewY + headerHeight()) owner.viewport.setViewPosition(owner.viewport.getViewPositionX(), top(row) - headerHeight());
    else if (top(row + 1) > viewY + visibleHeight)
        owner.viewport.setViewPosition(owner.viewport.getViewPositionX(), top(row + 1) - visibleHeight);
    nameEditor.setText(owner.session.trackName(target), false);
    nameEditor.setDescription("Enter commits; Escape cancels; Tab edits next track; Shift-Tab edits previous track.");
    nameEditor.setTooltip({});
    nameEditor.setVisible(true);
    positionNameEditor();
    if (isShowing()) nameEditor.grabKeyboardFocus();
    nameEditor.selectAll();
}

void Arrangement::Timeline::beginTakeRename(const juce::ValueTree& track, int take)
{
    if (renameTarget == track && renameTake == take && nameEditor.isVisible()) return;
    if ((renameTarget.isValid() || folderRenameTarget.isNotEmpty()) && !finishRename()) return;
    folderRenameTarget.clear();
    renameTarget = track;
    renameTake = take;
    const int row = renameRow();
    if (row < 0) { closeRename(); return; }
    cancel();
    partKeyboardTarget = false;
    const int viewY = owner.viewport.getViewPositionY();
    const int visibleHeight = owner.viewport.getMaximumVisibleHeight();
    if (top(row) < viewY + headerHeight()) owner.viewport.setViewPosition(owner.viewport.getViewPositionX(), top(row) - headerHeight());
    else if (top(row + 1) > viewY + visibleHeight)
        owner.viewport.setViewPosition(owner.viewport.getViewPositionX(), top(row + 1) - visibleHeight);
    nameEditor.setText(owner.session.takeLaneName(track, take), false);
    nameEditor.setDescription("Enter commits; Escape cancels; a blank name restores the default; Tab edits the next name; Shift-Tab edits the previous name.");
    nameEditor.setTooltip({});
    nameEditor.setVisible(true);
    positionNameEditor();
    if (isShowing()) nameEditor.grabKeyboardFocus();
    nameEditor.selectAll();
}

void Arrangement::Timeline::renameAlong(int fromRow, int direction)
{
    for (int r = fromRow + direction; r >= 0 && r < static_cast<int>(rows.size()); r += direction)
    {
        const auto& row = rows[static_cast<size_t>(r)];
        if (row.takeLane()) { beginTakeRename(owner.session.trackIdentity(row.laneOf), row.take); return; }
        if (row.isFolder || row.track < 0 || row.laneOf >= 0) continue;
        const auto identity = owner.session.trackIdentity(row.track);
        if (owner.session.role(identity) == ProjectSession::TrackRole::master) continue;
        beginRename(identity);
        return;
    }
}

void Arrangement::Timeline::beginFolderRename(const juce::String& id)
{
    if (folderRenameTarget == id && nameEditor.isVisible()) return;
    if ((renameTarget.isValid() || folderRenameTarget.isNotEmpty()) && !finishRename()) return;
    if (owner.session.folder(id).id.isEmpty()) return;
    renameTarget = {};
    folderRenameTarget = id;
    const int row = renameRow();
    if (row < 0) { closeRename(); return; }
    cancel();
    partKeyboardTarget = false;
    nameEditor.setText(owner.session.folder(id).name, false);
    nameEditor.setDescription("Enter commits; Escape cancels; Tab edits the next track.");
    nameEditor.setTooltip({});
    nameEditor.setVisible(true);
    positionNameEditor();
    if (isShowing()) nameEditor.grabKeyboardFocus();
    nameEditor.selectAll();
}

bool Arrangement::Timeline::finishRename(int direction)
{
    const int row = renameRow();
    if (row < 0) { closeRename(); return true; }
    if (folderRenameTarget.isNotEmpty())
    {
        const auto result = owner.session.renameFolder(folderRenameTarget, nameEditor.getText());
        if (result.failed()) { if (owner.onError) owner.onError(result.getErrorMessage()); return false; }
        closeRename();
        if (owner.onChanged) owner.onChanged();
        return true;
    }
    if (renameTake >= 0)
    {
        const auto result = owner.session.renameTakeLane(renameTarget, renameTake, nameEditor.getText());
        closeRename();
        owner.apply(result);
        owner.refresh();
        if (direction != 0) renameAlong(row, direction);
        return true;
    }
    const auto result = owner.session.renameTrack(renameTarget, nameEditor.getText());
    if (result.failed())
    {
        nameEditor.setDescription(result.getErrorMessage() + " Enter a non-blank track name.");
        nameEditor.setTooltip(nameEditor.getDescription());
        if (auto* handler = nameEditor.getAccessibilityHandler())
            handler->notifyAccessibilityEvent(juce::AccessibilityEvent::titleChanged);
        juce::Component::SafePointer<Timeline> safe(this);
        juce::MessageManager::callAsync([safe] { if (safe && safe->nameEditor.isVisible() && safe->isShowing()) safe->nameEditor.grabKeyboardFocus(); });
        if (owner.onError) owner.onError(nameEditor.getDescription());
        return false;
    }
    closeRename();
    owner.apply(result);
    if (direction != 0) renameAlong(row, direction);
    return true;
}

void Arrangement::Timeline::positionPartNameEditor()
{
    if (!partRenameTarget.isValid()) return;
    const auto part = findPartInfo(partRenameTarget);
    if (!part) { closePartRename(); return; }
    const auto area = bounds(*part);
    // Over the sticky name when the part starts left of the view.
    const float x = area.getX() + stickyLead(area, 2.0f, owner.session.partName(partRenameTarget));
    partNameEditor.setBounds(juce::roundToInt(x), top(part->track) + 1,
        std::clamp(juce::roundToInt(area.getWidth()) - 4, 40, 220),
        std::min(20, height(part->track) - 2));
    keepInFront();
}

void Arrangement::Timeline::beginPartRename(const juce::ValueTree& target)
{
    if (partRenameTarget == target && partNameEditor.isVisible()) return;
    if (partNameEditor.isVisible() && !finishPartRename()) return;
    if (nameEditor.isVisible() && !finishRename()) return;
    const auto part = findPartInfo(target);
    partRenameTarget = target;
    if (!part) { closePartRename(); return; }
    cancel();
    partKeyboardTarget = true;
    // Scroll the part label into view without moving the fixed track column.
    const int viewX = owner.viewport.getViewPositionX();
    const auto startX = xOfBeatExact(part->start);
    const int visibleWidth = owner.viewport.getMaximumVisibleWidth();
    if (startX < viewX + labelWidth)
        owner.layoutAxis(startX + axisOffset - labelWidth);
    else if (startX + 224 > viewX + visibleWidth)
        owner.layoutAxis(startX + axisOffset + 224 - visibleWidth);
    partNameEditor.setText(owner.session.partName(target), false);
    partNameEditor.setDescription("Enter commits; Escape cancels. The track and other parts keep their names.");
    partNameEditor.setTooltip({});
    partNameEditor.setVisible(true);
    positionPartNameEditor();
    if (isShowing()) partNameEditor.grabKeyboardFocus();
    partNameEditor.selectAll();
}

bool Arrangement::Timeline::finishPartRename()
{
    if (!partRenameTarget.isValid()) { closePartRename(); return true; }
    if (!findPartInfo(partRenameTarget).has_value()) { closePartRename(); return true; }
    const auto result = owner.session.renamePart(partRenameTarget, partNameEditor.getText());
    if (result.failed())
    {
        partNameEditor.setDescription(result.getErrorMessage() + " Enter a non-blank part name.");
        partNameEditor.setTooltip(partNameEditor.getDescription());
        if (auto* handler = partNameEditor.getAccessibilityHandler())
            handler->notifyAccessibilityEvent(juce::AccessibilityEvent::titleChanged);
        juce::Component::SafePointer<Timeline> safe(this);
        juce::MessageManager::callAsync([safe]
            { if (safe && safe->partNameEditor.isVisible() && safe->isShowing()) safe->partNameEditor.grabKeyboardFocus(); });
        if (owner.onError) owner.onError(partNameEditor.getDescription());
        return false;
    }
    closePartRename();
    owner.apply(result);
    return true;
}

void Arrangement::Timeline::updateFolderPowers(bool contentChanged)
{
    juce::StringArray shown;
    auto& s = owner.session;
    for (int r = 0; r < static_cast<int>(rows.size()); ++r)
    {
        const auto& row = rows[static_cast<size_t>(r)];
        if (!row.isFolder || row.track >= 0) continue;
        const auto id = row.folderID;
        shown.add(id);
        auto& button = folderPowers[id];
        const bool created = button == nullptr;
        if (created)
        {
            button = std::make_unique<style::DisableButton>();
            button->setWantsKeyboardFocus(true);
            button->onClick = [this, id] { owner.apply(owner.session.setTracksDisabled({}, { id }, !owner.session.folderDisabled(id))); };
            addAndMakeVisible(*button);
        }
        const int indent = row.depth * indentStep;
        // On the folder's name line, as a track row's controls.
        const auto slot = headerLayout(labelWidth - indent, height(r), style::HeaderRowKind::folder).slot(style::HeaderSlot::power);
        button->setVisible(!slot.isEmpty() && !underStickyBlock(r));
        button->setBounds(slot.translated(owner.viewport.getViewPositionX() + indent, top(r)));
        if (!contentChanged && !created) continue;
        const auto by = s.folderDisablingParent(id);
        const bool off = s.folderDisabled(id);
        button->setToggleState(off && by.isEmpty(), juce::dontSendNotification);
        button->setByFolder(by.isNotEmpty());
        button->setEnabled(by.isEmpty() && !s.isRecording());
        const auto text = by.isNotEmpty() ? "Disabled by folder " + s.folder(by).name : off ? juce::String("Enable folder") : juce::String("Disable folder");
        button->setTitle(s.folder(id).name + ": " + text);
        button->setTooltip(withShortcut(button->getTitle(), owner.commandShortcut ? owner.commandShortcut(command::toggleTrackEnabled) : juce::String()));
    }
    for (auto it = folderPowers.begin(); it != folderPowers.end();)
        it = shown.contains(it->first) ? std::next(it) : folderPowers.erase(it);
}

void Arrangement::Timeline::pointAtHeader(std::optional<juce::Point<int>> point)
{
    for (auto& c : controls) c->setPointed(point && c->isVisible() && c->getBounds().contains(*point));
}

void Arrangement::Timeline::followHeaderPointer()
{
    // Polled, so a scroll under a still pointer and the row's own buttons need no enter and exit bookkeeping.
    // An open menu or callout keeps the row it came from.
    if (juce::Component::getNumCurrentlyModalComponents() > 0) return;
    const auto* under = juce::Desktop::getInstance().getMainMouseSource().getComponentUnderMouse();
    const bool header = under == this || std::any_of(controls.begin(), controls.end(), [under](const auto& c) { return c->isParentOf(under); });
    pointAtHeader(header ? std::optional(getMouseXYRelative()) : std::nullopt);
}

void Arrangement::Timeline::timerCallback()
{
    if (!isShowing()) return;
    followHeaderPointer();
    for (auto& c : controls)
        if (c->isVisible())
        {
            c->meter.update(owner.session.trackMeter(c->target, 1));
            // D62: the chip's writing dot follows the pass.
            if (c->modeChip.isVisible() && c->modeChip.writing() != owner.session.automationWriting(c->target)) c->refresh();
        }
    updateAutomationValues();
    repaintWritingLanes();
    if (std::exchange(audioPreparing, false)) repaint(); // D71: the preparing bar follows the render
}

void Arrangement::Timeline::updateHeaderColumns()
{
    auto& s = owner.session;
    style::HeaderColumns columns;
    // The master is always listed and its MONO spans the arm and monitor columns, so the list
    // keeps them even without a clip track; otherwise MONO would cover the mode chip.
    columns.arm = true;
    for (int i = 0; i < s.trackNames().size(); ++i)
    {
        const auto identity = s.trackIdentity(i);
        if (trackRole::acceptsClips(s.role(identity))) columns.notes = true;
        if (s.trackTakeCount(identity) >= 2) columns.takes = true;
        if (s.hasPinnedMacros(identity)) columns.macros = true;
    }
    listColumns = columns;
}

void Arrangement::Timeline::updateControls(bool contentChanged)
{
    if (contentChanged) updateHeaderColumns();
    const int count = owner.session.trackNames().size();
    bool changed = static_cast<int>(controls.size()) != count;
    for (int i = 0; !changed && i < count; ++i) changed = controls[i]->target != owner.session.trackIdentity(i);
    if (changed)
    {
        abortStatePaint();
        controls.clear();
        for (int i = 0; i < count; ++i)
        {
            auto c = std::make_unique<Controls>(*this, owner.session.trackIdentity(i));
            addAndMakeVisible(*c);
            controls.push_back(std::move(c));
        }
    }
    for (int i = 0; i < count; ++i)
    {
        // A hidden (collapsed) channel keeps its state but shows no controls.
        const int row = rowOfTrack(i);
        controls[i]->setVisible(row >= 0 && !underStickyBlock(row));
        if (row >= 0)
        {
            controls[i]->setFolderHeader(rows[static_cast<size_t>(row)].isFolder);
            const int indent = rows[static_cast<size_t>(row)].depth * indentStep;
            controls[i]->setBounds(owner.viewport.getViewPositionX() + indent, top(row), labelWidth - keybedWidthFor(i) - indent, height(row));
        }
        if (contentChanged || changed) controls[i]->refresh();
    }
    updateFolderPowers(contentChanged || changed);
    // D59.2: one grid of pinned macros in each open macro lane's header.
    juce::StringArray lanesShown;
    for (int r = 0; r < static_cast<int>(rows.size()); ++r)
    {
        const auto& row = rows[static_cast<size_t>(r)];
        if (!row.macroLane()) continue;
        const auto identity = owner.session.trackIdentity(row.laneOf);
        const auto id = identity[tracktion::IDs::id].toString();
        lanesShown.add(id);
        auto& grid = laneGrids[id];
        if (grid == nullptr)
        {
            grid = std::make_unique<PinnedMacroGrid>(owner.session);
            grid->onChanged = [this] { if (owner.onMacrosChanged) owner.onMacrosChanged(); };
            grid->onResult = [this](const juce::Result& result) { if (result.failed() && owner.onError) owner.onError(result.getErrorMessage()); };
            grid->commandShortcut = [this](int id) { return owner.commandShortcut ? owner.commandShortcut(id) : juce::String(); };
            addAndMakeVisible(*grid);
        }
        grid->show(identity);
        const int indent = row.depth * indentStep;
        grid->setBounds(owner.viewport.getViewPositionX() + indent + 6, top(r) + laneCaption, labelWidth - indent - 12, height(r) - laneCaption - 2);
        grid->setVisible(!underStickyBlock(r));
    }
    for (auto it = laneGrids.begin(); it != laneGrids.end();)
        it = lanesShown.contains(it->first) ? std::next(it) : laneGrids.erase(it);
    updateAutomationControls();
    updateTakeControls();
    // D42: ruler and tempo row stay at the top of the visible area, above scrolled row controls.
    lane.setBounds(0, owner.viewport.getViewPositionY(), getWidth(), rulerHeight() + lane.laneHeight());
    lane.setView(labelWidth, owner.viewport.getViewPositionX(), axisOffset);
    // D45: the marker lanes sit under the tempo row in the same sticky header.
    markers.setBounds(0, lane.getBottom(), getWidth(), markers.totalHeight());
    markers.setView(labelWidth, owner.viewport.getViewPositionX(), axisOffset);
    chords.setBounds(0, markers.getBottom(), getWidth(), chords.totalHeight());
    chords.setVisible(chords.totalHeight() > 0);
    chords.setView(labelWidth, owner.viewport.getViewPositionX(), axisOffset);
    // D53: the arrangement track closes the sticky header.
    transposition.setBounds(0, chords.getBottom(), getWidth(), transposition.totalHeight());
    transposition.setVisible(transposition.totalHeight() > 0);
    transposition.setView(labelWidth, owner.viewport.getViewPositionX(), axisOffset);
    blocks.setBounds(0, transposition.getBottom(), getWidth(), blocks.totalHeight());
    blocks.setVisible(blocks.totalHeight() > 0);
    blocks.setView(labelWidth, owner.viewport.getViewPositionX(), axisOffset);
    // D101: the track band closes the sticky header: search, then "+", in the header column.
    {
        const int bandY = bodyTop() - style::trackBandHeight, viewX = owner.viewport.getViewPositionX();
        band.setBounds(viewX, bandY, owner.viewport.getMaximumVisibleWidth(), style::trackBandHeight);
        // Inset the field within the panel. Keep "+" aligned with the global lane buttons.
        const int searchLeft = viewX + 6;
        // Centre the 20 px visible body within the strip below the timeline gap.
        const int field = 22, y = bandY + (style::trackBandHeight + style::timelineGap - 20) / 2;
        addButton.setBounds(viewX + labelWidth - 24, y, 20, 20);
        search.setBounds(searchLeft, y, std::max(40, addButton.getX() - 6 - searchLeft), field);
    }
    owner.noteHeaderHeight(headerHeight());
    // Entirely on the header side: a part that starts at the first bar must keep its left edge grabbable.
    divider.setBounds(owner.viewport.getViewPositionX() + labelWidth - 8, 0, 8, getHeight());
    if (const juce::Range<int> band(bodyTop() - style::trackBandHeight, bodyTop()); band != divider.gap)
    { divider.gap = band; divider.repaint(); }
    positionNameEditor();
    positionPartNameEditor();
    keepInFront();
}

void Arrangement::Timeline::applyPaintState(const std::vector<juce::ValueTree>& targets)
{
    if (targets.empty()) return;
    const auto result = paintArm ? owner.session.setRecordArm(targets, paintValue)
                                 : owner.session.setTrackState(targets, paintSolo, paintValue);
    if (result.failed())
    {
        if (owner.onError) owner.onError(result.getErrorMessage());
        return;
    }
    paintDirty = true;
    updateControls();
}

void Arrangement::Timeline::beginStatePaint(const juce::ValueTree& target, bool solo, juce::Point<float> point)
{
    if (nameEditor.isVisible() && !finishRename()) return;
    cancel();
    partKeyboardTarget = false;
    auto& s = owner.session;
    paintSolo = solo;
    paintArm = false;
    paintValue = !(solo ? s.trackSoloed(target) : s.trackMuted(target));
    paintingState = true;
    paintDirty = false;
    s.beginTrackStateGesture(solo);
    lastPaintPoint = point;
    applyPaintState({target});
}

void Arrangement::Timeline::beginArmPaint(const juce::ValueTree& target, juce::Point<float> point)
{
    if (nameEditor.isVisible() && !finishRename()) return;
    cancel();
    partKeyboardTarget = false;
    auto& s = owner.session;
    paintSolo = false;
    paintArm = true;
    paintValue = !s.recordArmed(target);
    paintingState = true;
    paintDirty = false;
    s.beginTrackStateGesture(false, "Paint track record enable");
    lastPaintPoint = point;
    applyPaintState({target});
}

bool Arrangement::Timeline::crosses(juce::Point<float> a, juce::Point<float> b, juce::Rectangle<float> r)
{
    float lo = 0, hi = 1;
    const auto axis = [&](float start, float delta, float min, float max)
    {
        if (std::abs(delta) < 0.001f) return start >= min && start <= max;
        float x = (min - start) / delta, y = (max - start) / delta;
        if (x > y) std::swap(x, y);
        lo = std::max(lo, x); hi = std::min(hi, y);
        return lo <= hi;
    };
    return axis(a.x, b.x - a.x, r.getX(), r.getRight())
        && axis(a.y, b.y - a.y, r.getY(), r.getBottom());
}

void Arrangement::Timeline::dragStatePaint(const juce::MouseEvent& e)
{
    if (!paintingState) return;
    if (!e.mods.isLeftButtonDown()) { endStatePaint(); return; }
    const auto viewPoint = e.getEventRelativeTo(&owner.viewport).position;
    // Never scroll horizontally when painting the fixed header.
    if (viewPoint.x >= 0 && viewPoint.x < labelWidth)
        owner.viewport.autoScroll(labelWidth / 2, juce::roundToInt(viewPoint.y), 16, 12);
    const auto a = lastPaintPoint;
    const auto b = getLocalPoint(&owner.viewport, viewPoint);
    std::vector<juce::ValueTree> targets;
    for (auto& c : controls)
    {
        auto& button = paintArm ? static_cast<juce::Button&>(c->arm) : paintSolo ? static_cast<juce::Button&>(c->solo) : static_cast<juce::Button&>(c->mute);
        const auto rect = getLocalArea(&button, button.getLocalBounds()).toFloat();
        if (crosses(a, b, rect)) targets.push_back(c->target);
    }
    lastPaintPoint = b;
    if (!targets.empty()) applyPaintState(targets);
    updateControls();
}
}
