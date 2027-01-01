#include "ArrangementTimeline.h"
#include "ArrangementHelpers.h"

namespace composer
{
void Arrangement::paint(juce::Graphics& g) { g.fillAll(palette::background); }

Arrangement::Arrangement(ProjectSession& s) : session(s), timeline(std::make_unique<Timeline>(*this))
{
    chordWrites = std::make_unique<ChordWriter>(session, *this);
    chordWrites->onDone = [this](const juce::Result& result) { apply(result); };
    for (auto* button : { &selectButton, &rangeButton, &drawButton, &paintButton, &eraseButton, &cutButton, &glueButton, &shapeButton })
    {
        // Icon-only tools: the active tool is a glyph colour, never a filled tile or underline.
        addAndMakeVisible(button);
        button->setClickingTogglesState(true);
        button->setRadioGroupId(2);
    }
    selectButton.setToggleState(true, juce::dontSendNotification);
    // D49: the Durata seed for inline Draw and Paint, the same values as the editor's.
    addChildComponent(noteLengthBox);
    noteLengthBox.setTitle("Inline note length");
    noteLengthBox.setTooltip("Length of new inline notes (shared with the MIDI editor)");
    noteLengthBox.addItemList({ "1/16", "1/8", "1/4", "1/2", "1 bar" }, 1);
    noteLengthBox.setSelectedId(3, juce::dontSendNotification);
    noteLengthBox.onChange = [this]
    {
        const double values[] { 0.25, 0.5, 1, 2, 4 };
        if (onNoteLength && noteLengthBox.getSelectedItemIndex() >= 0) onNoteLength(values[noteLengthBox.getSelectedItemIndex()]);
    };
    selectButton.onClick = [this] { setTool(Tool::select); };
    rangeButton.onClick = [this] { setTool(Tool::range); };
    drawButton.onClick = [this] { setTool(Tool::draw); };
    paintButton.onClick = [this] { setTool(Tool::paint); };
    eraseButton.onClick = [this] { setTool(Tool::erase); };
    cutButton.onClick = [this] { setTool(Tool::cut); };
    glueButton.onClick = [this] { setTool(Tool::glue); };
    shapeButton.onClick = [this] { setTool(Tool::shape); };
    addAndMakeVisible(shapeMenu);
    shapeMenu.onCommand = [this](int id)
    {
        if (onCommand) onCommand(id);
        setTool(Tool::shape);
    };
    shapeMenu.shortcut = [this](int id) { return commandShortcut ? commandShortcut(id) : juce::String(); };
    // D61.3 review: the project grid, as the MIDI editor's tool row shows it (the owner wires the two boxes).
    addAndMakeVisible(gridBox);
    addAndMakeVisible(gridFeelBox);
    // As in the MIDI editor: the boxes are the snap grid, not the Shape period.
    addAndMakeVisible(snapLabel);
    snapLabel.setColour(juce::Label::textColourId, palette::secondary);
    snapLabel.setFont(style::font(style::metrics::small));
    snapLabel.setBorderSize({});
    addAndMakeVisible(tabTargetLabel);
    tabTargetLabel.setColour(juce::Label::textColourId, palette::secondary);
    tabTargetLabel.setFont(style::font(style::metrics::small));
    tabTargetLabel.setBorderSize({});
    addAndMakeVisible(tabTargetBox);
    tabTargetBox.setTitle("Tab target");
    tabTargetBox.setWantsKeyboardFocus(false);
    tabTargetBox.addItem("Zero crossing", 1);
    tabTargetBox.addItem("Transient or part edge", 2);
    tabTargetBox.onChange = [this]
    {
        session.setTabTargetMode(tabTargetBox.getSelectedId() == 2 ? range::Target::transient : range::Target::zeroCrossing);
        timeline->repaint();
        focusTimeline();
    };
    for (auto* button : { &fitWidthButton, &fitHeightButton })
    {
        addAndMakeVisible(button);
        button->setMouseClickGrabsKeyboardFocus(false);
    }
    fitWidthButton.onClick = [this] { fitWidth(); };
    fitHeightButton.onClick = [this] { fitHeight(); };
    addAndMakeVisible(gainLinesButton);
    gainLinesButton.setMouseClickGrabsKeyboardFocus(false);
    gainLinesButton.onClick = [this] { if (onCommand) onCommand(command::showGainLines); else setShowGainLines(!session.showGainLines()); };
    // D05 refinement: the waveform zoom glyph fills the scroll bars' corner; secondary at ×1, accent above.
    waveformZoomButton.setRestColour(palette::secondary);
    waveformZoomButton.setMouseClickGrabsKeyboardFocus(false);
    waveformZoomButton.setWantsKeyboardFocus(false);
    waveformZoomButton.onClick = [this] { showWaveformZoom(); };
    addAndMakeVisible(waveformZoomButton);
    scrollBars.setCorner(&waveformZoomButton);
    addAndMakeVisible(viewport);
    addChildComponent(importProgress); // D05: over the viewport, so the timeline's ghost rows never cover it
    importProgress.onCancel = [this] { if (onCancelImport) onCancelImport(); };
    viewport.onScroll = [this]
    {
        // D105: a scroll near the axis window's edge moves the window (layoutAxis does nothing otherwise).
        if (!layingAxis && timeline->getWidth() >= Timeline::axisWindow) layoutAxis(horizontalView());
        timeline->updateControls(false);
        timeline->repaint();
        updateFitButtons();
        if (onTimelineViewChanged) onTimelineViewChanged();
    };
    scrollBars.horizontalAxis = [this]
    { return std::pair<double, double>(std::max<double>(timeline->getWidth(), std::round(timeline->labelWidth + timeline->leadIn + timeline->axisEnd * timeline->scale)), horizontalView()); };
    scrollBars.onHorizontalScroll = [this](double x) { layoutAxis(x); };
    viewport.onWheel = [this](const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
    {
        // D49: a plain wheel over an inline part scrolls its track's pitches instead of the rows.
        if (!e.mods.isAnyModifierKeyDown() && timeline->wheelInline(e.getEventRelativeTo(timeline.get()).position, wheel)) return true;
        return scrollBars.wheel(e, wheel);
    };
    viewport.setViewedComponent(timeline.get(), false);
    scrollBars.onZoom = [this](bool vertical, double steps, std::optional<juce::Point<int>> anchor)
    {
        if (vertical) zoomTracks(steps > 0, anchor ? std::optional<int>(anchor->y) : std::nullopt);
        else zoom(std::pow(1.25, steps), anchor ? std::optional<int>(anchor->x) : std::nullopt);
    };
    refresh();
}
Arrangement::~Arrangement()
{
    // D149: an open icon picker goes with the project; left modal, it would keep plugin editors from opening.
    if (iconPicker != nullptr)
        if (auto* box = iconPicker->findParentComponentOfClass<juce::CallOutBox>())
        {
            box->setVisible(false);
            box->exitModalState(0);
        }
    viewport.setViewedComponent(nullptr, false);
}
style::Icon Arrangement::currentToolIcon() const
{
    switch (tool)
    {
        case Tool::draw: return style::Icon::draw;
        case Tool::paint: return style::Icon::paint;
        case Tool::erase: return style::Icon::erase;
        case Tool::cut: return style::Icon::scissors;
        case Tool::glue: return style::Icon::glue;
        case Tool::shape: return style::Icon::shape;
        case Tool::range: return style::Icon::range;
        case Tool::select: break;
    }
    return style::Icon::select;
}
void Arrangement::setTool(Tool value)
{
    timeline->cancel();
    tool = value;
    // The pointer follows the tool immediately, even before the mouse moves again.
    timeline->setMouseCursor(style::toolCursor(currentToolIcon()));
    const bool selects = tool == Tool::select || tool == Tool::range || tool == Tool::cut || tool == Tool::glue || tool == Tool::shape;
    timeline->lane.setTool(tool == Tool::erase ? TempoLane::Tool::erase : selects ? TempoLane::Tool::select : TempoLane::Tool::draw);
    timeline->markers.setTool(tool == Tool::erase ? MarkerLanes::Tool::erase : selects ? MarkerLanes::Tool::select : MarkerLanes::Tool::draw);
    timeline->lane.setToolCursor(style::toolCursor(currentToolIcon()));
    timeline->markers.setToolCursor(style::toolCursor(currentToolIcon()));
    timeline->chords.setTool(tool == Tool::erase ? ChordLane::Tool::erase : selects ? ChordLane::Tool::select : ChordLane::Tool::draw);
    timeline->chords.setToolCursor(style::toolCursor(currentToolIcon()));
    timeline->transposition.setTool(tool == Tool::erase ? TransposeLane::Tool::erase : selects ? TransposeLane::Tool::select : TransposeLane::Tool::draw);
    timeline->transposition.setToolCursor(style::toolCursor(currentToolIcon()));
    timeline->blocks.setToolCursor(style::toolCursor(currentToolIcon()));
    selectButton.setToggleState(tool == Tool::select, juce::dontSendNotification);
    rangeButton.setToggleState(tool == Tool::range, juce::dontSendNotification);
    drawButton.setToggleState(tool == Tool::draw, juce::dontSendNotification);
    paintButton.setToggleState(tool == Tool::paint, juce::dontSendNotification);
    eraseButton.setToggleState(tool == Tool::erase, juce::dontSendNotification);
    cutButton.setToggleState(tool == Tool::cut, juce::dontSendNotification);
    glueButton.setToggleState(tool == Tool::glue, juce::dontSendNotification);
    shapeButton.setToggleState(tool == Tool::shape, juce::dontSendNotification);
    if (tool == Tool::select || tool == Tool::range || tool == Tool::draw) timeline->partKeyboardTarget = true;
    timeline->repaint();
}
void Arrangement::cutParts(std::vector<juce::ValueTree> parts, std::vector<double> beats)
{
    if (parts.empty() || beats.empty()) return;
    if (!session.splitCrossesNotes(parts, beats))
    {
        apply(session.splitParts(parts, beats, true));
        return;
    }
    juce::Component::SafePointer<Arrangement> safe(this);
    cutConfirmation = style::Dialog::showScopedAsync(style::Dialog::Options().withTitle("Notes cross the cut")
        .withMessage("Cut the crossing notes at the line, or keep each one whole in the part where it starts?")
        .withAssociatedComponent(this).withButton("Split notes", 1).withButton("Keep notes whole", 2).withButton("Cancel", 0),
        [safe, parts = std::move(parts), beats = std::move(beats)](int result)
        { if (safe && result != 0) safe->apply(safe->session.splitParts(parts, beats, result == 1)); });
}
void Arrangement::splitAtPlayhead()
{
    if (timeline->partKeyboardTarget && performRangeCommand(command::splitAtPlayhead)) return;
    auto targets = session.selectedArrangementParts();
    // Several selected tracks cut together: every part of those tracks that the playhead crosses is split.
    const auto& selectedTracks = session.selectedTrackIdentities();
    if (selectedTracks.size() > 1)
    {
        for (const auto& part : session.parts())
            for (const auto& track : selectedTracks)
                if (session.trackIdentity(part.track) == track
                    && std::find(targets.begin(), targets.end(), part.identity) == targets.end())
                    targets.push_back(part.identity);
    }
    else if (targets.empty())
        for (const auto& part : session.parts())
            if (part.track == session.selectedTrackIndex()) targets.push_back(part.identity);
    cutParts(targets, { session.positionInBeats() });
}
void Arrangement::addTrackNow() { apply(session.addTrack()); }
void Arrangement::addPartNow()
{
    const auto track = session.selectedTrackIndex();
    double end = 0;
    for (const auto& part : session.parts()) if (part.track == track) end = std::max(end, part.start + part.length);
    timeline->partKeyboardTarget = true;
    apply(session.addPart(track, end));
}
int Arrangement::trackColumnWidth() const { return timeline->labelWidth; }
float Arrangement::localXOfBeat(double beat) const
{
    return getLocalPoint(timeline.get(), juce::Point<float>(timeline->xOfBeat(beat), 0.0f)).x;
}
double Arrangement::localXOfBeatExact(double beat) const
{
    return viewport.getX() + timeline->xOfBeatExact(beat) - viewport.getViewPositionX();
}
int Arrangement::timeAreaX() const { return viewport.getX() + timeline->labelWidth; }
int Arrangement::timeAreaWidth() const { return std::max(0, viewport.getMaximumVisibleWidth() - timeline->labelWidth); }
void Arrangement::followTo(double x)
{
    const auto visible = viewport.getMaximumVisibleWidth();
    if (const auto end = (x + visible - timeline->labelWidth - timeline->leadIn) / timeline->scale; end > timeline->axisEnd)
        timeline->axisEnd = end + visible / timeline->scale;
    layoutAxis(x);
}
int Arrangement::bodyTop() const { return viewport.getY() + timeline->headerHeight(); }
int Arrangement::rulerBottom() const { return viewport.getY() + timeline->rulerHeight(); }
double Arrangement::axisWidth() const { return std::round(timeline->labelWidth + timeline->leadIn + timeline->axisEnd * timeline->scale); }
double Arrangement::maxViewX() const { return std::max(0.0, axisWidth() - viewport.getMaximumVisibleWidth()); }
void Arrangement::setLeadIn(int pixels)
{
    if (timeline->leadIn == pixels) return;
    // The view keeps its pixel position, so the beats move with the keybed's right edge.
    const auto view = horizontalView();
    timeline->leadIn = pixels;
    layoutAxis(view);
    timeline->updateControls();
    timeline->repaint();
}
void Arrangement::zoomAt(double factor, int localX) { zoom(factor, localX - viewport.getX()); }
void Arrangement::showBeats(double start, double end, int leading, bool glide, double maxScale)
{
    if (!(end > start)) return;
    const double width = viewport.getMaximumVisibleWidth() - timeline->labelWidth - leading - 16;
    if (width <= 0) return;
    const double scale = std::clamp(width / (end - start), ProjectSession::ViewZoom::minArrangement,
                                    std::min(maxScale, ProjectSession::ViewZoom::maxArrangement));
    setScale(scale, timeline->leadIn + start * scale - leading, glide);
}
void Arrangement::setToolRowShown(bool shown)
{
    if (toolRow == shown) return;
    toolRow = shown;
    for (auto* control : std::initializer_list<juce::Component*> { &selectButton, &rangeButton, &drawButton, &paintButton, &gainLinesButton,
                                                                  &eraseButton, &cutButton, &glueButton, &shapeButton, &shapeMenu, &snapLabel,
                                                                  &gridBox, &gridFeelBox, &tabTargetLabel, &tabTargetBox, &fitWidthButton, &fitHeightButton })
        control->setVisible(shown);
    layoutTools();
    refresh(false);
}
juce::Rectangle<int> Arrangement::selectedPartsBounds() const
{
    const auto selected = session.selectedParts();
    juce::Rectangle<float> all;
    for (const auto& part : displayed)
        if (std::find(selected.begin(), selected.end(), part.identity) != selected.end())
            all = all.isEmpty() ? timeline->bounds(part) : all.getUnion(timeline->bounds(part));
    if (all.isEmpty()) return {};
    const auto shown = getLocalArea(timeline.get(), all.getSmallestIntegerContainer());
    return shown.getIntersection(viewport.getBounds().withTrimmedLeft(trackColumnWidth()));
}
void Arrangement::setTrackColumnWidth(int width)
{
    timeline->preferredLabelWidth = std::clamp(width, 130, 600);
    layoutTrackColumn();
}
void Arrangement::layoutTrackColumn()
{
    // Reserve musical canvas past the drawer and keybed, without losing the user's column width.
    const int available = viewport.getMaximumVisibleWidth() - editorLeadingWidth - style::metrics::minimumHeaderWidth;
    const int value = std::min(timeline->preferredLabelWidth, std::max(130, available));
    const int delta = value - timeline->labelWidth;
    timeline->labelWidth = value;
    timeline->setSize(std::max(viewport.getMaximumVisibleWidth(), timeline->getWidth() + delta), timeline->getHeight());
    timeline->updateControls();
    timeline->repaint();
    if (delta != 0 && onTrackColumnWidthChanged) onTrackColumnWidthChanged();
}
void Arrangement::updateTrackControls() { timeline->updateControls(); }
void Arrangement::focusTrackSearch() { timeline->search.grabKeyboardFocus(); }
bool Arrangement::trackSearchFocused() const { return timeline->search.hasKeyboardFocus(true); }
juce::String Arrangement::trackSearchText() const { return timeline->search.getText(); }
void Arrangement::setTrackSearchText(const juce::String& text)
{
    // JUCE posts the field's change message; the filter follows at once.
    timeline->search.setSearchText(text);
    timeline->applySearch();
}
void Arrangement::showAddTrackMenu()
{
    // D101: the Tracks menu's creation commands, in its order, with their live bindings.
    const auto presets = trackPresetMenu ? trackPresetMenu() : juce::PopupMenu();
    auto menu = trackCreationMenu::build(commandShortcut, false, {}, trackPresetMenu ? &presets : nullptr);
    auto& anchor = timeline->addButton;
    menu.showMenuAsync(menuAnchor::options(menuAnchor::onScreen(anchor) ? &anchor : nullptr),
        [safe = juce::Component::SafePointer<Arrangement>(this)](int id)
        {
            if (safe == nullptr || id <= 0) return; // a preset item runs its own action
            // A new track always shows: an active search would hide it. The timeline takes focus so the
            // creation command (unavailable while a text field has focus) runs.
            safe->setTrackSearchText({});
            safe->focusTimeline();
            if (safe->onCommand) safe->onCommand(id);
        });
}
// D110: the track presets by category under the "+", for the command that recalls one by keystroke.
void Arrangement::showTrackPresetMenu()
{
    if (!trackPresetMenu) return;
    auto menu = trackPresetMenu();
    auto& anchor = timeline->addButton;
    menu.showMenuAsync(menuAnchor::options(menuAnchor::onScreen(anchor) ? &anchor : nullptr));
}
void Arrangement::updateCommandHints()
{
    timeline->updateControls();
    {
        const auto find = commandShortcut ? commandShortcut(command::findTrack) : juce::String();
        timeline->search.setTextToShowWhenEmpty("Find track", palette::secondary);
        timeline->search.setShortcutHint(find);
        timeline->addButton.setTooltip(withShortcut("Add track", commandShortcut ? commandShortcut(command::showAddTrackMenu) : juce::String(), "  ("));
    }
    if (!commandShortcut) return;
    const auto hint = [this](juce::Button& button, int id)
    { button.setTooltip(withShortcut(button.getTitle(), commandShortcut(id), "  (")); };
    hint(selectButton, command::arrangementSelect); hint(rangeButton, command::arrangementRange); hint(drawButton, command::arrangementDraw);
    hint(paintButton, command::arrangementPaint); hint(eraseButton, command::arrangementErase); hint(cutButton, command::arrangementCut);
    hint(glueButton, command::arrangementGlue);
    hint(shapeButton, command::arrangementShape);
    hint(fitWidthButton, command::fitArrangementWidth); hint(fitHeightButton, command::fitArrangementHeight);
    hint(gainLinesButton, command::showGainLines);
    updateWaveformZoomButton();
}
void Arrangement::updateWaveformZoomButton()
{
    const auto factor = session.waveformZoom();
    waveformZoomButton.setToggleState(factor > ProjectSession::minWaveformZoom, juce::dontSendNotification);
    waveformZoomButton.setTooltip(withShortcut("Waveform zoom " + WaveformZoomView::text(factor),
                                               commandShortcut ? commandShortcut(command::waveformZoom) : juce::String(), "  ("));
}
void Arrangement::setWaveformZoom(double factor)
{
    session.setWaveformZoom(factor);
    updateWaveformZoomButton();
    if (auto* view = waveformZoomView(); view != nullptr && std::abs(view->factor() - session.waveformZoom()) > 1.0e-9)
        view->setFactor(session.waveformZoom());
    timeline->repaint();
}
WaveformZoomView* Arrangement::waveformZoomView() const
{
    return waveformZoomBox != nullptr ? dynamic_cast<WaveformZoomView*>(waveformZoomBox->getChildComponent(0)) : nullptr;
}
void Arrangement::showWaveformZoom()
{
    if (waveformZoomBox != nullptr) { waveformZoomBox->dismiss(); return; }
    auto view = std::make_unique<WaveformZoomView>(session.waveformZoom());
    juce::Component::SafePointer<Arrangement> safe(this);
    view->onChange = [safe](double factor) { if (safe) safe->setWaveformZoom(factor); };
    auto& box = juce::CallOutBox::launchAsynchronously(std::move(view), waveformZoomButton.getScreenBounds(), nullptr);
    box.setLookAndFeel(&getLookAndFeel());
    waveformZoomBox = &box;
}
juce::String Arrangement::audioPartTooltip(const juce::ValueTree& identity) const
{
    const auto view = session.audioPart(identity);
    if (!view || view->missing) return {};
    const auto name = session.partName(identity);
    auto text = name;
    if (view->reversed) text << juce::String::fromUTF8(" · Reversed");
    if (std::abs(view->stretch - 1.0) > 1.0e-6) text << juce::String::fromUTF8(" · Stretch ") << juce::roundToInt(view->stretch * 100.0) << " %";
    // D75: a mode other than Polyphonic, as the name row shows it, and what it does.
    if (view->originalSeconds > 0 && view->araPlugin.isEmpty() && view->stretchMode != stretch::Mode::polyphonic)
        text << juce::String::fromUTF8(" · ") << stretch::nameOf(view->stretchMode) << (view->stretchModeOwn ? "" : " (Auto)")
             << juce::String::fromUTF8(" — ") << stretch::engineOf(view->stretchMode);
    if (std::abs(view->gainDb) >= 0.05) text << juce::String::fromUTF8(" · Gain ") << Timeline::gainText(view->gainDb);
    // D87: "… · ARA: Melodyne", or "… · ARA: VocAlign Ultra is not installed · Plays the original audio".
    if (view->araPlugin.isNotEmpty())
    {
        text << juce::String::fromUTF8(" · ARA: ") << view->araPlugin << (view->araFollowsTrack ? " (track)" : "");
        if (view->araProblem.isNotEmpty()) text << " " << view->araProblem << juce::String::fromUTF8(" · Plays the original audio");
    }
    if (view->araRenderedFrom.isNotEmpty()) text << juce::String::fromUTF8(" · ARA: ") << view->araRenderedFrom << ", rendered";
    return text == name ? juce::String() : text;
}
AudioProcessView* Arrangement::audioProcessView() const
{
    return processBox != nullptr ? dynamic_cast<AudioProcessView*>(processBox->getChildComponent(0)) : nullptr;
}
void Arrangement::launchAudioProcess(std::unique_ptr<juce::Component> view, const std::vector<std::pair<juce::ValueTree, audioAnalysis::Region>>& regions)
{
    // Hung from the part that starts first; one scrolled out of view leaves the call-out over the timeline.
    std::optional<PartInfo> anchor;
    for (const auto& part : session.parts())
        for (const auto& entry : regions)
            if (part.identity == entry.first && (!anchor || part.start < anchor->start)) anchor = part;
    auto area = timeline->getScreenBounds().withSizeKeepingCentre(1, 1);
    if (anchor)
    {
        const auto local = timeline->bounds(*anchor).toNearestInt().getIntersection(timeline->getLocalBounds());
        if (!local.isEmpty()) area = timeline->localAreaToGlobal(local.withWidth(std::min(local.getWidth(), 120)));
    }
    auto& box = juce::CallOutBox::launchAsynchronously(std::move(view), area, nullptr);
    box.setLookAndFeel(&getLookAndFeel());
    processBox = &box;
}
void Arrangement::setShowGainLines(bool shown)
{
    session.setShowGainLines(shown);
    gainLinesButton.setToggleState(shown, juce::dontSendNotification);
    timeline->repaint();
}
void Arrangement::showPartGain()
{
    if (processBox != nullptr) return;
    std::vector<PartGainView::Part> parts;
    std::optional<PartInfo> anchor;
    const auto selection = session.selectedArrangementParts();
    for (const auto& part : session.parts())
    {
        if (std::find(selection.begin(), selection.end(), part.identity) == selection.end()) continue;
        if (!part.audio || !session.canEditGainCurve(part.identity) || session.isAudioTakePart(part.identity)) continue;
        parts.push_back({ part.identity, part.name, session.partGainDb(part.identity) });
        if (!anchor || part.start < anchor->start) anchor = part;
    }
    if (parts.empty()) return;
    // The anchor part's gain is the one the slider shows.
    std::stable_partition(parts.begin(), parts.end(), [&anchor](const auto& p) { return p.identity == anchor->identity; });
    auto view = std::make_unique<PartGainView>(std::move(parts));
    juce::Component::SafePointer<Arrangement> safe(this);
    view->onChange = [safe](std::vector<std::pair<juce::ValueTree, double>> gains, bool continuing)
    {
        if (!safe) return;
        const auto result = safe->session.changeAudioPartGains(gains, continuing);
        if (result.failed() && safe->onError) safe->onError(result.getErrorMessage());
        safe->timeline->repaint();
        if (safe->onChanged) safe->onChanged();
    };
    auto area = timeline->getScreenBounds().withSizeKeepingCentre(1, 1);
    const auto local = timeline->bounds(*anchor).toNearestInt().getIntersection(timeline->getLocalBounds());
    if (!local.isEmpty()) area = timeline->localAreaToGlobal(local.withWidth(std::min(local.getWidth(), 120)));
    auto& box = juce::CallOutBox::launchAsynchronously(std::move(view), area, nullptr);
    box.setLookAndFeel(&getLookAndFeel());
    processBox = &box;
}
void Arrangement::showNormalise()
{
    if (processBox != nullptr) return;
    const auto regions = session.audioAnalysisRegions(session.selectedArrangementParts());
    if (regions.empty()) return;
    std::vector<juce::String> names;
    for (const auto& entry : regions) names.push_back(session.partName(entry.first));
    auto view = std::make_unique<NormaliseView>(regions, names, audioAnalysis::loadNormalise(session.applicationSettings()));
    juce::Component::SafePointer<Arrangement> safe(this);
    view->onSettings = [safe](const audioAnalysis::NormaliseSettings& s) { if (safe) audioAnalysis::save(safe->session.applicationSettings(), s); };
    view->onApply = [safe](std::vector<std::pair<juce::ValueTree, double>> gains)
    {
        if (!safe) return;
        const auto result = safe->session.setAudioPartGains(gains);
        if (result.failed() && safe->onError) safe->onError(result.getErrorMessage());
        safe->refresh();
        if (safe->onChanged) safe->onChanged();
    };
    launchAudioProcess(std::move(view), regions);
}
void Arrangement::showStripSilence()
{
    if (processBox != nullptr) return;
    const auto regions = session.audioAnalysisRegions(session.selectedArrangementParts());
    if (regions.empty()) return;
    std::vector<juce::String> names;
    for (const auto& entry : regions) names.push_back(session.partName(entry.first));
    auto view = std::make_unique<StripSilenceView>(regions, names, audioAnalysis::loadStrip(session.applicationSettings()));
    juce::Component::SafePointer<Arrangement> safe(this);
    view->onSettings = [safe](const audioAnalysis::StripSettings& s) { if (safe) audioAnalysis::save(safe->session.applicationSettings(), s); };
    view->onPreview = [safe](std::optional<std::pair<std::vector<ProjectSession::StripPlan>, double>> preview)
    {
        if (!safe) return;
        if (!preview) safe->stripPreview.reset();
        else
        {
            StripPreview next;
            next.thresholdDb = preview->second;
            for (auto& plan : preview->first) next.parts.emplace_back(plan.part, plan.kept);
            safe->stripPreview = std::move(next);
        }
        safe->timeline->repaint();
    };
    view->onApply = [safe](std::vector<ProjectSession::StripPlan> plans, double fadeIn, double fadeOut)
    {
        if (!safe) return;
        safe->stripPreview.reset();
        const auto result = safe->session.stripSilence(plans, fadeIn, fadeOut);
        if (result.failed() && safe->onError) safe->onError(result.getErrorMessage());
        safe->refresh();
        if (safe->onChanged) safe->onChanged();
    };
    launchAudioProcess(std::move(view), regions);
}
bool Arrangement::fitActive(int id) const
{
    const auto width = id == command::fitArrangementWidth;
    const auto& fits = session.arrangementFits();
    const auto& after = width ? fits.afterWidth : fits.afterHeight;
    if (!after.active) return false;
    std::vector<juce::String> tracks;
    for (const auto& entry : after.heights) tracks.push_back(entry.first);
    auto now = fitState(width, tracks);
    now.active = true;
    return now == after;
}
void Arrangement::updateFitButtons()
{
    fitWidthButton.setToggleState(fitActive(command::fitArrangementWidth), juce::dontSendNotification);
    fitHeightButton.setToggleState(fitActive(command::fitArrangementHeight), juce::dontSendNotification);
}
bool Arrangement::editVelocity() { return timeline->editSelectedVelocity(); }
bool Arrangement::noteKeysTarget() const { return timeline->partKeyboardTarget && timeline->noteKeyboardTarget; }
void Arrangement::toggleInlineEditing(bool velocityLane)
{
    auto targets = session.selectedTrackIdentities();
    std::erase_if(targets, [this, velocityLane](const auto& track)
                  { return velocityLane ? !session.inlineEditing(track) : !session.canAcceptMidiParts(track); });
    if (targets.empty()) return;
    const auto on = [this, velocityLane](const auto& track)
    { return velocityLane ? session.inlineVelocityLane(track) : session.inlineEditing(track); };
    const bool enable = !std::all_of(targets.begin(), targets.end(), on);
    if (velocityLane) session.setInlineVelocityLane(targets, enable);
    else session.setInlineEditing(targets, enable);
    timeline->cancel();
    if (onChanged) onChanged();
}
bool Arrangement::partKeysTarget() const { return timeline->partKeyboardTarget; }
void Arrangement::focusTimeline() { if (timeline->isShowing()) timeline->grabKeyboardFocus(); }
void Arrangement::extendTrackSelection(int direction) { timeline->extendTrackSelection(direction); }
bool Arrangement::tempoKeysTarget() const { return timeline->lane.hasKeyboardFocus(false); }
bool Arrangement::tempoHasSelection() const { return timeline->lane.hasSelection(); }
void Arrangement::focusTempo() { if (timeline->lane.isShowing()) timeline->lane.grabKeyboardFocus(); }
bool Arrangement::markerKeysTarget() const { return timeline->markers.hasKeyboardFocus(false); }
bool Arrangement::markerHasSelection() const { return !timeline->markers.selectedMarkers().empty(); }
std::vector<int> Arrangement::selectedMarkers() const { return timeline->markers.selectedMarkers(); }
void Arrangement::selectMarkers(std::vector<int> ids) { timeline->markers.select(std::move(ids)); }
bool Arrangement::chordKeysTarget() const { return timeline->chords.hasKeyboardFocus(false); }
bool Arrangement::chordHasSelection() const { return !timeline->chords.selectedChords().empty(); }
bool Arrangement::chordCanPaste() const { return timeline->chords.canPaste(); }
ChordLane& Arrangement::chordLane() const { return timeline->chords; }
bool Arrangement::transposeKeysTarget() const { return timeline->transposition.hasKeyboardFocus(false); }
bool Arrangement::transposeHasSelection() const { return !timeline->transposition.selectedEvents().empty(); }
TransposeLane& Arrangement::transposeLane() const { return timeline->transposition; }
void Arrangement::writeChords(const juce::ValueTree& track, std::vector<chord::Event> events, const juce::ValueTree& part, bool dialog)
{
    if (dialog) chordWrites->open(track, std::move(events));
    else chordWrites->write(track, std::move(events), part);
}
std::vector<int> Arrangement::takeLaneRows() const
{
    std::vector<int> result;
    for (int r = 0; r < static_cast<int>(timeline->rows.size()); ++r)
        if (timeline->rows[static_cast<size_t>(r)].takeLane()) result.push_back(r);
    return result;
}
juce::Button* Arrangement::takesChip(const juce::ValueTree& track) const
{
    for (auto& c : timeline->controls) if (c->target == track) return &c->takesToggle;
    return nullptr;
}
juce::Button* Arrangement::takeLaneHeader(const juce::ValueTree& track, int take) const
{
    const auto it = timeline->takeHeaders.find(Timeline::laneID(track, "take:" + juce::String(take)));
    return it == timeline->takeHeaders.end() ? nullptr : it->second.get();
}
juce::Point<float> Arrangement::takeLanePoint(int row, double beat) const
{
    return { static_cast<float>(timeline->xOfBeatExact(beat)), static_cast<float>(timeline->top(row) + 20) };
}
juce::Point<float> Arrangement::takeLaneSeam(int row, double beat) const
{
    return { static_cast<float>(timeline->xOfBeatExact(beat)), static_cast<float>(timeline->top(row) + timeline->height(row)) };
}
void Arrangement::takeLaneHeaderAction(const juce::ValueTree& track, int take, bool rename) const
{
    const auto found = timeline->takeHeaders.find(timeline->laneID(track, "take:" + juce::String(take)));
    if (found == timeline->takeHeaders.end()) return;
    if (auto& header = *found->second; rename) { if (header.onRename) header.onRename(); }
    else if (header.onUse) header.onUse();
}
juce::TextEditor* Arrangement::nameField() const { return timeline->nameEditor.isVisible() ? &timeline->nameEditor : nullptr; }
std::optional<std::pair<juce::ValueTree, int>> Arrangement::focusedTakeLane() const
{
    if (timeline == nullptr || timeline->focusedTakeIndex < 0 || !timeline->focusedTakeTrack.isValid()) return std::nullopt;
    if (session.trackTakeCount(timeline->focusedTakeTrack) <= timeline->focusedTakeIndex) return std::nullopt;
    return std::pair { timeline->focusedTakeTrack, timeline->focusedTakeIndex };
}
std::optional<std::pair<juce::ValueTree, double>> Arrangement::focusedCompCut() const
{
    if (timeline == nullptr || !timeline->focusedCut) return std::nullopt;
    const auto& [part, beat] = *timeline->focusedCut;
    for (const auto& cut : session.compCrossfades(part))
        if (std::abs(cut.beat - beat) < 1.0e-6) return timeline->focusedCut;
    return std::nullopt;
}
void Arrangement::editTake(const juce::ValueTree& part, int take)
{
    const auto result = session.editTake(part, take);
    apply(result);
    if (result.failed()) return;
    refresh();
    if (onOpenEditor) onOpenEditor();
}
void Arrangement::showTakeLaneMenu(juce::Point<int> position)
{
    juce::PopupMenu menu;
    menu.setLookAndFeel(&getLookAndFeel());
    const auto add = [&](int id, const juce::String& label, bool danger = false)
    {
        juce::PopupMenu::Item item(label);
        item.itemID = id;
        item.isEnabled = !session.isRecording();
        if (danger) item.colour = palette::danger;
        if (commandShortcut) item.shortcutKeyDescription = commandShortcut(id);
        menu.addItem(std::move(item));
    };
    // D76 board "Gestures, menus and states" D: an audio lane adds Solo take and Reset take gain, and has no editor.
    bool audio = false;
    if (const auto lane = focusedTakeLane())
        for (const auto& part : session.partsWithTake(lane->first, lane->second)) audio |= session.isAudioTakePart(part);
    add(command::takeUseWhole, "Use whole take");
    if (audio)
    {
        juce::PopupMenu::Item solo("Solo take");
        solo.itemID = command::takeSolo;
        if (const auto lane = focusedTakeLane()) solo.isTicked = session.soloTake(lane->first) == lane->second;
        if (commandShortcut) solo.shortcutKeyDescription = commandShortcut(command::takeSolo);
        menu.addItem(std::move(solo));
        const auto lane = focusedTakeLane();
        juce::PopupMenu::Item reset("Reset take gain");
        reset.itemID = command::takeResetGain;
        reset.isEnabled = lane && std::abs(session.takeGain(lane->first, lane->second)) > 1.0e-9 && !session.isRecording();
        if (commandShortcut) reset.shortcutKeyDescription = commandShortcut(command::takeResetGain);
        menu.addItem(std::move(reset));
        menu.addSeparator();
    }
    add(command::takeRename, juce::String::fromUTF8("Rename\xe2\x80\xa6"));
    if (!audio) add(command::takeEdit, "Edit in editor");
    add(command::takeToNewTrack, "Take to new track");
    menu.addSeparator();
    add(command::takeDelete, "Delete take", true);
    juce::Component::SafePointer<Arrangement> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea({ position.x, position.y, 1, 1 }),
                       [safe](int id) { if (safe && id != 0) safe->performCommand(id); });
}
void Arrangement::performCommand(int id)
{
    timeline->endStatePaint();
    if (performRangeCommand(id)) return;
    // D61: a lane pressed last takes the track height presets and steps, exactly like a track.
    if (command::isTrackHeightCommand(id) && timeline->laneKeyboardTarget)
        if (const auto lane = focusedAutomationLane())
        {
            int height = session.automationLaneDefault;
            for (const auto& open : session.automationLanes(lane->first)) if (open.key == lane->second) height = open.height;
            const int preset = command::trackHeightPresetIndex(id);
            const int value = preset >= 0
                ? trackHeight::presets[static_cast<size_t>(preset)]
                : trackHeight::stepped(height, id == command::trackHeightIncrease);
            apply(session.setAutomationLaneHeight(lane->first, lane->second, value));
            refresh();
            return;
        }
    // D66 addition: and so does a take lane pressed last.
    if (command::isTrackHeightCommand(id))
        if (const auto lane = focusedTakeLane())
        {
            const int height = session.takeLaneHeight(lane->first, lane->second);
            const int preset = command::trackHeightPresetIndex(id);
            const int value = preset >= 0
                ? trackHeight::presets[static_cast<size_t>(preset)]
                : trackHeight::stepped(height, id == command::trackHeightIncrease);
            timeline->cancel();
            apply(session.setTakeLaneHeight(lane->first, lane->second, value));
            refresh();
            return;
        }
    if (command::isTrackHeightCommand(id))
    {
        timeline->cancel();
        auto targets = session.selectedTrackIdentities();
        if (targets.empty()) targets = { session.selectedTrackIdentity() };
        applyHeightCommand(id, targets);
        return;
    }
    if (id == command::takeRename || id == command::takeEdit)
    {
        const auto lane = focusedTakeLane();
        if (!lane) { if (onError) onError("Press a take lane first."); return; }
        if (id == command::takeRename) { timeline->beginTakeRename(lane->first, lane->second); return; }
        // The part pressed on the lane, else the selected part holding the take, else the first one.
        const auto holders = session.partsWithTake(lane->first, lane->second);
        auto target = holders.empty() ? juce::ValueTree() : holders.front();
        if (std::find(holders.begin(), holders.end(), session.selectedPart()) != holders.end()) target = session.selectedPart();
        if (std::find(holders.begin(), holders.end(), timeline->focusedTakePart) != holders.end()) target = timeline->focusedTakePart;
        if (target.isValid()) editTake(target, lane->second);
        return;
    }
    // D66: the take commands act on the take lane pressed last (Flatten on the selected parts with takes, else
    // on that lane's track); Show take lanes on the selected track.
    if (id == command::takeLanes)
    {
        const auto track = session.selectedTrackIdentity();
        session.setTakeLanesShown(track, !session.takeLanesShown(track));
        refresh();
        if (onChanged) onChanged();
        return;
    }
    // D76: Solo take and Reset take gain on the take lane pressed last.
    if (id == command::takeSolo || id == command::takeResetGain)
    {
        const auto lane = focusedTakeLane();
        if (!lane) { if (onError) onError("Press a take lane first."); return; }
        if (id == command::takeSolo)
            apply(session.setSoloTake(lane->first, session.soloTake(lane->first) == lane->second ? std::nullopt : std::optional<int>(lane->second)));
        else apply(session.setTakeGain(lane->first, lane->second, 0));
        refresh();
        if (onChanged) onChanged();
        return;
    }
    if (id == command::takeUseWhole || id == command::takeDelete || id == command::takeToNewTrack || id == command::takeFlatten)
    {
        const auto lane = focusedTakeLane();
        if (id == command::takeFlatten)
        {
            std::vector<juce::ValueTree> targets;
            for (const auto& part : session.selectedParts()) if (session.partTakeCount(part) >= 2) targets.push_back(part);
            if (targets.empty() && lane) for (const auto& part : session.partsWithTake(lane->first, 1)) targets.push_back(part);
            apply(session.flattenComp(targets));
        }
        else if (!lane) { if (onError) onError("Press a take lane first."); return; }
        else
        {
            const auto parts = session.partsWithTake(lane->first, lane->second);
            apply(id == command::takeUseWhole ? session.useWholeTake(parts, lane->second)
                  : id == command::takeDelete ? session.deleteTake(parts, lane->second)
                                              : session.takeToNewTrack(parts, lane->second));
            if (id == command::takeDelete) timeline->focusedTakeIndex = -1;
        }
        refresh();
        if (onChanged) onChanged();
        return;
    }
    switch (id)
    {
        case command::trackMute: timeline->toggleState(session.selectedTrackIdentity(), false); break;
        case command::trackSolo: timeline->toggleState(session.selectedTrackIdentity(), true); break;
        case command::chooseTrackColour: chooseTrackColours(session.selectedTrackIdentities().empty()
            ? std::vector<juce::ValueTree> { session.selectedTrackIdentity() } : session.selectedTrackIdentities()); break;
        case command::resetTrackColour: apply(session.resetTrackColours(session.selectedTrackIdentities().empty()
            ? std::vector<juce::ValueTree> { session.selectedTrackIdentity() } : session.selectedTrackIdentities())); break;
        case command::chooseTrackIcon:
        case command::trackIconFromName:
        case command::removeTrackIcon: iconCommand(id, selectedIconTargets()); break;
        case command::addTrack: addTrackNow(); break;
        case command::addAudioTrack: apply(session.addAudioTrack()); break;
        case command::addPart: addPartNow(); break;
        case command::renameTrack: renameTrack(session.selectedTrackIdentity()); break;
        case command::renamePart: renamePart(session.activeArrangementPart()); break;
        case command::arrangementSelect: setTool(Tool::select); break;
        case command::arrangementDraw: setTool(Tool::draw); break;
        case command::arrangementPaint: setTool(Tool::paint); break;
        case command::arrangementErase: setTool(Tool::erase); break;
        case command::arrangementCut: setTool(Tool::cut); break;
        case command::arrangementGlue: setTool(Tool::glue); break;
        case command::arrangementRange: setTool(Tool::range); break;
        case command::arrangementShape: setTool(Tool::shape); break;
        case command::insertTempoPoint: timeline->lane.insertAtPlayhead(); break;
        case command::editTempoPoint: timeline->lane.editSelected(); break;
        case command::tempoPointRamp: timeline->lane.toggleRamp(); break;
        case command::collapseTempoTrack: timeline->lane.toggleCollapsed(); break;
        case command::addMarkerAtPlayhead: timeline->markers.addAtPlayhead(); break;
        case command::addMarkerTrack: timeline->markers.addLane(); break;
        case command::renameMarker: timeline->markers.renameSelected(); break;
        case command::toggleMarkerLock: timeline->markers.toggleLockSelected(); break;
        case command::setLoopToMarkerRange: timeline->markers.loopSelected(); break;
        case command::chooseMarkerTrackColour: timeline->markers.chooseLaneColour(); break;
        case command::resetMarkerTrackColour: timeline->markers.resetLaneColour(); break;
        case command::moveMarkerTrackUp: timeline->markers.moveLane(-1); break;
        case command::moveMarkerTrackDown: timeline->markers.moveLane(1); break;
        case command::chooseMarkerColour: timeline->markers.chooseMarkerColour(); break;
        case command::resetMarkerColour: timeline->markers.resetMarkerColour(); break;
        case command::addChordAtPlayhead: timeline->chords.addAtPlayhead(); break;
        case command::editChord: timeline->chords.editSelected(); break;
        case command::deleteChord: timeline->chords.deleteSelection(); break;
        case command::addScaleChangeAtPlayhead: timeline->chords.addScaleChangeAtPlayhead(); break;
        case command::toggleChordLaneArm: timeline->chords.toggleArm(); break;
        case command::collapseChordLane: timeline->chords.toggleCollapsed(); break;
        case command::showChordTrack: timeline->chords.toggleShown(); break;
        case command::writeChordsToTrack: writeChords(session.selectedTrackIdentity(), timeline->chords.chordsToWrite(), {}, true); break;
        case command::lockChordInversion: timeline->chords.toggleLockSelected(); break;
        case command::playChordsViaSelectedTrack:
            if (const auto track = session.selectedTrackIdentity(); track.isValid()) timeline->chords.setPlayVia(track);
            else if (onError) onError("Select an instrument track first.");
            break;
        case command::stopChordPlayback: timeline->chords.setPlayVia({}); break;
        case command::showTransposeTrack: timeline->transposition.toggleShown(); break;
        case command::collapseTransposeLane: timeline->transposition.toggleCollapsed(); break;
        case command::addTranspositionAtPlayhead: timeline->transposition.addAtPlayhead(); break;
        case command::editTransposition: timeline->transposition.editSelected(); break;
        case command::transpositionUp: timeline->transposition.nudge(1); break;
        case command::transpositionDown: timeline->transposition.nudge(-1); break;
        case command::deleteTransposition: timeline->transposition.deleteSelection(); break;
        case command::deleteSelection:
            // D77: selected gain points go before the parts that hold them.
            if (timeline->gainPointsSelected())
            {
                apply(timeline->automationEditor.deleteSelection(session, "Delete gain points"));
                refresh();
                break;
            }
            if (tempoKeysTarget()) { timeline->lane.deleteSelection(); break; }
            if (markerKeysTarget()) { timeline->markers.deleteSelection(); break; }
            if (chordKeysTarget()) { timeline->chords.deleteSelection(); break; }
            if (transposeKeysTarget()) { timeline->transposition.deleteSelection(); break; }
            if (!timeline->partKeyboardTarget) { confirmDeleteTracks(session.selectedTrackIdentities()); break; }
            performPartAction(4, session.activeArrangementPart(), {}, 0); break;
        case command::copy:
            if (chordKeysTarget()) { timeline->chords.copySelection(false); break; }
            if (transposeKeysTarget()) { timeline->transposition.copySelection(false); break; }
            if (hasAutomationSelection()) { automationClipboard(id); break; }
            performPartAction(1, session.activeArrangementPart(), {}, 0); break;
        case command::cutSelection:
            if (chordKeysTarget()) { timeline->chords.copySelection(true); break; }
            if (transposeKeysTarget()) { timeline->transposition.copySelection(true); break; }
            automationClipboard(id); break;
        case command::openPart: performPartAction(2, session.selectedPart(), {}, 0); break;
        case command::duplicate:
            if (chordKeysTarget()) { timeline->chords.duplicateSelection(); break; }
            if (transposeKeysTarget()) { timeline->transposition.duplicateSelection(); break; }
            if (hasAutomationSelection()) { automationClipboard(id); break; }
            performPartAction(3, session.activeArrangementPart(), {}, 0); break;
        case command::paste:
            if (chordKeysTarget()) { timeline->chords.pasteAtPlayhead(); break; }
            if (transposeKeysTarget() && timeline->transposition.canPaste()) { timeline->transposition.pasteAtPlayhead(); break; }
            if (canPasteAutomation()) { automationClipboard(id); break; }
            performPartAction(5, {}, session.selectedTrackIdentity(), session.positionInBeats());
            timeline->partKeyboardTarget = true;
            break;
        case command::pinToTop: togglePinTop(); break;
        case command::hideSelectedTracks: apply(session.setTracksHidden(session.selectedTrackIdentities(), true)); break;
        case command::showAllTracks:
        {
            std::vector<juce::ValueTree> all;
            for (int i = 0; i < session.trackNames().size(); ++i) all.push_back(session.trackIdentity(i));
            apply(session.setTracksHidden(all, false));
            break;
        }
        case command::trackVisibility: showVisibilityMenu(); break;
        case command::showArrangementTrack:
            session.setArrangementTrackShown(!session.arrangementTrackShown());
            if (onChanged) onChanged();
            break;
        case command::addArrangementBlock:
        {
            // A new block follows the last one (bar 1 on an empty lane), four bars long.
            const auto blocks = session.arrangementBlocks();
            const auto at = blocks.empty() ? 0.0 : blocks.back().end;
            int created = 0;
            const auto result = session.addArrangementBlock(at, at + arrangementBlockLength(session, at),
                                                            "Block " + juce::String(session.arrangementBlocks().size() + 1), &created);
            if (result.wasOk()) timeline->blocks.select(created);
            apply(result);
            break;
        }
        case command::toggleArrangementWeld: apply(session.setArrangementWelded(!session.arrangementWelded())); break;
        case command::renameArrangementBlock: timeline->blocks.renameSelected(); break;
        case command::duplicateArrangementBlock: apply(session.duplicateArrangementBlock(selectedArrangementBlock())); break;
        case command::deleteArrangementBlock: apply(session.deleteArrangementBlock(selectedArrangementBlock())); break;
        case command::insertArrangementBlock:
        {
            const auto at = session.positionInBeats();
            apply(session.insertArrangementBlock(at, arrangementBlockLength(session, at),
                                                 "Block " + juce::String(session.arrangementBlocks().size() + 1)));
            break;
        }
        case command::appendBlockToPlaylist:
        {
            auto list = session.playlist();
            list.push_back(selectedArrangementBlock());
            apply(session.setPlaylist(list));
            break;
        }
        case command::clearPlaylist: apply(session.setPlaylist({})); break;
        case command::togglePlaylistPlayback:
            if (session.playlistPlayback()) session.stopPlaylist();
            else apply(session.startPlaylist());
            if (onChanged) onChanged();
            break;
        case command::flattenPlaylist:
        {
            juce::Component::SafePointer<Arrangement> safe(this);
            folderConfirmation = style::Dialog::showScopedAsync(style::Dialog::Options().withTitle("Flatten playlist?")
                .withMessage("The song is rewritten in playlist order, with each block's parts repeated as listed, and the "
                             "arrangement blocks are removed. Parts between blocks inside the arranged region are removed and "
                             "later parts follow the new end. Tempo, meter and markers stay. One undo restores everything.")
                .withAssociatedComponent(this).withButton("Cancel", 0).withButton("Flatten", 1),
                [safe](int result)
                {
                    if (!safe || result != 1) return;
                    const auto entries = safe->session.playlist().size();
                    const auto flattened = safe->session.flattenPlaylist();
                    safe->apply(flattened);
                    if (flattened.wasOk() && safe->onReadout)
                        safe->onReadout("Flattened " + juce::String(entries) + " playlist entries into the timeline; the blocks were removed.");
                });
            break;
        }
        case command::recallViewPreset1: case command::recallViewPreset2: case command::recallViewPreset3:
        case command::recallViewPreset4: case command::recallViewPreset5: case command::recallViewPreset6:
        case command::recallViewPreset7: case command::recallViewPreset8: case command::recallViewPreset9:
        case command::recallViewPreset10:
            apply(session.recallViewPreset(id - command::recallViewPreset1 + 1)); break;
        case command::saveViewPreset: showSavePresetMenu(); break;
        case command::newFolder: case command::moveFolderMembership: case command::toggleFolder:
        case command::folderToBus: case command::folderToVisual: case command::unfoldFolder:
        case command::deleteFolder:
            performFolderCommand(id);
            break;
        default: break;
    }
}
std::vector<Arrangement::RowInfo> Arrangement::rowInfo() const
{
    std::vector<RowInfo> result;
    if (timeline == nullptr) return result;
    for (const auto& row : timeline->rows)
        result.push_back({ row.isFolder, row.folderID, row.track, row.depth });
    return result;
}
juce::String Arrangement::headerNameTooltip(int row) const { return timeline->headerNameTooltip(row); }
int Arrangement::rowOfTrackIndex(int track) const
{
    return timeline == nullptr ? -1 : timeline->rowOfTrack(track);
}
int Arrangement::rowTop(int row) const { return timeline == nullptr ? 0 : timeline->top(row); }
int Arrangement::rowHeight(int row) const { return timeline == nullptr ? 0 : timeline->height(row); }
void Arrangement::setPlaylistShown(bool shown) { if (timeline) timeline->blocks.setPlaylistShown(shown); }
juce::Component& Arrangement::timelineView() const { return *timeline; }
int Arrangement::automationRow(const juce::ValueTree& track, const juce::String& key) const
{
    for (int r = 0; r < static_cast<int>(timeline->rows.size()); ++r)
    {
        const auto& row = timeline->rows[static_cast<size_t>(r)];
        if (row.automationLane() && row.automation == key && session.trackIdentity(row.laneOf) == track) return r;
    }
    return -1;
}
bool Arrangement::addLaneRow(int row) const
{
    return juce::isPositiveAndBelow(row, static_cast<int>(timeline->rows.size())) && timeline->rows[static_cast<size_t>(row)].addLane;
}
automationLane::Frame Arrangement::automationFrame(int row) const { return timeline->frameFor(row); }
int Arrangement::automationEdgeAt(juce::Point<float> point) const { return timeline->laneEdgeAt(point); }
AutomationLaneHeader* Arrangement::automationHeader(const juce::ValueTree& track, const juce::String& key) const
{
    const auto it = timeline->automationHeaders.find(Timeline::laneID(track, key));
    return it == timeline->automationHeaders.end() ? nullptr : it->second.get();
}
juce::Button* Arrangement::automationModeChip(const juce::ValueTree& track) const
{
    for (auto& c : timeline->controls) if (c->target == track && c->modeChip.isVisible()) return &c->modeChip;
    return nullptr;
}
juce::Button* Arrangement::automationChip(const juce::ValueTree& track) const
{
    for (auto& c : timeline->controls) if (c->target == track) return &c->automationToggle;
    return nullptr;
}
juce::Button* Arrangement::inlineEditingButton(const juce::ValueTree& track) const
{
    for (auto& c : timeline->controls) if (c->target == track) return &c->notes;
    return nullptr;
}
void Arrangement::pointAtHeader(int row)
{
    timeline->pointAtHeader(row < 0 ? std::nullopt : std::optional(juce::Point<int>(viewport.getViewPositionX() + timeline->labelWidth / 2,
                                                                                     timeline->top(row) + timeline->height(row) / 2)));
}
std::set<size_t> Arrangement::automationSelection(const juce::ValueTree& track, const juce::String& key) const
{
    return timeline->automationEditor.selectionFor(track, key);
}
void Arrangement::showAutomationPicker(const juce::ValueTree& track, juce::Component* anchor, bool region)
{
    if (!track.isValid() || session.automationTargets(track).empty()) return; // D151: a linked track without MIDI nodes has none
    if (anchor == nullptr)
        for (auto& c : timeline->controls)
            if (c->target == track && c->isVisible()) anchor = c->automationToggle.isVisible() ? static_cast<juce::Component*>(&c->automationToggle) : c.get();
    const auto touched = session.lastTouchedParameter();
    auto picker = std::make_unique<AutomationPicker>(session.automationTargets(track),
                                                     touched && touched->first == track ? touched->second : juce::String());
    juce::Component::SafePointer<Arrangement> safe(this);
    auto* raw = picker.get();
    raw->onChoose = [safe, track, raw, region](const juce::String& key)
    {
        if (!safe) return;
        if (auto* box = raw->findParentComponentOfClass<juce::CallOutBox>()) box->dismiss();
        safe->openAutomationLane(track, key, region);
    };
    const auto area = anchor != nullptr ? anchor->getScreenBounds() : getScreenBounds().withSizeKeepingCentre(1, 1);
    auto& box = juce::CallOutBox::launchAsynchronously(std::move(picker), area, nullptr);
    box.setLookAndFeel(&getLookAndFeel());
}
void Arrangement::chooseAutomationLaneColour(const juce::ValueTree& track, const juce::String& key)
{
    const auto custom = session.automationLaneColour(track, key);
    chooseColour("Automation", custom.isTransparent() ? session.trackColour(track) : custom, [this, track, key](juce::Colour colour)
    {
        apply(session.setAutomationLaneColour(track, key, colour));
        refresh();
    });
}
void Arrangement::showAutomationLaneMenu(const juce::ValueTree& track, const juce::String& key, juce::Point<int> screen)
{
    timeline->focusLane(track, key);
    const bool hasCurve = session.hasAutomation(track, key);
    juce::PopupMenu menu;
    const auto add = [&](int id, const juce::String& text, bool enabled, bool ticked = false)
    {
        juce::PopupMenu::Item item(text);
        item.itemID = id; item.isEnabled = enabled; item.isTicked = ticked;
        if (commandShortcut) item.shortcutKeyDescription = commandShortcut(id);
        menu.addItem(std::move(item));
    };
    add(command::automationSimplify, "Simplify curve", hasCurve);
    add(command::automationResetLane, "Reset lane", true);
    add(command::automationDelete, "Delete automation", hasCurve);
    add(command::automationLaneRead, "Lane read", hasCurve, hasCurve && session.automationLaneRead(track, key));
    add(command::automationLaneRegion, "Region points", true, session.automationLaneRegion(track, key));
    menu.addSeparator();
    int height = session.automationLaneDefault;
    for (const auto& open : session.automationLanes(track)) if (open.key == key) height = open.height;
    juce::PopupMenu heights;
    for (int i = 0; i < static_cast<int>(trackHeight::presets.size()); ++i)
    {
        juce::PopupMenu::Item item(trackHeight::names[static_cast<size_t>(i)]);
        item.itemID = command::trackHeightIds[static_cast<size_t>(i)];
        item.isTicked = height == trackHeight::presets[static_cast<size_t>(i)];
        if (commandShortcut) item.shortcutKeyDescription = commandShortcut(item.itemID);
        heights.addItem(std::move(item));
    }
    menu.addSubMenu("Height", heights);
    add(command::automationLaneColour, juce::String::fromUTF8("Colour\xe2\x80\xa6"), true);
    add(command::automationResetLaneColour, "Reset colour", !session.automationLaneColour(track, key).isTransparent());
    add(command::automationRandomLaneColours, "Random colours", true);
    menu.addSeparator();
    add(command::automationHideLane, "Hide lane", true);
    menu.setLookAndFeel(&getLookAndFeel());
    juce::Component::SafePointer<Arrangement> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea({ screen.x, screen.y, 1, 1 }),
        [safe, track, key](int id)
        {
            if (!safe || id == 0) return;
            safe->timeline->focusLane(track, key);
            if (safe->onCommand) safe->onCommand(id);
        });
}
bool Arrangement::automationKeysTarget() const { return timeline != nullptr && timeline->laneKeyboardTarget; }
bool Arrangement::hasAutomationSelection() const { return automationKeysTarget() && timeline->automationEditor.hasSelection(); }
bool Arrangement::canPasteAutomation() const
{
    return automationKeysTarget() && automationLane::Editor::canPaste() && focusedAutomationLane().has_value();
}
void Arrangement::automationClipboard(int id)
{
    auto& editor = timeline->automationEditor;
    const auto playhead = session.positionInBeats();
    if (id == command::copy) editor.copySelection(session);
    else if (id == command::cutSelection) apply(editor.cutSelection(session));
    else if (id == command::paste) apply(editor.paste(session, focusedAutomationLane(), playhead));
    else if (id == command::duplicate) apply(editor.duplicateSelection(session, session.gridStep(playhead, timeline->scale)));
    refresh();
}
void Arrangement::updateShape() { shapeMenu.update(); }
int Arrangement::gridValue() const { return session.gridValue(std::max(0.0, timeline->beatOfX(viewport.getViewPositionX() + timeline->labelWidth)), timeline->scale); }
void Arrangement::syncGrid()
{
    gridControls::sync(gridBox, gridFeelBox, session.gridSetting(), gridValue());
    timeline->repaint();
}
void Arrangement::openAutomationLane(const juce::ValueTree& track, const juce::String& key, bool region)
{
    auto result = session.addAutomationLane(track, key);
    if (result.wasOk() && region) result = session.setAutomationLaneRegion(track, key, true);
    apply(result);
    timeline->focusLane(track, key);
    refresh();
    if (onChanged) onChanged();
}
std::optional<std::pair<juce::ValueTree, juce::String>> Arrangement::focusedAutomationLane() const
{
    if (timeline == nullptr || !timeline->focusedLaneTrack.isValid()) return {};
    for (const auto& lane : session.automationLanes(timeline->focusedLaneTrack))
        // A Region lane also lives in the roll, shown there while the arrangement hides the track's lanes.
        if (lane.key == timeline->focusedLaneKey && (session.automationLanesShown(timeline->focusedLaneTrack) || lane.region))
            return std::pair { timeline->focusedLaneTrack, timeline->focusedLaneKey };
    return {};
}
void Arrangement::editAutomationPoint(const juce::ValueTree& track, const juce::String& key, size_t index, juce::Point<int> screen,
                                      const juce::ValueTree& part)
{
    const auto points = automationLane::Editor::load(session, track, key, part);
    if (index >= points.size()) return;
    // A Region point's position is typed in project bars, like a Track point's.
    double origin = 0.0;
    for (const auto& p : session.parts()) if (p.identity == part) origin = p.start;
    auto editor = std::make_unique<AutomationPointEditor>(session.automationValueText(track, key, points[index].value),
                                                          session.formatPosition(timecode::Format::bars, points[index].beat + origin));
    juce::Component::SafePointer<Arrangement> safe(this);
    editor->onCommit = [safe, track, key, index, part, origin](const juce::String& valueText, const juce::String& positionText)
    {
        if (!safe) return false;
        const auto value = safe->session.automationValueFromText(track, key, valueText);
        const auto beat = safe->session.parsePosition(timecode::Format::bars, positionText);
        if (!value || !beat)
        {
            if (safe->onError) safe->onError(!value ? "Type a value in the parameter's units, such as " + safe->session.automationValueText(track, key, 0.5) + "."
                                                    : juce::String("Type a position as bar.beat.sixteenth.tick, such as 9.1.1.000."));
            return false;
        }
        safe->apply(safe->timeline->automationEditor.setPoint(safe->session, track, key, index, *beat - origin, *value, part));
        safe->refresh();
        return true;
    };
    auto& box = juce::CallOutBox::launchAsynchronously(std::move(editor), juce::Rectangle<int>(screen.x, screen.y, 1, 1), nullptr);
    box.setLookAndFeel(&getLookAndFeel());
}
int Arrangement::selectedArrangementBlock() const { return timeline == nullptr ? 0 : timeline->blocks.selectedBlock(); }
int Arrangement::rowAt(int y) const { return timeline == nullptr ? -1 : timeline->rowAt(static_cast<float>(y)); }
// D81: the call-out a locked gesture shows, at the pointer.
void Arrangement::showFrozenCallout(juce::Point<int> screen) { showRefusal(screen, ProjectSession::frozenMessage); }
// D81, D82: why a gesture or a command did nothing, at the pointer; the status row repeats it.
void Arrangement::showRefusal(juce::Point<int> screen, const juce::String& message)
{
    auto label = std::make_unique<juce::Label>(juce::String(), message);
    label->setFont(style::font());
    label->setColour(juce::Label::textColourId, palette::text);
    label->setJustificationType(juce::Justification::centred);
    label->setSize(juce::GlyphArrangement::getStringWidthInt(style::font(), message) + 24, 28);
    juce::CallOutBox::launchAsynchronously(std::move(label), juce::Rectangle<int>(screen.x, screen.y, 1, 1), nullptr);
    apply(juce::Result::fail(message));
}
void Arrangement::apply(const juce::Result& result)
{
    if (result.failed()) { if (onError) onError(result.getErrorMessage()); }
    else if (onChanged) onChanged();
}
namespace
{
// D43: the meters offered by the ruler menu. The list stays short on purpose; the map itself accepts
// any numerator 1-64 over 1, 2, 4, 8, 16 or 32, which is what a MIDI import may deliver.
struct MeterChoice { int numerator, denominator; };
constexpr MeterChoice meterChoices[] { {4, 4}, {3, 4}, {2, 4}, {6, 8}, {9, 8}, {12, 8}, {5, 4}, {7, 8}, {5, 8} };
constexpr int meterRemoveID = 100;
}
// D43: the meter menu is the contextual entry to the same session calls the command registry uses.
// The common meters cover what a composer reaches for; any other pair is a MIDI import or, later, the
// dedicated meter lane.
juce::PopupMenu Arrangement::meterMenu(double beat) const
{
    juce::PopupMenu menu;
    const auto bars = session.barsInRange(beat, beat + 1.0e-6);
    const auto barStart = bars.empty() ? 0.0 : bars.front().start;
    const auto barNumber = bars.empty() ? 1 : bars.front().number;
    const auto changes = session.timeSignatures();
    const bool hasChange = std::any_of(changes.begin(), changes.end(), [barStart](const meter::Change& change)
    { return std::abs(change.startBeat - barStart) < 1.0e-6; });
    menu.addSectionHeader("Time signature at bar " + juce::String(barNumber));
    for (size_t i = 0; i < std::size(meterChoices); ++i)
        menu.addItem(static_cast<int>(i) + 1,
                     juce::String(meterChoices[i].numerator) + "/" + juce::String(meterChoices[i].denominator));
    if (hasChange && barStart > 1.0e-9)
    {
        menu.addSeparator();
        menu.addItem(meterRemoveID, "Remove time signature change");
    }
    return menu;
}
void Arrangement::showMeterMenu(double beat, juce::Point<int> screenPosition, bool withMeter)
{
    const auto bars = session.barsInRange(beat, beat + 1.0e-6);
    const auto barStart = bars.empty() ? 0.0 : bars.front().start;
    auto menu = withMeter ? meterMenu(beat) : juce::PopupMenu();
    if (rulerRowsMenu)
    {
        if (withMeter) menu.addSeparator();
        const auto rows = rulerRowsMenu(); // the iterator only references the menu
        for (juce::PopupMenu::MenuItemIterator it(rows); it.next();) menu.addItem(it.getItem());
    }
    juce::Component::SafePointer<Arrangement> safe(this);
    menu.showMenuAsync(
        juce::PopupMenu::Options().withTargetScreenArea({ screenPosition.x, screenPosition.y, 1, 1 }),
        [safe, barStart](int result)
        {
            if (safe == nullptr || result == 0) return;
            // Registry rows carry their command ID, far above the meter choices.
            if (result >= command::palette) { if (safe->onCommand) safe->onCommand(result); return; }
            if (result == meterRemoveID)
            {
                safe->apply(safe->session.removeTimeSignature(barStart));
                return;
            }
            const auto index = static_cast<size_t>(result - 1);
            if (index >= std::size(meterChoices)) return;
            safe->apply(safe->session.setTimeSignature(barStart, meterChoices[index].numerator,
                                                       meterChoices[index].denominator));
        });
}
void Arrangement::showMeterMenuAtPlayhead()
{
    showMeterMenu(session.positionInBeats(), getScreenPosition() + juce::Point<int>(0, 0));
}
juce::Rectangle<float> Arrangement::partBounds(const PartInfo& part) const { return timeline->bounds(part); }
bool Arrangement::audioTrimBandAt(juce::Point<float> at) const { return timeline->partStartAt(at).has_value(); }
bool Arrangement::fadeHandleAt(juce::Point<float> point) const { return timeline->fadeHandleAt(point).has_value(); }
bool Arrangement::fadeShapeAt(juce::Point<float> point) const { return timeline->fadeShapeAt(point).has_value(); }
std::optional<bool> Arrangement::stretchEdgeAt(juce::Point<float> point) const
{
    const auto hit = timeline->stretchEdgeAt(point);
    return hit ? std::optional<bool>(hit->second) : std::nullopt;
}
bool Arrangement::stretchHoverShown() const { return timeline->stretchHover.has_value(); }
std::optional<double> Arrangement::stretchPreview() const
{
    return timeline->stretchDrag && timeline->stretching(timeline->stretchDrag->grabbed) ? std::optional<double>(timeline->stretchDrag->ratio) : std::nullopt;
}
juce::String Arrangement::stretchReadout() const { return timeline->stretchReadout(); }
juce::Rectangle<float> Arrangement::stretchedBounds(const PartInfo& part) const { return timeline->bounds(timeline->stretchedPart(part)); }
bool Arrangement::slipBodyAt(juce::Point<float> point) const { return timeline->slipBodyAt(point).has_value(); }
bool Arrangement::slipHoverShown() const { return timeline->slipHover; }
std::optional<double> Arrangement::slipPreview() const
{
    return timeline->slipDrag && timeline->slipping(timeline->slipDrag->grabbed) ? std::optional<double>(timeline->slipDrag->beats) : std::nullopt;
}
juce::String Arrangement::slipReadout() const { return timeline->slipReadout(); }
std::optional<double> Arrangement::fadeDragPreview() const
{
    return timeline->fadeDrag ? std::optional<double>(timeline->fadeDrag->preview) : std::nullopt;
}
std::optional<juce::Rectangle<float>> Arrangement::fadeShapeChip() const
{
    const auto chip = timeline->shapeChip();
    return chip ? std::optional<juce::Rectangle<float>>(chip->box) : std::nullopt;
}
double Arrangement::crossfadeShown(const juce::ValueTree& identity) const
{
    const auto part = timeline->findPartInfo(identity);
    const auto layout = part ? timeline->fadeLayout(*part, timeline->bounds(*part)) : std::nullopt;
    return layout && layout->crossfadeOn() ? layout->overlapIn : 0.0;
}
juce::ValueTree Arrangement::trimmingAudioPart() const { return timeline->trimmingPart; }
double Arrangement::audioTrimPreview() const { return timeline->trimPreview; }
juce::String Arrangement::audioTrimReadout() const { return timeline->trimReadout; }
Arrangement::AudioDropState Arrangement::audioDropState() const
{
    const auto& d = timeline->audioDrop;
    return { d.active, d.track, d.items.size(), d.beat, d.refusal };
}
juce::FileDragAndDropTarget& Arrangement::fileDropTarget() { return *timeline; }
double Arrangement::timelineScale() const { return timeline->scale; }
float Arrangement::timelineX(double beat) const { return timeline->xOfBeat(beat); }
bool Arrangement::audioThumbnailsReady() const
{
    // An empty thumbnail counts as loaded until Tracktion has opened its file, so that has to have happened too.
    for (const auto& [path, thumb] : timeline->thumbnails)
        if (auto* smart = dynamic_cast<const tracktion::SmartThumbnail*>(thumb.get());
            !thumb->isFullyLoaded() || (smart != nullptr && smart->isOutOfDate() && juce::File(path).existsAsFile())) return false;
    return true;
}
void Arrangement::updatePendingImport()
{
    timeline->layoutPendingImport();
    timeline->repaint();
}
juce::Rectangle<int> Arrangement::importAnchor() const
{
    if (timeline->pendingAnchor.isEmpty()) return {};
    return timeline->localAreaToGlobal(timeline->pendingAnchor.toNearestInt());
}
void Arrangement::setPlayhead(double projectBeat)
{
    movePlayhead(projectBeat);
    updateAtPlayhead(projectBeat);
}
void Arrangement::movePlayhead(double projectBeat) { timeline->setPlayhead(projectBeat); }
void Arrangement::updateAtPlayhead(double projectBeat)
{
    timeline->lane.setPlayhead(projectBeat);
    timeline->markers.setPlayhead(projectBeat);
    timeline->chords.setPlayhead(projectBeat);
    timeline->transposition.setPlayhead(projectBeat);
    timeline->blocks.setPlayhead(projectBeat);
    juce::Rectangle<int> area;
    if (const auto recording = session.recordingPreview())
    {
        if (const auto end = recording->part.start + recording->part.length + 4; end > timeline->axisEnd)
        {
            timeline->axisEnd = end;
            layoutAxis(horizontalView());
        }
        if (const auto rect = timeline->bounds(recording->part); !rect.isEmpty()) area = rect.getSmallestIntegerContainer().expanded(2);
    }
    // D106: each recording audio track's region grows the same way.
    for (const auto& recording : session.audioRecordingPreviews())
    {
        if (const auto end = recording.part.start + recording.part.length + 4; end > timeline->axisEnd)
        {
            timeline->axisEnd = end;
            layoutAxis(horizontalView());
        }
        if (const auto rect = timeline->bounds(recording.part); !rect.isEmpty())
            area = area.isEmpty() ? rect.getSmallestIntegerContainer().expanded(2) : area.getUnion(rect.getSmallestIntegerContainer().expanded(2));
    }
    // Only the growing take changes; its previous area also clears a shrink (a loop pass) and the end of recording.
    if (!area.isEmpty() || !recordingArea.isEmpty()) timeline->repaint(area.getUnion(recordingArea));
    recordingArea = area;
}
void Arrangement::revealPlayhead(double projectBeat)
{
    const auto x = timeline->xOfBeatExact(projectBeat);
    const int viewX = viewport.getViewPositionX();
    if (x >= viewX + timeline->labelWidth && x < viewX + viewport.getMaximumVisibleWidth() - 8) return;
    // Past the content the timeline grows by a page, as it does for a recording, so the view can follow.
    timeline->axisEnd = std::max(timeline->axisEnd, projectBeat + viewport.getMaximumVisibleWidth() / timeline->scale);
    layoutAxis(x + timeline->axisOffset - timeline->labelWidth - 24);
}
bool Arrangement::isGliding() const { return scaleGlide != nullptr && scaleGlide->moving(); }
bool Arrangement::isBeatVisible(double projectBeat) const
{
    const auto x = timeline->xOfBeatExact(projectBeat);
    const int viewX = viewport.getViewPositionX();
    return x >= viewX + timeline->labelWidth && x < viewX + viewport.getMaximumVisibleWidth() - 8;
}
std::pair<double, double> Arrangement::visibleBeatRange() const
{
    const int viewX = viewport.getViewPositionX();
    const double start = std::max(0.0, timeline->beatOfX(static_cast<float>(viewX + timeline->labelWidth)));
    const double end = std::max(start, timeline->beatOfX(static_cast<float>(viewX + viewport.getMaximumVisibleWidth())));
    return { start, end };
}
void Arrangement::scrollToBeat(double startBeat)
{
    layoutAxis(std::max(0.0, timeline->leadIn + std::max(0.0, startBeat) * timeline->scale));
}
void Arrangement::showBeatRange(double startBeat, double endBeat)
{
    showBeats(startBeat, endBeat, 0, false);
}
void Arrangement::showNoteLength(double beats)
{
    const double values[] { 0.25, 0.5, 1, 2, 4 };
    for (int i = 0; i < 5; ++i)
        if (std::abs(values[i] - beats) < 1.0e-9) noteLengthBox.setSelectedId(i + 1, juce::dontSendNotification);
}
void Arrangement::refresh(bool trackControls)
{
    bool inlineTrack = false;
    for (int i = 0; i < session.trackNames().size(); ++i) inlineTrack |= session.inlineEditing(session.trackIdentity(i));
    if (noteLengthBox.isVisible() != (inlineTrack && toolRow))
    {
        noteLengthBox.setVisible(inlineTrack && toolRow);
        layoutTools();
    }
    const juce::ScopedValueSetter<bool> setting(settingView, true);
    if (!(scaleGlide && scaleGlide->moving())) timeline->setScale(session.viewZoom().arrangementPixelsPerBeat);
    updateWaveformZoomButton();
    gainLinesButton.setToggleState(session.showGainLines(), juce::dontSendNotification);
    syncGrid();
    tabTargetBox.setSelectedId(session.tabTargetMode() == range::Target::transient ? 2 : 1, juce::dontSendNotification);
    setPlayhead(session.positionInBeats());
    timeline->cancel();
    timeline->lane.refresh();
    timeline->markers.refresh();
    timeline->chords.refresh();
    timeline->transposition.refresh();
    timeline->blocks.refresh();
    displayed = session.parts();
    trackPartPresence();
    const auto names = session.trackNames();
    timeline->setTitle(names.isEmpty() ? "No tracks yet. Add a track or import MIDI." : "MIDI arrangement");
    double end = 32;
    for (const auto& part : displayed)
        end = std::max(end, part.start + part.length + 16);
    timeline->rebuildRows();
    timeline->axisEnd = end;
    timeline->setSize(timeline->getWidth(), std::max(viewport.getMaximumVisibleHeight(), timeline->contentHeight()));
    layoutAxis(horizontalView());
    if (trackControls) timeline->updateControls();
    timeline->repaint();
    updateFitButtons();
}
void Arrangement::trackPartPresence()
{
    std::vector<PartKey> keys;
    keys.reserve(displayed.size());
    for (const auto& p : displayed) keys.push_back({ p.track, p.start, p.length });
    std::sort(keys.begin(), keys.end());
    if (partsSeen && keys != shownParts)
    {
        std::vector<PartKey> arriving, leaving;
        std::set_difference(keys.begin(), keys.end(), shownParts.begin(), shownParts.end(), std::back_inserter(arriving));
        std::set_difference(shownParts.begin(), shownParts.end(), keys.begin(), keys.end(), std::back_inserter(leaving));
        if (arriving.empty() != leaving.empty() && arriving.size() + leaving.size() <= 500)
        {
            const auto frame = [this] { timeline->repaint(); };
            if (!partArrivalFade) partArrivalFade = std::make_unique<style::motion::Tween>(*this, frame, 1.0f);
            if (!partLeavingFade) partLeavingFade = std::make_unique<style::motion::Tween>(*this, frame, 0.0f);
            if (!arriving.empty()) { arrivingParts = std::move(arriving); partArrivalFade->jump(0.0f); partArrivalFade->set(1.0f, style::motion::base); }
            if (!leaving.empty()) { leavingParts = std::move(leaving); partLeavingFade->jump(1.0f); partLeavingFade->set(0.0f, style::motion::fast, style::motion::Curve::in); }
        }
    }
    partsSeen = true;
    shownParts = std::move(keys);
}
float Arrangement::partArrival(const PartInfo& p) const
{
    if (!partArrivalFade || !partArrivalFade->moving()) return 1.0f;
    return std::binary_search(arrivingParts.begin(), arrivingParts.end(), PartKey { p.track, p.start, p.length })
        ? partArrivalFade->value() : 1.0f;
}
void Arrangement::setScale(double pixelsPerBeat, double view, bool glide)
{
    const juce::ScopedValueSetter<bool> setting(settingView, true);
    const double fromScale = timeline->scale, fromView = horizontalView();
    if (scaleGlide) scaleGlide->jump(1.0f); // a glide in flight retargets from where it is shown
    auto zoom = session.viewZoom();
    zoom.arrangementPixelsPerBeat = pixelsPerBeat;
    session.setViewZoom(zoom);
    refresh();
    layoutAxis(view);
    glideToScale = timeline->scale;
    glideToView = horizontalView();
    if (glide && style::motion::duration(glideMs) > 0 && getPeer() != nullptr
        && (fromScale != glideToScale || fromView != glideToView))
    {
        if (!scaleGlide)
            scaleGlide = std::make_unique<style::motion::Tween>(*this, [this]
            {
                const juce::ScopedValueSetter<bool> gliding(settingView, true);
                const auto p = static_cast<double>(scaleGlide->value());
                timeline->setScale(glideFromScale + (glideToScale - glideFromScale) * p);
                layoutAxis(glideFromView + (glideToView - glideFromView) * p);
                timeline->updateControls();
                timeline->repaint();
            });
        glideFromScale = fromScale;
        glideFromView = fromView;
        scaleGlide->jump(0.0f);
        scaleGlide->set(1.0f, glideMs);
    }
    else if (scaleGlide) scaleGlide->jump(1.0f);
}
double Arrangement::horizontalView() const { return viewport.getViewPositionX() + timeline->axisOffset; }
void Arrangement::scrollHorizontally(double view) { layoutAxis(view); }
void Arrangement::layoutAxis(double wanted)
{
    auto& t = *timeline;
    const double visible = viewport.getMaximumVisibleWidth();
    const double total = std::max(visible, std::round(t.labelWidth + t.leadIn + t.axisEnd * t.scale));
    const double view = std::clamp(std::round(wanted), 0.0, std::max(0.0, total - visible));
    // While the arrangement fits in the window, the window is the arrangement (offset 0), as before D105.
    double width = total, offset = 0;
    if (total > Timeline::axisWindow)
    {
        // The window stays put while the view is at least a page inside it (or at the arrangement's end), so drags
        // and scrolling keep their coordinates; past that it re-centres on the view by whole pixels. During a drag it
        // moves only when the view would leave it.
        width = Timeline::axisWindow;
        offset = std::clamp(t.axisOffset, 0.0, total - width);
        const auto at = view - offset;
        const bool dragging = juce::Desktop::getInstance().getMainMouseSource().isDragging();
        const auto margin = dragging ? 0.0 : visible;
        const bool keep = (at >= margin || offset <= 0) && (at + visible + margin <= width || offset >= total - width)
                       && at >= 0 && at + visible <= width;
        if (!keep) offset = std::clamp(std::round(view - (width - visible) / 2), 0.0, total - width);
    }
    const bool moved = offset != t.axisOffset;
    t.axisOffset = offset;
    const juce::ScopedValueSetter<bool> laying(layingAxis, true);
    if (t.getWidth() != static_cast<int>(width)) t.setSize(static_cast<int>(width), t.getHeight());
    viewport.setViewPosition(static_cast<int>(view - offset), viewport.getViewPositionY());
    if (moved)
    {
        t.updateControls();
        t.repaint();
    }
    scrollBars.update();
    if (onTimelineViewChanged) onTimelineViewChanged();
}
void Arrangement::zoom(double factor, std::optional<int> anchorX)
{
    // The track column is sticky, so viewport x maps to content x + scroll.
    const auto anchor = anchorX.value_or(timeline->labelWidth);
    const auto now = fitState(true); // mid-glide, the target
    const auto beat = (now.view + anchor - timeline->labelWidth - timeline->leadIn) / now.scale;
    const auto scale = std::clamp(now.scale * factor, ProjectSession::ViewZoom::minArrangement,
                                  ProjectSession::ViewZoom::maxArrangement);
    setScale(scale, timeline->labelWidth + timeline->leadIn + beat * scale - anchor, !anchorX.has_value());
}
void Arrangement::zoomTracks(bool in, std::optional<int> anchorY)
{
    std::vector<std::pair<juce::ValueTree, int>> heights;
    double ratio = 0;
    for (int i = 0; i < session.trackNames().size(); ++i)
    {
        const auto track = session.trackIdentity(i);
        const auto height = session.trackHeight(track);
        // Every track moves one preset, so the heights stay on the five steps.
        const auto next = trackHeight::stepped(height, in);
        heights.emplace_back(track, next);
        if (next != height && ratio == 0) ratio = static_cast<double>(next) / height;
    }
    if (ratio == 0) return; // Every track is already at the limit: no undo step.
    const auto header = timeline->headerHeight();
    const auto anchor = anchorY.value_or(header);
    const auto content = viewport.getViewPositionY() + anchor - header;
    const auto result = session.setTrackHeights(heights);
    apply(result);
    if (result.failed()) return;
    refresh();
    viewport.setViewPosition(viewport.getViewPositionX(), std::max(0, juce::roundToInt(content * ratio) + header - anchor));
}
std::map<juce::String, juce::ValueTree> Arrangement::tracksById() const
{
    std::map<juce::String, juce::ValueTree> tracks;
    for (int i = 0, count = session.trackNames().size(); i < count; ++i)
    {
        const auto track = session.trackIdentity(i);
        tracks.emplace(track[tracktion::IDs::id].toString(), track);
    }
    return tracks;
}
Arrangement::Fit Arrangement::fitState(bool width, const std::vector<juce::String>& tracks) const
{
    if (width && scaleGlide && scaleGlide->moving()) return { glideToScale, glideToView, viewport.getMaximumVisibleWidth(), {} };
    if (width) return { timeline->scale, horizontalView(), viewport.getMaximumVisibleWidth(), {} };
    Fit fit { 0, static_cast<double>(viewport.getViewPositionY()), viewport.getMaximumVisibleHeight(), {} };
    if (tracks.empty()) return fit;
    const auto byId = tracksById();
    for (const auto& id : tracks)
        if (const auto found = byId.find(id); found != byId.end()) fit.heights.emplace_back(id, session.trackHeight(found->second));
    return fit;
}
bool Arrangement::restoreFit(int id)
{
    if (!fitActive(id)) return false;
    auto& fits = session.arrangementFits();
    if (id == command::fitArrangementWidth)
    {
        fits.afterWidth.active = false;
        setScale(fits.beforeWidth.scale, fits.beforeWidth.view, true);
    }
    else
    {
        fits.afterHeight.active = false;
        std::vector<std::pair<juce::ValueTree, int>> heights;
        const auto byId = tracksById();
        for (const auto& [track, height] : fits.beforeHeight.heights)
            if (const auto found = byId.find(track); found != byId.end()) heights.emplace_back(found->second, height);
        apply(session.setTrackHeights(heights));
        refresh();
        viewport.setViewPosition(viewport.getViewPositionX(), static_cast<int>(fits.beforeHeight.view));
    }
    updateFitButtons();
    return true;
}
void Arrangement::forgetEndedFits()
{
    auto& fits = session.arrangementFits();
    fits.afterWidth.active = fitActive(command::fitArrangementWidth);
    fits.afterHeight.active = fitActive(command::fitArrangementHeight);
}
void Arrangement::restoreFitView()
{
    const auto& fits = session.arrangementFits();
    if (fits.afterWidth.active) layoutAxis(fits.afterWidth.view);
    if (fits.afterHeight.active) viewport.setViewPosition(viewport.getViewPositionX(), static_cast<int>(fits.afterHeight.view));
    updateFitButtons();
}
void Arrangement::fitWidth()
{
    if (restoreFit(command::fitArrangementWidth)) return;
    const auto parts = session.parts();
    // Fit follows the content, not the project length: it ends at the last part, however much empty project follows.
    double end = 0;
    for (const auto& part : parts) end = std::max(end, part.start + part.length);
    if (parts.empty()) end = session.projectRange().end;
    // An empty project still shows its first 16 bars.
    if (parts.empty())
        if (const auto bars = session.barsInRange(0, 16 * 256.0); bars.size() >= 16) end = std::max(end, bars[15].start + bars[15].length);
    const auto width = viewport.getMaximumVisibleWidth() - timeline->labelWidth;
    if (!(end > 0) || width <= 0) return;
    auto& fits = session.arrangementFits();
    fits.beforeWidth = fitState(true);
    setScale(width / end, 0, true);
    fits.afterWidth = fitState(true);
    fits.afterWidth.active = true;
    updateFitButtons();
}
std::vector<int> Arrangement::fitHeightRows() const
{
    // Every visible channel row, whatever the selection; folder headers never count.
    std::vector<int> all;
    for (int r = 0; r < static_cast<int>(timeline->rows.size()); ++r)
    {
        const auto& row = timeline->rows[static_cast<size_t>(r)];
        if (!row.isFolder && row.track >= 0) all.push_back(r);
    }
    return all;
}
void Arrangement::fitHeight()
{
    if (restoreFit(command::fitArrangementHeight)) return;
    const auto targets = fitHeightRows();
    if (targets.empty()) return;
    auto& t = *timeline;
    const auto isTarget = [&targets](int r) { return std::find(targets.begin(), targets.end(), r) != targets.end(); };
    // The span from the first to the last scrolling target fills the area under the sticky header;
    // the rows in between that are not targets, and the sticky pinned block, keep their height.
    int first = -1, last = -1, others = 0;
    for (const auto r : targets) if (r < t.pinnedStart) { if (first < 0) first = r; last = r; }
    for (int r = 0; r < static_cast<int>(t.rows.size()); ++r)
        if (!isTarget(r) && ((first >= 0 && r > first && r < last) || r >= t.pinnedStart)) others += t.height(r);
    const auto available = viewport.getMaximumVisibleHeight() - t.headerHeight() - others;
    const auto height = std::clamp(available / static_cast<int>(targets.size()), trackHeight::minimum, trackHeight::maximum);
    std::vector<juce::String> tracks;
    std::vector<std::pair<juce::ValueTree, int>> fitted;
    for (const auto r : targets)
    {
        const auto track = session.trackIdentity(t.rows[static_cast<size_t>(r)].track);
        tracks.push_back(track[tracktion::IDs::id].toString());
        fitted.emplace_back(track, height);
    }
    const auto before = fitState(false, tracks);
    const auto result = session.setTrackHeights(fitted);
    apply(result);
    if (result.failed()) return;
    refresh();
    if (first >= 0) viewport.setViewPosition(viewport.getViewPositionX(), t.top(first) - t.headerHeight());
    auto& fits = session.arrangementFits();
    fits.beforeHeight = before;
    fits.afterHeight = fitState(false, tracks);
    fits.afterHeight.active = true;
    updateFitButtons();
}
void Arrangement::setEditorLayout(int height, int leadingWidth)
{
    if (editorLeadingWidth != leadingWidth)
    {
        editorLeadingWidth = leadingWidth;
        layoutTrackColumn();
    }
    if (editorToolsHeight == height) return;
    editorToolsHeight = height;
    if (!toolRow) layoutTools();
}
void Arrangement::layoutTools()
{
    style::ToolRow tools(0, 0, getWidth(), fitWidthButton, fitHeightButton);
    const bool compact = getWidth() < 990; // Natural width of the full row including both fits.
    tools.group({ { selectButton }, { rangeButton }, { drawButton }, { paintButton }, { gainLinesButton },
                  { eraseButton }, { cutButton }, { glueButton }, { shapeButton } }, compact ? 0 : 4);
    tools.group({ { shapeMenu, compact ? 132 : 150 } });
    tools.group({ { snapLabel, 32 }, { gridBox, compact ? 92 : 112 }, { gridFeelBox, compact ? 82 : 92 } }, compact ? 4 : 6);
    tools.group({ { tabTargetLabel, 38 }, { tabTargetBox, compact ? 148 : 156 } }, compact ? 4 : 6);
    if (noteLengthBox.isVisible()) tools.group({ { noteLengthBox, 96 } });
    else noteLengthBox.setSize(96, style::metrics::controlHeight);
    scrollBars.layout(getLocalBounds().withTrimmedTop(toolRow ? tools.height() : editorToolsHeight));
}
void Arrangement::resized()
{
    layoutTools();
    layoutTrackColumn();
    refresh();
}
}
