#pragma once
#include <deque>
#include "Arrangement.h"
#include "AraEditorPanel.h"
#include "GlueRenderBar.h"
#include "RenderDialog.h"
#include "ScoreLayoutWindow.h"
#include "BounceDialog.h"
#include "MergeDialog.h"
#include "ResampleDialog.h"
#include "RenderStatusView.h"
#include "AudioEditorPanel.h"
#include "AraKeyMonitor.h"
#include "MidiFunctionsDrawer.h"
#include "StepInput.h"
#include "ChannelStrip.h"
#include "Mixer.h"
#include "PlayheadMotion.h"
#include "RackEditor.h"
#include "OrchestraView.h"
#include "PlaylistPanel.h"
#include "AssistantPanel.h"
#include "McpServer.h"
#include "MonitorFxPanel.h"
#include "Browser.h"
#include "VisibilityPanel.h"
#include "StartupChooser.h"
#include "QuarantineViews.h"
#include "RecordingLatency.h"
#include "ProjectOverview.h"
#include "ArticulationLibraries.h"
#include "ReleaseUpdateChecker.h"
#include "ReleaseUpdateBadge.h"
#include "TranscriptionStore.h"

namespace composer
{
class AudioSettingsPanel;
class CalibrationRows;
class ArticulationLibrariesPage;
class StemStrip;
class TranscriptionStrip;
class TranscriptionSettingsPage;
class MainComponent;

// D111: what a project's window asks of the tab row that holds it.
class ProjectTabHost
{
public:
    virtual ~ProjectTabHost() = default;
    virtual bool canSwitch() const = 0; // false while recording, loading, rendering or asking
    virtual int tabCount() const = 0;
    virtual bool frontTabAtLeft() const = 0;
    virtual void selectTab(int) = 0;
    virtual void stepTab(int delta) = 0;
    virtual MainComponent& addTab() = 0; // a new front tab with an empty session
    // The front tab when it holds nothing, else a new front tab.
    virtual MainComponent& tabForNewProject() = 0;
    virtual bool bringForward(const juce::File&) = 0; // the tab that already has this document
    virtual void closeTab(MainComponent&, const juce::String& status = {}) = 0; // later: the caller may be on the stack
    virtual bool reopenTabs() = 0; // D97: the tabs remembered at the last quit
    virtual bool showRemainingRecoveries() = 0;
    virtual std::shared_ptr<McpServer> mcpServer() = 0;
    virtual std::shared_ptr<releaseUpdate::ReleaseUpdateService> releaseUpdates() { return {}; }
    virtual bool holdsRecovery(const juce::File& slot) const = 0;
};
class MainComponent : public juce::Component, public juce::DragAndDropContainer, private juce::KeyListener, private juce::Timer
{
public:
    explicit MainComponent(const juce::File& settingsDirectory); // a window of its own
    MainComponent(std::shared_ptr<EngineHost>, const juce::File& settingsDirectory, ProjectTabHost*);
    ~MainComponent() override;
    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;
    void requestClose(std::function<void()>);
    // D97/D98: the launch session: the chooser over an empty session, the last document, or an empty one.
    void startup();
    void startStartupPluginScan();
    void stopStartupPluginScan();
    std::function<void(juce::String)> onTitleChanged;
    void refresh();
    // The piano roll when it shows, else the arrangement timeline: never left on whichever control JUCE picks.
    void focusEditor() { if (roll.isShowing()) roll.focusEditor(); else arrangement.focusTimeline(); }
    // D111: the front tab owns playback, devices, the menu bar and the keyboard.
    void setActive(bool);
    bool canLeave() const;
    bool isBlank() const; // an empty, untouched untitled session
    juce::String tabName() const;
    bool hasUnsavedChanges(); // reads plugin state first
    bool isRecordingNow() const { return session.isRecording(); }
    bool isLoading() const { return loadingView != nullptr; }
    juce::File documentFile() const { return loadingView ? openingFile : session.file(); }
    ProjectSession& projectSession() { return session; }
    void saveForQuit(std::function<void(bool)> done) { saveDocument(false, std::move(done)); }
    void askToDiscard(std::function<void()> then) { confirmDiscard(std::move(then)); }
    void retireRecovery() { session.retireRecovery(); }
    void report(const juce::String& text, bool error) { showStatus(text, error); }
    // D97: one remembered tab; `done` says whether it opened.
    void reopen(const juce::File&, std::function<void(bool)> done);
    void showLaunchChooser() { showStartupChooser({}); }
    void showRecoveries() { showRecoveryChooser({}); }
    void closeProject() { commands.invoke(command::closeDocument); }
    void newProject() { commands.invoke(command::newProjectTab); }
    juce::String shortcutText(int id) const { return commands.shortcut(id); }
    // Set by the tab row on a tab it opens for a project: it closes again if none arrives.
    bool madeForNewProject = false;
    // D05: a document Finder asks to open (double-click, Open With), after the unsaved-changes prompt.
    void openFromFinder(const juce::File&);

private:
    friend struct AudioEditingUIChecks;
    friend struct RecordingLatencyUIChecks; // D137
    friend struct RecordingLatencyDeviceChecks;
    friend struct LoadTestChecks; // E08: measures the window at project scale
    friend struct OrchestraUIChecks; // D154
    friend struct OrchestraAudioChecks; // D154
friend struct TemplateUIChecks;
    friend struct ImportSessionChecks; // D148
    friend struct PlayheadUIChecks; // D143
    friend struct InterfaceScaleChecks; // D145
    friend struct AudioFadeUIChecks;
    friend struct VisibilityPanelUIChecks;
    friend struct SelectedTracksUIChecks;
    friend struct AudioTakesUIChecks;
    friend struct UIPerformanceChecks;
    friend struct StretchUIChecks;
    friend struct RangeSelectionUIChecks;
    friend struct TimelineSelectionUIChecks; // D113
    friend struct StretchModeUIChecks;
    friend struct AudioQuantiseUIChecks;
    friend struct GainCurveUIChecks;
    friend struct SlipUIChecks;
    friend struct SampleZoomChecks;
    friend struct AudioProcessUIChecks;
    friend struct AudioDiagnosticsUIChecks;
    friend struct AudioDiagnosticsDeviceChecks;
    friend struct AraUIChecks;
    friend struct TrackAraUIChecks; // D123
    friend struct CommandChecks;
    friend struct QuarantineUIChecks;
    friend struct LibrarySnapshotChecks;
    friend struct AutomationLaneChecks;
    friend struct RackEditorChecks;
    friend struct RackPresetChecks;
    friend struct BrowserChecks;
    friend struct ArrangementStateChecks;
    friend struct ChromeChecks;
    friend struct DocumentViewChecks;
    friend struct ChannelStripChecks;
    friend struct MasterChecks;
    friend struct PartRenameChecks;
    friend struct TimecodeChecks;
    friend struct MarkerChecks;
    friend struct ChordChecks;
    friend struct TranspositionChecks; // D78
    friend struct MidiFunctionChecks;
    friend struct MultiPartChecks;
    friend struct InlineEditingChecks;
    friend struct LocatorChecks;
    friend struct ArticulationLaneChecks;
    friend struct ScoreLaneChecks;
    friend struct MusicXmlChecks;
    friend struct ScorePrintChecks;
    friend struct MixerChecks;
    friend struct TrackKindChecks;
    friend struct SidechainChecks;
    friend struct GlueUIChecks; // D79
    friend struct RenderUIChecks; // D80
    friend struct FreezeUIChecks; // D81
    friend struct DisableUIChecks; // D83
    friend struct BounceUIChecks; // D82
    friend struct MergeUIChecks; // D127
    friend struct StemChecks; // D146
    friend struct TrackIconChecks; // D149
    friend struct InstrumentOutputUIChecks; // D150
    friend struct LinkedTrackUIChecks; // D151
    friend struct ProjectTabChecks; // D111
    friend class ProjectTabs;
    // inlineNotes: the arrangement's inline parts (D49) edit the shared note selection.
    enum class CommandContext { parts, tracks, notes, inlineNotes, tempo, markers, chords, text, racks, orchestra };
    CommandContext commandContext() const;
    bool dispatchCommandKey(const juce::KeyPress&, CommandContext);
    void initialiseCommands();
    void showCommandPalette();
    void dismissCommandPalette();
    void showKeybindings();
    void updateCommandHints();
    // D39: the snap and feel menus follow the project grid, with the live Auto value.
    void syncGridControls();
    void changeGrid(const std::function<void(grid::Setting&)>&);
    bool keyPressed(const juce::KeyPress&, juce::Component*) override;
    void timerCallback() override;
    // D121: the arrangement's area shows the Sequencer, the Editor (piano roll, audio or ARA editor) or
    // the FX Racks; the lower panel holds only the Mixer, open or closed on its own.
    enum class CentreView { sequencer, editor, racks, orchestra };
    void setEditorOpen(bool, std::optional<CentreView> shown = std::nullopt); // shown: the view before a change already made to FX Racks
    void showView(CentreView);
    CentreView centreView() const;
    void setMixerOpen(bool);
    // D121: in the Editor the track column chooses what is open: every MIDI part of the selected tracks.
    // force: reopen even when the part selection already covers the selected tracks (MIDI | AUDIO).
    void followTrackSelection(bool force = false);
    void fitEditorPart(bool glide); // the Editor's time axis fits the active part
    // D121: hybrid tracks (MIDI and audio parts) choose what the Editor opens.
    std::vector<juce::ValueTree> editorTrackSelection() const;
    bool hybridTrack(const juce::ValueTree& track) const;
    bool hybridSelected() const;
    bool editorPrefersAudio() const;
    void showEditorParts(bool audio);
    void syncRollTimeline();
    std::optional<std::pair<double, double>> sequencerView; // scale and view before the Editor opened
    bool instantTimelineFit = false; // D121: the fit on entering the Editor lands under the transition
    bool fitActivePartOnEntry = false;
    bool inFollowPlayhead = false, inEditorTransition = false, followPausedByUserScroll = false;
    std::optional<std::pair<double, double>> editorFollowWaitRange; // Double-clicking a part in the Sequencer zooms to that part on entry
    std::vector<juce::ValueTree> editorTracks, editorParts; // the selections the Editor last followed
    int editorMinimum() const;
    // D87: the ARA part the editor panel shows (the selected ARA audio part while no MIDI part is active), the
    // three ARA commands, and the "Render ARA edits first?" question before Reverse, Normalise and Strip Silence.
    juce::ValueTree araEditorPart() const;
    bool araShown() const;
    juce::ValueTree audioEditorPart() const; // D73: the active plain audio part, when no MIDI part is selected
    std::vector<juce::ValueTree> audioEditorParts() const;
    bool audioEditorShown() const;
    void editWithAra(juce::String plugin);
    bool renderAraParts(const std::vector<juce::ValueTree>& parts);
    // D123: the selected audio track's ARA slot: the picker (an empty slot), the slot menu, Set (asks before followers
    // switch plugin), Render, Remove (Render all / Remove all / Cancel), the editor on the track's ARA parts, and
    // Follow track ARA on the selected parts (asks before own plugins' edits go).
    void showTrackAraPicker(juce::Component* clicked = nullptr);
    void showTrackAraMenu(juce::Component* clicked = nullptr);
    void setTrackAraPlugin(juce::String plugin);
    void renderTrackAra();
    void removeTrackAra();
    void openTrackAraEditor();
    void followTrackAra();
    // D123: the ARA editor opens in its own window; docked it takes the lower panel like the Mixer.
    void openAraEditor();
    void closeAraEditor();
    bool araEditorOpen = false, araDocked = false, araOpenedLower = false;
    void askAra(style::NoticeContent, std::function<void()> primary, std::function<void()> secondary = {});
    // D79: glue per track; MIDI with audio asks first; a render shows its status row and can be cancelled.
    void glueParts(const std::vector<juce::ValueTree>& parts);
    // D80: the Render dialog (File > Render…), Render Again and the render itself.
    void openRenderDialog();
    void renderAgain();
    void runRender(const renderExport::Settings&, std::optional<bool> keepBoth = std::nullopt);
    RenderDialog* renderDialogContent() const;
    // D81: freeze (a frozen track is frozen again) with the progress card, unfreeze, the header and mixer button's
    // toggle (the clicked track, or every selected track when it is one of them), and the polled notices: a frozen
    // track that went out of date asks once; a frozen file missing on open is reported once.
    void freezeTracks(const std::vector<juce::ValueTree>&);
    void unfreezeTracks(const std::vector<juce::ValueTree>&);
    void toggleFreeze(const juce::ValueTree& clicked = {});
    std::vector<juce::ValueTree> freezeTargets(const juce::ValueTree& clicked = {}) const;
    juce::String freezeGroupText(const juce::ValueTree& track) const;
    juce::ValueTree freezeOwner(const juce::ValueTree& track) const; // the instrument an output channel or a linked track freezes with
    void pollFreezes();
    // D83: disable or enable the targets (nullopt: toggle, as the header and mixer button do). The targets are the
    // freeze targets, or the selected folder when no track but its bus is selected.
    struct DisableTargets { std::vector<juce::ValueTree> tracks; std::vector<juce::String> folders; };
    DisableTargets disableTargets() const;
    bool canSetDisabled(bool disabled) const;
    void setTracksDisabled(std::optional<bool> disabled);
    // D82: what a bounce acts on (the selected parts; from a track's menu, or with no part selected, the selected
    // tracks whole), the dialog, the bounce again with the last choices, and the bounce behind the render card.
    ProjectSession::BounceSource bounceSource() const;
    bool bounceHasSource() const;
    void openBounceDialog();
    // D127: exactly two audio tracks selected; the dialog, then the merge behind the render card.
    bool canMergeSelection() const;
    void openMergeDialog();
    bool canResampleSelection() const;
    void openResampleDialog();
    void runResample(const std::vector<juce::ValueTree>& tracks, const ProjectSession::ResampleSettings& settings);
    void runMerge(const std::vector<juce::ValueTree>& tracks, bool swap);
    void bounceAgain();
    void refuseBounce(const ProjectSession::BouncePlan&);
    void runBounce(const ProjectSession::BounceSettings&, const ProjectSession::BounceSource&);
    BounceDialog* bounceDialogContent() const;
    void afterAraRender(const juce::String& verb, const juce::String& reason, const juce::String& outcome, std::function<void()> then);
    juce::PopupMenu mixerSectionsMenu() const;
    void updateTransport();
    void updatePositionReadouts();
    bool readoutRecording = false;
    // F03: keys a focused plugin window leaves unhandled reach the same command registry.
    bool handlePluginKey(const juce::KeyPress&);
    // The play-start modes as a registry projection; the caret is their only surface.
    juce::PopupMenu playModeMenu() const;
    void showPlayModeMenu();
    // D44: timeline rows and timecode, projected from the registry.
    juce::PopupMenu rulerRowsMenu() const;
    // D90: the selected notes (in the editor) or the selected part, in project beats.
    std::optional<locator::Range> selectionRange() const;
    juce::PopupMenu locatorMenu() const;
    void showRulerRowsMenu(juce::Point<int> screen);
    void showTransportFormatMenu(int field);
    void showTimecodeSettings();
    // D62: the mode menu at a chip, and the glide setting.
    // D109: `direct` applies to the chip's channel without selecting it (the second strip).
    void showAutomationModeMenu(const juce::ValueTree& track, juce::Component& chip, bool direct = false);
    // D66: the global record mode menu on the transport chip, and a track's own on any anchor.
    void showRecordModeMenu();
    void showCountInMenu();
    void followPlayhead(double beat);
    // D143: MainComponentPlayhead.cpp.
    void updatePlayheads(double frameSeconds);
    double followContinuously(double beat, double frameSeconds, ScrollFollow::Jump);
    void timelineViewMoved();
    PlayheadClock playheadClock;
    ScrollFollow scrollFollow;
    bool playheadRolling = false;
    double shownBeat = 0, shownFrame = 0, lastTimelineView = 0;
    void updateCountInButton();
    void showTrackRecordModeMenu(const juce::ValueTree& track, juce::Component& anchor);
    void showAutomationSettings();
    // D45: marker navigation and the marker list window.
    void locateMarker(std::optional<marker::Marker>, const juce::String& missing);
    void showGoToMarker();
    void showMarkerList();
    void showStatus(juce::String, bool error = false);
    bool showResult(const juce::Result&);
    void confirmDiscard(std::function<void()>);
    void closeDocument();
    void newTab(); // D111: a tab with the startup chooser, on Recent
    void dismissChooserPanel(); // the New… and Edit Template… panels
    // D111: runs `action` on the tab a new project goes to; without tabs, here after the discard question.
    void inNewTab(std::function<void(MainComponent&)> action);
    void openProject(const juce::File&);
    void importInto(const juce::File&, bool midi); // this tab, already cleared for it
    void addTabCommands(std::vector<Commands::Entry>&);
    void saveDocument(bool saveAs, std::function<void(bool)> completion = {});
    void openDocument();
    void documentOpened();
    void clearTrackSearches();
    // D88: the quarantine commands and the notice a project with quarantined plugins opens with.
    void focusPlugin(const juce::String& pluginIdentifier, bool anyTrack = false);
    juce::String quarantineTarget(bool quarantined) const;
    void quarantineFocusedPlugin();
    void retryQuarantinedPlugin();
    void releaseQuarantinedPlugin();
    void showQuarantineNotice();
    // D05: audio import (the command's file chooser, Browser and Finder drops), its completion report, the
    // missing-audio notice a project opens with, relinking, and the Browser's audio folders.
    void chooseAudioToImport();
    void importAudioFiles(const juce::Array<juce::File>&, const juce::ValueTree& track, double beat);
    // D119: MIDI files into the open project; asks first what else the files carry should come.
    void chooseMidiToImport();
    void importMidiFiles(const juce::Array<juce::File>&, const juce::ValueTree& track, double beat);
    void updateAudioImport();
    void showRefusedFiles(const ProjectSession::ImportReport&);
    // D135: the Performance readout follows the audio diagnostics; its call-out holds the details.
    void updateAudioDiagnostics();
    void refreshPerformanceReadout();
    void showAudioDiagnostics();
    void resetAudioDiagnostics();
    // D137: recording-latency corrections and their calibration.
    bool canCalibrateRecordingLatency() const;
    void refreshRecordingLatency();
    juce::Result editRecordingLatency(int buffer, std::optional<int> samples);
    void resetRecordingLatency();
    void showLatencyCalibration();
    void startLatencyCalibration(int output, int input, const juce::String& inputName, const juce::Array<int>& buffers);
    void showCalibrationProgress();
    void showCalibrationResults(const juce::String& inputName);
    void showMissingAudioNotice();
    void relinkMissingAudio();
    void addAudioFolder();
    void addQuarantineItems(juce::PopupMenu&, const juce::String& pluginIdentifier, int firstItemID);
    void newDocument();
    // D110: project templates. The New… panel and the Edit Template… panel are the startup chooser on Templates.
    void showTemplateChooser(StartupChooser::Purpose);
    std::vector<TemplateRow> templateRows() const;
    void refreshTemplateChooser();
    void createFromTemplate(const juce::File& package); // an invalid file is Empty; the discard question is already answered
    void newFromDefaultTemplate();
    void editTemplate();
    void editTemplateFile(const juce::File& package);
    void saveAsTemplate();
    void writeTemplate(const juce::String& category, const juce::String& name, bool includeParts);
    void handleTemplateAction(TemplateAction, const TemplateRow&);
    void setDefaultTemplate(const juce::File& package);
    juce::PopupMenu newFromTemplateMenu();
    // D110: the track presets by category, as items that create the track below the selection (D94).
    juce::PopupMenu trackPresetMenu(std::function<void(const juce::ValueTree& preset, const juce::String& name)> chosen = {}); // by default it adds the track below the selection
    // D98: the chooser, opening a document through the D97 loading screen, and the recent list's menu.
    void showStartupChooser(const juce::File& crashed);
    // templateOrigin: `file` is the work copy of that template, opened untitled (D110).
    void openWithLoadingScreen(const juce::File&, bool fromChooser, const juce::File& recoveredFrom = {}, const juce::File& templateOrigin = {});
    bool showRecoveryChooser(const juce::File& crashed);
    void continueStartup(const juce::File& crashed);
    void openRecoveryCopy();
    void discardRecoveryCopy();
    juce::File recoveryInterrupted;
    ProjectTabHost* tabs = nullptr;
    juce::File openingFile;       // the document behind the loading screen
    juce::String importedFrom;    // D85/D111: names an untitled imported project's tab
    std::uint64_t importedDocument = 0;
    std::function<void(bool)> loadFinished; // set while reopening the remembered tabs
    void openRecent(const juce::File&);
    void removeRecent(const juce::File&);
    void clearRecentSessions();
    juce::PopupMenu recentMenu();
    void midiDocument(bool exporting);
    void openMusicXmlExport();
    void openScoreLayout();
    void chooseMusicXmlFile(std::vector<ProjectSession::ScoreExportChoice>, bool loopRange);
    void dawProjectDocument(bool exporting); // D85
    void showAudioSettings();
    // D96: the one Settings window, on a category; the legacy settings commands open their page.
    enum SettingsCategory { settingsAudio, settingsMidi, settingsPlugins, settingsEditing, settingsAutomation, settingsKeys, settingsStartup, settingsAppearance, settingsGeneral, settingsRender, settingsAssistant, settingsArticulationLibraries, settingsTranscription };
    void showSettings(int category = -1);
    void rescanAllPlugins();
    void applyAppearanceTheme(style::Theme);
    // D145: a value the main window's display cannot hold is unavailable.
    bool interfaceScaleFits(int percent) const;
    void applyInterfaceScale(int percent);
    std::unique_ptr<AudioSettingsPanel> makeAudioSettingsPanel();
    AudioSettingsPanel* audioSettingsPanel() const;
    // D127: the open Settings page of articulation libraries, else null.
    ArticulationLibrariesPage* articulationLibrariesPage() const;
    std::unique_ptr<juce::Component> makeArticulationLibrariesPage();
    // D131: Transcribe to MIDI (MainComponentTranscription.cpp).
    void createTranscription();
    bool canTranscribe() const;
    void showTranscribe();
    bool canAdjustTranscription() const; // D139
    void showAdjustTranscription();
    std::unique_ptr<juce::Component> makeTranscriptionSettings();
    TranscriptionSettingsPage* transcriptionSettingsPage() const;
    static juce::File oldTranscriptionModels(); // D131's downloads
    void refreshTranscriptionSettings();
    // D146: Separate Stems (MainComponentStems.cpp). One audio job, transcription or separation, at a time.
    void createStemSeparation();
    bool canSeparateStems() const;
    void showSeparateStems();
    bool audioJobRunning() const;
    void cancelAudioJob();
    // D132: Classify Articulations and Write Dynamics (MainComponentClassify.cpp).
    bool canClassify() const;
    void showClassify();
    void confirmClassify(const std::vector<juce::ValueTree>& parts, std::optional<articulationmap::Map> library);
    void runClassify(const std::vector<juce::ValueTree>& parts, const std::optional<articulationmap::Map>& library);
    bool canWriteDynamics() const;
    void showWriteDynamics();
    // D134: Measure Levels on the selected Articulation Split (MainComponentMeasure.cpp).
    bool canMeasureLevels() const;
    void showMeasureLevels();
    void offerSavingMeasure(const juce::String& rack, const juce::String& node, const ProjectSession::LevelMeasurement&);
    // Settings glyph menu: one place for system-level surfaces, one owner for their commands.
    juce::PopupMenu settingsMenu(bool header = true) const;
    // F05, D138: the entries of the macOS "Clef" app menu.
    juce::PopupMenu appMenu();
    // D93: the Add Multiple Tracks dialog.
    void showAddTracksDialog();
    void writeChordsIntoOpenPart(std::vector<chord::Event>);
    void stampChord();
    void resetTransposition();
    void toggleFollowTransposition();
    // D06.3: the chords heard in the selected notes (else the selected parts) onto the chord track.
    void chordTrackFromSelection();
    void splitChordIntoTracks();
    std::vector<juce::ValueTree> splitSourceNotes() const; // D68: selected notes, else the notes of the selected parts
    void quantisePitchToScale();
    // D102: the MIDI functions drawer. The request reads the drawer and the scope (selected notes in
    // the open editor, else every note of the selected parts); a preview ends on any other edit.
    ProjectSession::MidiFunctionRequest functionRequest(ProjectSession::MidiFunction) const;
    juce::String functionScopeText(bool& any) const;
    void previewFunction(ProjectSession::MidiFunction);
    void applyFunction(ProjectSession::MidiFunction);
    void transposeStep(int semitones, int octaves, bool inScale);
    void cancelFunctionPreview();
    void syncFunctionsDrawer();
    static int functionCommand(ProjectSession::MidiFunction);
    static bool keepsFunctionPreview(int commandID);
    void toggleStepInput();
    void stopStepInput(const juce::String& reason = {});
    void updateStepInput();      // the UI timer: drains the keyboard, turns off on play, record or a part change
    void syncStepControls();
    void showStepVelocityMenu();
    void setStepSettings(const StepInput::Settings&);
    void stepAction(const std::function<juce::Result()>&);
    juce::String stepStatus() const;
    void showNoteContextMenu(juce::Point<int> screen);
    // D06.3: the piano roll's Fold, SCALE and CHORD TONES controls follow the session's view state.
    void syncHarmonyControls();
    void updateToolStates();
    void selectAllAudioChannels(bool inputs);
    void refreshAudioSettingsHints();
    // F04: a menu opens under the clicked control; from a shortcut, under the selected track's own
    // control of that kind when it is on screen, otherwise at the pointer.
    juce::PopupMenu::Options menuOptions(juce::Component* clicked, std::initializer_list<juce::String> kinds);
    void showInstrumentMenu(juce::Component* clicked = nullptr);
    // D150: the output channels of the selected track's instrument (the selected track, or the owner of a selected channel).
    juce::ValueTree instrumentWithOutputs() const;
    std::vector<juce::ValueTree> selectedOutputChannels() const;
    void showInstrumentOutputs(juce::Component* clicked = nullptr);
    // D151: links the selected MIDI track to another track's instrument, or changes its channel; and the dialog that
    // creates linked tracks from the instrument's side.
    void showLinkInstrument(juce::Component* clicked = nullptr, bool atChannel = false);
    void showAddLinkedTracks();
    void toggleOutputChannels();
    // UI10.7: the plugin picker, opened beside the slot that asked.
    void showInstrumentPicker(juce::Component* clicked = nullptr);
    void showEffectPicker(int at = -1, juce::Component* clicked = nullptr, const juce::ValueTree& channel = {});
    // D59.3a: a new instrument rack in the Plugin slot, or the slot's instrument wrapped in one.
    void putInstrumentRack(bool wrap);
    // D94: the Browser in the right dock (exclusive with the Playlist and Monitor FX), shown on a segment;
    // shown already on that segment, it closes.
    void showBrowser(Browser::Segment);
    void toggleVisibilityPanel();
    void showInAudioBrowser(const juce::File&);
    // D94: inserting from the Browser. A track preset or instrument goes below the selected track (in its
    // folder), an effect into a new rack on it; an instrument dropped on a track asks before replacing.
    juce::ValueTree insertTrackPreset(const juce::ValueTree& preset, int beforeTrackIndex, const juce::String& folder);
    void insertPlugin(const juce::PluginDescription&);
    void dropInstrument(const juce::ValueTree& track, const juce::PluginDescription&);
    // D94: a rack template or preset dropped on a channel (its chain) or on empty space (a new track with it).
    void dropRackPreset(const juce::ValueTree& preset, const juce::String& name, const juce::ValueTree& track, int beforeTrackIndex, const juce::String& folder);
    void saveTrackPreset();
    bool canSaveTrackPreset() const;
    std::pair<int, juce::String> belowSelection() const;
    void showTrackRouting(bool input, juce::Component* clicked = nullptr);
    void showBusOutputMenu(juce::Component* clicked = nullptr, const juce::ValueTree& channel = {});
    void showTrackCreationMenu(juce::Point<int> screen);
    // D28: controller lanes of the selected part.
    void showControllerLaneMenu();
    void showControllerLaneContextMenu();
    void toggleControllerLaneCollapsed();
    void editControllerCurvature();
    void showSendsMenu(juce::Component* clicked = nullptr, const juce::ValueTree& channel = {});
    // One action: create an FX return, load the chosen effect on it and send into it.
    void showNewFxSendMenu(juce::Component* clicked = nullptr, const juce::ValueTree& channel = {});
    bool createSendWithEffect(const juce::PluginDescription&, const juce::ValueTree& channel = {});
    void showAudioInputMenu(bool groups = false, juce::Component* clicked = nullptr);
    void toggleAudioMonitoring();
    void showPluginSettings();
    // slot < 0 opens the insert menu for the whole chain; otherwise that slot's own actions.
    void showEffectMenu(int slot = -1, juce::Component* clicked = nullptr, const juce::ValueTree& channel = {});
    void toggleEffectBypass(int slot, const juce::ValueTree& channel = {});
    // Left click on an insert slot: slot >= 0 opens that effect, -1 the instrument.
    void openEffectEditor(int slot, const juce::ValueTree& channel = {});
    void toggleInstrumentBypass();
    void moveEffect(int slot, int delta, const juce::ValueTree& channel = {});
    void newRackOn(const juce::ValueTree& channel);
    // D109: the channel menus act on: the one the second strip names, else the selected one.
    juce::ValueTree channelOr(const juce::ValueTree& channel) const
    { return channel.isValid() ? channel : session.selectedTrackIdentity(); }
    // D109: what the second strip shows beside the selected channel (an aux bus, -1 the output, -2 nothing).
    int secondDestination();
    juce::ValueTree secondChannel();
    juce::ValueTree sendChannel(const juce::ValueTree& source, int bus) const;
    std::vector<int> sendDestinationCycle() const;
    void showSecondDestination(int bus);
    void showNextDestination();
    void wireSecondStrip();
    void layoutStrips(int x, int y, int height);
    void setInspectorVisible(bool);
    void undo();
    void redo();

