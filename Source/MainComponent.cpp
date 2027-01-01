#include "MainComponent.h"
#include "StemSeparationViews.h"
#include "TranscriptionViews.h"
#include "TrackDisable.h"
#include "ProjectPackage.h"
#include "ProjectTemplates.h"
#include "AudioImportViews.h"
#include "AudioDiagnosticsView.h"
#include "GridControls.h"
#include "AudioInputPermission.h"
#include "TrackCreationMenu.h"
#include "AudioSettingsPanel.h"
#include "SettingsPanel.h"
#include "MarkerList.h"
#include "MenuAnchor.h"
#include "PluginPicker.h"
#include "SidechainHeader.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <iterator>
#include <optional>
#include "MainComponentHelpers.h"

namespace composer
{
MainComponent::MainComponent(const juce::File& settingsDirectory)
    : MainComponent(std::make_shared<EngineHost>(settingsDirectory), settingsDirectory, nullptr) {}

MainComponent::MainComponent(std::shared_ptr<EngineHost> engineHost, const juce::File& settingsDirectory, ProjectTabHost* tabHost)
    : commands(settingsDirectory.getChildFile("keybindings.xml")), session(std::move(engineHost)), roll(session), arrangement(session), strip(session), secondStrip(session), projectOverview(session)
{
    tabs = tabHost;
    setLookAndFeel(&look);
    // D121: the arrangement is the bottom layer; the Editor's tools and the views opened in its area lie
    // over it, below its tool row and its timeline header.
    addAndMakeVisible(arrangement);
    // JUCE resolves every font's typeface through the default look and feel (installed by defaultLook):
    // the kit's makes it the system UI font (SF Pro) everywhere, menus and dialogs included. Drop any
    // typeface resolved before.
    juce::Typeface::clearTypefaceCache();

    // F05: the macOS system bar (installed once the registry exists), the drawn bar elsewhere.
    menuModel = std::make_unique<AppMenuModel>(*this);
   #if ! JUCE_MAC
    menuBar.setModel(menuModel.get());
    menuBar.setTitle("Application menu");
    addAndMakeVisible(menuBar);
   #endif
    addAndMakeVisible(commandsButton);
    for (auto* button : { &rewindButton, &playButton, &playModeButton, &stopButton, &recordButton, &captureButton, &punchButton, &loopButton, &metronomeButton })
    {
        addAndMakeVisible(button);
        button->setClickingTogglesState(false);
    }
    for (auto* button : { &rollSelectButton, &rollDrawButton, &rollPaintButton, &rollEraseButton, &rollCutButton, &rollGlueButton, &rollShapeButton })
    {
        addAndMakeVisible(button);
        button->setClickingTogglesState(true);
        button->setRadioGroupId(3);
    }
    rollSelectButton.onClick = [this] { roll.setTool(PianoRoll::Tool::select); roll.focusEditor(); updateToolStates(); };
    rollDrawButton.onClick = [this] { roll.setTool(PianoRoll::Tool::draw); roll.focusEditor(); updateToolStates(); };
    rollPaintButton.onClick = [this] { roll.setTool(PianoRoll::Tool::paint); roll.focusEditor(); updateToolStates(); };
    rollEraseButton.onClick = [this] { roll.setTool(PianoRoll::Tool::erase); roll.focusEditor(); updateToolStates(); };
    rollCutButton.onClick = [this] { roll.setTool(PianoRoll::Tool::cut); roll.focusEditor(); updateToolStates(); };
    rollGlueButton.onClick = [this] { roll.setTool(PianoRoll::Tool::glue); roll.focusEditor(); updateToolStates(); };
    rollShapeButton.onClick = [this] { roll.setTool(PianoRoll::Tool::shape); roll.focusEditor(); updateToolStates(); };
    addAndMakeVisible(rollShapeMenu);
    rollShapeMenu.onCommand = [this](int id)
    {
        commands.invoke(id);
        roll.setTool(PianoRoll::Tool::shape);
        updateToolStates();
    };
    rollShapeMenu.shortcut = [this](int id) { return commands.shortcut(id); };
    for (auto* label : { &subtitle, &status, &snapLabel, &lengthLabel })
        addAndMakeVisible(label);
   #if JUCE_MAC
    subtitle.setVisible(false); // F05: the window title carries the project name.
   #endif
    addAndMakeVisible(roll);
    // The strip scrolls inside its own column so every section stays reachable at the minimum size.
    inspectorViewport.setScrollBarsShown(true, false);
    inspectorViewport.setScrollBarThickness(8);
    inspectorViewport.setViewedComponent(&strip, false);
    inspectorViewport.setTitle("Channel strip inspector");
    addAndMakeVisible(inspectorViewport);
    addChildComponent(playlistPanel);
    playlistPanel.onChanged = [this] { refresh(); };
    playlistPanel.onError = [this](juce::String text) { showResult(juce::Result::fail(text)); };
    playlistPanel.onCommand = [this](int id) { commands.invoke(id); };
    playlistPanel.commandShortcut = [this](int id) { return commands.shortcut(id); };
    addChildComponent(monitorFxPanel);
    monitorFxPanel.onError = [this](juce::String text) { showResult(juce::Result::fail(text)); };
    monitorFxPanel.onCommand = [this](int id) { commands.invoke(id); };
    monitorFxPanel.commandShortcut = [this](int id) { return commands.shortcut(id); };
    // D94: the Browser shares the right dock.
    addChildComponent(browser);
    addAndMakeVisible(browserButton);
    browserButton.setTitle("Show browser");
    browserButton.setClickingTogglesState(false);
    browserButton.setMouseClickGrabsKeyboardFocus(false);
    browserButton.onClick = [this] { commands.invoke(command::showBrowser); };
    browser.onCommand = [this](int id) { commands.invoke(id); };
    browser.commandShortcut = [this](int id) { return commands.shortcut(id); };
    browser.onLayoutChanged = [this] { resized(); };
    // D153: the Visibility panel shares the right dock beside Assistant and Browser.
    addChildComponent(visibilityPanel);
    addAndMakeVisible(visibilityButton);
    visibilityButton.setTitle("Show visibility panel");
    visibilityButton.setClickingTogglesState(false);
    visibilityButton.setMouseClickGrabsKeyboardFocus(false);
    visibilityButton.onClick = [this] { commands.invoke(command::showVisibilityPanel); };
    visibilityPanel.onCommand = [this](int id) { commands.invoke(id); };
    visibilityPanel.commandShortcut = [this](int id) { return commands.shortcut(id); };
    visibilityPanel.onChanged = [this] { refresh(); };
    visibilityPanel.onLayoutChanged = [this] { resized(); };
    visibilityPanel.onStatus = [this](const juce::String& text) { showStatus(text); };
    visibilityPanel.onAssignViewShortcut = [this](int slot, std::optional<juce::KeyPress> key)
    {
        if (slot < 1 || slot > ProjectSession::viewPresetCount) return;
        const int cmdId = command::recallViewPreset1 + slot - 1;
        auto& mappings = *commands.manager.getKeyMappings();
        mappings.clearAllKeyPresses(cmdId);
        if (key) mappings.addKeyPress(cmdId, *key);
        updateCommandHints();
        refresh();
    };
    session.onViewPresetMidiRecalled = [this](int slot)
    {
        juce::String name = "View " + juce::String(slot);
        for (const auto& p : session.viewPresets()) if (p.slot == slot) { name = p.name; break; }
        refresh();
        showStatus("Recalled view " + juce::String(slot) + ": " + name);
    };
    session.onViewPresetMidiLearned = [this](int slot, std::optional<viewTrigger::Trigger> trigger)
    {
        visibilityPanel.refresh();
        if (trigger) showStatus("MIDI trigger for View " + juce::String(slot) + ": " + trigger->describe());
    };
    const auto selectedName = [this] { const auto t = session.selectedTrackIdentity(); return t.isValid() ? session.trackName(t) : juce::String(); };
    for (auto* list : { &browser.trackPresets(), &browser.rackPresets() })
    {
        list->trackName = selectedName;
        list->onResult = [this](const juce::Result& result) { if (result.failed()) showResult(result); };
    }
    browser.trackPresets().onInsert = [this](const juce::ValueTree& preset, const juce::String&)
    {
        const auto [index, folder] = belowSelection();
        insertTrackPreset(preset, index, folder);
    };
    browser.rackPresets().onInsert = [this](const juce::ValueTree& preset, const juce::String& name) { rackEditor.insertPreset(preset, name); refresh(); };
    browser.pluginList().onInsert = [this](const juce::PluginDescription& plugin) { insertPlugin(plugin); };
    browser.pluginList().onRescan = [this] { commands.invoke(command::discoverPlugins); };
    // D05: Return or a double-click in the Audio segment imports onto the selected track at the playhead.
    browser.audioFiles().onImport = [this](const juce::Array<juce::File>& files)
    {
        const auto track = session.selectedTrackIdentity();
        const bool holds = track.isValid() && session.role(track) == ProjectSession::TrackRole::hybrid;
        importAudioFiles(files, holds ? track : juce::ValueTree(), session.positionInBeats());
    };
    browser.audioFiles().onCommand = [this](int id) { commands.invoke(id); };
    browser.audioFiles().commandShortcut = [this](int id) { return commands.shortcut(id); };
    trackSaver.onResult = [this](const juce::Result& result) { showResult(result); };
    trackSaver.onSaved = [this] { browser.trackPresets().rescan(); };
    session.onMonitorFxChanged = [this] { updateMonitorFx(); };
    strip.onInputMenu = [this] { showTrackRouting(true, menuAnchor::clicked()); };
    strip.onInstrumentMenu = [this] { showInstrumentMenu(menuAnchor::clicked()); };
    strip.onOutputMenu = [this] { showBusOutputMenu(menuAnchor::clicked()); };
    strip.onSendsMenu = [this] { showSendsMenu(menuAnchor::clicked()); };
    strip.onNewSend = [this] { showNewFxSendMenu(menuAnchor::clicked()); };
    strip.onEffectMenu = [this](int slot)
    {
        // UI10.7: "Add audio effect…" and the mixer's "+" open the picker at once; a slot keeps its menu.
        if (slot < 0) showEffectPicker(-1, menuAnchor::clicked());
        else showEffectMenu(slot, menuAnchor::clicked());
    };
    strip.onLinkedChannel = [this] { showLinkInstrument(menuAnchor::clicked(), true); }; // D151
    strip.onInstrumentPick = [this] { showInstrumentPicker(menuAnchor::clicked()); };
    // D123: the ARA slot: a loaded slot opens its editor on the track's parts; the menu is the picker when empty.
    strip.onAraSlot = [this] { openTrackAraEditor(); };
    strip.onAraMenu = [this] { showTrackAraMenu(menuAnchor::clicked()); };
    strip.onEffectBypass = [this](int slot) { toggleEffectBypass(slot); };
    strip.onEffectOpen = [this](int slot) { openEffectEditor(slot); };
    strip.onInstrumentBypass = [this] { toggleInstrumentBypass(); };
    strip.onEffectMove = [this](int slot, int delta) { moveEffect(slot, delta); };
    strip.onResult = [this](const juce::Result& result) { showResult(result); };
    strip.onChanged = [this] { refresh(); };
    strip.onLiveChanged = [this] { if (mixer.isVisible()) mixer.syncValues(); };
    strip.onLayoutChanged = [this] { resized(); };
    wireSecondStrip();
    // D56: the mixer's strips ask the same host menus as the inspector, on their own channel.
    addChildComponent(mixer);
    mixer.onInputMenu = strip.onInputMenu;
    mixer.onInstrumentMenu = strip.onInstrumentMenu;
    mixer.onInstrumentPick = strip.onInstrumentPick;
    mixer.onAraSlot = strip.onAraSlot;
    mixer.onAraMenu = strip.onAraMenu;
    mixer.onOutputMenu = strip.onOutputMenu;
    mixer.onSendsMenu = strip.onSendsMenu;
    mixer.onEffectMenu = strip.onEffectMenu;
    mixer.onEffectBypass = strip.onEffectBypass;
    mixer.onEffectOpen = strip.onEffectOpen;
    mixer.onInstrumentBypass = strip.onInstrumentBypass;
    mixer.onResult = strip.onResult;
    mixer.onChanged = [this] { refresh(); };
    mixer.onLiveChanged = [this] { if (inspectorVisible) { strip.syncValues(); secondStrip.syncValues(); } };
    mixer.onTrackMenu = [this](const juce::ValueTree& track, juce::Point<int> screen) { arrangement.showTrackMenu(track, screen); };
    mixer.onTrackIcon = strip.onTrackIcon = [this](const juce::ValueTree& track, juce::Rectangle<int> screen) { arrangement.chooseIconFor(track, screen); }; // D149
    mixer.onEmptySpaceMenu = [this](juce::Point<int> screen) { showTrackCreationMenu(screen); };
    // D62: every mode chip (header, strip, inspector) opens the same menu of registry commands.
    const auto modeMenu = [this](const juce::ValueTree& track, juce::Component& chip) { showAutomationModeMenu(track, chip); };
    arrangement.onAutomationModeMenu = mixer.onAutomationModeMenu = strip.onAutomationModeMenu = modeMenu;
    arrangement.onAraMenu = [this](const juce::ValueTree& track, juce::Component& chip)
    {
        for (int i = 0; i < session.trackNames().size(); ++i)
            if (session.trackIdentity(i) == track) { session.selectTrack(i); break; }
        showTrackAraMenu(&chip);
    };
    strip.onRecordModeMenu = [this](const juce::ValueTree& track, juce::Component& anchor) { showTrackRecordModeMenu(track, anchor); };
    session.onAutomationStatus = [this](const juce::String& text) { showStatus(text); };
    // D56: Editor and Mixer sit side by side in the status row; each toggles its own view.
    addAndMakeVisible(inspectorButton);
    inspectorButton.setTitle("Channel strip");
    inspectorButton.setClickingTogglesState(false);
    inspectorButton.onClick = [this] { commands.invoke(command::trackInspector); };
    addAndMakeVisible(infoButton);
    infoButton.setTitle("Status info");
    infoButton.setClickingTogglesState(false);
    infoButton.onClick = [this] { commands.invoke(command::toggleStatusInfo); };
    addAndMakeVisible(projectOverview);
    projectOverview.visibleRange = [this] { return arrangement.visibleBeatRange(); };
    projectOverview.onScrollToBeat = [this](double b) { arrangement.scrollToBeat(b); };
    projectOverview.onZoomRange = [this](double a, double b) { arrangement.showBeatRange(a, b); };
    projectOverview.onFitProject = [this] { arrangement.fitWidth(); };
    addChildComponent(statusInfoBox);
    statusInfoBox.onClose = [this] { setStatusInfoVisible(false); };
    addAndMakeVisible(mixerButton);
    mixerButton.setTitle("Mixer");
    mixerButton.setClickingTogglesState(false);
    mixerButton.onClick = [this] { commands.invoke(command::showMixer); };
    // D59: FX Racks is the third tab, beside the mixer.
    addAndMakeVisible(racksButton);
    racksButton.setTitle("FX Racks");
    racksButton.setClickingTogglesState(false);
    racksButton.onClick = [this] { if (centreView() != CentreView::racks) commands.invoke(command::showFxRacks); };
    for (auto* b : { &hybridMidiButton, &hybridAudioButton })
    {
        addChildComponent(*b);
        b->setClickingTogglesState(false);
    }
    hybridMidiButton.setTitle("Show MIDI parts");
    hybridAudioButton.setTitle("Show audio parts");
    hybridMidiButton.onClick = [this] { commands.invoke(command::showMidiParts); };
    hybridAudioButton.onClick = [this] { commands.invoke(command::showAudioParts); };
    addChildComponent(rackEditor);
    // D87: the ARA editor in the editor panel. The plugin's editor is the window Tracktion creates for it.
    addChildComponent(araPanel);
    session.embeddedPluginEditor = [this](tracktion::Plugin& plugin) { return araPanel.createEmbedded(plugin); };
    araPanel.onRemoveAra = [this] { commands.invoke(command::araRemove); };
    araPanel.removeShortcut = [this] { return commands.shortcut(command::araRemove); };
    araPanel.onMinimumChanged = [this] { resized(); repaint(); };
    araPanel.onFloatingClosed = [this] { closeAraEditor(); };
    addChildComponent(audioPanel);
    audioPanel.onStatus = [this](const juce::String& text) { showStatus(text); };
    audioPanel.onScrolled = [this] { if (!session.isRecording()) scrollFollow.pause(); }; // D143
    audioPanel.onDeleteKey = [this] { commands.invoke(command::deleteAudioMarkers); };
    audioPanel.onToggleGainLines = [this] { commands.invoke(command::showEditorGainLines); }; // D77: the editor's own
    audioPanel.stretchModeMenu = [this] { auto menu = arrangement.stretchModeMenu(); bindToRegistry(menu); return menu; }; // D75
    rackEditor.onResult = [this](const juce::Result& result) { showResult(result); };
    rackEditor.onChanged = [this] { refresh(); };
    rackEditor.onChooseColour = [this](const juce::String& what, juce::Colour initial, std::function<void(juce::Colour)> apply)
    { arrangement.chooseColour(what, initial, std::move(apply)); };
    // D59.2: a learned controller, a touch in map mode or a learn landed outside a UI gesture.
    session.onMacrosChanged = [this] { refresh(); };
    arrangement.onMacrosChanged = [this] { refresh(); };
    rackEditor.onDiscoverPlugins = [this] { commands.invoke(command::discoverPlugins); };
    rackEditor.onPresetSaved = [this] { browser.rackPresets().rescan(); };
    rackEditor.onInstrumentDropped = [this](const juce::ValueTree& track, const juce::PluginDescription& plugin) { dropInstrument(track, plugin); };
    rackEditor.invokeCommand = [this](int id) { return commands.invoke(id); };
    rackEditor.libraries = [this] { return &articulationLibraryStore; };
    rackEditor.onPluginFocused = [this](const juce::String& plugin) { focusPlugin(plugin); };
    session.onRecoveryWarning = [this](const juce::String& text) { showStatus(text, true); };
    session.onLowLatencyFailed = [this](const juce::String& text) { showStatus(text, true); refresh(); };
    // D88: a failed load quarantined a plugin while the project was open: the status row says so.
    session.onPluginQuarantined = [this](const juce::String& text)
    {
        showStatus(text, true);
        refresh();
        if (quarantineList) quarantineList->refresh();
    };
    rackEditor.shortcutFor = [this](int id) { return commands.shortcut(id); };
    // A detached rack window owns its keys (Delete, Duplicate in the racks context) and passes the rest on.
    rackEditor.onWindowKey = [this](const juce::KeyPress& key) { return dispatchCommandKey(key, commandContext()); };
    addChildComponent(mixerSectionsButton);
    mixerSectionsButton.setTitle("Mixer sections");
    mixerSectionsButton.onClick = [this]
    {
        mixerSectionsMenu().showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&mixerSectionsButton),
            [safe = juce::Component::SafePointer<MainComponent>(this)](int id) { if (safe && id != 0) safe->commands.invoke(id); });
    };
    createTranscription();
    createStemSeparation();
    createOrchestra();
    arrangement.onChanged = [this] { roll.cancelGesture(); followTrackSelection(); refresh(); };
    // D44: both rulers open the same registry menu of timeline rows.
    arrangement.rulerRowsMenu = [this] { return rulerRowsMenu(); };
    arrangement.onCommand = [this](int id) { commands.invoke(id); };
    arrangement.trackPresetMenu = [this] { return trackPresetMenu(); }; // D110
    arrangement.onEmptySpaceMenu = [this](juce::Point<int> screen) { showTrackCreationMenu(screen); };
    arrangement.onTrackPresetDropped = [this](const juce::ValueTree& preset, int index, const juce::String& folder) { insertTrackPreset(preset, index, folder); };
    arrangement.onInstrumentDropped = [this](const juce::ValueTree& track, const juce::PluginDescription& plugin) { dropInstrument(track, plugin); };
    // D05: Finder and Browser drops of audio files; the progress call-out's Cancel.
    arrangement.onAudioDropped = [this](const juce::Array<juce::File>& files, const juce::ValueTree& track, double beat)
    { importAudioFiles(files, track, beat); };
    arrangement.onMidiDropped = [this](const juce::Array<juce::File>& files, const juce::ValueTree& track, double beat)
    { importMidiFiles(files, track, beat); };
    arrangement.onCancelImport = [this] { commands.invoke(command::cancelAudioImport); };
    arrangement.onRackPresetDropped = [this](const juce::ValueTree& preset, const juce::String& name, const juce::ValueTree& track, int index, const juce::String& folder)
    { dropRackPreset(preset, name, track, index, folder); };
    mixer.onRackPresetDropped = arrangement.onRackPresetDropped;
    mixer.onTrackPresetDropped = arrangement.onTrackPresetDropped;
    mixer.onInstrumentDropped = arrangement.onInstrumentDropped;
    roll.onRulerMenu = [this](juce::Point<int> screen) { showRulerRowsMenu(screen); };
    roll.onNoteMenu = [this](juce::Point<int> screen) { showNoteContextMenu(screen); };
    // D121: in the Editor the roll follows the arrangement's ruler; its time-axis gestures move that view.
    arrangement.onTimelineViewChanged = [this]
    {
        syncRollTimeline();
        projectOverview.repaint();
        timelineViewMoved();
    };
    arrangement.onHeaderChanged = [this] { if (editorOpen) resized(); };
    arrangement.onTrackColumnWidthChanged = [this] { resized(); repaint(); };
    roll.onTimelineZoom = [this](double factor, int rollX) { arrangement.zoomAt(factor, rollX + roll.getX() - arrangement.getX()); };
    roll.onTimelineScroll = [this](double pixels) { arrangement.scrollViewTo(arrangement.viewX() + pixels); };
    roll.onTimelineScrollTo = [this](double x) { arrangement.scrollViewTo(x); };
    roll.timelineAxis = [this]
    {
        const double rollView = std::max(1, roll.getWidth() - roll.keybedRight() - ZoomScrollBars::thickness);
        return std::pair<double, double>(arrangement.maxViewX() + rollView, arrangement.viewX());
    };
    roll.onFitActivePart = [this] { fitEditorPart(!session.isPlaying() && !session.isRecording()); };
    roll.onTimelineFit = [this](double start, double end, int leading)
    { arrangement.showBeats(start, end, leading, !instantTimelineFit, ProjectSession::ViewZoom::maxRoll); };
    roll.onIdleEscape = [this] { if (!editorOpen) return false; commands.invoke(command::closeEditor); return true; };
    addAndMakeVisible(editorButton);
    addChildComponent(closeEditorButton);
    closeEditorButton.onClick = [this] { setMixerOpen(false); };
    addChildComponent(editorDivider);
    editorButton.setTitle("Editor");
    editorButton.setClickingTogglesState(false);
    // D121: SEQUENCER | EDITOR | FX RACKS choose the arrangement area's view; MIXER opens the lower panel.
    editorButton.onClick = [this] { if (centreView() != CentreView::editor || araEditorPart().isValid()) commands.invoke(command::showPianoRoll); };
    addAndMakeVisible(sequencerButton);
    sequencerButton.setTitle("Sequencer");
    sequencerButton.setClickingTogglesState(false);
    sequencerButton.onClick = [this] { if (centreView() != CentreView::sequencer) commands.invoke(command::closeEditor); };
    editorDivider.setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
    editorDivider.setTitle("Resize mixer");
    editorDivider.onDrag = [this](int delta)
    {
        if (delta == 0) dragStartHeight = lowerPanelHeight();
        const int height = std::clamp(dragStartHeight - delta, editorMinimum(), lowerMaximum());
        editorHeight = height; // D121: the lower panel holds only the Mixer
        lowerShown.jump(static_cast<float>(lowerPanelHeight())); // a drag stays one to one with the pointer
        resized();
        repaint();
    };
    arrangement.onOpenEditor = [this]
    {
        const juce::ScopedValueSetter<bool> focusPart(fitActivePartOnEntry, true);
        showView(CentreView::editor);
    };
    arrangement.onEditWithAra = [this](const juce::String& plugin) { editWithAra(plugin); };
    arrangement.onShowInBrowser = [this](const juce::File& file) { showInAudioBrowser(file); };
    arrangement.onError = [this](auto text) { showStatus(text, true); };
    arrangement.onStatus = [this](auto text) { showStatus(text); };
    roll.onLocatorsChanged = [this] { refresh(); };
    roll.onSeek = arrangement.onSeek = [this]
    {
        const auto beat = session.positionInBeats();
        roll.setPlayhead(beat);
        arrangement.setPlayhead(beat);
        // D143: under continuous scrolling the next frame moves the view to a running playhead.
        if ((session.isPlaying() || session.isRecording()) && session.continuousScrolling()) scrollFollow.restart();
        else followPlayhead(beat);
        updateTransport();
        showStatus("Playhead moved | Playback stopped");
    };
    // D121: the editors share the arrangement's ruler. Placing the playhead there must not take the keys from the
    // editor, or a paste at the new position would go to the arrangement.
    arrangement.onRulerLocate = [this]
    {
        if (!editorOpen) return;
        if (audioEditorShown()) audioPanel.grabKeyboardFocus();
        else if (roll.isShowing()) roll.resumeFocus();
    };
    addAndMakeVisible(snapBox);
    addAndMakeVisible(feelBox);
    addAndMakeVisible(lengthBox);
    subtitle.setFont(style::font(style::metrics::small));
    subtitle.setJustificationType(juce::Justification::centredRight);
    status.setFont(style::font(style::metrics::small));
    status.setJustificationType(juce::Justification::centredRight);
    for (auto* caption : { &snapLabel, &lengthLabel })
    {
        caption->setBorderSize({});
        caption->setFont(style::font(style::metrics::small));
        caption->setColour(juce::Label::textColourId, palette::secondary);
    }
    snapLabel.setText("Snap", juce::dontSendNotification);
    lengthLabel.setText("Length", juce::dontSendNotification);
    const auto changeSetting = [this](std::function<void(grid::Setting&)> change) { changeGrid(change); };
    gridControls::setup(snapBox, feelBox, changeSetting);
    // D61.3: the arrangement's tool row shows the same project grid.
    gridControls::setup(arrangement.gridBox, arrangement.gridFeelBox, changeSetting);
    roll.onGridChanged = [this] { syncGridControls(); };
    syncGridControls();
    lengthBox.setTitle("Length of new notes");
    lengthBox.addItemList({ "1/16", "1/8", "1/4", "1/2", "1 bar" }, 1);
    lengthBox.setSelectedId(3);
    lengthBox.onChange = [this] { const double values[] { 0.25, 0.5, 1, 2, 4 }; roll.setNoteLength(values[lengthBox.getSelectedItemIndex()]); };
    // Snap and a committed insertion both move the proposal; keep the named readout honest when
    // the value is one of its options. A dragged 3/8 stays unnamed and the ghost carries it instead.
    roll.onProposedLengthChanged = [this](double beats)
    {
        arrangement.showNoteLength(beats);
        const double values[] { 0.25, 0.5, 1, 2, 4 };
        for (int i = 0; i < 5; ++i)
            if (std::abs(values[i] - beats) < 1.0e-9)
            {
                lengthBox.setSelectedId(i + 1, juce::dontSendNotification);
                break;
            }
    };
    arrangement.onNoteLength = [this](double beats) { roll.setNoteLength(beats); };
    arrangement.onReadout = [this](juce::String text) { showStatus(text); };
    arrangement.onGlue = [this](std::vector<juce::ValueTree> parts) { glueParts(parts); }; // D79
    roll.onReadout = [this](juce::String text) { showStatus(text); };
    arrangement.onDrawLength = [this](double beats) { roll.rememberDrawLength(beats); };
    for (auto* c : std::initializer_list<juce::Component*> { &rollHarmonyCaption, &rollHarmony, &rollScaleButton })
        addAndMakeVisible(*c);
    // D06.3: the harmony controls; the chips and the menu only invoke registry commands.
    rollHarmonyCaption.setText("Selection", juce::dontSendNotification);
    rollHarmonyCaption.setFont(style::font(style::metrics::small));
    rollHarmonyCaption.setColour(juce::Label::textColourId, palette::secondary);
    rollHarmonyCaption.setJustificationType(juce::Justification::centredRight);
    rollHarmony.setTitle("Chord of the selected notes");
    rollHarmony.setFont(style::font(12.0f).boldened());
    rollHarmony.setColour(juce::Label::textColourId, palette::accent);
    rollHarmony.setColour(juce::Label::backgroundColourId, palette::canvas);
    rollHarmony.setJustificationType(juce::Justification::centred);
    roll.onHarmonyChanged = [this]
    {
        if (const auto text = roll.harmonyReadout(); text != rollHarmony.getText()) rollHarmony.setText(text, juce::dontSendNotification);
        // Composer, 2026-12-12: the Selection readout shows only while notes are selected.
        const bool shown = roll.isVisible() && !roll.selectedNotes().empty();
        rollHarmonyCaption.setVisible(shown);
        rollHarmony.setVisible(shown);
    };
    rollScaleButton.setClickingTogglesState(false);
    rollScaleButton.setColour(juce::TextButton::buttonOnColourId, palette::content);
    rollScaleButton.onClick = [this] { commands.invoke(command::toggleScaleRows); };
    roll.onNotePreview = [this] { commands.invoke(command::toggleNotePreview); };
    roll.onFoldMenu = [this](juce::Component& button)
    {
        juce::PopupMenu menu;
        const auto fold = session.chordRollView().fold;
        const auto item = [this, &menu](int id, const juce::String& text, bool ticked)
        { menu.addItem(juce::PopupMenu::Item(withShortcut(text, commands.shortcut(id))).setID(id).setTicked(ticked)); };
        item(command::foldOff, "Off", fold == chord::Fold::off);
        item(command::foldToScale, "Scale", fold == chord::Fold::scale);
        item(command::foldToUsedNotes, "Used notes", fold == chord::Fold::used);
        juce::Component::SafePointer<MainComponent> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&button),
                           [safe](int id) { if (safe && id != 0) safe->commands.invoke(id); });
    };
    syncHarmonyControls();
    for (auto* button : { &rollFitWidthButton, &rollFitHeightButton })
    {
        addChildComponent(button);
        button->setMouseClickGrabsKeyboardFocus(false);
    }
    rollFitWidthButton.onClick = [this] { roll.fitWidth(); };
    rollFitHeightButton.onClick = [this] { roll.fitHeight(); };
    roll.onViewChanged = [this]
    {
        rollFitWidthButton.setToggleState(roll.fitActive(true), juce::dontSendNotification);
        rollFitHeightButton.setToggleState(roll.fitActive(false), juce::dontSendNotification);
    };
    roll.onSelectionChanged = [this] { arrangement.repaint(); syncFunctionsDrawer(); };
    // D102: the MIDI functions drawer.
    functionsDrawer.setSettings(MidiFunctionsDrawer::fromJson(session.midiFunctionSettings()));
    functionsDrawer.setLegatoOverlap(session.legatoOverlapTicks());
    functionsDrawer.onLegatoOverlap = [this](int ticks) { showResult(session.setLegatoOverlapTicks(ticks)); };
    addChildComponent(functionsDrawer);
    functionsDrawer.onSettingsChanged = [this] { session.setMidiFunctionSettings(MidiFunctionsDrawer::toJson(functionsDrawer.settings())); };
    functionsDrawer.onChanged = [this](ProjectSession::MidiFunction f) { previewFunction(f); };
    functionsDrawer.onApply = [this](ProjectSession::MidiFunction f) { commands.invoke(functionCommand(f)); };
    functionsDrawer.onCancel = [this] { cancelFunctionPreview(); };
    functionsDrawer.onToggleCollapsed = [this] { commands.invoke(command::midiFunctions); };
    commands.onBeforePerform = [this](int id) { if (!keepsFunctionPreview(id)) cancelFunctionPreview(); };
    roll.onUserKey = [this] { cancelFunctionPreview(); };
    pressWatcher.onDown = [this](const juce::MouseEvent& e)
    {
        // Clicks inside the drawer and on the transport bar keep the preview (play it, change it).
        if (!session.midiPreview()) return;
        auto* c = e.originalComponent;
        if (c == &functionsDrawer || functionsDrawer.isParentOf(c)) return;
        if (transportBounds.contains(e.getEventRelativeTo(this).getPosition())) return;
        cancelFunctionPreview();
    };
    addMouseListener(&pressWatcher, true);
    // D103: step input controls in the piano roll tool row.
    stepInput.settings = StepInput::fromJson(session.stepInputSettings());
    stepButton.setClickingTogglesState(false);
    stepButton.setColour(juce::TextButton::buttonOnColourId, palette::content);
    stepButton.setTitle("Step input");
    stepButton.onClick = [this] { commands.invoke(command::stepInput); };
    for (int i = 0, v = 1; v <= 64; ++i, v *= 2) stepLengthBox.addItem("1/" + juce::String(v), i + 1);
    stepLengthBox.setTitle("Step length");
    stepLengthBox.onChange = [this]
    {
        auto s = stepInput.settings;
        s.value = 1 << std::max(0, stepLengthBox.getSelectedItemIndex());
        setStepSettings(s);
    };
    stepTriplet.onClick = [this] { commands.invoke(command::stepTriplet); };
    stepDotted.onClick = [this] { commands.invoke(command::stepDotted); };
    stepVelocityButton.setTitle("Step input velocity");
    stepVelocityButton.onClick = [this] { showStepVelocityMenu(); };
    for (auto* c : std::initializer_list<juce::Component*> { &stepButton, &stepLengthBox, &stepTriplet, &stepDotted, &stepVelocityButton })
        addChildComponent(c);
    // D49: the inline parts share the editor's note selection and its Draw/Paint lengths.
    arrangement.selectedNotes = [this]
    {
        std::vector<juce::ValueTree> ids;
        for (const auto& note : roll.selectedNotes()) ids.push_back(note.identity);
        return ids;
    };
    arrangement.onSelectNotes = [this](std::vector<juce::ValueTree> ids) { roll.setSelectedNotes(std::move(ids)); };
    arrangement.noteLength = [this](bool paint) { return roll.noteLengthFor(paint); };
    roll.onEdited = [this] { refresh(); showStatus(withShortcut("Edit applied", commands.shortcut(command::undo), " | Undo: ", {})); };
    roll.onStatus = [this](auto text) { showStatus(text, true); };
    roll.onPartsChanged = [this] { refresh(); };
    // D06.2: chords dropped from the chord lane onto the open part are written at once, no dialog.
    roll.onChordsDropped = [this](std::vector<chord::Event> events) { writeChordsIntoOpenPart(std::move(events)); };
    roll.onAddControllerLane = [this] { showControllerLaneMenu(); };
    roll.onControllerLaneMenu = [this](int) { showControllerLaneContextMenu(); };
    roll.onRegionLaneMenu = [this](const juce::ValueTree& track, const juce::String& key, juce::Point<int> screen)
    { arrangement.showAutomationLaneMenu(track, key, screen); };
    roll.onRegionPointEdit = [this](const juce::ValueTree& track, const juce::String& key, size_t index, juce::Point<int> screen,
                                    const juce::ValueTree& part)
    { arrangement.editAutomationPoint(track, key, index, screen, part); };
    for (auto* component : std::initializer_list<juce::Component*> { &positionFormatButton, &positionField,
            &secondaryPosition, &tempoLabel, &tempoField, &recordButton }) addAndMakeVisible(component);
    tempoLabel.setText("BPM", juce::dontSendNotification);
    for (auto* button : { &positionFormatButton, &secondaryPosition })
        button->setMouseClickGrabsKeyboardFocus(false);
    positionFormatButton.setTitle("Primary position format");
    positionFormatButton.onClick = [this] { showTransportFormatMenu(0); };
    secondaryPosition.setTitle("Secondary position");
    secondaryPosition.onClick = [this] { showTransportFormatMenu(1); };
    addAndMakeVisible(formatDisplay);
    formatDisplay.onClick = [this] { commands.invoke(command::audioSettings); };
    addAndMakeVisible(performanceReadout);
    performanceReadout.onClick = [this] { commands.invoke(command::showAudioDiagnostics); };
    tempoField.setTitle("Tempo at current position, BPM");
    addAndMakeVisible(tapButton);
    tapButton.setTitle("Tap tempo");
    tapButton.setMouseClickGrabsKeyboardFocus(false);
    // A tap is timed at the press, not the release.
    tapButton.setTriggeredOnMouseDown(true);
    tapButton.onClick = [this] { commands.invoke(command::tapTempo); };
    tapButton.onMenu = [this] { showTapMenu(); };
    session.onTap = [this] { tapFlashTicks = 4; tapButton.setToggleState(true, juce::dontSendNotification); };
    session.onTapTriggerLearned = [this]
    { showStatus("MIDI tap trigger: " + session.tapTrigger()->describe()); refresh(); };
    tapButton.setColour(juce::TextButton::buttonOnColourId, palette::content);
    addAndMakeVisible(conductorButton);
    conductorButton.setTitle("Conductor");
    conductorButton.setMouseClickGrabsKeyboardFocus(false);
    conductorButton.setClickingTogglesState(false);
    conductorButton.onClick = [this] { commands.invoke(command::conductor); };
    // D60: the always-visible Monitor FX state; a click toggles its panel.
    addAndMakeVisible(monitorFxButton);
    monitorFxButton.setTitle("Monitor FX");
    monitorFxButton.setMouseClickGrabsKeyboardFocus(false);
    monitorFxButton.onClick = [this] { commands.invoke(command::toggleMonitorFxPanel); };
    monitorFxButton.setColour(juce::TextButton::buttonOnColourId, palette::content);
    // The on/off glyph lives inside MONITOR so the bypass reads as Monitor's own.
    monitorFxButton.addAndMakeVisible(monitorBypassButton);
    monitorBypassButton.onAccentFill = true;
    monitorBypassButton.setMouseClickGrabsKeyboardFocus(false);
    monitorBypassButton.onClick = [this] { commands.invoke(command::bypassMonitorFx); };
    for (auto* field : { &positionField, &tempoField })
    {
        field->setInputRestrictions(14, "0123456789.-");
        field->addKeyListener(this);
    }
    // D44: the primary field accepts its own format: bar.beat.tick, timecode, clock or samples.
    positionField.setInputRestrictions(16, "0123456789.:;");
    playButton.onClick = [this]
    {
        if (showResult(session.play()))
        {
            const auto latency = session.playbackLatencySeconds();
            showStatus(latency > 0 ? "Playing | PDC startup delay: " + juce::String(latency * 1000, 1)
                + " ms | The playhead follows audible audio" : "Playing MIDI");
        }
        refresh();
    };
    // Transport lamps: play is the accent green, record is the readable red, so the running
    // transport is legible from a glance even while the button itself is unavailable.
    playButton.setActiveColour(palette::accent);
    recordButton.setActiveColour(palette::danger);
    loopButton.setActiveColour(style::colours::solo);
    // F03: the caret is the only surface for the play-start modes, and each row is a registry action.
    playModeButton.onClick = [this] { showPlayModeMenu(); };
    // F03: the first Stop press stops in place, a further press returns to the project start.
    stopButton.onClick = [this]
    {
        if (!session.isPlaying() && !session.isRecording())
        {
            if (showResult(session.seek(session.projectRange().start))) showStatus("Back to project start");
            refresh();
            return;
        }
        session.stop();
        refresh();
        showStatus("Stopped | Notes released");
    };
    rewindButton.onClick = [this] { showResult(session.seek(session.projectRange().start)); updateTransport(); };
    recordButton.setDescription("Record the armed MIDI track and armed audio tracks (selected track if none armed)");
    recordButton.onClick = [this] { showResult(session.record()); wasRecording = session.isRecording(); refresh(); };
    captureButton.setDescription("Capture the last phrase played on the armed track (selected track if none armed)");
    captureButton.onClick = [this] { if (showResult(session.captureMidi())) showStatus("Captured MIDI"); refresh(); };
    addAndMakeVisible(recordModeButton);
    recordModeButton.setMouseClickGrabsKeyboardFocus(false);
    recordModeButton.onClick = [this] { showRecordModeMenu(); };
    loopButton.onClick = [this]
    {
        if (showResult(session.setLooping(!session.isLooping()))) refresh();
        showStatus(!session.isLooping() ? "Loop off"
                   : session.loopLocators() ? "Loop on: the loop locators repeat" : "Loop on: the selected part repeats");
    };
    // D90: punch sits between record and loop; like the loop it is accent, not a second record lamp.
    punchButton.onClick = [this]
    {
        session.setPunchEnabled(!session.punchEnabled());
        refresh();
        showStatus(!session.punchEnabled() ? "Punch off"
                   : session.punchRange() ? "Punch on: recording keeps only the punch range"
                                          : "Punch on: set punch in and out before recording");
    };
    // D61: global automation read follows Loop, Punch and Click; off, every control stays where it is put.
    addAndMakeVisible(automationReadButton);
    automationReadButton.setTitle("Automation read");
    automationReadButton.setClickingTogglesState(false);
    automationReadButton.setMouseClickGrabsKeyboardFocus(false);
    automationReadButton.setColour(juce::TextButton::buttonOnColourId, style::colours::peacock);
    automationReadButton.onClick = [this]
    {
        commands.invoke(command::automationRead);
        showStatus(session.automationRead() ? "Automation read on: every lane plays its curve"
                                            : "Automation read off: curves are ignored and controls stay where they are put");
    };
    addAndMakeVisible(countInButton);
    countInButton.setTitle("Count-in");
    countInButton.setMouseClickGrabsKeyboardFocus(false);
    countInButton.setColour(juce::TextButton::buttonOnColourId, palette::content);
    countInButton.onClick = [this] { showCountInMenu(); };
    // The metronome sits beside the loop glyph: both are transport states, both lit in the accent.
    metronomeButton.onClick = [this]
    {
        if (showResult(session.setMetronomeEnabled(!session.metronomeEnabled()))) refresh();
        showStatus(session.metronomeEnabled()
            ? "Metronome on: the click follows the tempo; its level lives in Audio settings"
            : "Metronome off");
    };
    showStatus("Select a track, then load an Instrument or choose Track MIDI | Commands... searches actions; Keyboard... edits shortcuts");
    // F03: an open plugin window never takes the transport away: its unhandled keys land here.
    session.onPluginWindowKey = [this](const juce::KeyPress& key) { return handlePluginKey(key); };
    session.pluginWindowHeader = [this](const juce::ValueTree& plugin) -> std::unique_ptr<juce::Component>
    { return std::make_unique<SidechainHeader>(session, plugin, [this] { refresh(); }); };
    initialiseCommands();
    appliedTheme = style::currentTheme();
    style::addThemeListener(this, [this](style::Theme next)
    {
        const auto previous = appliedTheme;
        appliedTheme = next;
        // Desktop top-level windows are refreshed by style::setTheme(); offscreen instances (such as tests) refresh here.
        if (getTopLevelComponent() == nullptr || !getTopLevelComponent()->isOnDesktop())
            style::refreshComponentTheme(*this, previous, next);
        for (auto* w : { static_cast<juce::Component*>(settingsWindow.get()),
                         static_cast<juce::Component*>(renderWindow.get()),
                         static_cast<juce::Component*>(bounceWindow.get()),
                         static_cast<juce::Component*>(markerListWindow.get()),
                         static_cast<juce::Component*>(addTracksWindow.get()) })
            if (w != nullptr && !w->isOnDesktop())
                style::refreshComponentTheme(*w, previous, next);
        repaint();
    });
    setSize(1240, 864);
    refresh();
    showResult(session.initialisePlayback());
    updateTransport();
    initialiseAssistant(settingsDirectory);
    initialiseReleaseUpdates();
    startTimerHz(30);
}
MainComponent::~MainComponent()
{
    if (diagnosticsCallout) diagnosticsCallout->dismiss();
    stopStartupPluginScan();
    if (session.isFront()) session.engineHost().audioDiagnostics().finish(); // D135: closing the project ends its session
    style::removeThemeListener(this);
    shutdownReleaseUpdates();
    shutdownAssistant();
    loadHandle.reset(); // cancels an open in flight and joins its thread while the session still exists
    removeMouseListener(&pressWatcher);
    // Nothing may hold keyboard focus while members are destroyed: JUCE would hand it to a surviving child
    // (the articulation band), whose focus callback reaches the inspector after its fields are gone.
    if (hasKeyboardFocus(true)) juce::Component::unfocusAllComponents();
    if (&juce::LookAndFeel::getDefaultLookAndFeel() == &look) juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
   #if JUCE_MAC
    if (juce::MenuBarModel::getMacMainMenu() == menuModel.get()) juce::MenuBarModel::setMacMainMenu(nullptr);
   #endif
    stopTimer();
    commandPalette.reset();
    settingsWindow.reset();
    session.stop();
    setLookAndFeel(nullptr);
}
void MainComponent::updateToolStates()
{
    const auto tool = roll.currentTool();
    rollSelectButton.setToggleState(tool == PianoRoll::Tool::select, juce::dontSendNotification);
    rollDrawButton.setToggleState(tool == PianoRoll::Tool::draw, juce::dontSendNotification);
    rollPaintButton.setToggleState(tool == PianoRoll::Tool::paint, juce::dontSendNotification);
    rollEraseButton.setToggleState(tool == PianoRoll::Tool::erase, juce::dontSendNotification);
    rollCutButton.setToggleState(tool == PianoRoll::Tool::cut, juce::dontSendNotification);
    rollGlueButton.setToggleState(tool == PianoRoll::Tool::glue, juce::dontSendNotification);
    rollShapeButton.setToggleState(tool == PianoRoll::Tool::shape, juce::dontSendNotification);
}
// D06.2: the open part's track takes the chords, voiced with the last write settings; the conflict
// prompt asks first when the range already holds notes.
void MainComponent::writeChordsIntoOpenPart(std::vector<chord::Event> events)
{
    const auto part = session.selectedPart();
    juce::ValueTree track;
    for (const auto& info : session.parts())
        if (info.identity == part) track = session.trackIdentity(info.track);
    if (!part.isValid() || !track.isValid()) { showStatus("Open a part to write the chords into.", true); return; }
    arrangement.writeChords(track, std::move(events), part, false);
}
void MainComponent::syncHarmonyControls()
{
    const auto& view = session.chordRollView();
    roll.syncFoldButton();
    roll.foldButton.setTooltip(withShortcut("Fold the pitch rows: Off, Scale or Used notes", commands.shortcut(command::foldToScale), " (Scale ", ")"));
    rollScaleButton.setToggleState(view.scaleRows, juce::dontSendNotification);
    roll.notePreviewButton.setToggleState(session.notePreview(), juce::dontSendNotification);
    roll.notePreviewButton.setTooltip(withShortcut(session.notePreview() ? "Note preview: on" : "Note preview: off",
                                                   commands.shortcut(command::toggleNotePreview)));
    rollScaleButton.setTooltip(withShortcut("Shade rows outside the scale and mark in-scale keys", commands.shortcut(command::toggleScaleRows)));
    rollHarmony.setText(roll.harmonyReadout(), juce::dontSendNotification);
}
void MainComponent::chordTrackFromSelection()
{
    std::vector<chord::HeldNote> held;
    double pixelsPerBeat = session.viewZoom().arrangementPixelsPerBeat;
    if (const auto notes = roll.selectedNotes(); !notes.empty())
    {
        const auto origin = session.editorOriginInBeats();
        for (const auto& n : notes) held.push_back({ origin + n.value.start, origin + n.value.start + n.value.duration, n.value.pitch });
        pixelsPerBeat = session.viewZoom().rollPixelsPerQuarter;
    }
    else held = session.heldNotesOfParts(session.selectedParts());
    if (held.empty()) { showStatus("Select notes or MIDI parts to read chords from.", true); return; }
    auto events = session.chordsFromNotes(held, pixelsPerBeat);
    if (events.empty()) { showStatus("No chord was recognised in the selection.", true); return; }
    double from = events.front().start, to = events.back().end;
    for (const auto& n : held) to = std::max(to, n.end);
    const auto existing = session.chords();
    const auto overlapping = std::count_if(existing.begin(), existing.end(), [from, to](const chord::Event& e)
    { return e.start < to - chord::epsilon && e.end > from + chord::epsilon; });
    juce::Component::SafePointer<MainComponent> safe(this);
    const auto write = [safe, from, to, events]
    {
        if (!safe) return;
        safe->session.setChordLaneShown(true);
        if (safe->showResult(safe->session.replaceChords(from, to, events, "Chord track from selection")))
            safe->showStatus(juce::String((int) events.size()) + (events.size() == 1 ? " chord" : " chords") + " written on the chord track.");
        safe->refresh();
    };
    if (overlapping == 0) { write(); return; }
    messageBox = style::Dialog::showScopedAsync(style::Dialog::Options()
        .withTitle("The chord track already has chords there")
        .withMessage(juce::String((int) overlapping) + (overlapping == 1 ? " chord" : " chords")
                     + " in that range. Replace removes them and writes the chords heard in the selection.")
        .withAssociatedComponent(this).withButton("Replace", 1).withButton("Cancel", 0),
        [write](int choice) { if (choice == 1) write(); });
}
// D68: the notes' voices on new tracks; asks whether to keep or delete the originals.
std::vector<juce::ValueTree> MainComponent::splitSourceNotes() const
{
    std::vector<juce::ValueTree> notes;
    for (const auto& n : roll.selectedNotes()) notes.push_back(n.identity);
    if (notes.empty())
        for (const auto& part : session.selectedParts())
            for (const auto& n : session.notes(part)) notes.push_back(n.identity);
    return notes;
}
void MainComponent::splitChordIntoTracks()
{
    const auto notes = splitSourceNotes();
    int voices = 0;
    if (const auto check = session.voicesToSplit(notes, voices); check.failed()) { showStatus(check.getErrorMessage(), true); return; }
    juce::Component::SafePointer<MainComponent> safe(this);
    messageBox = style::Dialog::showScopedAsync(style::Dialog::Options()
        .withTitle("Split into " + juce::String(voices) + " tracks")
        .withMessage("Each voice goes to a new track below, top voice first. Keep leaves the original notes in place; "
                     "Delete removes them.")
        .withAssociatedComponent(this).withButton("Keep", 1).withButton("Delete", 2).withButton("Cancel", 0),
        [safe, notes, voices](int choice)
        {
            if (!safe || choice == 0) return;
            if (safe->showResult(safe->session.splitIntoVoiceTracks(notes, choice == 1)))
                safe->showStatus(juce::String(voices) + " voices split into new tracks.");
            safe->refresh();
        });
}
// D69: one undo step; the status says how many notes moved. Since 2026-11-13 it is the drawer's Scale
// quantize function: it applies a pending preview, else runs with the drawer's direction.
void MainComponent::quantisePitchToScale()
{
    if (session.midiPreview() == ProjectSession::MidiFunction::scaleQuantize) { applyFunction(ProjectSession::MidiFunction::scaleQuantize); return; }
    const auto request = functionRequest(ProjectSession::MidiFunction::scaleQuantize);
    int moved = 0;
    if (showResult(session.quantisePitchToScale(request.notes, moved, request.scaleDirection)))
        showStatus(juce::String(moved) + (moved == 1 ? " note" : " notes") + " moved to the scale.");
    refresh();
}
// ---- D102: MIDI functions ----------------------------------------------------------------------
int MainComponent::functionCommand(ProjectSession::MidiFunction f)
{
    switch (f)
    {
        case ProjectSession::MidiFunction::quantize: return command::midiQuantize;
        case ProjectSession::MidiFunction::humanize: return command::midiHumanize;
        case ProjectSession::MidiFunction::transpose: return command::midiTranspose;
        case ProjectSession::MidiFunction::noteOperator: return command::midiNoteOperator;
        case ProjectSession::MidiFunction::strum: return command::midiStrum;
        case ProjectSession::MidiFunction::legato: return command::legato;
        case ProjectSession::MidiFunction::scaleQuantize: return command::quantisePitchToScale;
    }
    return command::midiQuantize;
}
bool MainComponent::keepsFunctionPreview(int id)
{
    // The functions themselves (Apply), the transport and the view keep a pending preview.
    switch (id)
    {
        case command::midiQuantize: case command::midiHumanize: case command::midiTranspose: case command::midiNoteOperator: case command::midiStrum: case command::legato:
        case command::quantisePitchToScale:
        case command::playStop: case command::stop: case command::start: case command::loopTransport: case command::metronome:
        case command::zoomIn: case command::zoomOut: case command::fitRollWidth: case command::fitRollHeight:
        case command::rollZoomInVertically: case command::rollZoomOutVertically: case command::palette:
            return true;
        default:
            return false;
    }
}
ProjectSession::MidiFunctionRequest MainComponent::functionRequest(ProjectSession::MidiFunction f) const
{
    ProjectSession::MidiFunctionRequest r;
    r.function = f;
    const auto& s = functionsDrawer.settings();
    r.quantize = s.quantize;
    if (s.quantizeFollowsSnap)
    {
        const auto g = session.gridSetting();
        r.quantize.value = g.mode == grid::Mode::free ? 16 : roll.gridValueInView();
        r.quantize.feel = g.mode == grid::Mode::free ? grid::Feel::straight : g.feel;
    }
    r.humanize = s.humanize;
    r.transpose = s.transpose;
    r.noteOperator = s.noteOperator;
    r.strum = s.strum;
    r.legatoOverlapTicks = session.legatoOverlapTicks();
    r.scaleDirection = s.scaleDirection;
    r.seed = functionsDrawer.seed();
    // The arrangement's inline notes (D49) share the editor's selection.
    r.fromSelection = !roll.selectedNotes().empty() && (editorOpen || commandContext() == CommandContext::inlineNotes);
    if (r.fromSelection)
        for (const auto& n : roll.selectedNotes()) r.notes.push_back(n.identity);
    else
        for (const auto& part : session.selectedParts())
            for (const auto& n : session.notes(part)) r.notes.push_back(n.identity);
    return r;
}
juce::String MainComponent::functionScopeText(bool& any) const
{
    any = false;
    if (editorOpen && !roll.selectedNotes().empty())
    {
        std::vector<juce::ValueTree> parts;
        const auto notes = roll.selectedNotes();
        for (const auto& n : notes)
            if (const auto p = session.partOfNote(n.identity); std::find(parts.begin(), parts.end(), p) == parts.end()) parts.push_back(p);
        any = true;
        return juce::String(notes.size()) + (notes.size() == 1 ? " note" : " notes") + juce::String::fromUTF8(" \xc2\xb7 ")
            + juce::String(parts.size()) + (parts.size() == 1 ? " part" : " parts");
    }
    int parts = 0;
    for (const auto& part : session.selectedParts()) if (!session.notes(part).empty()) ++parts;
    if (parts == 0) return "Nothing to process";
    any = true;
    return "All notes of " + juce::String(parts) + (parts == 1 ? " part" : " parts");
}
void MainComponent::syncFunctionsDrawer()
{
    bool any = false;
    const auto text = functionScopeText(any);
    functionsDrawer.setTarget(text, any && !session.isRecording());
    functionsDrawer.setPreview(session.midiPreview());
    if (functionsDrawer.settings().open[static_cast<size_t>(ProjectSession::MidiFunction::scaleQuantize)] && any)
    {
        const auto notes = functionRequest(ProjectSession::MidiFunction::scaleQuantize).notes;
        const auto outside = session.notesOutsideScale(notes);
        functionsDrawer.setScaleReadout(juce::String(outside) + " of " + juce::String(notes.size()) + (notes.size() == 1 ? " note" : " notes")
                                        + " outside the scale");
    }
    else functionsDrawer.setScaleReadout({});
    const auto g = session.gridSetting();
    functionsDrawer.setSnapName("Snap (" + (g.mode == grid::Mode::free ? juce::String("1/16") : grid::name(roll.gridValueInView(), g.feel)) + ")");
    functionsDrawer.setCollapseHint(withShortcut(functionsDrawer.settings().collapsed ? "Expand MIDI functions" : "Collapse MIDI functions",
                                                 commands.shortcut(command::midiFunctions)));
}
void MainComponent::previewFunction(ProjectSession::MidiFunction f)
{
    const auto request = functionRequest(f);
    if (request.notes.empty()) { showStatus("Select notes or MIDI parts first.", true); return; }
    // Another function's preview is cancelled first, and its values go back with its notes.
    if (const auto other = session.midiPreview(); other && *other != f)
    {
        functionsDrawer.restore(*other);
        session.cancelMidiPreview();
    }
    int changed = 0;
    std::vector<juce::ValueTree> produced;
    const auto result = session.previewMidiFunction(request, changed, &produced);
    if (result.wasOk() && f == ProjectSession::MidiFunction::noteOperator && request.fromSelection) roll.setSelectedNotes(produced);
    if (result.failed()) showStatus(result.getErrorMessage(), true);
    else showStatus(ProjectSession::midiFunctionName(f) + " preview: " + juce::String(changed) + (changed == 1 ? " change" : " changes")
                    + ". Return applies, Esc cancels.");
    refresh();
}
void MainComponent::applyFunction(ProjectSession::MidiFunction f)
{
    const auto name = ProjectSession::midiFunctionName(f);
    if (session.midiPreview() == f)
    {
        session.applyMidiPreview();
        showStatus(name + " applied.");
        refresh();
        return;
    }
    const auto request = functionRequest(f);
    int changed = 0;
    std::vector<juce::ValueTree> produced;
    if (showResult(session.runMidiFunction(request, changed, &produced)))
    {
        if (f == ProjectSession::MidiFunction::noteOperator && request.fromSelection) roll.setSelectedNotes(produced);
        showStatus(name + ": " + juce::String(changed) + (changed == 1 ? " change." : " changes."));
    }
    refresh();
}
void MainComponent::transposeStep(int semitones, int octaves, bool inScale)
{
    auto request = functionRequest(ProjectSession::MidiFunction::transpose);
    request.transpose = { semitones, octaves, inScale };
    int changed = 0;
    if (showResult(session.runMidiFunction(request, changed)))
        showStatus("Transposed " + juce::String(changed) + (changed == 1 ? " note." : " notes."));
    refresh();
}
void MainComponent::cancelFunctionPreview()
{
    const auto pending = session.midiPreview();
    if (!pending) return;
    functionsDrawer.restore(*pending);
    session.cancelMidiPreview();
    showStatus("Preview cancelled.");
    refresh();
}
// ---- D103: step input ----------------------------------------------------------------------------
juce::String MainComponent::stepStatus() const
{
    const auto& s = stepInput.settings;
    const auto key = [this](int id, const char* fallback) { const auto k = commands.shortcut(id); return k.isEmpty() ? juce::String(fallback) : k; };
    const auto dot = juce::String::fromUTF8(" \xc2\xb7 ");
    return "Step input" + dot + "1/" + juce::String(s.value) + (s.feel == grid::Feel::triplet ? " triplet" : s.feel == grid::Feel::dotted ? " dotted" : "")
        + dot + (s.fixedVelocity ? "velocity " + juce::String(s.velocity) : juce::String("keyboard velocity"))
        + dot + key(command::stepRest, "-") + " rest" + dot + key(command::stepTie, "-") + " tie" + dot + key(command::stepBack, "-") + " back";
}
void MainComponent::syncStepControls()
{
    const auto& s = stepInput.settings;
    stepButton.setToggleState(stepInput.active(), juce::dontSendNotification);
    stepButton.setTooltip(withShortcut("Step input: enter notes and chords from a MIDI keyboard at the playhead", commands.shortcut(command::stepInput)));
    int index = 0;
    for (int v = s.value; v > 1; v /= 2) ++index;
    stepLengthBox.setSelectedItemIndex(index, juce::dontSendNotification);
    stepTriplet.setToggleState(s.feel == grid::Feel::triplet, juce::dontSendNotification);
    stepDotted.setToggleState(s.feel == grid::Feel::dotted, juce::dontSendNotification);
    stepTriplet.setTooltip(withShortcut("Triplet", commands.shortcut(command::stepTriplet)));
    stepDotted.setTooltip(withShortcut("Dotted", commands.shortcut(command::stepDotted)));
    stepVelocityButton.setButtonText((s.fixedVelocity ? "Velocity: " + juce::String(s.velocity) : juce::String("Velocity: Keyboard"))
                                     + juce::String::fromUTF8(" \xe2\x96\xbe"));
    roll.setStepCursor(stepInput.active() ? std::optional<double>(stepInput.stepLength()) : std::nullopt);
}
void MainComponent::setStepSettings(const StepInput::Settings& settings)
{
    stepInput.settings = settings;
    session.setStepInputSettings(StepInput::toJson(settings));
    syncStepControls();
    if (stepInput.active()) showStatus(stepStatus());
}
void MainComponent::toggleStepInput()
{
    if (stepInput.active()) { stopStepInput("Step input off."); return; }
    if (auto listening = session.startStepListening(); !showResult(listening)) return;
    if (!showResult(stepInput.start(roll.snapDown(session.positionInBeats())))) { session.stopStepListening(); return; }
    showStatus(stepStatus());
    refresh();
    resized();
}
void MainComponent::stopStepInput(const juce::String& reason)
{
    if (!stepInput.active()) return;
    stepInput.stop();
    session.stopStepListening();
    if (reason.isNotEmpty()) showStatus(reason);
    refresh();
    resized();
}
void MainComponent::stepAction(const std::function<juce::Result()>& action)
{
    if (showResult(action())) showStatus(stepStatus());
    refresh();
}
void MainComponent::updateStepInput()
{
    if (!stepInput.active()) return;
    if (session.isPlaying() || session.isRecording()) { stopStepInput("Step input off: the transport started."); return; }
    if (!editorOpen || session.selectedPart() != stepInput.part()) { stopStepInput("Step input off."); return; }
    bool missed = false;
    const auto events = session.takeStepEvents(missed);
    bool wrote = false;
    for (const auto& e : events)
    {
        const auto before = session.positionInBeats();
        if (auto result = stepInput.note(e); result.failed()) { showStatus(result.getErrorMessage(), true); break; }
        wrote |= session.positionInBeats() != before;
    }
    if (missed) showStatus("Step input missed notes.", true);
    if (wrote) { showStatus(stepStatus()); refresh(); }
}
void MainComponent::showStepVelocityMenu()
{
    juce::PopupMenu menu;
    menu.setLookAndFeel(&look);
    const auto& s = stepInput.settings;
    menu.addItem(juce::PopupMenu::Item("From keyboard").setID(1).setTicked(!s.fixedVelocity));
    menu.addSectionHeader("Fixed");
    for (const int v : { 127, 112, 100, 96, 80, 64, 48, 32 })
        menu.addItem(juce::PopupMenu::Item(juce::String(v)).setID(1000 + v).setTicked(s.fixedVelocity && s.velocity == v));
    menu.addItem(juce::PopupMenu::Item(juce::String::fromUTF8("Other…")).setID(2));
    juce::Component::SafePointer<MainComponent> safe(this);
    menu.showMenuAsync(menuOptions(&stepVelocityButton, {}), [safe](int id)
    {
        if (!safe || id == 0) return;
        auto settings = safe->stepInput.settings;
        if (id == 1) { settings.fixedVelocity = false; safe->setStepSettings(settings); return; }
        if (id > 1000) { settings.fixedVelocity = true; settings.velocity = id - 1000; safe->setStepSettings(settings); return; }
        safe->messageBox = style::Dialog::showScopedAsync(style::Dialog::Options().withTitle("Step input velocity")
            .withMessage("A fixed velocity for every step, 1-127.").withAssociatedComponent(safe.getComponent())
            .withTextField("velocity", "Velocity", juce::String(settings.velocity)).withButton("Set", 1).withButton("Cancel", 0),
            [safe](const style::Dialog::Answer& answer)
            {
                if (!safe || answer.result != 1) return;
                const auto text = answer.text("velocity").trim();
                const auto value = text.getIntValue();
                if (!text.containsOnly("0123456789") || value < 1 || value > 127) { safe->showStatus("Velocity: 1-127.", true); return; }
                auto settings = safe->stepInput.settings;
                settings.fixedVelocity = true;
                settings.velocity = value;
                safe->setStepSettings(settings);
            });
    });
}
// D78: Reset asks first; it is one undo step.
void MainComponent::resetTransposition()
{
    if (session.transpositions().empty()) { showStatus("There is no transposition to reset.", true); return; }
    juce::Component::SafePointer<MainComponent> safe(this);
    messageBox = style::Dialog::showScopedAsync(style::Dialog::Options()
        .withTitle("Reset transposition")
        .withMessage("Every transposition event is removed and the project plays as written. Undo brings them back.")
        .withAssociatedComponent(this).withButton("Reset", 1).withButton("Cancel", 0),
        [safe](int choice)
        {
            if (!safe || choice == 0) return;
            if (safe->showResult(safe->session.resetTransposition())) safe->showStatus("Transposition reset.");
            safe->refresh();
        });
}
// D78: the selected tracks (and the selected folder) follow the global transposition, or play as written. The new
// state is the opposite of the first target's.
void MainComponent::toggleFollowTransposition()
{
    const auto folder = session.selectedFolder();
    std::vector<juce::ValueTree> tracks;
    for (const auto& track : session.selectedTrackIdentities())
        if (trackKind::isMidi(track) || trackKind::isAudio(track)) tracks.push_back(track);
    if (tracks.empty() && folder.isEmpty()) { showStatus("Select a MIDI or audio track.", true); return; }
    const bool follows = !(tracks.empty() ? session.ownFolderFollowsTransposition(folder) : session.ownFollowsTransposition(tracks.front()));
    if (showResult(session.setFollowsTransposition(tracks, tracks.empty() ? std::vector<juce::String> { folder } : std::vector<juce::String> {}, follows)))
        showStatus(follows ? "Follows the global transposition." : "Plays as written.");
    refresh();
}
void MainComponent::stampChord()
{
    const auto chord = chord::at(session.chords(), session.positionInBeats());
    if (!chord) { showStatus("There is no chord at the playhead.", true); return; }
    writeChordsIntoOpenPart({ *chord });
}
void MainComponent::refreshAudioSettingsHints()
{
    if (auto* panel = audioSettingsPanel())
        {
            panel->setHints(commands.shortcut(command::selectAllAudioInputs), commands.shortcut(command::selectAllAudioOutputs));
            panel->setLatencyHints(commands.shortcut(command::lowLatencyManual), commands.shortcut(command::lowLatencyAutomatic),
                commands.shortcut(command::lowLatencyToggle), commands.shortcut(command::lowLatencyBuffer));
            panel->setLatencyState(session.lowLatencyAutomatic(), session.lowLatencyEnabled(), session.isRecording(),
                session.availableBufferSizes(), session.lowLatencyBufferSize(), session.lowLatencyStatus());
            refreshRecordingLatency(); // D137
        }
}
// D88 ---------------------------------------------------------------------------------------------
void MainComponent::focusPlugin(const juce::String& pluginIdentifier, bool anyTrack)
{
    pluginFocus = { pluginIdentifier, session.selectedTrackIdentity(), anyTrack };
}
juce::String MainComponent::quarantineTarget(bool quarantined) const
{
    const auto fits = [&](const juce::String& plugin)
    { return plugin.isNotEmpty() && session.quarantineReason(plugin).isNotEmpty() == quarantined; };
    const auto track = session.selectedTrackIdentity();
    if ((pluginFocus.anyTrack || pluginFocus.track == track) && fits(pluginFocus.plugin)) return pluginFocus.plugin;
    // D87: an ARA plugin lives in no slot; the selected ARA part stands for it.
    if (const auto part = araEditorPart(); part.isValid())
        if (const auto plugin = session.araPluginIdentifier(part); fits(plugin)) return plugin;
    if (!track.isValid()) return {};
    if (const auto plugin = session.instrumentPluginIdentifier(track); fits(plugin)) return plugin;
    if (quarantined)
        for (int slot = 0; slot < session.effectNames(track).size(); ++slot)
            if (const auto plugin = session.effectPluginIdentifier(slot, track); fits(plugin)) return plugin;
    return {};
}
void MainComponent::addQuarantineItems(juce::PopupMenu& menu, const juce::String& pluginIdentifier, int firstItemID)
{
    if (pluginIdentifier.isEmpty()) return;
    const auto add = [&](int offset, int commandID, const juce::String& text)
    {
        juce::PopupMenu::Item item(text);
        item.itemID = firstItemID + offset;
        item.shortcutKeyDescription = commands.shortcut(commandID);
        menu.addItem(std::move(item));
    };
    if (session.quarantineReason(pluginIdentifier).isNotEmpty())
    {
        add(0, command::pluginRetryQuarantined, "Retry quarantined plugin");
        add(1, command::pluginReleaseQuarantined, "Release plugin from quarantine");
        add(2, command::showQuarantinedPlugins, juce::String::fromUTF8("Show quarantined plugins…"));
        menu.addSeparator();
    }
    else add(3, command::pluginQuarantine, "Quarantine plugin");
}
void MainComponent::quarantineFocusedPlugin()
{
    const auto plugin = quarantineTarget(false);
    // The name is read once it is quarantined: an ARA plugin (D87) is in no slot to read it from.
    if (showResult(session.quarantinePlugin(plugin))) showStatus(session.pluginDisplayName(plugin) + " is quarantined. Its slots keep their settings.");
    refresh();
    if (quarantineList) quarantineList->refresh();
}
void MainComponent::retryQuarantinedPlugin()
{
    const auto plugin = quarantineTarget(true);
    const auto name = session.pluginDisplayName(plugin);
    if (showResult(session.retryQuarantinedPlugin(plugin))) showStatus(name + " loaded and is released from quarantine.");
    refresh();
    if (quarantineList) quarantineList->refresh();
}
void MainComponent::releaseQuarantinedPlugin()
{
    const auto plugin = quarantineTarget(true);
    const auto name = session.pluginDisplayName(plugin);
    if (showResult(session.releaseQuarantinedPlugin(plugin))) showStatus(name + " is released from quarantine.");
    refresh();
    if (quarantineList) quarantineList->refresh();
}
void MainComponent::showQuarantineNotice()
{
    quarantineNotice.reset();
    session.settlePluginLoads();
    auto slots = session.quarantinedSlots();
    if (slots.empty()) return;
    const auto count = static_cast<int>(slots.size());
    juce::Component::SafePointer<MainComponent> safe(this);
    // Closed on the next message: a button of the notice is still inside its own click.
    const auto close = [safe]
    {
        juce::MessageManager::callAsync([safe] { if (safe) { safe->quarantineNotice.reset(); safe->showMissingAudioNotice(); safe->focusEditor(); } });
    };
    quarantineNotice = std::make_unique<QuarantineNotice>(std::move(slots),
        [safe] { if (safe) safe->commands.invoke(command::showQuarantinedPlugins); }, close);
    addAndMakeVisible(*quarantineNotice);
    quarantineNotice->setBounds(getLocalBounds());
    quarantineNotice->toFront(true);
    // After the open's own focus move: Return and Escape belong to the notice while it shows.
    juce::MessageManager::callAsync([safe] { if (safe && safe->quarantineNotice && safe->quarantineNotice->isShowing()) safe->quarantineNotice->grabKeyboardFocus(); });
    showStatus(juce::String(count) + (count == 1 ? " slot holds a quarantined plugin in this project." : " slots hold quarantined plugins in this project."), true);
}
void MainComponent::openFromFinder(const juce::File& file) { openRecent(file); }
// D05: the audio files the File menu's Import Audio… chooses go to the selected audio or MIDI track at the
// playhead; with no such track selected, each file gets a new audio track.
void MainComponent::chooseAudioToImport()
{
    juce::Component::SafePointer<MainComponent> safe(this);
    chooser = std::make_unique<juce::FileChooser>("Import audio", juce::File(), "*.wav;*.aif;*.aiff;*.caf;*.mp3;*.m4a;*.aac;*.flac;*.ogg", true, false, this);
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                         | juce::FileBrowserComponent::canSelectMultipleItems,
        [safe](const juce::FileChooser& chosen)
        {
            if (!safe || chosen.getResults().isEmpty()) return;
            const auto track = safe->session.selectedTrackIdentity();
            const bool holds = track.isValid() && safe->session.role(track) == ProjectSession::TrackRole::hybrid;
            safe->importAudioFiles(chosen.getResults(), holds ? track : juce::ValueTree(), safe->session.positionInBeats());
        });
}
void MainComponent::importAudioFiles(const juce::Array<juce::File>& files, const juce::ValueTree& track, double beat)
{
    if (!showResult(session.importAudio(files, track, std::max(0.0, beat)))) return;
    arrangement.updatePendingImport();
}
void MainComponent::chooseMidiToImport()
{
    juce::Component::SafePointer<MainComponent> safe(this);
    chooser = std::make_unique<juce::FileChooser>("Import MIDI into the project", juce::File(), "*.mid;*.midi", true, false, this);
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                         | juce::FileBrowserComponent::canSelectMultipleItems,
        [safe](const juce::FileChooser& chosen)
        {
            if (!safe || chosen.getResults().isEmpty()) return;
            const auto track = safe->session.selectedTrackIdentity();
            const bool holds = track.isValid() && safe->session.role(track) == ProjectSession::TrackRole::hybrid
                            && !trackKind::isAudio(track);
            safe->importMidiFiles(chosen.getResults(), holds ? track : juce::ValueTree(), safe->session.positionInBeats());
        });
}
namespace
{
// D119: one box per kind of project data the files carry.
struct MidiImportChoices final : juce::Component
{
    juce::ToggleButton tempo, meters, markers;
    MidiImportChoices() { for (auto* box : { &tempo, &meters, &markers }) addChildComponent(box); }
    void offer(juce::ToggleButton& box, const juce::String& text, bool on)
    {
        box.setButtonText(text);
        box.setToggleState(on, juce::dontSendNotification);
        box.setVisible(true);
    }
    int height() const { return 24 * (static_cast<int>(tempo.isVisible()) + static_cast<int>(meters.isVisible()) + static_cast<int>(markers.isVisible())); }
    void resized() override
    {
        auto area = getLocalBounds();
        for (auto* box : { &tempo, &meters, &markers })
            if (box->isVisible()) box->setBounds(area.removeFromTop(24));
    }
};
}
void MainComponent::importMidiFiles(const juce::Array<juce::File>& files, const juce::ValueTree& track, double beat)
{
    std::vector<midiFile::Content> contents;
    juce::StringArray refused;
    for (const auto& file : files)
    {
        midiFile::Content content;
        if (const auto read = midiFile::read(file, content); read.failed())
            refused.add(file.getFileName() + ": " + read.getErrorMessage());
        else contents.push_back(std::move(content));
    }
    if (contents.empty()) { showStatus(refused.joinIntoString("  "), true); return; }
    beat = std::max(0.0, beat);
    int parts = 0, tempos = 0, markers = 0, overlaps = 0;
    juce::StringArray signatures;
    for (const auto& content : contents)
    {
        parts += static_cast<int>(content.parts.size());
        overlaps += content.overlaps;
        markers += static_cast<int>(content.markers.size());
        if (tempos == 0) tempos = static_cast<int>(content.tempo.size());
        if (signatures.isEmpty())
            for (const auto& change : content.meters)
                signatures.addIfNotAlreadyThere(juce::String(change.numerator) + "/" + juce::String(change.denominator));
    }
    juce::Component::SafePointer<MainComponent> safe(this);
    const auto document = session.documentNumber();
    auto apply = [safe, document, contents, refused, track, beat, parts, overlaps](ProjectSession::MidiImportChoice choice)
    {
        if (!safe || safe->session.documentNumber() != document) return;
        if (!safe->showResult(safe->session.importMidiParts(contents, track, beat, choice))) return;
        safe->refresh();
        auto message = "Imported " + juce::String(parts) + (parts == 1 ? " MIDI part." : " MIDI parts.");
        message << midiFile::overlapNotice(overlaps);
        if (!refused.isEmpty()) message << " Not imported: " << refused.joinIntoString("  ");
        safe->showStatus(message, !refused.isEmpty());
    };
    if (tempos == 0 && signatures.isEmpty() && markers == 0) { apply({}); return; }
    // On by default only for a project with no parts, filled from its start.
    const bool fresh = session.parts().empty() && beat <= 0;
    auto view = std::make_shared<MidiImportChoices>();
    if (tempos > 0) view->offer(view->tempo, "Tempo (" + juce::String(tempos) + (tempos == 1 ? " value)" : " changes)"), fresh);
    if (!signatures.isEmpty())
    {
        const bool onBar = session.startsBar(beat);
        view->offer(view->meters, onBar ? "Time signatures (" + signatures.joinIntoString(", ") + ")"
                                        : juce::String("Time signatures: drop at the start of a bar"), fresh && onBar);
        view->meters.setEnabled(onBar);
    }
    if (markers > 0) view->offer(view->markers, "Markers (" + juce::String(markers) + ", on a new lane)", fresh);
    const auto bars = session.barsInRange(beat, beat + 1.0e-6);
    const auto title = contents.size() == 1 ? juce::String::fromUTF8("Import from “") + files.getFirst().getFileName() + juce::String::fromUTF8("”")
                                            : "Import from " + juce::String(static_cast<int>(contents.size())) + " MIDI files";
    messageBox = style::Dialog::showScopedAsync(style::Dialog::Options().withTitle(title)
        .withMessage(juce::String(parts) + (parts == 1 ? " part" : " parts") + " will be added at bar "
                     + juce::String(bars.empty() ? 1 : bars.front().number) + ". Also import:")
        .withContent(view, view->height()).withAssociatedComponent(this)
        .withButton("Import", 1).withButton("Cancel", 0),
        [apply, view](int result)
        {
            if (result != 1) return;
            apply({ view->tempo.getToggleState(), view->meters.getToggleState(), view->markers.getToggleState() });
        });
}
void MainComponent::updateAudioImport()
{
    if (!session.importing()) return;
    arrangement.updatePendingImport();
    const auto report = session.updateAudioImport();
    if (!report) return;
    arrangement.updatePendingImport();
    refresh();
    showStatus(report->message, !report->refused.empty() || report->message.contains("shorter"));
    if (!report->refused.empty()) showRefusedFiles(*report);
}
void MainComponent::showRefusedFiles(const ProjectSession::ImportReport& report)
{
    if (refusedCallout) refusedCallout->dismiss();
    juce::Component::SafePointer<MainComponent> safe(this);
    auto view = std::make_unique<RefusedFilesView>(report.refused, report.imported, [safe]
    { juce::MessageManager::callAsync([safe] { if (safe && safe->refusedCallout) safe->refusedCallout->dismiss(); }); });
    const auto anchor = arrangement.importAnchor();
    refusedCallout = &juce::CallOutBox::launchAsynchronously(std::move(view),
        anchor.isEmpty() ? arrangement.getScreenBounds().withSizeKeepingCentre(1, 1) : anchor, nullptr);
}
void MainComponent::updateAudioDiagnostics()
{
    auto& engine = *session.engineHost().engine;
    auto& diagnostics = session.engineHost().audioDiagnostics();
    const auto project = session.file() == juce::File() ? juce::String("Untitled") : session.file().getFileNameWithoutExtension();
    // The first blocks of a new graph can still be late just after the load.
    const bool opening = isLoading() || juce::Time::getMillisecondCounterHiRes() - openedAtMs < 1000.0;
    diagnostics.update(currentDevice(engine), project, [&](const void* plugin) { return pluginAt(plugin, engine, session.monitorFx()); }, opening);
    refreshPerformanceReadout();
}
void MainComponent::refreshPerformanceReadout()
{
    auto& engine = *session.engineHost().engine;
    const auto& s = session.engineHost().audioDiagnostics().snapshot();
    const auto before = performanceReadout.problems();
    performanceReadout.setValues(s.load, diskLoad(engine, s.budgetMs), s.problems());
    const auto dot = juce::String::fromUTF8(" · ");
    const auto described = s.device.rate > 0 ? AudioDiagnosticsView::rateText(s.device.rate) + dot + juce::String(s.device.buffer) + " samples" + dot
                                                   + "budget " + juce::String(s.budgetMs, 2) + " ms"
                                             : juce::String("No audio device");
    const auto tip = withShortcut(described + juce::String::fromUTF8(" — ") + "Show Audio Diagnostics", commands.shortcut(command::showAudioDiagnostics));
    if (performanceReadout.getTooltip() != tip) performanceReadout.setTooltip(tip);
    performanceReadout.setTitle(s.problems() > 0 ? "Performance: " + juce::String(s.problems()) + " dropouts or overruns" : juce::String("Performance"));
    if ((s.problems() > 0) != (before > 0)) resized(); // the count widens the readout
}
void MainComponent::showAudioDiagnostics()
{
    if (diagnosticsCallout) { diagnosticsCallout->dismiss(); return; }
    juce::Component::SafePointer<MainComponent> safe(this);
    auto view = std::make_unique<AudioDiagnosticsView>(
        [safe]() -> const AudioDiagnostics::Snapshot* { return safe ? &safe->session.engineHost().audioDiagnostics().snapshot() : nullptr; },
        [safe] { if (safe) safe->commands.invoke(command::resetAudioDiagnostics); });
    const auto anchor = performanceReadout.isShowing() ? performanceReadout.getScreenBounds()
                                                       : formatDisplay.isShowing() ? formatDisplay.getScreenBounds()
                                                       : getScreenBounds().removeFromTop(48).removeFromRight(260).withSizeKeepingCentre(1, 1);
    diagnosticsCallout = &juce::CallOutBox::launchAsynchronously(std::move(view), anchor, nullptr);
}
void MainComponent::resetAudioDiagnostics()
{
    session.engineHost().audioDiagnostics().reset("reset");
    refreshPerformanceReadout();
}
// D05 board 2: once on open, the notice in the D88 box lists the missing files; Relink… runs the command.
void MainComponent::showMissingAudioNotice()
{
    missingAudioNotice.reset();
    const auto missing = session.missingAudio();
    if (missing.empty()) return;
    style::NoticeContent content;
    const auto count = static_cast<int>(missing.size());
    content.title = "Missing audio";
    content.heading = juce::String(count) + (count == 1 ? " audio file is missing" : " audio files are missing");
    content.body = "Their parts stay in place and play silence. Relink asks for one file, then looks in the same folder for the "
                   "others by name. Relinked files are copied into the project.";
    content.captions = { "File", "Parts", "Last location" };
    for (const auto& entry : missing)
        content.rows.push_back({ entry.fileName,
            entry.tracks.joinIntoString(", ") + juce::String::fromUTF8(" · ") + juce::String(entry.parts) + (entry.parts == 1 ? " part" : " parts"),
            juce::File::isAbsolutePath(entry.reference) ? juce::File(entry.reference).getParentDirectory().getFullPathName()
                                                        : entry.reference.upToLastOccurrenceOf("/", true, false) + " in this project" });
    content.secondary = "Later";
    content.primary = juce::String::fromUTF8("Relink… ↩");
    juce::Component::SafePointer<MainComponent> safe(this);
    const auto close = [safe]
    { juce::MessageManager::callAsync([safe] { if (safe) { safe->missingAudioNotice.reset(); safe->focusEditor(); } }); };
    missingAudioNotice = std::make_unique<style::NoticeBox>(std::move(content), nullptr,
        [safe] { juce::MessageManager::callAsync([safe] { if (safe) safe->commands.invoke(command::relinkMissingAudio); }); }, close);
    addAndMakeVisible(*missingAudioNotice);
    missingAudioNotice->setBounds(getLocalBounds());
    missingAudioNotice->toFront(true);
    juce::MessageManager::callAsync([safe] { if (safe && safe->missingAudioNotice && safe->missingAudioNotice->isShowing()) safe->missingAudioNotice->grabKeyboardFocus(); });
    showStatus(juce::String(count) + (count == 1 ? " audio file is missing in this project." : " audio files are missing in this project."), true);
}
// D106 board 3. Keep the current notice until dismissed, including during close and quit.
bool MainComponent::showRecordingStopped()
{
    if (recordingStoppedNotice) return true;
    const auto stopped = session.checkAudioRecording();
    if (!stopped) return false;
    style::NoticeContent content;
    content.title = "Recording stopped";
    content.heading = stopped->heading;
    content.body = stopped->cause;
    content.captions = { "Track", "File", "Kept" };
    for (const auto& row : stopped->rows) content.rows.push_back({ row.track, row.file, row.kept });
    content.primary = juce::String::fromUTF8("OK ↩");
    juce::Component::SafePointer<MainComponent> safe(this);
    const auto close = [safe]
    {
        juce::MessageManager::callAsync([safe]
        {
            if (!safe) return;
            safe->recordingStoppedNotice.reset();
            safe->focusEditor();
            if (auto resume = std::exchange(safe->afterRecordingNotice, {})) resume();
        });
    };
    recordingStoppedNotice = std::make_unique<style::NoticeBox>(std::move(content), nullptr, nullptr, close);
    addAndMakeVisible(*recordingStoppedNotice);
    recordingStoppedNotice->setBounds(getLocalBounds());
    recordingStoppedNotice->toFront(true);
    juce::MessageManager::callAsync([safe] { if (safe && safe->recordingStoppedNotice && safe->recordingStoppedNotice->isShowing()) safe->recordingStoppedNotice->grabKeyboardFocus(); });
    showStatus(stopped->heading + ". " + stopped->cause, true);
    refresh();
    return true;
}
void MainComponent::relinkMissingAudio()
{
    const auto missing = session.missingAudio();
    if (missing.empty()) { showStatus("No audio file is missing."); return; }
    const auto reference = missing.front().reference;
    juce::Component::SafePointer<MainComponent> safe(this);
    chooser = std::make_unique<juce::FileChooser>("Locate " + missing.front().fileName, juce::File(),
                                                  "*.wav;*.aif;*.aiff;*.caf;*.mp3;*.m4a;*.aac;*.flac;*.ogg", true, false, this);
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe, reference](const juce::FileChooser& chosen)
        {
            if (!safe || chosen.getResult() == juce::File()) return;
            if (safe->showResult(safe->session.relinkMissingAudio(reference, chosen.getResult()))) safe->arrangement.updatePendingImport();
        });
}
void MainComponent::addAudioFolder()
{
    juce::Component::SafePointer<MainComponent> safe(this);
    chooser = std::make_unique<juce::FileChooser>("Add a folder to the Browser", juce::File(), juce::String(), true, false, this);
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
        [safe](const juce::FileChooser& chosen)
        {
            if (!safe || chosen.getResult() == juce::File()) return;
            if (safe->showResult(safe->session.addAudioFolder(chosen.getResult()))) safe->browser.audioFiles().rescan();
        });
}
void MainComponent::openEffectEditor(int slot, const juce::ValueTree& channel)
{
    const auto target = channelOr(channel);
    if (!target.isValid()) return;
    // D83: a disabled track's plugins are not loaded; the call-out says so where the click was.
    if (session.trackDisabled(target)) { arrangement.showRefusal(juce::Desktop::getMousePosition(), trackDisable::message); return; }
    // D59: a rack slot opens its box in the FX Racks tab instead of a plugin window; D59.3a: the
    // Plugin slot too when it holds an instrument rack.
    if (const auto rack = slot >= 0 ? session.rackAtSlot(slot, target)
                                       : session.isLinkedTrack(target) ? juce::String() : session.instrumentRack(target); rack.isNotEmpty()) // D151
    {
        // The FX Racks tab shows the selected channel, so opening a rack selects it.
        if (target != session.selectedTrackIdentity())
            for (int i = 0; i < session.trackNames().size(); ++i)
                if (session.trackIdentity(i) == target) { session.selectTrack(i); refresh(); break; }
        showView(CentreView::racks);
        rackEditor.focusRack(rack);
        return;
    }
    showResult(slot < 0 ? session.showInstrumentEditor() : session.showEffectEditor(slot, target));
}
void MainComponent::toggleInstrumentBypass()
{
    const auto target = session.selectedTrackIdentity();
    if (!target.isValid()) return;
    showResult(session.setInstrumentBypassed(target, !session.instrumentBypassed(target)));
    refresh();
}
void MainComponent::toggleEffectBypass(int slot, const juce::ValueTree& channel)
{
    const auto target = channelOr(channel);
    if (!target.isValid()) return;
    showResult(session.setEffectBypassed(slot, target, !session.effectBypassed(slot, target)));
    refresh();
}
void MainComponent::moveEffect(int slot, int delta, const juce::ValueTree& channel)
{
    const auto target = channelOr(channel);
    if (!target.isValid()) return;
    showResult(session.moveEffect(slot, target, delta));
    refresh();
}
juce::ValueTree MainComponent::sendChannel(const juce::ValueTree& source, int bus) const
{
    for (const auto& send : session.sends(source))
        if (send.bus == bus && send.resolved)
            for (const auto& entry : session.fxBuses())
                if (entry.bus == bus) return entry.track;
    return {};
}
int MainComponent::secondDestination()
{
    const auto selected = session.selectedTrackIdentity();
    if (selected != secondOwner) { secondOwner = selected; secondSend = -1; }
    if (!selected.isValid()) return -2;
    if (secondSend >= 0 && (session.isLinkedTrack(selected) || !sendChannel(selected, secondSend).isValid())) secondSend = -1;
    return secondSend < 0 && session.role(selected) == ProjectSession::TrackRole::master ? -2 : secondSend;
}
juce::ValueTree MainComponent::secondChannel()
{
    const int destination = secondDestination();
    if (destination == -2) return {};
    const auto selected = session.selectedTrackIdentity();
    if (destination >= 0) return sendChannel(selected, destination);
    // D151: a linked track sounds through its instrument's track; with none, the column is empty.
    if (const auto link = session.trackLink(selected)) return link->track;
    const auto output = session.trackOutputDestination(selected);
    return output.isValid() ? output : session.masterTrackIdentity();
}
std::vector<int> MainComponent::sendDestinationCycle() const
{
    std::vector<int> buses;
    const auto selected = session.selectedTrackIdentity();
    if (!selected.isValid()) return buses;
    for (const auto& send : session.sends(selected))
        if (sendChannel(selected, send.bus).isValid()) buses.push_back(send.bus);
    return buses;
}
// The left strip may be inside its own click here: it redraws its mark on the next message.
void MainComponent::showSecondDestination(int bus)
{
    secondOwner = session.selectedTrackIdentity();
    secondSend = bus;
    secondStrip.refresh();
}
void MainComponent::showNextDestination()
{
    auto cycle = sendDestinationCycle();
    if (cycle.empty()) return;
    if (session.role(session.selectedTrackIdentity()) != ProjectSession::TrackRole::master) cycle.insert(cycle.begin(), -1);
    const auto at = std::find(cycle.begin(), cycle.end(), secondDestination());
    showSecondDestination(at == cycle.end() || std::next(at) == cycle.end() ? cycle.front() : *std::next(at));
    strip.refresh();
}
void MainComponent::wireSecondStrip()
{
    strip.addAndMakeVisible(secondStrip); // D109: the right column scrolls with the strip
    secondStrip.setMouseClickGrabsKeyboardFocus(false);
    strip.shownDestination = [this] { return secondDestination(); };
    strip.onShowSend = [this](int bus) { showSecondDestination(bus); };
    secondStrip.channelSource = [this] { return secondChannel(); };
    secondStrip.setTitle("Second channel strip");
    secondStrip.setDescription("The channel the selected one feeds: its output destination, or the send chosen on the left strip.");
    // Every menu names the second strip's channel, so none of them moves the selection.
    const auto channel = [this] { return secondStrip.channel(); };
    // D151: beside a linked track stands its instrument's track. Its own menus act on the selected track.
    const auto selectShown = [this, channel]
    {
        for (int i = 0; i < session.trackNames().size(); ++i)
            if (session.trackIdentity(i) == channel()) { session.selectTrack(i); refresh(); return true; }
        return false;
    };
    secondStrip.onInputMenu = [this, selectShown] { if (selectShown()) showTrackRouting(true); };
    secondStrip.onInstrumentMenu = [this, selectShown] { if (selectShown()) showInstrumentMenu(); };
    secondStrip.onInstrumentPick = [this, selectShown] { if (selectShown()) showInstrumentPicker(); };
    secondStrip.onInstrumentBypass = [this, channel] { showResult(session.setInstrumentBypassed(channel(), !session.instrumentBypassed(channel()))); refresh(); };
    secondStrip.onOutputMenu = [this, channel] { showBusOutputMenu(menuAnchor::clicked(), channel()); };
    secondStrip.onSendsMenu = [this, channel] { showSendsMenu(menuAnchor::clicked(), channel()); };
    secondStrip.onNewSend = [this, channel] { showNewFxSendMenu(menuAnchor::clicked(), channel()); };
    secondStrip.onEffectMenu = [this, channel](int slot)
    {
        if (slot < 0) showEffectPicker(-1, menuAnchor::clicked(), channel());
        else showEffectMenu(slot, menuAnchor::clicked(), channel());
    };
    secondStrip.onEffectBypass = [this, channel](int slot) { toggleEffectBypass(slot, channel()); };
    secondStrip.onEffectOpen = [this, channel](int slot) { openEffectEditor(slot, channel()); };
    secondStrip.onEffectMove = [this, channel](int slot, int delta) { moveEffect(slot, delta, channel()); };
    secondStrip.onResult = strip.onResult;
    secondStrip.onChanged = strip.onChanged;
    secondStrip.onLiveChanged = strip.onLiveChanged;
    secondStrip.onLayoutChanged = strip.onLayoutChanged;
    secondStrip.onAutomationModeMenu = [this](const juce::ValueTree& track, juce::Component& chip) { showAutomationModeMenu(track, chip, true); };
}
// D109: the strip keeps the drawer's width; its second column starts under the header.
void MainComponent::timerCallback()
{
    if (!session.isFront())
    {
        // D111: a project behind keeps its imports and its recovery copy; the rest belongs to the front one.
        updateAudioImport();
        if (!loadingView && !chooserView)
            if (const auto warning = session.pollRecovery(); warning.isNotEmpty()) showStatus(warning, true);
        return;
    }
    pollAssistant(); // D89
    if (++diagnosticsTicks >= 3) { diagnosticsTicks = 0; updateAudioDiagnostics(); refreshRecordingLatency(); } // D135: about 10 Hz; D137
    updateStepInput();
    session.updateRecordingPreview();
    showRecordingStopped(); // D106
    if (auto unlinked = session.takeTakeGroupNotice()) { showTakesNotice(*unlinked, false); showStatus(*unlinked, true); } // D76
    session.updateChordRecording();
    session.updateCaptureClock();
    // D65: about 4 Hz; the session copies the input buffer only when it changed.
    if (++captureTicks >= 8) { captureTicks = 0; updateCaptureButton(); }
    session.updateTapState(juce::Time::getMillisecondCounterHiRes() * 0.001);
    updateAudioImport(); // D05
    pollFreezes(); // D81
    if (const auto invalid = session.takeInvalidAudioNotice(); invalid.isNotEmpty()) showStatus(invalid, true); // F18
    if (!chooserView && !loadingView && !rendering && !araRendering && !glueRendering
        && !juce::ModifierKeys::getCurrentModifiers().isAnyMouseButtonDown())
        if (const auto warning = session.pollRecovery(); warning.isNotEmpty()) showStatus(warning, true);
    if (!session.isRecording() && !rendering) session.reconcileDisabled(); // D83: a track moved into or out of a disabled folder
    if (wasRecording && !session.isRecording())
    {
        wasRecording = false;
        refresh();
        // D78 rule 9: a take under a transposition is written at played − offset; what fell outside 0–127 is reported.
        if (const int dropped = session.droppedTransposedNotes(); dropped > 0)
            showStatus(juce::String(dropped) + (dropped == 1 ? " note" : " notes") + juce::String::fromUTF8(" outside 0–127 after the transposition were not recorded."), true);
    }
    if (session.stopAtProjectEnd()) { refresh(); showStatus("Stopped at the project end"); }
    // 4 ticks at 30 Hz: the 120 ms tap flash.
    if (tapFlashTicks > 0 && --tapFlashTicks == 0) tapButton.setToggleState(false, juce::dontSendNotification);
    const auto beat = session.displayPositionInBeats();
    // D143: the playhead's line and the view move in updatePlayheads, on every display frame.
    roll.updateAtPlayhead(beat);
    arrangement.updateAtPlayhead(beat);
    if (++statusTicks < 6) return;
    statusTicks = 0;
    const auto status = session.instrumentLoadStatus();
    if (status != lastLoadStatus)
    {
        lastLoadStatus = status;
        if (status.isNotEmpty()) showStatus(status, status.startsWith("Failed"));
    }
    // Poll document dirtiness without cancelling in-progress piano-roll or arrangement gestures.
    const auto name = session.file() == juce::File() ? juce::String("Senza titolo")
        : session.isTemplateDocument() ? "Template: " + projectTemplate::identify(session.file()).second : session.file().getFileName();
    subtitle.setText(name + (session.isModified() ? " *" : ""), juce::dontSendNotification);
    if (onTitleChanged) onTitleChanged(name + (session.isModified() ? " *" : "") + " - Clef");
    updateTransport();
}
void MainComponent::RecordModeChip::paintButton(juce::Graphics& g, bool over, bool down)
{
    const auto area = getLocalBounds().toFloat();
    style::paintControlBody(g, getLocalBounds(), (over || down) && isEnabled() ? palette::field.brighter(0.08f) : palette::field,
                            isEnabled(), over);
    const auto word = takes::name(mode);
    const auto wordColour = !isEnabled() ? palette::disabled : mode == takes::Mode::replace ? palette::danger
                          : mode == takes::Mode::newTake ? palette::accent : palette::secondary;
    const auto ink = isEnabled() ? palette::secondary : palette::disabled;
    g.setFont(style::font(style::metrics::small)); // the same 11 px as the automation mode chips
    auto text = style::captionBody(getLocalBounds()).reduced(7, 0);
    g.setColour(ink);
    g.drawText("REC", text.removeFromLeft(24), juce::Justification::centredLeft, false);
    style::drawDisclosure(g, text.removeFromRight(12).toFloat(), true, ink);
    g.setColour(wordColour);
    g.drawText(word, text.withTrimmedLeft(2), juce::Justification::centredLeft, false);
    if (style::showsFocusRing(*this))
    {
        g.setColour(palette::accent.withAlpha(0.8f));
        g.drawRoundedRectangle(area.reduced(0.75f), 2.0f, 1.5f);
    }
}
void MainComponent::showRecordModeMenu()
{
    juce::PopupMenu menu;
    menu.setLookAndFeel(&look);
    for (const auto& [id, mode] : { std::pair { command::recordModeMerge, takes::Mode::merge },
                                    std::pair { command::recordModeReplace, takes::Mode::replace },
                                    std::pair { command::recordModeNewTake, takes::Mode::newTake } })
    {
        juce::PopupMenu::Item item(takes::name(mode));
        item.itemID = id;
        item.isTicked = mode == session.recordMode();
        item.isEnabled = !session.isRecording();
        item.shortcutKeyDescription = commands.shortcut(id);
        if (mode == takes::Mode::replace) item.colour = palette::danger;
        menu.addItem(std::move(item));
    }
    juce::Component::SafePointer<MainComponent> safe(this);
    menu.showMenuAsync(menuAnchor::options(&recordModeButton), [safe](int chosen)
    {
        if (safe != nullptr && chosen != 0) safe->commands.invoke(chosen);
    });
}
void MainComponent::showCountInMenu()
{
    juce::PopupMenu menu;
    menu.setLookAndFeel(&look);
    const auto bars = session.countIn();
    const bool idle = !session.isPlaying() && !session.isRecording();
    const auto add = [&](int id, const juce::String& text, bool ticked)
    {
        juce::PopupMenu::Item item(text);
        item.itemID = id;
        item.isTicked = ticked;
        item.isEnabled = idle;
        item.shortcutKeyDescription = commands.shortcut(id);
        menu.addItem(std::move(item));
    };
    add(command::countInOff, "Off", bars == ProjectSession::CountIn::off);
    add(command::countInOneBar, "1 bar", bars == ProjectSession::CountIn::oneBar);
    add(command::countInTwoBars, "2 bars", bars == ProjectSession::CountIn::twoBars);
    menu.addSeparator();
    add(command::countInOnPlay, "Also on Play (not only Record)", session.countInOnPlay());
    juce::Component::SafePointer<MainComponent> safe(this);
    menu.showMenuAsync(menuAnchor::options(&countInButton), [safe](int chosen)
    {
        if (safe != nullptr && chosen != 0) safe->commands.invoke(chosen);
    });
}
void MainComponent::updateCountInButton()
{
    const auto bars = session.countIn();
    const bool on = bars != ProjectSession::CountIn::off;
    countInButton.setButtonText(bars == ProjectSession::CountIn::oneBar ? "1 BAR" : bars == ProjectSession::CountIn::twoBars ? "2 BARS" : "COUNT");
    countInButton.setToggleState(on, juce::dontSendNotification);
    countInButton.setEnabled(!session.isPlaying() && !session.isRecording());
    countInButton.setTooltip(on ? juce::String("Count-in: ") + (bars == ProjectSession::CountIn::oneBar ? "1 bar" : "2 bars")
                                    + (session.countInOnPlay() ? " before Play and Record" : " before Record") + " (click only)"
                                : juce::String("Count-in off"));
}
void MainComponent::showTrackRecordModeMenu(const juce::ValueTree& track, juce::Component& anchor)
{
    juce::PopupMenu menu;
    menu.setLookAndFeel(&look);
    const auto own = session.trackRecordMode(track);
    for (const auto& [id, mode] : { std::pair { command::trackRecordModeGlobal, std::optional<takes::Mode>() },
                                    std::pair { command::trackRecordModeMerge, std::optional(takes::Mode::merge) },
                                    std::pair { command::trackRecordModeReplace, std::optional(takes::Mode::replace) },
                                    std::pair { command::trackRecordModeNewTake, std::optional(takes::Mode::newTake) } })
    {
        juce::PopupMenu::Item item(mode ? takes::name(*mode) : "Global (" + takes::name(session.recordMode()) + ")");
        item.itemID = id;
        item.isTicked = own == mode;
        item.isEnabled = !session.isRecording();
        item.shortcutKeyDescription = commands.shortcut(id);
        if (mode == takes::Mode::replace) item.colour = palette::danger;
        menu.addItem(std::move(item));
        if (!mode) menu.addSeparator();
    }
    juce::Component::SafePointer<MainComponent> safe(this);
    menu.showMenuAsync(menuAnchor::options(&anchor), [safe, track](int chosen)
    {
        if (safe == nullptr || chosen == 0) return;
        const std::optional<takes::Mode> mode = chosen == command::trackRecordModeMerge ? std::optional(takes::Mode::merge)
            : chosen == command::trackRecordModeReplace ? std::optional(takes::Mode::replace)
            : chosen == command::trackRecordModeNewTake ? std::optional(takes::Mode::newTake) : std::nullopt;
        safe->showResult(safe->session.setTrackRecordMode(track, mode));
        safe->refresh();
    });
}
void MainComponent::updateCaptureButton()
{
    const auto& phrase = session.pendingCapture();
    const bool ready = phrase.has_value();
    captureButton.setEnabled(ready);
    captureButton.setToggleState(ready, juce::dontSendNotification); // ready is the accent glyph
    auto tip = withShortcut(commands.find(command::captureMidi)->name, commands.shortcut(command::captureMidi), "  (");
    if (ready)
        tip << " - " << phrase->notes << (phrase->notes == 1 ? " note, " : " notes, ")
            << juce::String(phrase->editEnd - phrase->editStart, 1) << " s";
    else tip << " - nothing to capture";
    captureButton.setTooltip(tip);
}
void MainComponent::updateTransport()
{
    refreshAudioSettingsHints();
    session.updateMidiInputs();
    recordButton.setEnabled(session.canRecord());
    recordButton.setToggleState(session.isRecording(), juce::dontSendNotification);
    recordButton.setTooltip(withShortcut(commands.find(command::record)->name, commands.shortcut(command::record), "  ("));
    updateCaptureButton();
    const bool modeChanged = std::exchange(recordModeButton.mode, session.recordMode()) != session.recordMode();
    recordModeButton.setEnabled(!session.isRecording());
    recordModeButton.setTitle("Record mode: " + takes::name(session.recordMode()));
    recordModeButton.setTooltip("Record mode: " + takes::name(session.recordMode()) + " (tracks on Global follow it)");
    if (modeChanged) recordModeButton.repaint();
    updateCountInButton();
    if (!session.checkMidiConnection()) showStatus("Legacy MIDI unavailable; route retained. Load VirtualExternal in FX 1 and configure its MIDI/audio return.", true);
    if (const auto warning = session.takeArticulationPlaybackError(); warning.isNotEmpty()) showStatus(warning, true);
    playButton.setEnabled(session.canPlay() && !session.isPlaying());
    // The play-start mode is a document setting, so its caret stays available while the transport runs.
    playModeButton.setEnabled(session.canPlay());
    arrangement.updateTrackControls();
    playButton.setToggleState(session.isPlaying(), juce::dontSendNotification);
    loopButton.setToggleState(session.isLooping(), juce::dontSendNotification);
    punchButton.setToggleState(session.punchEnabled(), juce::dontSendNotification);
    punchButton.setEnabled(session.canPlay());
    loopButton.setEnabled(session.canPlay());
    metronomeButton.setToggleState(session.metronomeEnabled(), juce::dontSendNotification);
    automationReadButton.setToggleState(session.automationRead(), juce::dontSendNotification);
    metronomeButton.setEnabled(session.canPlay());
    conductorButton.setToggleState(session.conductorEnabled(), juce::dontSendNotification);
    updatePositionReadouts();
    const auto format = session.deviceFormat();
    formatDisplay.setFormat(format.sampleRate, format.bitDepth, format.bufferSize);
    const auto described = format.sampleRate > 0 ? formatDisplay.rateText() + " kHz, " + formatDisplay.depthText() + " bit, "
                                                     + formatDisplay.bufferText() + " samples"
                                                 : juce::String("no audio device");
    formatDisplay.setTitle("Audio format: " + described);
    formatDisplay.setTooltip(withShortcut("Audio device: " + described + ". Click for Audio settings", commands.shortcut(command::audioSettings)));
    if (!tempoField.hasKeyboardFocus(true)) tempoField.setText(juce::String(session.tempo(), 2), false);
}
// Called on every display frame, so the counters run with the transport rather than at the 5 Hz status poll.
void MainComponent::updatePositionReadouts()
{
    const auto primary = session.transportFormat(0), secondary = session.transportFormat(1);
    const auto beat = session.displayPositionInBeats();
    const auto first = positionField.hasKeyboardFocus(true) ? positionField.getText() : session.formatPosition(primary, beat);
    const auto second = session.formatPosition(secondary, beat);
    const bool recording = session.isRecording();
    if (first == positionField.getText() && second == secondaryPosition.getButtonText() && recording == readoutRecording
        && positionFormatButton.getButtonText() == timecode::name(primary)) return;
    readoutRecording = recording;
    positionFormatButton.setButtonText(timecode::name(primary));
    positionField.setTitle(juce::String("Position, ") + timecode::name(primary));
    if (!positionField.hasKeyboardFocus(true)) positionField.setText(first, false);
    secondaryPosition.setButtonText(second);
    secondaryPosition.setTooltip(juce::String(timecode::name(secondary)) + ": click to choose the format");
    // The counters change colour with the record state, which their own controls do not repaint.
    repaint(positionField.getBounds().getUnion(secondaryPosition.getBounds()));
}
void MainComponent::showStatus(juce::String text, bool error)
{
    status.setColour(juce::Label::textColourId, error ? palette::danger : palette::text);
    status.setText(text, juce::dontSendNotification);
    statusInfoBox.setMessage(text, error);
    if (error && text.isNotEmpty() && isShowing() && style::Dialog::frontmost() == nullptr)
        style::Dialog::notify(this, "Error", text);
}
void MainComponent::setStatusInfoVisible(bool visible)
{
    if (statusInfoVisible == visible) return;
    statusInfoVisible = visible;
    infoButton.setToggleState(statusInfoVisible, juce::dontSendNotification);
    resized();
    repaint();
}
bool MainComponent::showResult(const juce::Result& result)
{
    if (result.failed())
    {
        // D76 board E: processing a part with takes offers to flatten its comp.
        if (result.getErrorMessage().endsWith(ProjectSession::flattenFirst)) showTakesNotice(result.getErrorMessage(), true);
        showStatus(result.getErrorMessage(), true);
        return false;
    }
    return true;
}
// D76 board E: a NoticeBox for audio takes: a refused processing (primary Flatten Comp, which flattens the selected
// parts with takes), or a New take pass that unlinked tracks from their take group.
void MainComponent::showTakesNotice(const juce::String& message, bool offerFlatten)
{
    takesNotice.reset();
    style::NoticeContent content;
    content.title = "Audio takes";
    content.heading = message;
    content.body = offerFlatten ? "Flatten Comp turns what the comp plays into ordinary parts with crossfades; then run the command again."
                                : "Each track keeps its takes and its comp; they no longer comp together.";
    content.primary = offerFlatten ? juce::String::fromUTF8("Flatten Comp ↩") : juce::String::fromUTF8("OK ↩");
    if (offerFlatten) content.secondary = "OK";
    juce::Component::SafePointer<MainComponent> safe(this);
    const auto close = [safe] { juce::MessageManager::callAsync([safe] { if (safe) { safe->takesNotice.reset(); safe->focusEditor(); } }); };
    const auto flatten = [safe, close]
    {
        close();
        juce::MessageManager::callAsync([safe] { if (safe) safe->commands.invoke(command::takeFlatten); });
    };
    takesNotice = std::make_unique<style::NoticeBox>(std::move(content), offerFlatten ? std::function<void()>(close) : nullptr,
                                                     offerFlatten ? std::function<void()>(flatten) : std::function<void()>(close), close);
    addAndMakeVisible(*takesNotice);
    takesNotice->setBounds(getLocalBounds());
    takesNotice->toFront(true);
    juce::MessageManager::callAsync([safe] { if (safe && safe->takesNotice && safe->takesNotice->isShowing()) safe->takesNotice->grabKeyboardFocus(); });
}
// The mixer tab never gets shorter than its strips' fixed bottom (48: the tab row above it).
int MainComponent::editorMinimum() const
{
    return std::max({ 360, 48 + mixer.minimumHeight(), araShown() ? 48 + araPanel.minimumHeight() : 0 });
}
juce::ValueTree MainComponent::araEditorPart() const
{
    if (session.selectedPart().isValid()) return {};
    const auto part = session.activeArrangementPart();
    return session.isAraPart(part) ? part : juce::ValueTree();
}
bool MainComponent::handleAraEditorKey(const juce::KeyPress& key)
{
    if (!session.isFront()) return false;
    // D17 for plugin editors: the plugin keeps every key but play/stop, stop and go to start, under their live
    // bindings. Record (a plain letter by default) stays with the plugin, which may be taking text.
    if (!araShown() || araPanel.embeddedEditor() == nullptr) return false;
    const auto id = commands.manager.getKeyMappings()->findCommandForKeyPress(key);
    for (const auto transport : { command::playStop, command::stop, command::start })
        if (id == transport) return commands.invoke(id);
    return false;
}
juce::ValueTree MainComponent::audioEditorPart() const
{
    if (session.selectedPart().isValid()) return {};
    const auto part = session.activeArrangementPart();
    // D76: a part with takes is edited on its take lanes; the editor would show only its first file.
    return session.isAudioPart(part) && !session.isAraPart(part) && !session.isAudioTakePart(part) ? part : juce::ValueTree();
}
std::vector<juce::ValueTree> MainComponent::audioEditorParts() const
{
    std::vector<juce::ValueTree> shown;
    if (!audioEditorPart().isValid()) return shown;
    for (const auto& part : session.selectedArrangementParts())
        if (session.isAudioPart(part) && !session.isAraPart(part) && !session.isAudioTakePart(part)) shown.push_back(part);
    if (shown.empty()) shown.push_back(audioEditorPart());
    return shown;
}
bool MainComponent::audioEditorShown() const
{
    return editorOpen && !session.racksShown() && audioEditorPart().isValid();
}
bool MainComponent::araShown() const
{
    // D123: only the notice of a part whose plugin is unavailable takes the lower panel; an editor is a window.
    return session.mixerShown() && araEditorOpen && araDocked && araEditorPart().isValid();
}
void MainComponent::openAraEditor()
{
    const auto part = araEditorPart();
    if (!part.isValid()) return;
    // The editor is always the plugin's own window. A part whose plugin is missing or quarantined has none: its
    // notice takes the lower panel instead.
    const auto view = session.audioPart(part);
    araDocked = view && view->araProblem.isNotEmpty();
    araEditorOpen = true;
    if (araDocked && !session.mixerShown()) { araOpenedLower = true; session.setMixerShown(true); }
    refresh();
    resized();
}
void MainComponent::closeAraEditor()
{
    araEditorOpen = false;
    if (araOpenedLower) { araOpenedLower = false; session.setMixerShown(false); }
    araPanel.release();
    refresh();
    resized();
}

