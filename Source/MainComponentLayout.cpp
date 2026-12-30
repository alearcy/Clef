// MainComponent: painting and layout of the window.
#include "MainComponentHelpers.h"
#include "StemSeparationViews.h"
#include "TranscriptionViews.h"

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
    secondStrip.setBounds(column + ChannelStrip::columnGapWidth, header, width - column - ChannelStrip::columnGapWidth, content - header);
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
    // The reserved scrollbar column belongs to the inspector even when idle.
    if (inspectorViewport.isVisible())
    {
        g.setColour(palette::surface);
        g.fillRect(inspectorViewport.getBounds());
    }
    // The transport is one drawn surface, not a row of stock controls.
    style::paintTransportBar(g, transportBounds, transportBounds.getY() == 0 && tabs && tabs->frontTabAtLeft());
    // Dividers between the counter groups: bars | time | device format.
    g.setColour(palette::divider);
    for (const auto& [left, right] : { std::pair<juce::Component*, juce::Component*> { &positionField, &secondaryPosition },
                                       std::pair<juce::Component*, juce::Component*> { &secondaryPosition, &formatDisplay } })
        if (left->isVisible() && right->isVisible() && right->getX() > left->getRight())
            g.fillRect((left->getRight() + right->getX()) / 2, left->getY() + 4, 1, left->getHeight() - 8);
}
void MainComponent::paintOverChildren(juce::Graphics& g)
{
    if (loadingView || chooserView) return; // D97/D98: the launch screens cover the whole window
    for (auto* panel : std::initializer_list<juce::Component*> { &inspectorViewport, &statusInfoBox, &playlistPanel, &monitorFxPanel,
                                                               &browser, &assistantPanel, &mixer, &araPanel })
        if (panel->isVisible()) style::paintPanelCorners(g, panel->getBounds());
    if (roll.isVisible())
    {
        const juce::Graphics::ScopedSaveState saved(g);
        g.reduceClipRegion(roll.getBounds().removeFromBottom(style::metrics::panelRadius));
        style::paintPanelCorners(g, roll.getBounds());
    }
    if ((chooserView && chooserView->isVisible()) || (loadingView && loadingView->isVisible())
        || (commandPalette && commandPalette->isVisible()))
        return;
    // Cover the underlying editor and button only when displaying their readouts.
    const auto* dialog = style::Dialog::frontmost();
    const bool dialogOver = dialog != nullptr && dialog->getParentComponent() == this;
    const auto ink = session.isRecording() ? palette::danger : palette::text;
    const auto counter = [&](juce::Component& target, const juce::String& text)
    {
        const auto bounds = target.getBounds();
        const juce::Graphics::ScopedSaveState saved(g);
        if (dialogOver) g.excludeClipRegion(dialog->box());
        g.setColour(palette::surface);
        g.fillRect(bounds);
        style::paintSegmentDisplay(g, bounds, text, ink);
        if (style::showsFocusRing(target))
        {
            g.setColour(palette::accent);
            g.drawRoundedRectangle(bounds.toFloat().reduced(0.5f), style::metrics::controlRadius, 1);
        }
        if (dialogOver)
        {
            g.setColour(palette::background.darker(0.4f).withAlpha(0.62f));
            g.fillRect(bounds);
        }
    };
    if (!positionField.hasKeyboardFocus(true)) counter(positionField, positionField.getText());
    if (secondaryPosition.isVisible()) counter(secondaryPosition, secondaryPosition.getButtonText());
}
void MainComponent::resized()
{
    if (commandPalette) commandPalette->setBounds(getLocalBounds());
    // D131, D146: over the bottom edge; at most one of them runs.
    for (auto* strip : { static_cast<juce::Component*>(transcriptionStrip.get()), static_cast<juce::Component*>(stemStrip.get()) })
        if (strip != nullptr)
            strip->setBounds(style::metrics::workspacePadding, getHeight() - 48, getWidth() - style::metrics::workspacePadding * 2, 40);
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

   #if JUCE_MAC
    // F05: the system bar holds the menus; the transport bar is the first chrome row.
    transportBounds = { pad, tabs ? 0 : pad, getWidth() - pad * 2, style::metrics::transportHeight };
   #else
    const int menuY = pad;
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
    // At minimum width reclaim 2 px per gap before narrowing any hit target.
    const int toolGap = getWidth() < style::metrics::minimumWindowWidth + 16 ? 2 : 4;
    for (auto* button : { &rewindButton, &playButton })
    {
        button->setBounds(x, ty, style::metrics::toolTarget, style::metrics::toolTarget);
        x += style::metrics::toolTarget + toolGap;
    }
    playModeButton.setBounds(playButton.getRight(), ty, caretWidth, style::metrics::toolTarget);
    x = playModeButton.getRight() + toolGap;
    for (auto* button : { &stopButton, &recordButton, &captureButton, &punchButton, &loopButton, &metronomeButton })
    {
        button->setBounds(x, ty, style::metrics::toolTarget, style::metrics::toolTarget);
        x += style::metrics::toolTarget + toolGap;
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
    // Reserve the digital counter before deciding which view controls fit beside it.
    const auto textWidth = [](const juce::Button& b)
    { return juce::GlyphArrangement::getStringWidthInt(style::font(style::metrics::body).boldened(), b.getButtonText()) + 20; };
    const int transportEnd = transportBounds.getRight() - 8 - 112 - 6
   #if JUCE_MAC
        - style::metrics::toolTarget - 6
   #endif
        ;
    const int available = transportEnd - x - 64 - 6 - 112 - style::metrics::sectionGap;
    const int gap = 4, mixerGap = style::metrics::sectionGap;
    // D154: ORCHESTRA is there while the project has an orchestration.
    std::vector<style::TextToggle*> views { &sequencerButton, &editorButton, &racksButton, &mixerButton };
    if (orchestraButton.isVisible()) views.insert(views.begin() + 2, &orchestraButton);
    const int viewCount = static_cast<int>(views.size());
    int viewWidth = (viewCount - 2) * gap + mixerGap;
    for (auto* b : views) viewWidth += textWidth(*b);
    const bool icons = viewWidth + 6 + 112 > available;
    if (icons) viewWidth = viewCount * style::metrics::toolTarget + (viewCount - 2) * gap + mixerGap;
    const auto targetWidth = [&](const juce::Button& b) { return icons ? style::metrics::toolTarget : textWidth(b); };
    const bool viewsBelow = viewWidth > available;
    const int rightGroup = viewsBelow ? transportEnd : transportEnd - viewWidth - style::metrics::sectionGap;
    int vx = viewsBelow ? 84 : transportEnd - viewWidth;
    for (auto* b : views)
    {
        b->setBounds(vx, viewsBelow ? getHeight() - 34 : ty + 1, targetWidth(*b), 26);
        vx = b->getRight() + (b == &racksButton ? mixerGap : gap);
    }
    // At the minimum width the format word gives up what the bars counter needs.
    transport(positionFormatButton, juce::jlimit(44, 64, rightGroup - x - 6 - 112));
    transport(positionField, 112);
    // D135: the Performance readout is always shown, right-aligned before the view buttons; the time counter and
    // the format share what is left and yield first. Only at the narrowest windows does the readout give way too.
    const int readoutWidth = performanceReadout.preferredWidth();
    performanceReadout.setVisible(x + readoutWidth <= rightGroup);
    const int countersEnd = performanceReadout.isVisible() ? rightGroup - readoutWidth - 6 : rightGroup;
    if (performanceReadout.isVisible())
        performanceReadout.setBounds(rightGroup - readoutWidth, ty, readoutWidth, style::metrics::toolTarget);
    else performanceReadout.setBounds({});
    // D65: the time counter yields to the transport glyphs when the right-hand group would overlap it.
    // The bars counter, the time counter and the device format read as three groups: a divider in a wider gap
    // between them (painted in paint()).
    constexpr int counterGap = 10;
    secondaryPosition.setVisible(!viewsBelow && x + counterGap + 112 <= countersEnd);
    if (secondaryPosition.isVisible()) { x += counterGap; transport(secondaryPosition, 112); }
    else secondaryPosition.setBounds({});
    // UI11: the device format follows the time counter, compact when the full form does not fit, and
    // yields before it.
    const int formatWidth = !secondaryPosition.isVisible() ? 0
                          : x + counterGap + style::FormatDisplay::wideWidth <= countersEnd ? style::FormatDisplay::wideWidth
                          : x + counterGap + style::FormatDisplay::compactWidth <= countersEnd ? style::FormatDisplay::compactWidth : 0;
    formatDisplay.setVisible(formatWidth > 0);
    if (formatWidth > 0) { x += counterGap; transport(formatDisplay, formatWidth); }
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
                                : visibilityVisible ? static_cast<juce::Component*>(&visibilityPanel)
                                : assistantVisible ? static_cast<juce::Component*>(&assistantPanel) : nullptr;
    if (dock != nullptr)
    {
        lastDock = dock;
        lastDockWidth = dock == &browser ? browser.preferredWidth()
                      : dock == &visibilityPanel ? visibilityPanel.preferredWidth()
                      : dock == &assistantPanel ? AssistantPanel::width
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
    const int toolbarY = transportBounds.getBottom() + pad;
    // The lower panels live between the side drawers, which take the whole height.
    const int lowerLeft = pad + juce::roundToInt((style::metrics::inspectorWidth + pad) * leftShown);
    const int dockWidth = lastDockWidth;
    const int lowerRight = getWidth() - pad - juce::roundToInt((dockWidth + pad) * rightShown);
    // A closing drawer slides out past the window edge.
    const int leftSlide = juce::roundToInt((1.0f - leftShown) * (style::metrics::inspectorWidth + pad));
    const int rightSlide = juce::roundToInt((1.0f - rightShown) * (dockWidth + pad));
    const auto docked = [&](const juce::Component& panel)
    { return &panel == dock || (dock == nullptr && &panel == lastDock && rightShown > 0.0f); };
    mixerSectionsButton.setBounds(lowerLeft, lowerToolbarY + 2, 84, style::metrics::controlHeight);
    style::ToolRow tools(lowerLeft, toolbarY, lowerRight, rollFitWidthButton, rollFitHeightButton);
    tools.group({ { rollSelectButton }, { rollDrawButton }, { rollPaintButton }, { rollEraseButton }, { rollCutButton }, { rollGlueButton }, { rollShapeButton } }, 4);
    tools.group({ { rollShapeMenu, 150 } });
    if (roll.foldButton.getParentComponent() == this)
        tools.group({ { rollScaleButton, 60 }, { roll.foldButton, 96 } });
    else tools.group({ { rollScaleButton, 60 } });
    tools.group({ { snapLabel, 32 }, { snapBox, 112 }, { feelBox, 92 } });
    if (stepInput.active())
        tools.group({ { stepButton, 52 }, { stepLengthBox, 64 }, { stepTriplet, 24 }, { stepDotted, 24 }, { stepVelocityButton, 140 } });
    else
        tools.group({ { lengthLabel, 52 }, { lengthBox, 108 }, { stepButton, 52 } });
    closeEditorButton.setBounds(lowerRight - 28, lowerToolbarY, 28, 28);
    // Selection is optional when the tools need the whole row.
    const int right = rollFitWidthButton.getX() - style::metrics::sectionGap;
    const bool room = tools.spaceBeforeFits() >= 52 + 6 + 104;
    rollHarmony.setBounds(room ? juce::Rectangle<int>(right - 104, toolbarY + 2, 104, style::metrics::controlHeight) : juce::Rectangle<int>());
    rollHarmonyCaption.setBounds(room ? juce::Rectangle<int>(right - 104 - 6 - 52, toolbarY + 2, 52, style::metrics::controlHeight) : juce::Rectangle<int>());
    const int drawerWidth = functionsDrawer.preferredWidth();
    roll.setLeftInset(drawerWidth); // the keybed and the lanes rest against the drawer
    const bool midiEditor = centreView() == CentreView::editor && !audioEditorShown();
    arrangement.setEditorLayout(tools.height(), midiEditor ? roll.keybedRight() : 0);
    contentTop = toolbarY;
    panelTop = getHeight() - 44 - shownLower;
    const int panelBottom = getHeight() - 44;
    const int mixerY = lowerTop + 48;
    // Side drawers (the channel strip on the left; the playlist, Monitor FX and the Browser docked
    // right) take the whole height between the transport bar and the status row. The arrangement and
    // the lower panels (MIDI editor, Mixer, FX Racks) share the width between them.
    const int drawerHeight = getHeight() - contentTop - 44;
    const int seqX = lowerLeft;
    const int sequenceHeight = panelTop - contentTop;
    constexpr int statusBoxHeight = 76;
    const int inspectorHeight = statusInfoVisible ? std::max(0, drawerHeight - statusBoxHeight - 6) : drawerHeight;
    inspectorViewport.setVisible(leftShown > 0.0f);
    if (leftShown > 0.0f) layoutStrips(pad - leftSlide, contentTop, inspectorHeight);
    statusInfoBox.setVisible(statusInfoVisible);
    if (statusInfoVisible)
    {
        if (leftShown > 0.0f)
            statusInfoBox.setBounds(pad - leftSlide, contentTop + drawerHeight - statusBoxHeight, style::metrics::inspectorWidth, statusBoxHeight);
        else
            statusInfoBox.setBounds(pad, getHeight() - 44 - statusBoxHeight, 260, statusBoxHeight);
        statusInfoBox.toFront(false);
    }
    // D53: the playlist docks right, the channel strip's mirror; the arrangement keeps the rest.
    // D60, D94: Monitor FX and the Browser take the same dock; the three panels are exclusive. The
    // Browser keeps its own width.
    const int playlistWidth = getWidth() - pad - lowerRight;
    playlistPanel.setVisible(docked(playlistPanel));
    playlistPanel.setBounds(getWidth() - pad - style::metrics::inspectorWidth + rightSlide, contentTop, style::metrics::inspectorWidth, drawerHeight);
    monitorFxPanel.setVisible(docked(monitorFxPanel));
    monitorFxPanel.setBounds(playlistPanel.getBounds());
    browser.setVisible(docked(browser));
    browser.setBounds(getWidth() - pad - browser.preferredWidth() + rightSlide, contentTop, browser.preferredWidth(), drawerHeight);
    // D153: Visibility shares the right dock; opening another drawer closes it.
    if (playlistVisible || monitorFxVisible || browserVisible) visibilityVisible = false;
    visibilityPanel.setVisible(docked(visibilityPanel));
    visibilityPanel.setBounds(getWidth() - pad - visibilityPanel.preferredWidth() + rightSlide, contentTop, visibilityPanel.preferredWidth(), drawerHeight);
    // D89: the Assistant shares the right dock; opening any other drawer closes it.
    if (playlistVisible || monitorFxVisible || browserVisible || visibilityVisible) assistantVisible = false;
    assistantPanel.setVisible(docked(assistantPanel));
    assistantPanel.setBounds(getWidth() - pad - AssistantPanel::width + rightSlide, contentTop, AssistantPanel::width, drawerHeight);
    assistantButton.setToggleState(assistantVisible, juce::dontSendNotification);
    const int centreWidth = getWidth() - seqX - pad - playlistWidth;
    arrangement.setBounds(seqX, contentTop, centreWidth, sequenceHeight);
    {
        // D121: MIDI | AUDIO sits at the right end of the track band, above the Editor.
        const auto width = [](const juce::Button& b)
        { return juce::roundToInt(juce::GlyphArrangement::getStringWidth(style::font(style::metrics::body), b.getButtonText())) + 20; };
        const int bandY = arrangement.getY() + arrangement.bodyTop() - style::trackBandHeight;
        const int h = style::metrics::toolTarget - 2, y = bandY + (style::trackBandHeight + style::timelineGap - h) / 2;
        int right = arrangement.getRight() - 16;
        hybridAudioButton.setBounds(right - width(hybridAudioButton), y, width(hybridAudioButton), h);
        right = hybridAudioButton.getX() - 4;
        hybridMidiButton.setBounds(right - width(hybridMidiButton), y, width(hybridMidiButton), h);
    }
    editorDivider.setBounds(seqX, panelTop, centreWidth, 10);
    inspectorButton.setBounds(18, getHeight() - 33, 24, 24);
    infoButton.setBounds(inspectorButton.getRight() + 6, getHeight() - 33, 24, 24);
    infoButton.setToggleState(statusInfoVisible, juce::dontSendNotification);
    browserButton.setBounds(getWidth() - 18 - targetWidth(browserButton), getHeight() - 34, targetWidth(browserButton), 26);
    browserButton.setToggleState(browserVisible, juce::dontSendNotification);
    assistantButton.setBounds(browserButton.getX() - gap - targetWidth(assistantButton), getHeight() - 34, targetWidth(assistantButton), 26);
    visibilityButton.setBounds(assistantButton.getX() - gap - targetWidth(visibilityButton), getHeight() - 34, targetWidth(visibilityButton), 26);
    visibilityButton.setToggleState(visibilityVisible, juce::dontSendNotification);
    mcpIndicator.setBounds(visibilityButton.getX() - 56, getHeight() - 33, 52, 24);
    int statusRight = mcpIndicator.isVisible() ? mcpIndicator.getX() : visibilityButton.getX();
    const int overviewLeft = (viewsBelow ? mixerButton.getRight() : infoButton.getRight()) + 12;
    if (updateBadge.isVisible())
    {
        const int badgeW = updateBadge.preferredWidth();
        const int badgeX = statusRight - 8 - badgeW;
        if (badgeW > 0 && badgeX - overviewLeft >= 80)
        {
            updateBadge.setBounds(badgeX, getHeight() - 32, badgeW, ReleaseUpdateBadge::height);
            statusRight = badgeX;
        }
        else updateBadge.setBounds({});
    }
    else updateBadge.setBounds({});
    const int overviewRight = statusRight - 12;
    projectOverview.setBounds(overviewLeft, getHeight() - 34, std::max(0, overviewRight - overviewLeft), 26);
    status.setBounds(0, 0, 0, 0);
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
    roll.setBounds(columnRight, rollY, areaWidth, std::max(0, panelTop - rollY));
    const int drawerTop = rollY + roll.rulerBottom(); // beside the Transpose and articulation rows too
    functionsDrawer.setBounds(columnRight, drawerTop, drawerWidth, std::max(0, panelTop - drawerTop));
    // D121: in the Editor the timeline keeps room before beat 0 for the keybed and the drawer.
    arrangement.setLeadIn(midiEditor ? roll.keybedRight() : 0);
    syncRollTimeline();
    if (orchestraWindow == nullptr) orchestraView->setBounds(arrangement.getBounds()); // D154
    layoutLinkedNotice();
}
}