    // Menu bar (F05: the macOS system bar, the drawn bar elsewhere): a short projection of the
    // shared command registry, so every entry, its enablement and its shortcut come from it alone.
    struct AppMenuModel final : juce::MenuBarModel
    {
        explicit AppMenuModel(MainComponent& o) : owner(o) {}
        juce::StringArray getMenuBarNames() override { return { "File", "Edit", "Tracks", "View", "Window" }; }
        juce::PopupMenu getMenuForIndex(int, const juce::String&) override;
        // Items carry the command manager, which invokes them; running here too would run twice.
        void menuItemSelected(int, int) override {}
        MainComponent& owner;
    };
    // Lets the command manager invoke every registry item and the macOS bar show its live key.
    void bindToRegistry(juce::PopupMenu&);
    void installMacMenu();
    void zoomWindow();
    void showAboutDialog(bool licenses); // D125
    void checkForUpdates(); // D138
    // D148: Import from Clef Session: the file chooser, the dialog, the import (MainComponentImport.cpp).
    void chooseImportSession();
    void showImportSession(const juce::File&);
    void importSession(const juce::File&, const ImportChoice&);
    releaseUpdate::ReleaseUpdateService& releaseUpdateService() { return *updateService; }
    juce::Rectangle<int> unzoomedBounds;

