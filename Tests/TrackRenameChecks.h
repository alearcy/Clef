#pragma once

void checkTrackRenaming(const juce::File& directory)
{
    ProjectSession session(directory.getChildFile("InlineRename"));
    Arrangement arrangement(session);
    // 36 pixels of tool row + 92 of timeline: the third row stays offscreen, so Tab must scroll.
    arrangement.setSize(1000, 128);
    arrangement.onChanged = [&] { arrangement.refresh(); };
    require(session.addTrack().wasOk() && session.addTrack().wasOk(), "Create rename neighbours");
    const auto first = session.trackIdentity(0), second = session.trackIdentity(1), third = session.trackIdentity(2);
    arrangement.refresh();
    juce::Viewport* viewport = nullptr;
    for (auto* child : arrangement.getChildren())
        if (auto* v = dynamic_cast<juce::Viewport*>(child)) viewport = v;
    require(viewport != nullptr, "Rename viewport");
    auto* timeline = viewport->getViewedComponent();
    juce::TextEditor* editor = nullptr;
    for (auto* child : timeline->getChildren())
        if (auto* e = dynamic_cast<juce::TextEditor*>(child); e && e->getTitle() == "Track name") editor = e;
    require(editor && !editor->isVisible(), "Inline editor starts hidden");
    const auto press = [&](int code, int modifiers = 0)
    { return static_cast<juce::Component*>(editor)->keyPressed(juce::KeyPress(code, modifiers, 0)); };
    session.selectTrack(0);
    arrangement.performCommand(command::renameTrack);
    require(editor->isVisible() && editor->getText() == session.trackName(first), "Existing rename command prefills inline editor");
    editor->setText("  Violins  ", false);
    session.selectTrack(1);
    arrangement.refresh();
    require(editor->getText() == "  Violins  ", "Refresh/selection preserves edit and target");
    require(press(juce::KeyPress::returnKey) && session.trackName(first) == "Violins"
        && session.trackName(second) != "Violins" && !editor->isVisible(), "Enter trims and commits captured identity");
    require(session.undo() && session.trackName(first) == "Piano", "One rename undo");
    require(session.redo() && session.trackName(first) == "Violins", "Rename redo");
    session.selectTrack(0);
    arrangement.performCommand(command::renameTrack);
    editor->setText("discard", false);
    press(juce::KeyPress::escapeKey);
    require(!editor->isVisible() && session.trackName(first) == "Violins", "Escape cancels");
    arrangement.performCommand(command::renameTrack);
    editor->setText("   ", false);
    press(juce::KeyPress::tabKey);
    require(editor->isVisible() && session.trackName(first) == "Violins"
        && editor->getDescription().contains("non-blank"), "Blank Tab stays editing with accessible feedback");
    static_cast<juce::Component*>(editor)->focusLost(juce::Component::focusChangedDirectly);
    require(editor->isVisible() && session.trackName(first) == "Violins", "Blank outside click does not mutate or close");
    editor->setText("First", false);
    press(juce::KeyPress::tabKey);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    require(editor->isVisible() && session.trackName(first) == "First" && editor->getText() == session.trackName(second), "Tab edits next row after deferred JUCE messages");
    editor->setText("Second", false);
    press(juce::KeyPress::tabKey);
    require(session.trackName(second) == "Second" && editor->getText() == session.trackName(third)
        && viewport->getViewPositionY() > 0, "Tab scrolls destination into view");
    editor->setText("Third", false);
    press(juce::KeyPress::tabKey);
    // D29: the master keeps its fixed name, so Tab past the last musical channel ends editing.
    require(!editor->isVisible() && session.trackName(third) == "Third"
        && session.trackName(session.masterTrackIdentity()) == ProjectSession::masterTrackName
        && session.musicalTrackCount() == 3 && session.trackNames().size() == 4,
        "Last Tab skips the unrenameable master and commits without wrapping or creating");
    require(session.undo() && session.trackName(second) == "Second" && session.trackName(third) != "Third", "Each Tab rename is separate history");
    require(session.redo(), "Redo last Tab rename");
    session.selectTrack(1);
    arrangement.performCommand(command::renameTrack);
    press(juce::KeyPress::tabKey, juce::ModifierKeys::shiftModifier);
    require(editor->isVisible() && editor->getText() == "First", "Shift-Tab edits previous row");
    press(juce::KeyPress::tabKey, juce::ModifierKeys::shiftModifier);
    require(!editor->isVisible(), "First Shift-Tab exits without wrapping");
    arrangement.performCommand(command::renameTrack);
    editor->setText("  Outside  ", false);
    static_cast<juce::Component*>(editor)->focusLost(juce::Component::focusChangedDirectly);
    require(!editor->isVisible() && session.trackName(second) == "Outside", "Outside focus commits trimmed name");
    const auto file = directory.getChildFile("InlineRename.composer");
    require(session.save(file).wasOk() && session.open(file).wasOk()
        && session.trackNames()[0] == "First" && session.trackNames()[1] == "Outside", "Inline names survive reopen");
    ArrangementChecks::rename(arrangement, first);
    require(!editor->isVisible(), "Stale target cannot redirect rename");
    for (int height : trackHeight::presets)
    {
        require(session.setTrackHeight(session.trackIdentity(0), height).wasOk(), "Rename height fixture");
        arrangement.refresh();
        session.selectTrack(0);
        arrangement.performCommand(command::renameTrack);
        require(editor->getHeight() >= 20 && editor->getBottom() <= 24 + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight + height, "Editor fits every track-height preset");
        press(juce::KeyPress::escapeKey);
    }
    timeline->setSize(timeline->getWidth() + 200, timeline->getHeight());
    viewport->setViewPosition(80, 0);
    const auto click = [&](float x, float y)
    {
        const juce::Point<float> point(x, y);
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point,
            juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 1.0f, 0, 0, 0, 0,
            timeline, timeline, juce::Time::getCurrentTime(), point, juce::Time::getCurrentTime(), 2, false);
    };
    // On the name: the kind glyph before it opens the icon picker (D149, checked in TrackIconChecks).
    timeline->mouseDoubleClick(click(130, 34.0f + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight));
    require(editor->isVisible() && editor->getText() == "First" && editor->getX() == 84, "Double-click fixed-column name uses same editor");
    editor->selectAll();
    press(juce::KeyPress::backspaceKey);
    require(editor->getText().isEmpty() && session.musicalTrackCount() == 3, "Native Backspace edits text, not tracks");
    press(juce::KeyPress::escapeKey);
    session.selectTrack(1);
    arrangement.performCommand(command::renameTrack);
    require(session.deleteTrack(session.trackIdentity(1)).wasOk(), "Delete target during inline editing");
    arrangement.refresh();
    require(!editor->isVisible(), "Removed target closes editor safely");
    arrangement.performCommand(command::renameTrack);
    require(editor->isVisible(), "Editor reusable after deletion");
    const auto image = arrangement.createComponentSnapshot(arrangement.getLocalBounds());
    juce::MemoryOutputStream output;
    require(juce::PNGImageFormat().writeImageToStream(image, output)
        && juce::File("/tmp/d20-inline.png").replaceWithData(output.getData(), output.getDataSize()), "Render inline editing");
    press(juce::KeyPress::escapeKey);
}
