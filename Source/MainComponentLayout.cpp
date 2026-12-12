// MainComponent: painting and layout of the window.
#include "MainComponentHelpers.h"

namespace composer
{
void MainComponent::layoutStrips(int x, int y, int height)
{
    inspectorViewport.setBounds(x, y, style::metrics::inspectorWidth, height);
    const int width = style::metrics::inspectorWidth - inspectorViewport.getScrollBarThickness();
    const int column = (width - ChannelStrip::columnGapWidth) / 2;
    auto left = strip.naturalSections(), right = secondStrip.naturalSections();
    for (size_t i = 2; i < left.size(); ++i) left[i] = right[i] = std::max(left[i], right[i]);
    right[0] = right[1] = 0;
    strip.setSize(width, strip.getHeight());
    secondStrip.setSize(column, secondStrip.getHeight());
    const int columns = height * 2 / 3; // D109: the two columns take two thirds of the drawer
    strip.alignSections(left, columns);
    secondStrip.alignSections(right, columns);
    const int header = strip.headerHeight();
    // Fill a taller panel: the columns sit on its bottom edge.
    const int content = std::max({ strip.preferredHeight(), secondStrip.preferredHeight() + header, height });
    strip.setSize(width, content);
    secondStrip.setBounds(column + ChannelStrip::columnGapWidth, header, column, content - header);
}
void MainComponent::setInspectorVisible(bool visible)
{
    inspectorVisible = visible;
    refresh();
    if (visible) strip.grabKeyboardFocus();
    else arrangement.focusTimeline();
}
void MainComponent::paint(juce::Graphics& g)
{
    g.fillAll(palette::background);
    if (rollScaleButton.isVisible() && !rollToolDivider.isEmpty())
    {
        g.setColour(palette::divider);
        g.fillRect(rollToolDivider);
    }
    // UI09: the transport casts a soft edge into its margin instead of a rule.
    style::paintRegionShadow(g, transportBounds, { 0, 1 });
    // The transport is one drawn surface, not a row of stock controls.
    style::paintTransportBar(g, transportBounds);
    // No section rules: the menu row, the transport bar and the channel strip are separated by
    // margins and their own surfaces, never by a long thin line.
    if (roll.isVisible()) g.drawVerticalLine(roll.getRight() + 14, static_cast<float>(roll.getY()), static_cast<float>(roll.getBottom()));
    // UI10: a 1 × 12 divider tick between the panel switch's words: the control's own separator.
    g.setColour(palette::divider);
    for (const auto* left : { static_cast<const juce::Component*>(&sequencerButton), static_cast<const juce::Component*>(&editorButton),
                              static_cast<const juce::Component*>(&racksButton), static_cast<const juce::Component*>(&assistantButton) })
        if (left->isVisible())
            g.fillRect(left->getRight() + 5, left->getBounds().getCentreY() - 6, 1, 12);
}
void MainComponent::paintOverChildren(juce::Graphics& g)
{
    if (loadingView || chooserView) return; // D97/D98: the launch screens cover the whole window
    // D57: both position slots read as one seven-segment counter, red only while recording; the
    // primary slot shows its plain editor while it is being typed into.
    const auto colour = session.isRecording() ? palette::danger : palette::text;
    if (!positionField.hasKeyboardFocus(true))
        style::paintSegmentDisplay(g, positionField.getBounds(), positionField.getText(), colour);
    if (secondaryPosition.isVisible())
        style::paintSegmentDisplay(g, secondaryPosition.getBounds(), secondaryPosition.getButtonText(), colour);
}
void MainComponent::resized()
{
    if (commandPalette) commandPalette->setBounds(getLocalBounds());
    if (chooserView) chooserView->setBounds(getLocalBounds());
    if (quarantineNotice) quarantineNotice->setBounds(getLocalBounds());
    if (araQuestion) araQuestion->setBounds(getLocalBounds());
    if (araRenderView) araRenderView->setBounds(getLocalBounds());
    if (missingAudioNotice) missingAudioNotice->setBounds(getLocalBounds());
    if (recordingStoppedNotice) recordingStoppedNotice->setBounds(getLocalBounds());
    if (freezeNotice) freezeNotice->setBounds(getLocalBounds());
    if (loadingView) { loadingView->setBounds(getLocalBounds()); loadingView->toFront(false); }
    // One chrome order for every surface: menu row, transport bar, then the editing area.
    const int pad = style::metrics::workspacePadding;
    const int menuY = pad - 4;
   #if JUCE_MAC
    // F05: the system bar holds the menus; the transport bar is the first chrome row.
    transportBounds = { pad, menuY, getWidth() - pad * 2, style::metrics::transportHeight };
   #else
    menuBar.setBounds(pad, menuY, 132, style::metrics::menuBarHeight);
    commandsButton.setBounds(getWidth() - pad - 28, menuY, 28, style::metrics::menuBarHeight);
    subtitle.setBounds(menuBar.getRight() + 12, menuY, commandsButton.getX() - menuBar.getRight() - 24,
                       style::metrics::menuBarHeight);
    transportBounds = { pad, menuBar.getBottom() + 4, getWidth() - pad * 2, style::metrics::transportHeight };
   #endif
    int x = transportBounds.getX() + 8;
    const int ty = transportBounds.getY() + (style::metrics::transportHeight - style::metrics::toolTarget) / 2;
    // The play caret takes its own 16 pixels of the transport row instead of a second row.
    constexpr int caretWidth = 16;
    for (auto* button : { &rewindButton, &playButton })
    {
        button->setBounds(x, ty, style::metrics::toolTarget, style::metrics::toolTarget);
        x += style::metrics::toolTarget + 2;
    }
    playModeButton.setBounds(playButton.getRight(), ty, caretWidth, style::metrics::toolTarget);
    x = playModeButton.getRight() + 2;
    for (auto* button : { &stopButton, &recordButton, &captureButton, &punchButton, &loopButton, &metronomeButton })
    {
        button->setBounds(x, ty, style::metrics::toolTarget, style::metrics::toolTarget);
        x += style::metrics::toolTarget + 2;
        // D66: the record-mode chip follows Capture MIDI, before Punch.
        if (button == &captureButton)
        {
            recordModeButton.setBounds(x, ty + 2, recordModeWidth, style::metrics::toolTarget - 4);
            x += recordModeWidth + 4;
        }
        if (button == &metronomeButton)
        {
            countInButton.setBounds(x, ty + 2, countInWidth, style::metrics::toolTarget - 4);
            x += countInWidth + 4;
        }
    }
    x += 4;
    auto transport = [&](juce::Component& component, int width)
    { component.setBounds(x, ty + 2, width, style::metrics::toolTarget - 4); x += width + 6; };
    // D61: READ follows Click, sized like TAP.
    transport(automationReadButton, 44);
    // Tempo, tap and the Conductor glyph follow the metronome: the tempo controls stay together.
    transport(tempoLabel, 36);
    transport(tempoField, 70);
    transport(tapButton, 44);
    conductorButton.setBounds(x, ty, style::metrics::toolTarget, style::metrics::toolTarget);
    // 10 px before the counters keeps the row whole at the 1024 px minimum window with READ in it.
    x += style::metrics::toolTarget + 10;
    // D121: SEQUENCER | EDITOR | FX RACKS, a wider gap, then MIXER, right of the counters and before the
    // glyphs and MONITOR FX at the right end; the counters stop before them.
    const auto textWidth = [](const juce::Button& b)
    { return juce::roundToInt(juce::GlyphArrangement::getStringWidth(style::font(style::metrics::body), b.getButtonText())) + 20; };
    const int viewGap = 11, mixerGap = 23;
    const int viewWidth = textWidth(sequencerButton) + textWidth(editorButton) + textWidth(racksButton) + textWidth(mixerButton)
                        + viewGap * 2 + mixerGap;
    const int rightGroup = transportBounds.getRight() - 8 - 112 - 6
   #if JUCE_MAC
        - style::metrics::toolTarget - 6
   #endif
        - viewWidth - 12;
    {
        int vx = rightGroup + 6;
        for (auto* b : { static_cast<juce::Button*>(&sequencerButton), static_cast<juce::Button*>(&editorButton),
                         static_cast<juce::Button*>(&racksButton), static_cast<juce::Button*>(&mixerButton) })
        {
            b->setBounds(vx, ty + 1, textWidth(*b), style::metrics::toolTarget - 2);
            vx = b->getRight() + (b == &racksButton ? mixerGap : viewGap);
        }
    }
    // At the minimum width the format word gives up what the bars counter needs.
    transport(positionFormatButton, juce::jlimit(44, 64, rightGroup - x - 6 - 112));
    transport(positionField, 112);
    // D65: the time counter yields to the transport glyphs when the right-hand group would overlap it.
    secondaryPosition.setVisible(x + 112 <= rightGroup);
    if (secondaryPosition.isVisible()) transport(secondaryPosition, 112);
    else secondaryPosition.setBounds({});
    // UI11: the device format follows the time counter, compact when the full form does not fit, and
    // yields before it.
    const int formatWidth = !secondaryPosition.isVisible() ? 0
                          : x + style::FormatDisplay::wideWidth <= rightGroup ? style::FormatDisplay::wideWidth
                          : x + style::FormatDisplay::compactWidth <= rightGroup ? style::FormatDisplay::compactWidth : 0;
    formatDisplay.setVisible(formatWidth > 0);
    if (formatWidth > 0) transport(formatDisplay, formatWidth);
    else formatDisplay.setBounds({});
    // D60: MONITOR and its on/off glyph sit at the right end of the transport bar
    // (F05: on macOS the Commands search glyph sits just before it; D93 removed the settings glyph, settings live in the app menu).
    const int monitorHeight = style::metrics::toolTarget - 4;
    monitorFxButton.setBounds(transportBounds.getRight() - 8 - 112, ty + 2, 112, monitorHeight);
   #if JUCE_MAC
    commandsButton.setBounds(monitorFxButton.getX() - 6 - style::metrics::toolTarget, ty,
                             style::metrics::toolTarget, style::metrics::toolTarget);
   #endif
    monitorBypassButton.setBounds(112 - monitorHeight, 0, monitorHeight, monitorHeight);
    // UI13: the drawers and the lower panel glide to their sizes; a window resize lands at once.
    const bool windowChanged = laidOutSize != juce::Point<int>(getWidth(), getHeight());
    laidOutSize = { getWidth(), getHeight() };
    const auto glide = [windowChanged](style::motion::Tween& t, float target)
    { if (windowChanged) t.jump(target); else t.set(target, style::motion::slow); };
    juce::Component* const dock = playlistVisible ? static_cast<juce::Component*>(&playlistPanel)
                                : monitorFxVisible ? static_cast<juce::Component*>(&monitorFxPanel)
                                : browserVisible ? static_cast<juce::Component*>(&browser)
                                : assistantVisible ? static_cast<juce::Component*>(&assistantPanel) : nullptr;
    if (dock != nullptr)
    {
        lastDock = dock;
        lastDockWidth = dock == &browser ? browser.preferredWidth() : dock == &assistantPanel ? AssistantPanel::width
                                                                     : style::metrics::inspectorWidth;
    }
    glide(leftDrawerShown, inspectorVisible ? 1.0f : 0.0f);
    glide(dockShown, dock != nullptr ? 1.0f : 0.0f);
    glide(lowerShown, session.mixerShown() ? static_cast<float>(lowerPanelHeight()) : 0.0f);
    const float leftShown = leftDrawerShown.value(), rightShown = dockShown.value();
    const int shownLower = juce::roundToInt(lowerShown.value());
    // The lower panel's content follows the glide; at rest, open or closed, it keeps the open
    // geometry, so commands and checks that read it while the panel is hidden stay meaningful.
    const int lowerTop = lowerShown.moving() ? getHeight() - 44 - shownLower : getHeight() - 44 - lowerPanelHeight();
    const int lowerToolbarY = lowerTop + 12;
    // D121: the editor's tools take the arrangement's tool row, at the top of its area.
    const int toolbarY = transportBounds.getBottom() + 12;
    // The lower panels live between the side drawers, which take the whole height.
    const int lowerLeft = 18 + juce::roundToInt((style::metrics::inspectorWidth + 12) * leftShown);
    const int dockWidth = lastDockWidth;
    const int lowerRight = getWidth() - 18 - juce::roundToInt((dockWidth + 12) * rightShown);
    // A closing drawer slides out past the window edge.
    const int leftSlide = juce::roundToInt((1.0f - leftShown) * (style::metrics::inspectorWidth + 18));
    const int rightSlide = juce::roundToInt((1.0f - rightShown) * (dockWidth + 18));
    const auto docked = [&](const juce::Component& panel)
    { return &panel == dock || (dock == nullptr && &panel == lastDock && rightShown > 0.0f); };
    mixerSectionsButton.setBounds(lowerLeft, lowerToolbarY + 2, 84, style::metrics::controlHeight);
    x = lowerLeft;
    for (auto* button : { &rollSelectButton, &rollDrawButton, &rollPaintButton, &rollEraseButton, &rollCutButton, &rollShapeButton })
    {
        button->setBounds(x, toolbarY, style::metrics::toolTarget, style::metrics::toolTarget);
        x += style::metrics::toolTarget + 4;
    }
    // Every bodied control of a tool row is controlHeight tall, centred in the toolTarget row, as in
    // the arrangement's row (composer, 2026-11-12); the tool glyphs keep their toolTarget square.
    const int controlY = toolbarY + (style::metrics::toolTarget - style::metrics::controlHeight) / 2;
    // The board: the shape menu beside the Shape tool, part of its drawing.
    rollShapeMenu.setBounds(x, controlY, 150, style::metrics::controlHeight);
    x += 150 + 8;
    // D06.3: SCALE follows the tools, past a divider: they are view toggles, not tools.
    rollToolDivider = { x, toolbarY + 4, 1, style::metrics::toolTarget - 8 };
    x += 9;
    rollScaleButton.setBounds(x, controlY, 60, style::metrics::controlHeight); x += 60 + 8;
    if (roll.foldButton.getParentComponent() == this) { roll.foldButton.setBounds(x, controlY, 96, style::metrics::controlHeight); x += 96 + 8; }
    auto place = [&](juce::Component& component, int width)
    { component.setBounds(x, controlY, width, style::metrics::controlHeight); x += width + 8; };
    place(snapLabel, 40); place(snapBox, 112); place(feelBox, 92);
    // D103: STEP follows Length. While it is on, its length, feel and velocity take the place of Length,
    // which step entry does not use, so the row still fits beside the fits. (Legato lives in the drawer.)
    const bool stepping = stepInput.active();
    if (!stepping) { place(lengthLabel, 52); place(lengthBox, 108); }
    place(stepButton, 52);
    if (stepping)
    {
        place(stepLengthBox, 64);
        stepTriplet.setBounds(x - 4, controlY, 24, style::metrics::controlHeight); x += 24;
        stepDotted.setBounds(x, controlY, 24, style::metrics::controlHeight); x += 24 + 8;
        place(stepVelocityButton, 140);
    }
    const int toolRowEnd = x;
    closeEditorButton.setBounds(lowerRight - 28, lowerToolbarY, 28, 28);
    rollFitHeightButton.setBounds(lowerRight - 28, toolbarY, 28, 28);
    rollFitWidthButton.setBounds(rollFitHeightButton.getX() - 32, toolbarY, 28, 28);
    {
        // D06.3: the Selection readout sits right-aligned before the fits; on a short row it yields.
        const int right = rollFitWidthButton.getX() - 12, floor = toolRowEnd + 4;
        const bool room = right - 52 - 6 - 104 >= floor;
        rollHarmony.setBounds(room ? juce::Rectangle<int>(right - 104, controlY, 104, style::metrics::controlHeight) : juce::Rectangle<int>());
        rollHarmonyCaption.setBounds(room ? juce::Rectangle<int>(right - 104 - 6 - 52, controlY, 52, style::metrics::controlHeight) : juce::Rectangle<int>());
    }
    contentTop = transportBounds.getBottom() + 12;
    panelTop = getHeight() - 44 - shownLower;
    const int panelBottom = getHeight() - 44;
    const int mixerY = lowerTop + 48;
    // Side drawers (the channel strip on the left; the playlist, Monitor FX and the Browser docked
    // right) take the whole height between the transport bar and the status row. The arrangement and
    // the lower panels (MIDI editor, Mixer, FX Racks) share the width between them.
    const int drawerHeight = getHeight() - contentTop - 44;
    const int seqX = lowerLeft;
    const int sequenceHeight = panelTop - contentTop;
    inspectorViewport.setVisible(leftShown > 0.0f);
    if (leftShown > 0.0f) layoutStrips(18 - leftSlide, contentTop, drawerHeight);
    // D53: the playlist docks right, the channel strip's mirror; the arrangement keeps the rest.
    // D60, D94: Monitor FX and the Browser take the same dock; the three panels are exclusive. The
    // Browser keeps its own width.
    const int playlistWidth = getWidth() - 18 - lowerRight;
    playlistPanel.setVisible(docked(playlistPanel));
    playlistPanel.setBounds(getWidth() - 18 - style::metrics::inspectorWidth + rightSlide, contentTop, style::metrics::inspectorWidth, drawerHeight);
    monitorFxPanel.setVisible(docked(monitorFxPanel));
    monitorFxPanel.setBounds(playlistPanel.getBounds());
    browser.setVisible(docked(browser));
    browser.setBounds(getWidth() - 18 - browser.preferredWidth() + rightSlide, contentTop, browser.preferredWidth(), drawerHeight);
    // D89: the Assistant shares the right dock; opening any other drawer closes it.
    if (playlistVisible || monitorFxVisible || browserVisible) assistantVisible = false;
    assistantPanel.setVisible(docked(assistantPanel));
    assistantPanel.setBounds(getWidth() - 18 - AssistantPanel::width + rightSlide, contentTop, AssistantPanel::width, drawerHeight);
    assistantButton.setToggleState(assistantVisible, juce::dontSendNotification);
    const int centreWidth = getWidth() - seqX - 18 - playlistWidth;
    arrangement.setBounds(seqX, contentTop, centreWidth, sequenceHeight);
    {
        // D121: MIDI | AUDIO sits at the right end of the track band, above the Editor.
        const auto width = [](const juce::Button& b)
        { return juce::roundToInt(juce::GlyphArrangement::getStringWidth(style::font(style::metrics::body), b.getButtonText())) + 20; };
        const int bandY = arrangement.getY() + arrangement.bodyTop() - style::trackBandHeight;
        const int h = style::metrics::toolTarget - 2, y = bandY + (style::trackBandHeight - h) / 2;
        int right = arrangement.getRight() - 16;
        hybridAudioButton.setBounds(right - width(hybridAudioButton), y, width(hybridAudioButton), h);
        right = hybridAudioButton.getX() - 4;
        hybridMidiButton.setBounds(right - width(hybridMidiButton), y, width(hybridMidiButton), h);
    }
    editorDivider.setBounds(seqX, panelTop, centreWidth, 10);
    // Editor and Mixer centred in the status row; messages sit right-aligned at its right end.
    inspectorButton.setBounds(18, getHeight() - 33, 24, 24);
    // D94: BROWSER closes the status row at the right, lit while the Browser shows.
    // ASSISTANT | BROWSER read like the centred tabs: text-sized targets, the same gap and tick.
    const auto dockWidthOf = [](const juce::Button& b)
    { return juce::roundToInt(juce::GlyphArrangement::getStringWidth(style::font(style::metrics::body), b.getButtonText())) + 20; };
    browserButton.setBounds(getWidth() - 18 - dockWidthOf(browserButton), getHeight() - 34, dockWidthOf(browserButton), 26);
    browserButton.setToggleState(browserVisible, juce::dontSendNotification);
    assistantButton.setBounds(browserButton.getX() - 11 - dockWidthOf(assistantButton), getHeight() - 34, dockWidthOf(assistantButton), 26);
    mcpIndicator.setBounds(assistantButton.getX() - 56, getHeight() - 33, 52, 24);
    const int statusEnd = mcpIndicator.isVisible() ? mcpIndicator.getX() : assistantButton.getX();
    status.setBounds(inspectorButton.getRight() + 12, getHeight() - 33, statusEnd - inspectorButton.getRight() - 24, 24);
    if (assistantQuestion) assistantQuestion->setBounds(getLocalBounds());
    // The mixer keeps its geometry while hidden, so commands that read it stay meaningful.
    mixer.setBounds(seqX, mixerY, centreWidth, panelBottom - mixerY);
    // D121: the editors and the FX Racks take the arrangement's area right of its track column, which
    // stays to choose tracks. They keep this geometry while hidden.
    const int columnRight = seqX + arrangement.trackColumnWidth();
    const int areaWidth = std::max(0, seqX + centreWidth - columnRight);
    // D121: every view opened in the area stays below the tool row and the timeline header.
    const int rollY = arrangement.getY() + arrangement.bodyTop();
    const juce::Rectangle<int> editorArea(columnRight, rollY, areaWidth, std::max(0, panelTop - rollY));
    audioPanel.setBounds(editorArea); // D73: the audio editor's header takes the editor's place
    rackEditor.setBounds(editorArea);
    araPanel.setBounds(seqX, mixerY, centreWidth, panelBottom - mixerY); // D123: docked, the ARA editor takes the Mixer's place
    // D102: the drawer takes the editor's left edge, from below the tool row; the roll keeps the rest.
    // D121: it lies under the roll's ruler rows, so they stay joined to the track column's header.
    const int drawerWidth = functionsDrawer.preferredWidth();
    roll.setBounds(columnRight, rollY, areaWidth, std::max(0, panelTop - rollY));
    roll.setLeftInset(drawerWidth + 8);
    const int drawerTop = rollY + roll.gridTop();
    functionsDrawer.setBounds(columnRight, drawerTop, drawerWidth, std::max(0, panelTop - drawerTop));
    // D121: in the Editor the timeline keeps room before beat 0 for the keybed and the drawer.
    arrangement.setLeadIn(centreView() == CentreView::editor && !audioEditorShown() ? roll.keybedRight() : 0);
    syncRollTimeline();
}
}