    struct EditorDivider : juce::Component
    {
        std::function<void(int)> onDrag;
        void mouseDown(const juce::MouseEvent& e) override { startY = e.getScreenY(); if (onDrag) onDrag(0); }
        void mouseDrag(const juce::MouseEvent& e) override { if (onDrag) onDrag(e.getScreenY() - startY); }
        void paint(juce::Graphics& g) override
        {
            g.setColour(palette::accent);
            g.fillRoundedRectangle(getWidth() * 0.5f - 24, 4, 48, 3, 1.5f);
        }
        int startY = 0;
    };
    EditorDivider editorDivider;
    // UI10: the lower-panel switch is flat text in the status row, divided by short divider ticks.
    style::TextToggle editorButton { "EDITOR", palette::secondary, style::metrics::body, style::Icon::editor };
    style::TextToggle sequencerButton { "SEQUENCER", palette::secondary, style::metrics::body, style::Icon::sequencer };
    style::ToolButton closeEditorButton { style::Icon::close, "Close mixer" }; // D121: the lower panel holds only the Mixer
    // D91: the editor's fits, lit while pressing again would return to the previous view.
    style::ToolButton rollFitWidthButton { style::Icon::fitWidth, "Fit piano roll width" },
        rollFitHeightButton { style::Icon::fitHeight, "Fit piano roll height" };
    bool editorOpen = false;
    int editorHeight = 480, dragStartHeight = 480;
    // D59.4 review 3: the FX Racks tab's own height; 0 is the tallest the window allows.
    int racksHeight = 0;
    int lowerPanelHeight() const;
    int lowerMaximum() const;
    composer::style::LookAndFeel look;
    // The kit look becomes the default before any child is built: controls that copy colours when
    // they are made (a slider's value box) would otherwise keep JUCE's V4 defaults.
    struct DefaultLook
    {
        explicit DefaultLook(composer::style::LookAndFeel& l)
        { composer::applyComposerLookAndFeel(l); juce::LookAndFeel::setDefaultLookAndFeel(&l); }
    } defaultLook { look };
    style::TooltipWindow tooltips { this, 650 };
    Commands commands;
    std::unique_ptr<CommandPalette> commandPalette;
    std::optional<CommandContext> commandContextOverride;
    CommandContext paletteContext = CommandContext::parts;
    juce::Component::SafePointer<juce::Component> palettePreviousFocus;
    style::ToolButton commandsButton { style::Icon::search, "Commands" };
    juce::MenuBarComponent menuBar;
    std::unique_ptr<AppMenuModel> menuModel;
    juce::Rectangle<int> transportBounds;
    // Editing band between the chrome and the lower panel; keeps dividers off the roll.
    int contentTop = 0, panelTop = 0;
    ProjectSession session;
    PianoRoll roll;
    // D102: the drawer left of the keybed and the press watcher that ends its preview on any other click.
    MidiFunctionsDrawer functionsDrawer;
    struct PressWatcher final : juce::MouseListener
    {
        std::function<void(const juce::MouseEvent&)> onDown;
        void mouseDown(const juce::MouseEvent& e) override { if (onDown) onDown(e); }
    } pressWatcher;
    // D103: step input and its tool-row controls (the chip; while on, length, feel and velocity).
    StepInput stepInput { session };
    juce::TextButton stepButton { "STEP" }, stepVelocityButton;
    juce::ComboBox stepLengthBox;
    style::GlyphToggle stepTriplet { style::Icon::triplet, "Triplet" }, stepDotted { style::Icon::dotted, "Dotted" };
    Arrangement arrangement;
    // D25: the selected channel's strip lives left of the sequencer in its own scrolling column.
    juce::Viewport inspectorViewport;
    ChannelStrip strip, secondStrip;
    int secondSend = -1;
    juce::ValueTree secondOwner;
    Mixer mixer { session };
    style::TextToggle mixerButton { "MIXER", palette::secondary, style::metrics::body, style::Icon::mixer };
    juce::TextButton mixerSectionsButton { "Sections" };
    RackEditor rackEditor { session };
    AraEditorPanel araPanel { session };
    AudioEditorPanel audioPanel { session }; // D73: the editor of plain audio parts
    int araHeight = 0; // the panel's height while it shows an ARA editor; 0 = the editor's
    bool araRendering = false;
    std::unique_ptr<style::NoticeBox> araQuestion;
    std::unique_ptr<juce::Component> araRenderView; // shown while Render ARA to Audio runs
    std::unique_ptr<style::NoticeBox> glueQuestion; // D79: MIDI with audio becomes audio
    // D80: the Render window, the overwrite question and the card shown while a render runs and after it.
    std::unique_ptr<juce::DocumentWindow> renderWindow;
    std::unique_ptr<juce::DocumentWindow> bounceWindow; // D82
    std::unique_ptr<juce::DocumentWindow> mergeWindow, resampleWindow; // D127
    std::unique_ptr<style::NoticeBox> renderQuestion;
    std::unique_ptr<style::NoticeBox> freezeNotice; // D81: the out-of-date question or the missing-file notice
    std::unique_ptr<RenderStatusView> renderStatus;
    bool rendering = false;
    bool glueRendering = false;
    void runGlue(const std::vector<juce::ValueTree>& parts);
    // The plugin's native view takes the keyboard: the transport keys are picked up before it (macOS).
    bool handleAraEditorKey(const juce::KeyPress&);
    AraKeyMonitor araKeys { *this, [this](const juce::KeyPress& key) { return handleAraEditorKey(key); } };
    // D154: the Orchestra covers the arrangement's whole area, its track column too, or lives in its own window.
    Orchestra orchestra { session };
    class LinkedPartNotice;
    std::unique_ptr<OrchestraView> orchestraView;
    std::unique_ptr<juce::Component> linkedNotice; // a LinkedPartNotice
    std::unique_ptr<juce::DocumentWindow> orchestraWindow;
    bool orchestraShown = false; // view state, not saved
    void createOrchestra();
    void attachOrchestra();
    void showOrchestra(bool ofSelectedPart);
    void syncOrchestra();
    // An audio source: Dettato hears it once, then its controls decode the kept analysis again while they move. The
    // decode runs on the store's worker; one at a time, always followed by the newest settings.
    struct Hearing { juce::ValueTree item; transcription::Settings wanted; bool waiting = false, changed = false, released = false; };
    std::optional<Hearing> hearing; // a change of the controls that is not in the project yet
    bool canOrchestrate() const;
    void orchestrateAudio(const juce::ValueTree& part);
    void hearForOrchestra(const juce::ValueTree& part, const transcription::Settings&);
    bool analysisKept();
    bool canTranscribeOrchestraAgain();
    void transcribeOrchestraAgain();
    void adjustHearing(const transcription::Settings&, bool released);
    void requestHearing();
    void showHeard(const transcription::Settings&, const Orchestra::Hearing&);
    bool dropHearing();   // false: there was none
    void settleHearing(); // keeps what the view shows
    void showHearingAdvanced();
    void layoutLinkedNotice();
    style::TextToggle orchestraButton { "ORCHESTRA", palette::secondary, style::metrics::body, style::Icon::orchestra };
    style::TextToggle racksButton { "FX RACKS", palette::secondary, style::metrics::body, style::Icon::racks };
    // D121: MIDI | AUDIO at the right of the track band, for hybrid tracks in the Editor.
    style::TextToggle hybridMidiButton { "MIDI", palette::secondary, style::metrics::body };
    style::TextToggle hybridAudioButton { "AUDIO", palette::secondary, style::metrics::body };
    // D53: the playlist docked right of the arrangement; view state, not saved.
    PlaylistPanel playlistPanel { session };
    bool playlistVisible = false;
    // D60: Monitor FX in the same right dock; view state, not saved.
    MonitorFxPanel monitorFxPanel { session };
    bool monitorFxVisible = false;
    // D94: the Browser, the dock's third occupant; view state, not saved (its width and segment are per user).
    Browser browser { session };
    bool browserVisible = false;
    // The status row's right end: flat text, accent while the Browser shows (UI10, as the panel switch).
    style::TextToggle browserButton { "BROWSER", palette::secondary, style::metrics::body, style::Icon::folder };
    // D153: Cubase-style Visibility drawer docked right beside Assistant and Browser.
    VisibilityPanel visibilityPanel { session };
    bool visibilityVisible = false;
    style::TextToggle visibilityButton { "VISIBILITY", palette::secondary, style::metrics::body, style::Icon::visibility };
    PresetSaver trackSaver;
    style::ScopedDialog instrumentQuestion, linkedDialog;
    style::ScopedDialog templateDialog; // D110: Save as Template, rename, new category and their questions
    void updateMonitorFx();
    bool inspectorVisible = true;
    juce::Label subtitle, status, snapLabel, lengthLabel;
    // D06.3: the piano roll's harmony controls: the Selection readout, the Fold menu and two chips.
    juce::Label rollHarmonyCaption, rollHarmony;
    juce::TextButton rollScaleButton { "SCALE" };
    // The divider between the editor's tools and the two harmony chips (painted).
    // Transport and tool glyphs come from the kit; no text labels and no toolbar tiles.
    style::ToolButton rewindButton { style::Icon::rewind, "Back to start" },
        playButton { style::Icon::play, "Play" },
        // F03: the caret beside Play opens the play-start modes; it is a registry projection.
        playModeButton { style::Icon::chevronDown, "Play start mode" },
        stopButton { style::Icon::stop, "Stop" },
        recordButton { style::Icon::record, "Record" },
        // D65: lit (accent) while a phrase played without Record can be captured.
        captureButton { style::Icon::capture, "Capture MIDI" }, punchButton { style::Icon::punch, "Punch" },
        loopButton { style::Icon::loop, "Loop" },
        metronomeButton { style::Icon::metronome, "Metronome" },
        rollSelectButton { style::Icon::select, "Select tool" }, rollDrawButton { style::Icon::draw, "Draw tool" },
        inspectorButton { style::Icon::panelLeft, "Channel strip" },
        infoButton { style::Icon::info, "Status info" },
        rollPaintButton { style::Icon::paint, "Paint tool" }, rollEraseButton { style::Icon::erase, "Erase tool" },
        rollCutButton { style::Icon::scissors, "Scissors tool" }, rollGlueButton { style::Icon::glue, "Glue tool" },
        rollShapeButton { style::Icon::shape, "Shape tool" };
    ShapeMenuButton rollShapeMenu;
    // D66: the global record mode, "REC Merge ▾", after Capture MIDI. The word takes the D62 chip colours
    // (Merge secondary, New take accent, Replace danger); no fill of its own, no lamp.
    struct RecordModeChip final : juce::Button
    {
        RecordModeChip() : juce::Button("Record mode") {}
        void paintButton(juce::Graphics&, bool over, bool down) override;
        takes::Mode mode = takes::Mode::merge;
    } recordModeButton;
    static constexpr int recordModeWidth = 96; // 11-px words: "REC New take ▾" fits
    // Count-in chip after the metronome: lit with the bars while on; a click opens its menu.
    juce::TextButton countInButton;
    static constexpr int countInWidth = 48;
    juce::Label tempoLabel;
    // D44: the primary readout's format chip, and the secondary readout; each click opens its format menu.
    juce::TextButton positionFormatButton, secondaryPosition;
    style::FormatDisplay formatDisplay;
    style::PerformanceReadout performanceReadout; // D135
    juce::Component::SafePointer<juce::CallOutBox> diagnosticsCallout;
    std::unique_ptr<recordingLatency::Calibration> calibration; // D137
    std::shared_ptr<CalibrationRows> calibrationRows;
    style::ScopedDialog calibrationDialog;
    juce::String recordingLatencyShown;
    int diagnosticsTicks = 0;
    double openedAtMs = juce::Time::getMillisecondCounterHiRes(); // D135: the window, then each project it opens
    // D40: flashes with the accent on every tap from any source; right-click holds the MIDI trigger.
    struct TapButton : juce::TextButton
    {
        using juce::TextButton::TextButton;
        std::function<void()> onMenu;
        void mouseDown(const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu()) { if (onMenu) onMenu(); return; }
            juce::TextButton::mouseDown(e);
        }
    } tapButton { "TAP" };
    // D61: global automation read, a text button with TAP's proportions; peacock while on.
    juce::TextButton automationReadButton { "READ" };
    // D41: the Conductor glyph, lit in the accent while taps follow the tempo during playback.
    style::ToolButton conductorButton { style::Icon::conductor, "Conductor" };
    // D60: opens the Monitor FX panel; lit while Monitor is on.
    juce::TextButton monitorFxButton { "MONITOR FX" };
    // D60: Monitor on/off beside MONITOR, the track inserts' power glyph (lit = on).
    style::PowerButton monitorBypassButton { "Monitor on/off" };
    int tapFlashTicks = 0;
    int captureTicks = 0;
    void updateCaptureButton();
    void showTapMenu();
    juce::TextEditor positionField, tempoField;
    bool wasRecording = false;
    juce::ComboBox snapBox, feelBox, lengthBox;
    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<TranscriptionStrip> transcriptionStrip; // D131
    std::unique_ptr<StemStrip> stemStrip; // D146
    juce::File analysisCache; // D139: this session's transcription analyses
    std::unique_ptr<transcription::Store> transcriptions; // D139: what Adjust works from
    style::ScopedDialog transcriptionDialog, stemDialog, classifyDialog, measureDialog;
    std::unique_ptr<style::NoticeBox> measureNotice; // D134: the measured offsets before they are applied
    articulationmap::LibraryStore articulationLibraryStore; // D127: ~/Library/Application Support/Clef/ArticulationMaps
    style::ScopedDialog messageBox;
    std::unique_ptr<juce::DialogWindow> settingsWindow, markerListWindow, addTracksWindow;
    std::unique_ptr<ScoreLayoutWindow> scoreLayoutWindow; // D120
    int scoreLayoutDocument = 0;
    int lastSettingsCategory = settingsAudio;
    style::Theme appliedTheme = style::currentTheme();
    std::unique_ptr<juce::Component> loadingView; // D97
    // D97 revision: the async open in flight behind the loading screen; released first on destruction.
    std::shared_ptr<tracktion::EditLoader::Handle> loadHandle;
    std::unique_ptr<StartupChooser> chooserView; // D98
    juce::String lastLoadStatus;
    // D88: the plugin the quarantine commands act on: the slot whose menu was opened last on this track,
    // the rack node whose menu was opened, or the Settings list's selection (no track).
    struct PluginFocus { juce::String plugin; juce::ValueTree track; bool anyTrack = false; };
    PluginFocus pluginFocus;
    std::unique_ptr<QuarantineNotice> quarantineNotice;
    std::unique_ptr<style::NoticeBox> missingAudioNotice;
    std::unique_ptr<style::NoticeBox> recordingStoppedNotice; // D106
    std::function<void()> afterRecordingNotice;
    bool showRecordingStopped();
    std::unique_ptr<style::NoticeBox> takesNotice; // D76
    void showTakesNotice(const juce::String& message, bool offerFlatten);
    juce::Component::SafePointer<juce::CallOutBox> refusedCallout;
    juce::Component::SafePointer<QuarantineList> quarantineList;
    std::function<void()> triggerRescanAllPlugins;
    // D125: always-visible footer project overview minimap and toggleable status info box.
    ProjectOverview projectOverview;
    struct StatusInfoBox final : juce::Component
    {
        StatusInfoBox()
        {
            setTitle("Status info");
            closeButton.setTitle("Close status info");
            closeButton.onClick = [this] { if (onClose) onClose(); };
            addAndMakeVisible(closeButton);
            message.setFont(style::font(style::metrics::small));
            message.setJustificationType(juce::Justification::topLeft);
            message.setMinimumHorizontalScale(1.0f);
            message.setColour(juce::Label::textColourId, palette::secondary);
            message.setText("No status messages yet.", juce::dontSendNotification);
            addAndMakeVisible(message);
        }
        void setMessage(const juce::String& text, bool error)
        {
            message.setColour(juce::Label::textColourId, error ? palette::danger : palette::text);
            message.setText(text.isNotEmpty() ? text : juce::String("No status messages yet."), juce::dontSendNotification);
            repaint();
        }
        void paint(juce::Graphics& g) override
        {
            const auto area = getLocalBounds();
            g.setColour(palette::surface);
            g.fillRoundedRectangle(area.toFloat(), style::metrics::panelRadius);
            g.setColour(palette::secondary);
            g.setFont(style::font(style::metrics::small).boldened());
            g.drawText("STATUS", 10, 6, area.getWidth() - 36, 16, juce::Justification::centredLeft, false);
        }
        void resized() override
        {
            auto area = getLocalBounds().reduced(6, 4);
            auto top = area.removeFromTop(18);
            closeButton.setBounds(top.removeFromRight(18));
            area.removeFromTop(2);
            message.setBounds(area);
        }
        std::function<void()> onClose;
        style::ToolButton closeButton { style::Icon::close, "Close" };
        juce::Label message;
    } statusInfoBox;
    bool statusInfoVisible = false;
    void setStatusInfoVisible(bool visible);
    int statusTicks = 0;
    bool awaitingDecision = false;
    // D89 (MainComponentAssistant.cpp). The tool layer outlives the chat and the MCP server that call it.
    ToolLayer toolLayer { session, &commands };
    std::shared_ptr<McpServer> mcp;
    assistant::Assistant chat { toolLayer };
    AssistantPanel assistantPanel { chat };
    style::TextToggle assistantButton { "ASSISTANT", palette::secondary, style::metrics::body, style::Icon::assistant };
    juce::Label mcpIndicator;
    std::shared_ptr<releaseUpdate::ReleaseUpdateService> updateService; // D138
    int updateListenerId = 0;
    ReleaseUpdateBadge updateBadge;
    void initialiseReleaseUpdates();
    void shutdownReleaseUpdates();
    void syncReleaseUpdateBadge();
    std::deque<std::pair<ToolLayer::Question, ToolLayer::Answer>> questions;
    std::unique_ptr<AssistantQuestion> assistantQuestion;
    juce::String assistantQuestionSource;
    bool assistantVisible = false, hasApiKey = false;
    unsigned conversationDocument = 0;
    void initialiseAssistant(const juce::File& settingsDirectory);
    void shutdownAssistant();
    void bindMcp();
    void addAssistantCommands(std::vector<Commands::Entry>&);
    bool aiSetting(const char* key) const;
    void storeAiSetting(const char* key, const juce::var&);
    assistant::ProviderSettings providerSettings() const;
    void configureAssistant();
    void refreshAssistant();
    void pollAssistant();
    void readKeyState();
    void apiKeyChanged();
    void askApiKey();
    void showNextQuestion();
    // Refuses the pending questions of one source: a stopped turn, or MCP clients that are cut off.
    void withdrawQuestions(const juce::String& sourcePrefix);
    void showModelMenu(juce::Component&);
    std::unique_ptr<juce::Component> makeAssistantSettings();
    void reloadAssistantSettings();
    static juce::String mcpClientConfiguration();
    // UI13: the channel strip, the right dock and the lower panel open and close over `slow`;
    // resized() lays out their shown sizes. A window resize never animates.
    style::motion::Tween leftDrawerShown { *this, [this] { resized(); }, 1.0f };
    style::motion::Tween dockShown { *this, [this] { resized(); } };
    style::motion::Tween lowerShown { *this, [this] { resized(); } };
    juce::Component* lastDock = nullptr;
    int lastDockWidth = 0;
    juce::Point<int> laidOutSize;
    std::unique_ptr<juce::Thread> startupPluginScanner;
    // Last, so it stops before anything it reads is destroyed.
    juce::VBlankAttachment readoutFrames { this, [this](double seconds) { updatePlayheads(seconds); updatePositionReadouts(); } };
};
}
