#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include <array>
#include <functional>
#include <vector>

namespace composer
{
namespace command
{
// Stable IDs: stored in the user's keybindings.xml, never renumber existing entries.
enum ID
{
    palette = 0x2000, keybindings, newDocument, openDocument, save, saveAs, undo, redo,
    playStop, stop, start, record, monitor, audioSettings, instruments, discoverPlugins,
    instrumentEditor, removeInstrument, importMidi, exportMidi, addTrack, renameTrack,
    addPart, movePart, // Retired: reserve its persisted ID; never register or reuse it.
    copy, openPart, duplicate, deleteSelection, paste, selectAll,
    toggleEditor, closeEditor, arrangementSelect, arrangementDraw, noteSelect, noteDraw,
    zoomIn, zoomOut,
    focusInspector, // Retired: reserve its persisted ID; never register or reuse it.
    addNote,
    trackMicro, trackMini, trackNormal, trackBig, trackJumbo, trackHeightIncrease, trackHeightDecrease,
    trackArm, trackInput, trackOutput,
    trackColumnWider, trackColumnNarrower, trackColumnReset,
    trackMidiOutput, // Retired: reserve its persisted ID; never register or reuse it.
    trackMute, trackSolo, chooseTrackColour, resetTrackColour,
    renamePart,
    trackAudioInput, trackAudioMonitor, audioInputGroups,
    selectAllAudioInputs, selectAllAudioOutputs,
    addFxTrack, addBusTrack, trackBusOutput, trackSends, trackEffect,
    newFolder, moveFolderMembership, toggleFolder, folderToBus, folderToVisual, unfoldFolder, deleteFolder,
    trackInspector,
    // Appended, never renumbered: these IDs are stored in the user's keybindings.xml.
    arrangementPaint, arrangementErase, notePaint, noteErase, loopTransport, masterMono,
    metronome,
    chaseMidiState,
    addControllerLane, removeControllerLane, collapseControllerLane, simplifyControllerLane,
    renameControllerLane,
    playModeResume, playModePrevious,
    insertTimeSignature,
    lowLatencyToggle, lowLatencyManual, lowLatencyAutomatic, lowLatencyBuffer, trackTimeOffset,
    gridAuto, gridFiner, gridCoarser, gridTriplet, gridDotted, gridFree,
    tapTempo, tapTempoLearn, tapTempoClear,
    conductor,
    insertTempoPoint, editTempoPoint, tempoPointRamp, collapseTempoTrack,
    toggleRulerBars, toggleRulerTimecode, toggleRulerTime, toggleRulerSamples, timecodeSettings,
    addMarkerAtPlayhead, previousMarker, nextMarker, goToMarker,
    goToMarker1, goToMarker2, goToMarker3, goToMarker4, goToMarker5, goToMarker6, goToMarker7, goToMarker8, goToMarker9,
    addMarkerTrack, showMarkerList, renameMarker, toggleMarkerLock, setLoopToMarkerRange,
    chooseMarkerTrackColour, resetMarkerTrackColour, chooseMarkerColour, resetMarkerColour,
    moveMarkerTrackUp, moveMarkerTrackDown,
    setLoopFromSelection, setLoopStartAtPlayhead, setLoopEndAtPlayhead, clearLoop,
    togglePunch, setPunchFromSelection, setPunchInAtPlayhead, setPunchOutAtPlayhead, clearPunch,
    setProjectStartAtPlayhead, setProjectEndAtPlayhead, projectEndFollowsContent,
    selectAllPartsOfTrack, nextActivePart, previousActivePart, cyclePartVisibility, showAllParts, showOnlyActivePart,
    togglePartColumn,
    legato,
    arrangementZoomIn, arrangementZoomOut, fitArrangementWidth, fitArrangementHeight, fitRollWidth, fitRollHeight,
    arrangementZoomInVertically, arrangementZoomOutVertically, rollZoomInVertically, rollZoomOutVertically,
    inlineEditing, inlineVelocityLane, editVelocity,
    pinToTop,
    hideSelectedTracks, showAllTracks, trackVisibility, showVisibilityPanel, saveViewPreset,
    recallViewPreset1, recallViewPreset2, recallViewPreset3, recallViewPreset4, recallViewPreset5,
    recallViewPreset6, recallViewPreset7, recallViewPreset8, recallViewPreset9, recallViewPreset10,
    showArrangementTrack, addArrangementBlock, toggleArrangementWeld, renameArrangementBlock, duplicateArrangementBlock,
    deleteArrangementBlock, insertArrangementBlock, appendBlockToPlaylist, clearPlaylist, togglePlaylistPlayback, flattenPlaylist,
    togglePlaylistPanel,
    showPianoRoll, showMixer,
    mixerSectionInput, mixerSectionTrim, mixerSectionInserts, mixerSectionSends,
    // Pan and width sections were retired (always shown); their IDs stay so later IDs keep their numbers.
    mixerSectionRecord, mixerSectionPanRetired, mixerSectionWidthRetired, mixerSectionOutput,
    pluginSidechainSources, pluginSidechainToggle,
    toggleMonitorFxPanel, bypassMonitorFx,
    arrangementCut, noteCut, splitAtPlayhead,
    minimiseWindow, zoomWindow,
    addMultipleTracks, routeSelectionToNewBus, sendSelectionToNewFx,
    showFxRacks, newRack, rackBypassSelection, rackAddNode,
    rackMacroMap, rackMacroLearn, rackMacroPin, rackMacroEdit, rackMacroRename, rackMacroReset,
    showPinnedMacros, toggleMacroColumn,
    newInstrumentRack, wrapInstrumentRack,
    rackStoreSnapshotA, rackStoreSnapshotB, rackMorphToA, rackMorphToB,
    rackFoldNodes, rackFoldAll, rackUnfoldAll, rackFoldRack, rackFocusNext, rackFocusPrevious,
    rackShowBrowser, rackSavePreset, rackReplaceMissing,
    rackDelete,
    showBrowser, browserTracks, browserRacks, browserPlugins, saveTrackPreset,
    // D61 automation lanes.
    automationAddParameter, automationAddLastTouched, automationShowLanes, automationShowAutomated,
    automationHideLane, automationDelete, automationLaneRead, automationRead, automationResetLane,
    automationLaneColour, automationResetLaneColour,
    // D61.2 Region automation.
    automationLaneRegion, automationAddRegionLane,
    automationSimplify,
    // D61.3 Shape tool and clipboard.
    cutSelection, arrangementShape, noteShape, shapeLine, shapeRamp, shapeSine, shapeTriangle, shapeSquare, shapeSaw,
    // D61.3 review: the Shape period (the grid, or a value of its own).
    shapePeriodGrid, shapePeriodBar, shapePeriodHalf, shapePeriodQuarter, shapePeriodEighth, shapePeriodSixteenth, shapePeriodTriplet,
    // D62 automation record modes.
    automationModeRead, automationModeTouch, automationModeLatch, automationModeWrite, automationModeCycle, automationModeAllRead,
    automationSettings,
    articulationShow, articulationFold, articulationFocus, articulationInsert,
    articulationNextRow, articulationPreviousRow, articulationNext, articulationPrevious,
    articulationMoveLeft, articulationMoveRight, articulationMoveUp, articulationMoveDown,
    articulationSkipFirst1, articulationSkipFirst16 = articulationSkipFirst1 + 15,
    articulationColour1, articulationColour16 = articulationColour1 + 15,
    articulationResetColour1, articulationResetColour16 = articulationResetColour1 + 15,
    // D28 follow-up: controller segment curvature.
    editControllerCurvature, resetControllerCurvature,
    // D65 retrospective record.
    captureMidi,
    // D66 MIDI takes: the global and the track record modes, the take lanes and the take actions.
    recordModeMerge, recordModeReplace, recordModeNewTake,
    trackRecordModeGlobal, trackRecordModeMerge, trackRecordModeReplace, trackRecordModeNewTake,
    takeLanes, takeUseWhole, takeDelete, takeFlatten, takeToNewTrack,
    // D66 addition: rename the take lane pressed last; show its take in the MIDI editor.
    takeRename, takeEdit,
    // Random colours for the selected tracks, their automation lanes and an Articulation Split's rows.
    randomTrackColours, automationRandomLaneColours, articulationRandomColours,
    // D96: the one Settings window.
    settings,
    // D98: the startup chooser and File › Open Recent.
    openRecentSession, removeRecentSession, clearRecentSessions,
    closeDocument,
    takeNew,
    // Count-in beside the metronome.
    countInOff, countInOneBar, countInTwoBars, countInOnPlay,
    // Settings › General toggles.
    toggleFollowPlayhead, toggleOpenPluginOnLoad,
    // D88 plugin quarantine: the focused slot's plugin, or the Settings list's selected one.
    pluginQuarantine, pluginRetryQuarantined, pluginReleaseQuarantined, showQuarantinedPlugins,
    // D67: the automatic MIDI monitoring mode.
    cycleAutoMonitoring,
    // D06.1: the chord lane and its scale row.
    addChordAtPlayhead, editChord, deleteChord, addScaleChangeAtPlayhead, toggleChordLaneArm, collapseChordLane, showChordTrack,
    // D06.2: from chords to notes, Play via and the inversion lock.
    writeChordsToTrack, stampChord, playChordsViaSelectedTrack, stopChordPlayback, lockChordInversion,
    // D06.3: the piano roll's harmony and the chord track from notes.
    chordTrackFromSelection, toggleScaleRows, foldOff, foldToScale, foldToUsedNotes,
    toggleOutOfChordNotes, // Retired (CHORD TONES removed, 2026-11-13): reserve its persisted ID; never register or reuse it.
    // D101: the track band's search (arrangement or mixer) and its "+" creation menu.
    findTrack, showAddTrackMenu,
    // D68: split a chord into one track per note.
    splitChordIntoTracks,
    // D69: scale-constrained pitch quantisation.
    quantisePitchToScale,
    // D102: the MIDI functions drawer and its functions.
    midiFunctions, midiQuantize, midiHumanize, midiTranspose, midiNoteOperator,
    transposeUpSemitone, transposeDownSemitone, transposeUpOctave, transposeDownOctave,
    transposeUpDegree, transposeDownDegree,
    // D103: step input.
    stepInput, stepRest, stepBack, stepTie, stepDotted, stepTriplet,
    stepLength1, stepLength2, stepLength4, stepLength8, stepLength16, stepLength32, stepLength64,
    // D102 addition: the drawer's Strum.
    midiStrum,
    // D100: two track kinds; addTrack (above) creates the MIDI track.
    addAudioTrack,
    // D05: audio import, missing media and the Browser's Audio segment.
    importAudio, relinkMissingAudio, cancelAudioImport,
    browserAudio, browserAddAudioFolder, browserRemoveAudioFolder, browserRescanAudioFolder, browserShowAudioFolder,
    // D05 refinement: the arrangement's waveform zoom (a drawing scale, never a gain).
    waveformZoom, waveformZoomIn, waveformZoomOut, waveformZoomReset,
    // D70: fades and crossfades on audio parts, and the anti-click setting.
    fadeInToPlayhead, fadeOutFromPlayhead, removeFades, crossfadeSelectedParts,
    fadeInLinear, fadeInConvex, fadeInConcave, fadeInSCurve,
    fadeOutLinear, fadeOutConvex, fadeOutConcave, fadeOutSCurve,
    crossfadeEqualPower, crossfadeEqualGain, antiClickFades,
    // D71: part-edge time stretch; the stretch itself is a gesture.
    resetStretch,
    // D72: reverse, normalise, part gain and strip silence on audio parts. The audio part menu dispatches the ids
    // from fadeInToPlayhead to stripSilence as one range (Arrangement::performPartAction): keep them contiguous.
    reverseAudio, normaliseAudio, resetPartGain, stripSilence,
    // D87: ARA 2 on audio parts. Contiguous with the range above: the audio part menu dispatches them too.
    araEdit, araRender, araRemove,
    // D106: mute or unmute the selected parts (audio or MIDI). Contiguous with the range above: the part menus
    // dispatch it too.
    mutePart,
    // D73: audio quantise and the audio editor. Contiguous with the range above: the audio part menu dispatches
    // them too.
    quantizeAudio, resetWarp, addWarpMarkerAtPlayhead, addTransientAtPlayhead, deleteAudioMarkers, setGuidePart,
    // D73 feedback 6: finding markers apart from quantizing.
    findAudioMarkers, sliceAtAudioMarkers,
    // D75: the stretch mode of the selected audio parts (the audio part menu dispatches this range too), of the
    // selected tracks and of the project. Keep each group contiguous and in stretch::modes order after Auto.
    stretchModeAuto, stretchModePolyphonic, stretchModeRhythmic, stretchModeLight, stretchModeTape,
    trackStretchModeAuto, trackStretchModePolyphonic, trackStretchModeRhythmic, trackStretchModeLight, trackStretchModeTape,
    projectStretchModePolyphonic, projectStretchModeRhythmic, projectStretchModeLight, projectStretchModeTape,
    // D76 audio takes: the take lane pressed last (solo, gain), the selected parts' take group, the comp cut
    // pressed or hovered last on a part.
    takeSolo, takeResetGain, takeUnlink, compCrossfadeEqualPower, compCrossfadeEqualGain,
    // D77 gain-trim curves: the arrangement's gain lines, the Part Gain call-out and Reset Gain Curve. The audio part
    // menu dispatches partGain and resetGainCurve as a range: keep them contiguous.
    showGainLines, partGain, resetGainCurve,
    // D77 feedback: the audio editor shows its gain lines on its own.
    showEditorGainLines,
    // D78: the global transposition lane and each track's Follow flag.
    showTransposeTrack, collapseTransposeLane, addTranspositionAtPlayhead, editTransposition, transpositionUp, transpositionDown,
    deleteTransposition, resetTransposition, toggleFollowTransposition,
    // D78 revision: the piano roll's Transpose row.
    toggleRollTransposeRow,
    // D79: the arrangement's Glue tool and Glue Parts on the selection.
    arrangementGlue, glueParts,
    // D80: the Render dialog, Render Again with the last settings, and Cancel Render while one runs.
    renderDialog, renderAgain, cancelRender,
    // D81: freeze and unfreeze the selected tracks, the button's toggle, every out-of-date freeze again, and the
    // selected track's freeze point one insert earlier or later.
    freezeTrack, unfreezeTrack, toggleFreeze, refreezeStale, freezePointEarlier, freezePointLater,
    // D82: the Bounce in Place dialog and the bounce again with the last choices.
    bounceInPlace, bounceAgain,
    // D83: disable and enable the selected tracks (or the selected folder), and the header and mixer button's toggle.
    disableTrack, enableTrack, toggleTrackEnabled,
    openRecoveryCopy, discardRecoveryCopy, continueStartup,
    // D89: the Assistant drawer, its chat and MCP switches, the running turn and the API key.
    toggleAssistant, toggleAiChat, toggleMcpServer, stopAiTurn, setApiKey, removeApiKey, newMcpToken,
    // D109: the second channel strip cycles the output and the sends.
    nextStripDestination,
    // D110: project templates (New… itself is newDocument) and recalling a track preset from the track menu.
    newFromDefaultTemplate, saveAsTemplate, editTemplate, setDefaultTemplate, clearDefaultTemplate, newFromTrackPreset,
    // D85: DAWproject interchange.
    importDawProject, exportDawProject,
    // D111: project tabs. goToProjectTab1 … goToProjectTab1 + 8.
    nextProjectTab, previousProjectTab, goToProjectTab1, goToProjectTab9 = goToProjectTab1 + 8, newProjectTab,
    // D112: the Range tool, the Tab target mode and moves, and the two edits that remove time.
    arrangementRange, tabTargetNext, tabForward, tabBack, tabExtendForward, tabExtendBack, rangeDeleteCloseGap, rangeCutCloseGap,
    // D86: the score lane.
    toggleScoreLane, toggleScoreTransposed, scoreCleaner, scoreMoreFaithful, applyScoreTiming, scoreSettings,
    insertScoreDynamic, reverseScoreHairpin, deleteScoreDynamic, exportMusicXml,
    // D119: MIDI files into the open project.
    importMidiIntoProject,
    // D86: the notation dynamics lane on its own.
    toggleDynamicsLane,
    // D120: the printed score and parts.
    scoreLayout, scoreExportPdf, scorePrint,
    // D121: what a hybrid track opens in the Editor.
    showMidiParts, showAudioParts,
    // D123: the selected audio track's ARA slot, and Follow track ARA on the selected parts (the audio part menu
    // dispatches it by id).
    araTrackSet, araTrackRender, araTrackRemove, araFollowTrack,
    // D123: the ARA plugin's editor in its own window or docked in the lower panel.
    araOpenEditor,
    // D125: Window > About Clef and Window > Licenses. D138: Clef > Check for Updates.
    showAbout, showLicenses, checkForUpdates,
    // D148: tracks from another project.
    importFromSession,
    // UI16: application-wide appearance themes (Settings › Appearance).
    themeComposerDark, themeComposerLight, themeComposerGrey,
    // Plugins: rescan both AudioUnit and VST3 formats in sequence.
    rescanAllPlugins,
    // D125: toggle the compact status info box under the channel strip.
    toggleStatusInfo,
    // D127: Settings › Articulation Libraries.
    openArticulationLibraries, importArticulationLibrary, newArticulationLibrary, duplicateArticulationLibrary,
    deleteArticulationLibrary, showArticulationLibrariesFolder, saveArticulationLibrary, revertArticulationLibrary,
    // D129: one "Apply Articulation" per abstract articulation (sustain … pizzicato), and the row link menu.
    applyArticulationSustain, applyArticulationPizzicato = applyArticulationSustain + 5, articulationLinkRow,
    // D128: the selected Articulation Split's library: None, and reload from Settings.
    clearArticulationLibrary, updateArticulationLibrary,
    // D131: audio-to-MIDI.
    transcribeToMidi, cancelTranscription, openTranscriptionSettings,
    downloadTranscriptionModel, // Retired (D139, models built in): reserve its persisted ID; never register or reuse it.
    removeTranscriptionModel,   // D139: removes D131's old downloaded models.
    cancelModelDownload,        // Retired (D139): reserve its persisted ID; never register or reuse it.
    // D132: articulations and dynamics from how the notes are played.
    classifyArticulations, writeDynamics,
    // D134: measure the loaded instrument's level per articulation.
    measureArticulationLevels,
    // D127: two mono audio tracks become one stereo track.
    mergeMonoTracks,
    trackInputSources, resampleSelected,
    // D132: the Assistant's reasoning effort.
    assistantEffortDefault, assistantEffortLow, assistantEffortMedium, assistantEffortHigh,
    // D135: audio deadline and dropout diagnostics.
    showAudioDiagnostics, resetAudioDiagnostics,
    // D137: recording-latency calibration.
    calibrateRecordingLatency, resetRecordingLatency,
    trackHuge, // Retired: reserve its persisted ID; never register or reuse it.
    // Composer fixes 2026-12-21: the piano roll's Glue tool and Glue Notes on the selection.
    noteGlue, glueNotes,
    // D139: re-decode a transcription of this session with new settings.
    adjustTranscription,
    // Composer fixes 2026-12-22: leave no part selected.
    deselectParts,
    // D143: following scrolls under a still playhead.
    toggleContinuousScrolling,
    // D145: how large Clef draws itself (Settings › Appearance).
    interfaceScale100, interfaceScale110, interfaceScale125, interfaceScale150, interfaceScaleUp, interfaceScaleDown,
    separateStems, // D146
    // D149: the selected tracks' (or folder's) icon.
    chooseTrackIcon, trackIconFromName, removeTrackIcon,
    // D150: the selected instrument's output channels.
    instrumentOutputs, removeOutputChannel, toggleOutputChannels,
    // D151: MIDI tracks that play the instrument of another track.
    linkInstrument, addLinkedTracks, linkedChannel, unlinkInstrument,
    // D154: the Orchestra view. orchestraGiveVoice1 … orchestraGiveVoice1 + 7.
    orchestrate, showOrchestra, orchestraWrite, orchestraLinkAgain, orchestraRemove, orchestraClearCorrections,
    orchestraGiveVoice1, orchestraGiveVoice8 = orchestraGiveVoice1 + 7,
    orchestraTranscribeAgain,
    // D155: the MIDI editor's note and keybed preview.
    toggleNotePreview,
    // D11: the track selection grows or shrinks from the keyboard.
    extendTrackSelectionUp, extendTrackSelectionDown,
};

inline constexpr std::array<int, 5> trackHeightIds { trackMicro, trackMini, trackNormal, trackBig, trackJumbo };
inline constexpr int trackHeightPresetIndex(int id)
{
    for (int i = 0; i < static_cast<int>(trackHeightIds.size()); ++i)
        if (trackHeightIds[static_cast<size_t>(i)] == id) return i;
    return -1;
}
inline constexpr bool isTrackHeightCommand(int id)
{
    return trackHeightPresetIndex(id) >= 0 || id == trackHeightIncrease || id == trackHeightDecrease;
}
}

// Appends a live binding to a label; an unbound command adds nothing.
inline juce::String withShortcut(const juce::String& text, const juce::String& key, const juce::String& open = " (", const juce::String& close = ")")
{ return key.isEmpty() ? text : text + open + key + close; }

class Commands final : public juce::ApplicationCommandTarget, private juce::ChangeListener
{
public:
    struct Entry
    {
        int id;
        juce::String name, category, description;
        juce::Array<juce::KeyPress> defaults;
        std::function<void()> run;
        std::function<bool()> enabled;
    };
    explicit Commands(juce::File settingsFile);
    ~Commands() override;
    void reload(); // D111: another project tab may have saved new keys
    void initialise(std::vector<Entry>);
    bool invoke(int id);
    bool dispatch(const juce::KeyPress&);
    bool enabled(int id) const;
    juce::String shortcut(int id) const;
    std::vector<int> search(const juce::String&) const;
    const Entry* find(int id) const;
    juce::Result saveMappings();
    juce::ApplicationCommandManager manager;
    std::function<void()> onMappingsChanged;
    // D97 revision: while it returns true every command is unavailable (a session is loading behind the
    // loading screen); menus grey out and keys do nothing.
    std::function<bool()> suspended;
    // D80: a command that stays available while the others are suspended (Cancel Render during a render).
    std::function<bool(int)> runsWhileSuspended;
    std::function<void(juce::String)> onError;
    // D102: runs before every command (a pending MIDI function preview ends unless the command keeps it).
    std::function<void(int)> onBeforePerform;

private:
    juce::ApplicationCommandTarget* getNextCommandTarget() override { return nullptr; }
    void getAllCommands(juce::Array<juce::CommandID>&) override;
    void getCommandInfo(juce::CommandID, juce::ApplicationCommandInfo&) override;
    bool perform(const InvocationInfo&) override;
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    juce::File file;
    std::vector<Entry> entries;
    juce::String savedMappings;
};

// Spotlight-style, app-local search. The owner restores the originating focus/context before invoking.
class CommandPalette final : public juce::Component, private juce::ListBoxModel, private juce::KeyListener
{
public:
    explicit CommandPalette(Commands&);
    ~CommandPalette() override;
    void begin(juce::String context = {});
    void resized() override;
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    std::function<void(int)> onChoose;
    std::function<void()> onDismiss;
    // D61.3: results a command offers for the query (Automation: add parameter… lists the selected channel's
    // parameters). They follow the command matches and run through onChooseOffer.
    // An offer with `replaces` set stands in for its command's own row (D87: "Edit with Melodyne").
    struct Offer { juce::String name; int command = 0; std::function<void()> run; bool replaces = false; };
    std::function<std::vector<Offer>(const juce::String& query)> offers;
    std::function<void(std::function<void()>)> onChooseOffer;
    const std::vector<Offer>& offerMatches() const { return offered; }
    juce::TextEditor searchField;
    juce::ListBox results;
    const std::vector<int>& matches() const { return filtered; }
    void chooseSelected();

private:
    friend struct CommandChecks;
    bool keyPressed(const juce::KeyPress&, juce::Component*) override;
    int getNumRows() override { return static_cast<int>(filtered.size() + offered.size()); }
    void paintListBoxItem(int, juce::Graphics&, int, int, bool) override;
    void listBoxItemDoubleClicked(int, const juce::MouseEvent&) override { chooseSelected(); }
    void returnKeyPressed(int) override { chooseSelected(); }
    void updateSearch();
    Commands& commands;
    juce::Rectangle<int> panel;
    juce::Label hint;
    juce::String contextName;
    std::vector<int> filtered;
    std::vector<Offer> offered;
};
}