int MainComponent::lowerMaximum() const
{
    const int topLimit = contentTop > 0 ? contentTop + arrangement.bodyTop() : 160;
    return std::max(editorMinimum(), getHeight() - 44 - topLimit);
}

int MainComponent::lowerPanelHeight() const
{
    // D121: the lower panel holds only the Mixer; the editors and FX Racks take the arrangement's place.
    return std::clamp(editorHeight, editorMinimum(), lowerMaximum());
}

void MainComponent::showView(CentreView view)
{
    roll.cancelGesture();
    // D121: the view shown now is read before FX Racks changes, so Editor <-> FX Racks is a view change too.
    const auto shown = centreView();
    // D154: the Orchestra lies over the Sequencer, so opening it closes the Editor first.
    orchestraShown = view == CentreView::orchestra;
    if (view == CentreView::sequencer || orchestraShown)
    {
        setEditorOpen(false, shown);
        if (orchestraShown) orchestraView->takeKeys();
        return;
    }
    session.setRacksShown(view == CentreView::racks);
    setEditorOpen(true, shown);
}
void MainComponent::syncRollTimeline()
{
    // D121: Fold leaves the hidden ruler for the tool row, beside SCALE, while the roll is locked.
    const bool locked = centreView() == CentreView::editor && !audioEditorShown();
    if (locked && roll.foldButton.getParentComponent() != this) addAndMakeVisible(roll.foldButton);
    if (!locked && roll.foldButton.getParentComponent() != &roll) roll.addAndMakeVisible(roll.foldButton);
    if (!locked) { roll.lockTimeline(std::nullopt); return; }
    roll.lockTimeline(PianoRoll::TimelineLock { arrangement.viewScale(),
                                                arrangement.localXOfBeatExact(0.0) + arrangement.getX() - roll.getX() });
}
std::vector<juce::ValueTree> MainComponent::editorTrackSelection() const
{
    auto tracks = session.selectedTrackIdentities();
    if (session.selectedTrackIdentity().isValid() && std::find(tracks.begin(), tracks.end(), session.selectedTrackIdentity()) == tracks.end())
        tracks.push_back(session.selectedTrackIdentity());
    return tracks;
}
bool MainComponent::hybridTrack(const juce::ValueTree& track) const
{
    bool midi = false, audio = false;
    for (const auto& part : session.parts())
    {
        if (session.trackIdentity(part.track) != track) continue;
        if (!part.audio) midi = true;
        else if (!session.isAudioTakePart(part.identity)) audio = true;
        if (midi && audio) return true;
    }
    return false;
}
bool MainComponent::hybridSelected() const
{
    for (const auto& track : editorTrackSelection()) if (hybridTrack(track)) return true;
    return false;
}
// The active track's choice when it is hybrid, else the first hybrid track's; MIDI otherwise.
bool MainComponent::editorPrefersAudio() const
{
    const auto active = session.selectedTrackIdentity();
    if (active.isValid() && hybridTrack(active)) return session.editorShowsAudio(active);
    for (const auto& track : editorTrackSelection()) if (hybridTrack(track)) return session.editorShowsAudio(track);
    return false;
}
void MainComponent::showEditorParts(bool audio)
{
    for (const auto& track : editorTrackSelection()) if (hybridTrack(track)) session.setEditorShowsAudio(track, audio);
    followTrackSelection(true);
    refresh();
    resized();
}
void MainComponent::followTrackSelection(bool force)
{
    if (centreView() != CentreView::editor) { editorTracks.clear(); editorParts.clear(); return; }
    const auto tracks = editorTrackSelection();
    const auto selection = session.selectedArrangementParts();
    const bool partsMoved = selection != editorParts, tracksMoved = tracks != editorTracks;
    if (!force && !partsMoved && !tracksMoved) return;
    const auto followed = [this] { editorTracks = editorTrackSelection(); editorParts = session.selectedArrangementParts(); };
    const auto covered = [&](const juce::ValueTree& track)
    {
        return std::any_of(selection.begin(), selection.end(), [&](const juce::ValueTree& part)
        { for (const auto& p : session.parts()) if (p.identity == part) return session.trackIdentity(p.track) == track; return false; });
    };
    // Parts chosen by themselves (a click, a marquee, a command) stay open as they are, and every track they lie on
    // shows selected. A change of the tracks alone opens the parts of exactly those tracks.
    if (!force && partsMoved && !selection.empty() && std::all_of(tracks.begin(), tracks.end(), covered))
    {
        session.selectTracksOfParts();
        followed();
        return;
    }
    followed();
    if (!force && !tracksMoved) return;
    // MIDI parts open in the roll; tracks with audio parts only open those in the audio editor (or the
    // ARA editor, for an ARA part).
    const auto beat = session.positionInBeats();
    const auto gather = [&](bool audio)
    {
        std::vector<juce::ValueTree> found;
        juce::ValueTree under;
        for (const auto& part : session.parts())
        {
            if (part.audio != audio || std::find(tracks.begin(), tracks.end(), session.trackIdentity(part.track)) == tracks.end()) continue;
            if (audio && session.isAudioTakePart(part.identity)) continue; // D76: takes are edited on their lanes
            found.push_back(part.identity);
            if (!under.isValid() && beat >= part.start && beat < part.start + part.length) under = part.identity;
        }
        return std::pair(found, under);
    };
    // A hybrid track opens what its MIDI | AUDIO choice says; the other kind is the fallback.
    const bool audioFirst = editorPrefersAudio();
    auto [open, underPlayhead] = gather(audioFirst);
    if (open.empty()) std::tie(open, underPlayhead) = gather(!audioFirst);
    if (open.empty()) return; // a track with no parts keeps the open set
    // The active part stays when it is still open; else the one under the playhead, else the first.
    const auto active = session.activeArrangementPart();
    const bool keep = std::find(open.begin(), open.end(), active) != open.end();
    // D46: every selected track stays selected; only the active one follows the active part.
    auto kept = session.trackSelectionState();
    session.selectParts(open, keep ? active : underPlayhead.isValid() ? underPlayhead : open.front());
    kept.active = session.selectedTrackIdentity();
    session.restoreTrackSelection(kept);
    followed();
}
MainComponent::CentreView MainComponent::centreView() const
{
    return !editorOpen ? (orchestraShown ? CentreView::orchestra : CentreView::sequencer) : session.racksShown() ? CentreView::racks : CentreView::editor;
}
void MainComponent::setMixerOpen(bool open)
{
    // D123: closing the lower panel closes a docked ARA editor with it.
    if (!open && araShown()) { araEditorOpen = false; araOpenedLower = false; araPanel.release(); }
    session.setMixerShown(open);
    refresh();
}
juce::PopupMenu MainComponent::mixerSectionsMenu() const
{
    juce::PopupMenu menu;
    const std::pair<int, int> rows[] { { command::mixerSectionInput, ProjectSession::mixerInput },
        { command::mixerSectionTrim, ProjectSession::mixerTrim }, { command::mixerSectionInserts, ProjectSession::mixerInserts },
        { command::mixerSectionSends, ProjectSession::mixerSends }, { command::mixerSectionRecord, ProjectSession::mixerRecord },
        { command::mixerSectionOutput, ProjectSession::mixerOutput } };
    // UI10.6: each row toggles its section and the menu stays open, so several sections change in one visit.
    auto* self = const_cast<MainComponent*>(this);
    for (const auto& [id, section] : rows)
        if (const auto* entry = commands.find(id))
        {
            juce::Component::SafePointer<MainComponent> safe(self);
            menu.addCustomItem(id, std::make_unique<style::ToggleMenuItem>(entry->name, commands.shortcut(id),
                [safe, section = section] { return safe != nullptr && (safe->session.mixerSections() & section) != 0; },
                [safe, id = id] { if (safe) safe->commands.invoke(id); }, commands.enabled(id)), nullptr, entry->name);
        }
    return menu;
}
void MainComponent::fitEditorPart(bool glide)
{
    editorFollowWaitRange.reset();
    followPausedByUserScroll = false;
    scrollFollow.restart();
    // Under a picture transition (or during PLAY to prevent zoom-vs-scroll artifacts) the fit lands at once.
    const juce::ScopedValueSetter<bool> instant(instantTimelineFit, !glide), transitioning(inEditorTransition, true);
    roll.fitActivePart();
    if (!session.isPlaying() && !session.isRecording()) return;
    // The view stays on the part until the playhead reaches it.
    const auto start = session.selectedPartStartInBeats(), length = session.lengthInBeats(), beat = session.displayPositionInBeats();
    if (length > 0.0 && (beat < start || beat > start + length)) editorFollowWaitRange = std::pair<double, double>(start, start + length);
}
void MainComponent::setEditorOpen(bool open, std::optional<CentreView> shown)
{
    roll.cancelGesture();
    const auto before = shown.value_or(centreView());
    const bool next = open && (session.racksShown() || session.selectedPart().isValid() || audioEditorPart().isValid());
    const auto after = !next ? CentreView::sequencer : session.racksShown() ? CentreView::racks : CentreView::editor;
    if (after != before) scrollFollow.restart(); // D143
    // D121: the view switch is one transition. The old picture is taken before the change; the new
    // view is laid out at once underneath it, so the first switch costs what the later ones do.
    // UI14: between the Sequencer and the piano roll the grid really glides (the ruler's zoom runs from the
    // one view's to the other's under the fading picture); other views are taken as a picture, once.
    const bool fromRoll = before == CentreView::editor && !audioEditorShown();
    juce::Component* transition = nullptr;
    if (after != before && arrangement.isShowing())
    {
        const auto area = arrangement.getBounds();
        const auto parts = before == CentreView::sequencer && after == CentreView::editor
                         ? arrangement.selectedPartsBounds() + arrangement.getPosition() : juce::Rectangle<int>();
        transition = style::motion::reveal(*this, area, parts);
    }
    // D121: the Sequencer's zoom and view come back when the Editor closes.
    if (after == CentreView::editor && before != CentreView::editor)
        sequencerView = std::pair<double, double>(arrangement.viewScale(), arrangement.viewX());
    editorOpen = next;
    editorTracks.clear(); editorParts.clear();
    followTrackSelection();
    refresh();
    resized();
    const juce::ScopedValueSetter<bool> transitioning(inEditorTransition, true);
    const bool playing = session.isPlaying() || session.isRecording();
    const bool toRoll = after == CentreView::editor && before == CentreView::sequencer && !audioEditorShown();
    const bool glide = transition != nullptr && !playing && (toRoll || (fromRoll && after == CentreView::sequencer));
    if (glide) style::motion::showLive(transition);
    const juce::ScopedValueSetter<int> glideLength(arrangement.glideMs, style::motion::slow);
    if (before == CentreView::editor && after != CentreView::editor && sequencerView)
    {
        editorFollowWaitRange.reset();
        arrangement.restoreView(sequencerView->first, sequencerView->second, glide);
        sequencerView.reset();
    }
    // On entry the time axis fits the double-clicked part (or the open parts), after the keybed and the drawer.
    if (after == CentreView::editor && before != CentreView::editor && !audioEditorShown())
    {
        if (fitActivePartOnEntry) fitEditorPart(glide);
        else
        {
            editorFollowWaitRange.reset();
            followPausedByUserScroll = false;
            const juce::ScopedValueSetter<bool> instant(instantTimelineFit, !glide);
            roll.fitWidth();
        }
    }
    if (editorOpen && audioEditorShown()) { audioPanel.grabKeyboardFocus(); return; }
    if (editorOpen) roll.focusEditor();
    else arrangement.grabKeyboardFocus();
}
bool MainComponent::handlePluginKey(const juce::KeyPress& key)
{
    // A plugin window is a second window that still owns the composer's transport. Only shortcuts
    // without Command, Control or Option travel there, so a plugin's text editing and its own
    // shortcuts keep their meaning, and the registry suppresses single keys in a text context.
    const auto modifiers = key.getModifiers();
    if (modifiers.isCommandDown() || modifiers.isCtrlDown() || modifiers.isAltDown()) return false;
    return dispatchCommandKey(key, commandContext());
}
void MainComponent::changeGrid(const std::function<void(grid::Setting&)>& change)
{
    auto setting = session.gridSetting();
    change(setting);
    if (!(setting == session.gridSetting())) roll.setGrid(setting);
    else syncGridControls();
}
void MainComponent::syncGridControls()
{
    gridControls::sync(snapBox, feelBox, session.gridSetting(), roll.gridValue());
    arrangement.syncGrid();
}
void MainComponent::refresh()
{
    syncOrchestra(); // D154: the linked parts follow before anything shows them
    roll.refresh();
    syncFunctionsDrawer();
    syncHarmonyControls();
    // D120: another document, another score.
    if (scoreLayoutWindow && scoreLayoutDocument != session.documentNumber()) scoreLayoutWindow.reset();
    if (markerListWindow)
        if (auto* list = dynamic_cast<MarkerList*>(markerListWindow->getContentComponent()))
        {
            list->refresh();
            list->select(arrangement.selectedMarkers());
        }
    syncGridControls();
    const bool hasPart = session.selectedPart().isValid();
    // D121: the Mixer is the lower panel; the Editor or the FX Racks take the arrangement's area.
    const bool mixerTab = session.mixerShown(), racksTab = session.racksShown();
    const auto araPart = araEditorPart(); // D87: an ARA audio part's plugin; D123: in its own window or docked below
    const auto audioPart = audioEditorPart(); // D73: a plain audio part's editor takes the roll's place
    if (!hasPart && !audioPart.isValid() && !racksTab) editorOpen = false;
    const bool visible = editorOpen;
    const bool audioTab = visible && !racksTab && audioPart.isValid();
    const bool rollShown = visible && !racksTab && !audioTab;
    // D123: the ARA editor is the plugin's window; only the notice of an unavailable plugin takes the lower panel.
    if (araEditorOpen && araPart.isValid())
    {
        const auto view = session.audioPart(araPart);
        araDocked = view && view->araProblem.isNotEmpty();
    }
    const bool araLower = mixerTab && araEditorOpen && araDocked && araPart.isValid();
    const bool araFloating = araEditorOpen && !araDocked && araPart.isValid();
    editorButton.setEnabled(hasPart || audioPart.isValid() || araPart.isValid());
    inspectorButton.setToggleState(inspectorVisible, juce::dontSendNotification);
    infoButton.setToggleState(statusInfoVisible, juce::dontSendNotification);
    projectOverview.refresh();
    visibilityPanel.refresh();
    editorButton.setToggleState(rollShown || audioTab, juce::dontSendNotification);
    sequencerButton.setToggleState(centreView() == CentreView::sequencer, juce::dontSendNotification);
    arrangement.setToolRowShown(!rollShown); // the roll's tools take the row's place; the other views keep it
    audioPanel.setVisible(audioTab);
    if (audioTab) audioPanel.show(audioEditorParts(), session.activeArrangementPart());
    else if (!session.audioQuantisePreviewing()) audioPanel.release();
    araPanel.setVisible(araLower);
    if (araLower) araPanel.show(araPart, false);
    else if (araFloating) araPanel.show(araPart, true);
    else if (!(araPanel.isDetached() && araEditorOpen)) araPanel.release(); // a floating ARA editor stays open
    mixerButton.setToggleState(mixerTab, juce::dontSendNotification);
    racksButton.setToggleState(visible && racksTab, juce::dontSendNotification);
    {
        const bool hybrid = centreView() == CentreView::editor && hybridSelected();
        const bool audio = hybrid && editorPrefersAudio();
        hybridMidiButton.setVisible(hybrid);
        hybridAudioButton.setVisible(hybrid);
        hybridMidiButton.setToggleState(hybrid && !audio, juce::dontSendNotification);
        hybridAudioButton.setToggleState(audio, juce::dontSendNotification);
    }
    editorDivider.setVisible(mixerTab);
    for (auto* control : std::initializer_list<juce::Component*> {
            &roll, &functionsDrawer,
            &rollSelectButton, &rollDrawButton, &rollPaintButton, &rollEraseButton, &rollCutButton, &rollGlueButton, &rollShapeButton, &rollShapeMenu,
            &snapLabel, &snapBox, &feelBox, &lengthLabel, &lengthBox,
            &rollFitWidthButton, &rollFitHeightButton,
            &rollScaleButton, &stepButton })
        control->setVisible(rollShown);
    for (auto* control : std::initializer_list<juce::Component*> { &rollHarmonyCaption, &rollHarmony })
        control->setVisible(rollShown && !roll.selectedNotes().empty());
    for (auto* control : std::initializer_list<juce::Component*> { &stepLengthBox, &stepTriplet, &stepDotted, &stepVelocityButton })
        control->setVisible(rollShown && stepInput.active());
    for (auto* control : std::initializer_list<juce::Component*> { &lengthLabel, &lengthBox })
        control->setVisible(rollShown && !stepInput.active());
    syncStepControls();
    closeEditorButton.setVisible(mixerTab);
    mixerSectionsButton.setVisible(mixerTab && !araLower);
    mixer.setVisible(mixerTab && !araLower);
    if (mixer.isVisible()) mixer.refresh();
    if (browser.isShowing() && browser.segment() == Browser::Segment::audio) browser.audioFiles().rescan();
    rackEditor.setVisible(visible && racksTab);
    if (rackEditor.isVisible() || rackEditor.hasWindows()) rackEditor.refresh(); // a detached rack window follows edits with the tab hidden
    inspectorViewport.setVisible(inspectorVisible);
    if (inspectorVisible) { strip.refresh(); secondStrip.refresh(); }
    if (playlistVisible) playlistPanel.refresh();
    arrangement.setPlaylistShown(playlistVisible);
    updateMonitorFx();
    resized();
    arrangement.refresh(false); // F08: updateTransport() below refreshes the track headers, once
    updateToolStates();
    repaint();
    const auto name = session.file() == juce::File() ? "Senza titolo" : session.file().getFileName();
    subtitle.setText(name + (session.isModified() ? " *" : ""), juce::dontSendNotification);
    subtitle.setTooltip(session.file() == juce::File() ? "Untitled composition" : session.file().getFullPathName());
    if (onTitleChanged) onTitleChanged(name + (session.isModified() ? " *" : "") + " - Clef");
    updateTransport();
}
bool MainComponent::keyPressed(const juce::KeyPress& key, juce::Component* source)
{
    if (source == &positionField || source == &tempoField)
    {
        if (key.getKeyCode() == juce::KeyPress::escapeKey) { updateTransport(); roll.focusEditor(); return true; }
        if (key.getKeyCode() != juce::KeyPress::returnKey) return false;
        if (source == &positionField)
        {
            const auto format = session.transportFormat(0);
            if (const auto beat = session.parsePosition(format, positionField.getText()))
            { if (showResult(session.seek(*beat))) { roll.focusEditor(); refresh(); } }
            else
            {
                const char* examples[] { "bar.beat.tick, such as 5.1.000", "hh:mm:ss:ff, such as 01:00:10:00",
                                         "h:mm:ss.mmm, such as 0:01:30.500", "a whole number of samples" };
                showStatus(juce::String("Enter a position as ") + examples[static_cast<int>(format)] + " and press Return.", true);
            }
            return true;
        }
        const auto text = static_cast<juce::TextEditor*>(source)->getText().trim().toStdString();
        double value = 0;
        const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
        if (parsed.ec != std::errc() || parsed.ptr != text.data() + text.size() || !std::isfinite(value))
            showStatus("Enter a valid number and press Return.", true);
        else if (showResult(session.setTempo(value)))
        { roll.focusEditor(); refresh(); }
        return true;
    }
    return false;
}
void MainComponent::undo()
{
    const auto context = commandContext();
    const bool inAudioEditor = audioPanel.isVisible() && audioPanel.hasKeyboardFocus(true); // D77: it keeps the keys
    if (dropHearing()) { refresh(); showStatus(juce::String::fromUTF8("Undo · Adjust notes")); return; } // D154: not in the history yet
    const auto step = session.undoDescription();
    roll.cancelGesture();
    const bool undone = session.undo();
    refresh();
    // The status row names the step, so a run of undos shows what each one took back.
    showStatus(undone ? "Undo" + juce::String::fromUTF8(" \xc2\xb7 ") + (step.isNotEmpty() ? step : juce::String("unnamed step")) : juce::String("Nothing to undo"));
    if (inAudioEditor) audioPanel.grabKeyboardFocus();
    else if (context == CommandContext::notes) roll.focusEditor();
    else if (context == CommandContext::tempo) arrangement.focusTempo();
    else arrangement.focusTimeline();
}
void MainComponent::redo()
{
    const auto context = commandContext();
    const bool inAudioEditor = audioPanel.isVisible() && audioPanel.hasKeyboardFocus(true); // D77: it keeps the keys
    dropHearing();
    const auto step = session.redoDescription();
    roll.cancelGesture();
    const bool redone = session.redo();
    refresh();
    showStatus(redone ? "Redo" + juce::String::fromUTF8(" \xc2\xb7 ") + (step.isNotEmpty() ? step : juce::String("unnamed step")) : juce::String("Nothing to redo"));
    if (inAudioEditor) audioPanel.grabKeyboardFocus();
    else if (context == CommandContext::notes) roll.focusEditor();
    else if (context == CommandContext::tempo) arrangement.focusTempo();
    else arrangement.focusTimeline();
}
bool MainComponent::keyPressed(const juce::KeyPress& key)
{
    if (session.learningTapTrigger() && key.getKeyCode() == juce::KeyPress::escapeKey)
    { session.learnTapTrigger(false); showStatus("MIDI tap learning cancelled"); return true; }
    if (commandPalette && commandPalette->isVisible())
    {
        if (commands.manager.getKeyMappings()->findCommandForKeyPress(key) == command::palette)
        { dismissCommandPalette(); return true; }
        return false;
    }
    if (dispatchCommandKey(key, commandContext())) return true;
    // D121: Esc with nothing else to cancel returns to the Sequencer.
    if (key.getKeyCode() == juce::KeyPress::escapeKey && centreView() != CentreView::sequencer) return commands.invoke(command::closeEditor);
    return false;
}

void MainComponent::updateMonitorFx()
{
    auto& fx = session.monitorFx();
    const bool on = fx.enabled();
    monitorFxButton.setToggleState(on, juce::dontSendNotification);
    monitorBypassButton.setToggleState(on, juce::dontSendNotification);
    const auto describe = on ? "Monitor on: every output pair plays the master through its Monitor FX"
                             : "Monitor off: the master plays on its own route";
    const auto hint = [this](int id)
    {
        const auto* entry = commands.find(id);
        return entry == nullptr ? juce::String() : withShortcut(entry->name, commands.shortcut(id));
    };
    monitorFxButton.setTooltip(juce::String(describe) + " | " + hint(command::toggleMonitorFxPanel));
    monitorBypassButton.setTooltip(juce::String(describe) + " | " + hint(command::bypassMonitorFx));
    if (monitorFxVisible) monitorFxPanel.refresh();
}
}
