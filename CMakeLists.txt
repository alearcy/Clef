cmake_minimum_required(VERSION 3.22)
project(Clef VERSION 0.2.4 LANGUAGES C CXX)
# Hide internal JUCE/HarfBuzz/Tracktion symbols from loaded plugin bundles so plugins built
# against another JUCE version cannot coalesce weak/template symbols with Clef at runtime.
# On macOS, JUCE compiles its core/graphics/GUI modules as Objective-C++ (.mm), so OBJC/OBJCXX
# visibility must be hidden too; otherwise singletons like juce::TypefaceCache leak as weak external.
set(CMAKE_C_VISIBILITY_PRESET hidden)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_OBJC_VISIBILITY_PRESET hidden)
set(CMAKE_OBJCXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
if(APPLE)
    enable_language(OBJCXX)
endif()

set(JUCE_SOURCE_DIR "" CACHE PATH "Path to an existing JUCE 9 checkout")
if(NOT EXISTS "${JUCE_SOURCE_DIR}/modules/juce_core/juce_core.h")
    message(FATAL_ERROR "Set JUCE_SOURCE_DIR to an existing JUCE 9 checkout.")
endif()
add_compile_definitions(JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=$<BOOL:${APPLE}>)
# macOS merges separate dirty rectangles into their bounding box, so two small repaints far apart (a meter and the
# playhead) repaint everything between them. JUCE's Metal layer renderer paints each dirty rectangle on its own.
add_compile_definitions(JUCE_COREGRAPHICS_RENDER_WITH_MULTIPLE_PAINT_CALLS=1)
include(cmake/JucePluginOutputs.cmake)
add_subdirectory("${JUCE_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/JUCE" EXCLUDE_FROM_ALL)
# One rendering authority: the Composer style kit. Its preview/tests stay off when imported.
add_subdirectory(UI/ComposerStyleKit)

add_library(ComposerEditing STATIC Source/MidiClip.cpp)
target_compile_features(ComposerEditing PUBLIC cxx_std_20)
target_include_directories(ComposerEditing PUBLIC Source)
target_compile_definitions(ComposerEditing PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(ComposerEditing PUBLIC juce::juce_data_structures)

# D139: Dettato's audio front ends and decoders (Apache-2.0, ported to C++); no JUCE, no network runtime.
add_library(ClefDettato STATIC Source/DettatoFrontEnd.cpp Source/DettatoNotes.cpp Source/DettatoGrouper.cpp)
target_compile_features(ClefDettato PUBLIC cxx_std_20)
target_include_directories(ClefDettato PUBLIC Source)
target_compile_definitions(ClefDettato PRIVATE ACCELERATE_NEW_LAPACK)
target_link_libraries(ClefDettato PUBLIC "-framework Accelerate")

# D146: what Demucs does around its network (MIT, ported to C++); no JUCE, no network runtime.
add_library(ClefDemucs STATIC Source/Demucs.cpp)
target_compile_features(ClefDemucs PUBLIC cxx_std_20)
target_include_directories(ClefDemucs PUBLIC Source)
target_compile_definitions(ClefDemucs PRIVATE ACCELERATE_NEW_LAPACK)
target_link_libraries(ClefDemucs PUBLIC "-framework Accelerate")

include(CTest)
if(BUILD_TESTING)
    add_executable(MidiEditingTests Tests/MidiEditingTests.cpp)
    target_link_libraries(MidiEditingTests PRIVATE ComposerEditing)
    add_test(NAME MidiEditing COMMAND MidiEditingTests)
    add_executable(ChordTests Tests/ChordTests.cpp)
    target_link_libraries(ChordTests PRIVATE ComposerEditing)
    add_test(NAME Chords COMMAND ChordTests)
    add_executable(VoiceLineTests Tests/VoiceLineTests.cpp)
    target_link_libraries(VoiceLineTests PRIVATE ComposerEditing)
    add_test(NAME VoiceLines COMMAND VoiceLineTests)
    add_executable(MidiFunctionsTests Tests/MidiFunctionsTests.cpp)
    target_link_libraries(MidiFunctionsTests PRIVATE ComposerEditing)
    add_test(NAME MidiFunctions COMMAND MidiFunctionsTests)
    add_executable(ArticulationMapTests Tests/ArticulationMapTests.cpp)
    target_link_libraries(ArticulationMapTests PRIVATE ComposerEditing)
    target_compile_definitions(ArticulationMapTests PRIVATE CLEF_FIXTURE_DIR="${CMAKE_SOURCE_DIR}/Tests/Fixtures")
    add_test(NAME ArticulationMap COMMAND ArticulationMapTests) # D126
    add_executable(ArticulationLibrariesTests Tests/ArticulationLibrariesTests.cpp)
    target_link_libraries(ArticulationLibrariesTests PRIVATE ComposerEditing)
    target_compile_definitions(ArticulationLibrariesTests PRIVATE CLEF_FIXTURE_DIR="${CMAKE_SOURCE_DIR}/Tests/Fixtures")
    add_test(NAME ArticulationLibraries COMMAND ArticulationLibrariesTests) # D127
    add_executable(ArticulationFormTests Tests/ArticulationFormTests.cpp)
    target_link_libraries(ArticulationFormTests PRIVATE ComposerEditing)
    target_compile_definitions(ArticulationFormTests PRIVATE CLEF_FIXTURE_DIR="${CMAKE_SOURCE_DIR}/Tests/Fixtures")
    add_test(NAME ArticulationForm COMMAND ArticulationFormTests) # D127
    add_executable(ArticulationNodeRowsTests Tests/ArticulationNodeRowsTests.cpp)
    target_link_libraries(ArticulationNodeRowsTests PRIVATE ComposerEditing)
    target_compile_definitions(ArticulationNodeRowsTests PRIVATE CLEF_FIXTURE_DIR="${CMAKE_SOURCE_DIR}/Tests/Fixtures")
    add_test(NAME ArticulationNodeRows COMMAND ArticulationNodeRowsTests) # D128
    add_executable(DettatoTests Tests/DettatoTests.cpp)
    target_link_libraries(DettatoTests PRIVATE ClefDettato)
    target_compile_definitions(DettatoTests PRIVATE CLEF_FIXTURE_DIR="${CMAKE_SOURCE_DIR}/Tests/Fixtures")
    add_test(NAME DettatoParity COMMAND DettatoTests) # D139
    add_executable(DemucsTests Tests/DemucsTests.cpp)
    target_link_libraries(DemucsTests PRIVATE ClefDemucs)
    target_compile_definitions(DemucsTests PRIVATE CLEF_FIXTURE_DIR="${CMAKE_SOURCE_DIR}/Tests/Fixtures")
    add_test(NAME DemucsParity COMMAND DemucsTests) # D146
    add_executable(TempoTests Tests/TempoTests.cpp Source/TempoAnalysis.cpp)
    target_compile_features(TempoTests PRIVATE cxx_std_20)
    target_include_directories(TempoTests PRIVATE Source)
    add_test(NAME TempoAnalysis COMMAND TempoTests) # D139
    add_executable(PlayheadMotionTests Tests/PlayheadMotionTests.cpp)
    target_compile_features(PlayheadMotionTests PRIVATE cxx_std_20)
    target_include_directories(PlayheadMotionTests PRIVATE Source)
    add_test(NAME PlayheadMotion COMMAND PlayheadMotionTests) # D143
    add_executable(BuiltinEqTests Tests/BuiltinEqTests.cpp)
    target_compile_features(BuiltinEqTests PRIVATE cxx_std_20)
    target_include_directories(BuiltinEqTests PRIVATE Source)
    add_test(NAME BuiltinEq COMMAND BuiltinEqTests) # D139
    add_executable(BuiltinCompressorTests Tests/BuiltinCompressorTests.cpp)
    target_compile_features(BuiltinCompressorTests PRIVATE cxx_std_20)
    target_include_directories(BuiltinCompressorTests PRIVATE Source)
    add_test(NAME BuiltinCompressor COMMAND BuiltinCompressorTests) # D140
endif()

# E06: the score probe (display quantisation and score rendering); needs Bravura from cmake/fetch-dependencies.sh.
option(SCORE_PROBE "Build the E06 score probe" OFF)
if(SCORE_PROBE)
    add_subdirectory(Research/ScoreProbe)
endif()

# The Tracktion app is optional; the historical editing-only tests still build without it.
set(TRACKTION_ENGINE_SOURCE_DIR "" CACHE PATH "Path to a Tracktion Engine checkout for the app and probe")
if(TRACKTION_ENGINE_SOURCE_DIR)
    # D87: the app hosts ARA 2 plugins through Tracktion, so the Celemony ARA SDK is a required dependency
    # (ARA_SDK releases/2.3.0 with its ARA_API and ARA_Library submodules, as pinned in Research/TracktionProbe/README.md).
    set(ARA_SDK_DIR "" CACHE PATH "Path to a Celemony ARA_SDK checkout (required by the app)")
    if(NOT EXISTS "${ARA_SDK_DIR}/ARA_API/ARAInterface.h" OR NOT EXISTS "${ARA_SDK_DIR}/ARA_Library/Dispatch/ARAHostDispatch.h")
        message(FATAL_ERROR "Set ARA_SDK_DIR to an ARA_SDK checkout with the ARA_API and ARA_Library submodules.")
    endif()
    add_subdirectory(Research/TracktionProbe)
    include(cmake/TracktionMidiSafety.cmake)
    include(cmake/Verovio.cmake)
    if(TARGET verovio)
        set_target_properties(verovio PROPERTIES C_VISIBILITY_PRESET default CXX_VISIBILITY_PRESET default VISIBILITY_INLINES_HIDDEN OFF)
    endif()
    include(cmake/Transcription.cmake)
    add_library(ComposerSession STATIC Source/ProjectSession.cpp Source/EngineHost.cpp Source/BuiltinEqEditor.cpp Source/BuiltinCompressorEditor.cpp Source/BuiltinIrLoaderEditor.cpp Source/ProjectSessionDocument.cpp Source/ProjectSessionMidiImport.cpp Source/ProjectSessionTemplates.cpp Source/ProjectSessionImport.cpp Source/ProjectSessionEditing.cpp Source/ProjectSessionTransport.cpp Source/ProjectSessionDevices.cpp Source/ProjectSessionMixer.cpp Source/ProjectSessionFolders.cpp Source/ProjectSessionIcons.cpp Source/Orchestra.cpp Source/ProjectSessionMarkers.cpp Source/ProjectSessionRacks.cpp Source/ProjectSessionOutputs.cpp Source/ProjectSessionLinks.cpp Source/ProjectSessionMacros.cpp Source/ProjectSessionAutomation.cpp Source/ProjectSessionArticulations.cpp Source/ProjectSessionCapture.cpp Source/ProjectSessionTakes.cpp Source/ProjectSessionAudioTakes.cpp Source/ProjectSessionChords.cpp Source/ProjectSessionTransposition.cpp Source/ProjectSessionMidiFunctions.cpp Source/MonitorFx.cpp Source/AudioDiagnostics.cpp Source/RecordingLatency.cpp Source/PluginQuarantine.cpp Source/PluginScanGuard.cpp Source/ProjectSessionQuarantine.cpp Source/Latency.cpp Source/ArrangementTrack.cpp Source/ProjectSessionAudio.cpp Source/ProjectSessionFades.cpp Source/ProjectSessionStretch.cpp Source/ProjectSessionSlip.cpp Source/ProjectSessionRecording.cpp Source/ProjectSessionAudioProcess.cpp Source/ProjectSessionGainCurve.cpp Source/GainCurve.cpp Source/ProjectSessionAra.cpp Source/AudioAnalysis.cpp Source/AudioMedia.cpp Source/AudioQuantise.cpp Source/ProjectSessionQuantise.cpp Source/ProjectSessionGlue.cpp Source/ProjectSessionRender.cpp Source/RenderExport.cpp Source/ProjectSessionFreeze.cpp Source/ProjectSessionBounce.cpp Source/ProjectSessionMerge.cpp Source/ProjectSessionResample.cpp Source/ProjectSessionDisable.cpp Source/DawProject.cpp Source/ProjectSessionDawProject.cpp Source/ProjectSessionRange.cpp Source/ProjectSessionTimeline.cpp Source/ProjectSessionScore.cpp Source/ScoreTranscription.cpp Source/MusicXml.cpp Source/ScoreLayout.cpp Source/ProjectSessionTranscription.cpp Source/ProjectSessionStems.cpp Source/ProjectSessionClassify.cpp Source/ProjectSessionMeasure.cpp Source/TranscriptionJob.cpp Source/StemSeparation.cpp Source/TranscriptionStore.cpp Source/TempoAnalysis.cpp)
    if(APPLE)
        target_sources(ComposerSession PRIVATE Source/AudioInputPermission.mm)
        target_link_libraries(ComposerSession PUBLIC "-framework AVFoundation")
    endif()
    target_compile_features(ComposerSession PUBLIC cxx_std_20)
    target_include_directories(ComposerSession PUBLIC Source)
    # D73: the warp renderer instantiates Signalsmith Stretch's inline templates; the linker keeps one copy for the
    # whole program, so this file is built optimised like Tracktion's stretcher (D71), or D71 renders slow too.
    set_source_files_properties(Source/AudioQuantise.cpp PROPERTIES COMPILE_OPTIONS "-O3")
    # D85: the DAWproject export names the application version, as the app does.
    set_source_files_properties(Source/ProjectSessionDawProject.cpp PROPERTIES COMPILE_DEFINITIONS "CLEF_VERSION=\"${PROJECT_VERSION}\"")
    target_compile_definitions(ComposerSession PUBLIC
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1 TRACKTION_LOG_ENABLED=0
        # D80: MP3 renders through an installed LAME executable (juce::LAMEEncoderAudioFormat).
        JUCE_USE_LAME_AUDIO_FORMAT=1
        # D71: Signalsmith Stretch (MIT, bundled with Tracktion) stretches audio parts, pitch preserved.
        TRACKTION_ENABLE_TIMESTRETCH_SIGNALSMITH=1
        # D87: Tracktion's ARA 2 host; JUCE's flag makes the plugin descriptions carry hasARAExtension.
        JUCE_PLUGINHOST_ARA=1 TRACKTION_ENABLE_ARA=1)
    # Tracktion's ARA host includes the ARA SDK and JUCE's bundled VST3 interfaces by SDK-relative path.
    target_include_directories(ComposerSession PUBLIC "${ARA_SDK_DIR}"
        "${JUCE_SOURCE_DIR}/modules/juce_audio_processors_headless/format_types/VST3_SDK")
    target_link_libraries(ComposerSession PUBLIC
        tracktion::tracktion_core tracktion::tracktion_engine tracktion::tracktion_graph)
    target_link_libraries(ComposerSession PUBLIC Composer::Style juce::juce_cryptography)
    # D89: the AI tool layer, the in-app chat and the MCP server; clef-mcp is the bridge MCP clients launch.
    set(ASSISTANT_SOURCES Source/ToolLayer.cpp Source/McpServer.cpp Source/Assistant.cpp Source/AssistantProviders.cpp
        Source/AssistantPanel.cpp Source/CredentialStore.cpp Source/MainComponentAssistant.cpp)
    if(APPLE)
        target_link_libraries(ComposerSession PUBLIC "-framework Security")
    endif()
    juce_add_console_app(clef-mcp PRODUCT_NAME "clef-mcp")
    target_sources(clef-mcp PRIVATE Tools/clef-mcp.cpp)
    target_include_directories(clef-mcp PRIVATE Source)
    target_compile_features(clef-mcp PRIVATE cxx_std_20)
    target_compile_definitions(clef-mcp PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(clef-mcp PRIVATE juce::juce_core)

    # D86: Bravura (SIL OFL 1.1), the score lane's music font and its metadata, from cmake/fetch-dependencies.sh.
    set(BRAVURA_DIR "${CMAKE_SOURCE_DIR}/.dependencies/bravura" CACHE PATH "Bravura checkout (cmake/fetch-dependencies.sh)")
    juce_add_binary_data(ClefScoreData HEADER_NAME BinaryData.h NAMESPACE ClefScoreData SOURCES
        "${BRAVURA_DIR}/redist/otf/Bravura.otf" "${BRAVURA_DIR}/redist/Bravura.json" "${BRAVURA_DIR}/redist/OFL.txt")

    # D120: the printed score: engraving, its window, PDF and print.
    set(SCORE_PRINT_SOURCES Source/ScoreEngraver.cpp Source/ScoreLayoutWindow.cpp Source/ScorePdf.mm)

    juce_add_gui_app(ClefApp PRODUCT_NAME "Clef"
        BUNDLE_ID "com.arcidiaco.clef.juce" COMPANY_NAME "Alessandro Arcidiaco"
        MICROPHONE_PERMISSION_ENABLED TRUE
        MICROPHONE_PERMISSION_TEXT "Monitor explicitly selected audio-interface inputs on your tracks."
        PLIST_TO_MERGE [[<plist><dict>
            <key>CFBundleIconFile</key><string>Clef-Dock.icns</string>
            <!-- D05: a project package appears in Finder as one file. -->
            <key>CFBundleDocumentTypes</key><array><dict>
                <key>CFBundleTypeName</key><string>Clef Project</string>
                <key>CFBundleTypeRole</key><string>Editor</string>
                <key>LSHandlerRank</key><string>Owner</string>
                <key>LSTypeIsPackage</key><true/>
                <key>LSItemContentTypes</key><array><string>com.arcidiaco.clef.juce.project</string></array>
            </dict><dict>
                <key>CFBundleTypeName</key><string>Legacy Composer Project</string>
                <key>CFBundleTypeRole</key><string>Editor</string>
                <key>LSHandlerRank</key><string>Alternate</string>
                <key>LSTypeIsPackage</key><true/>
                <key>LSItemContentTypes</key><array><string>com.arcidiaco.composerdaw.project</string></array>
            </dict></array>
            <key>UTExportedTypeDeclarations</key><array><dict>
                <key>UTTypeIdentifier</key><string>com.arcidiaco.clef.juce.project</string>
                <key>UTTypeDescription</key><string>Clef Project</string>
                <key>UTTypeConformsTo</key><array><string>com.apple.package</string><string>public.composite-content</string></array>
                <key>UTTypeTagSpecification</key><dict>
                    <key>public.filename-extension</key><array><string>clefproject</string></array>
                </dict>
            </dict><dict>
                <key>UTTypeIdentifier</key><string>com.arcidiaco.composerdaw.project</string>
                <key>UTTypeDescription</key><string>Legacy Composer Project</string>
                <key>UTTypeConformsTo</key><array><string>com.apple.package</string><string>public.composite-content</string></array>
                <key>UTTypeTagSpecification</key><dict>
                    <key>public.filename-extension</key><array><string>composer</string></array>
                </dict>
            </dict></array>
        </dict></plist>]])
    # Keep all ten macOS representations, including the small-size artwork.
    set_source_files_properties(UI/Brand/Clef-Dock.icns PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    target_sources(ClefApp PRIVATE UI/Brand/Clef-Dock.icns)
    target_sources(ClefApp PRIVATE Source/App.cpp Source/MainComponent.cpp Source/MainComponentTimelineMenus.cpp Source/MainComponentDocument.cpp Source/MainComponentTemplates.cpp Source/MainComponentImport.cpp Source/MainComponentMenus.cpp Source/MainComponentLayout.cpp Source/MainComponentAddTracks.cpp Source/MainComponentTabs.cpp Source/ProjectTabs.cpp Source/MainComponentRender.cpp Source/MainComponentSettings.cpp Source/MainComponentRecordingLatency.cpp Source/MainComponentTranscription.cpp Source/MainComponentStems.cpp Source/MainComponentOrchestra.cpp Source/OrchestraView.cpp Source/MainComponentClassify.cpp Source/MainComponentMeasure.cpp Source/MainComponentPlayhead.cpp Source/TranscriptionViews.cpp Source/JobStrip.cpp Source/StemSeparationViews.cpp Source/MainCommands.cpp Source/Commands.cpp Source/PianoRoll.cpp Source/MidiFunctionsDrawer.cpp Source/AudioEditorPanel.cpp Source/Arrangement.cpp Source/ArrangementMenus.cpp Source/ArrangementTimelineHeaders.cpp Source/ArrangementTimelineLanes.cpp Source/ArrangementTimelineMouse.cpp Source/ArrangementTimelinePaint.cpp Source/ArrangementTimelineInline.cpp Source/ArrangementTimelineAudio.cpp Source/ArrangementTimelineRange.cpp Source/TransposeLane.cpp Source/AutomationLane.cpp Source/AutomationControls.cpp Source/TempoLane.cpp Source/MarkerLanes.cpp Source/ChordLane.cpp Source/ArrangementLane.cpp Source/PlaylistPanel.cpp Source/MonitorFxPanel.cpp Source/MarkerList.cpp Source/ChannelStrip.cpp Source/Mixer.cpp Source/RackEditor.cpp Source/RackEditorNodeView.cpp Source/PresetList.cpp Source/PluginList.cpp Source/Browser.cpp Source/VisibilityPanel.cpp Source/AudioFileList.cpp Source/RenderDialog.cpp Source/BounceDialog.cpp ${ASSISTANT_SOURCES} ${SCORE_PRINT_SOURCES})
    set_source_files_properties(Source/App.cpp Source/ProjectTabs.cpp Source/MainComponentSettings.cpp PROPERTIES COMPILE_DEFINITIONS "CLEF_VERSION=\"${PROJECT_VERSION}\"")
    target_link_libraries(ClefApp PRIVATE ComposerSession Composer::Style ClefScoreData)
    clef_bundle_verovio(ClefApp)
    clef_link_transcription(ClefApp)
    target_link_libraries(ClefApp PRIVATE "-framework PDFKit")
    if(APPLE)
        # Code the compiler emits as weak default-visibility definitions in spite of -fvisibility=hidden
        # (JUCE's CoreMidi helpers marked API_AVAILABLE above the deployment target, libc++ ABI-tagged
        # inlines, rpmalloc) is made local at link time, so dyld cannot coalesce it with a hosted plugin's copy.
        target_link_options(ClefApp PRIVATE "LINKER:-unexported_symbols_list,${CMAKE_SOURCE_DIR}/cmake/ClefApp.unexported")
        set_property(TARGET ClefApp APPEND PROPERTY LINK_DEPENDS "${CMAKE_SOURCE_DIR}/cmake/ClefApp.unexported")
    endif()
    if(BUILD_TESTING)
        if(APPLE)
            add_test(NAME AppSymbolVisibility
                COMMAND ${CMAKE_COMMAND} -DAPP_BINARY=$<TARGET_FILE:ClefApp> -P ${CMAKE_SOURCE_DIR}/cmake/CheckAppSymbolVisibility.cmake)
            set_tests_properties(AppSymbolVisibility PROPERTIES TIMEOUT 30)
        endif()
        juce_add_console_app(EngravingTests)
        target_sources(EngravingTests PRIVATE Tests/EngravingTests.cpp Source/MusicXml.cpp Source/ScoreTranscription.cpp)
        target_compile_features(EngravingTests PRIVATE cxx_std_20)
        target_include_directories(EngravingTests PRIVATE Source)
        target_compile_definitions(EngravingTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
            VEROVIO_RESOURCES="${VEROVIO_RESOURCES}")
        target_link_libraries(EngravingTests PRIVATE juce::juce_core verovio)
        add_test(NAME Engraving COMMAND EngravingTests)
        juce_add_console_app(ReleaseUpdateTests PRODUCT_NAME "Clef Release Update Tests")
        target_sources(ReleaseUpdateTests PRIVATE Tests/ReleaseUpdateTests.cpp)
        target_compile_features(ReleaseUpdateTests PRIVATE cxx_std_20)
        target_include_directories(ReleaseUpdateTests PRIVATE Source)
        target_compile_definitions(ReleaseUpdateTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 CLEF_VERSION="${PROJECT_VERSION}")
        target_link_libraries(ReleaseUpdateTests PRIVATE juce::juce_core juce::juce_events juce::juce_gui_basics Composer::Style)
        add_test(NAME ReleaseUpdate COMMAND ReleaseUpdateTests)
        set_tests_properties(ReleaseUpdate PROPERTIES TIMEOUT 30 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
    endif()
    add_dependencies(ClefApp clef-mcp)
    add_custom_command(TARGET ClefApp POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:clef-mcp>" "$<TARGET_FILE_DIR:ClefApp>/clef-mcp")
    if(APPLE)
        target_sources(ClefApp PRIVATE Source/AraKeyMonitor.mm) # D87: transport keys from an embedded plugin editor
    endif()
    if(BUILD_TESTING)
        juce_add_console_app(ProjectSessionTests PRODUCT_NAME "Composer Session Tests")
        target_sources(ProjectSessionTests PRIVATE Tests/ProjectSessionTests.cpp Source/Arrangement.cpp Source/ArrangementMenus.cpp Source/ArrangementTimelineHeaders.cpp Source/ArrangementTimelineLanes.cpp Source/ArrangementTimelineMouse.cpp Source/ArrangementTimelinePaint.cpp Source/ArrangementTimelineInline.cpp Source/ArrangementTimelineAudio.cpp Source/ArrangementTimelineRange.cpp Source/TransposeLane.cpp Source/AutomationLane.cpp Source/AutomationControls.cpp Source/TempoLane.cpp Source/MarkerLanes.cpp Source/ChordLane.cpp Source/ArrangementLane.cpp Source/PlaylistPanel.cpp Source/MonitorFxPanel.cpp Source/MarkerList.cpp Source/MainComponent.cpp Source/MainComponentTimelineMenus.cpp Source/MainComponentDocument.cpp Source/MainComponentTemplates.cpp Source/MainComponentImport.cpp Source/MainComponentMenus.cpp Source/MainComponentLayout.cpp Source/MainComponentAddTracks.cpp Source/MainComponentTabs.cpp Source/ProjectTabs.cpp Source/MainComponentRender.cpp Source/MainComponentSettings.cpp Source/MainComponentRecordingLatency.cpp Source/MainComponentTranscription.cpp Source/MainComponentStems.cpp Source/MainComponentOrchestra.cpp Source/OrchestraView.cpp Source/MainComponentClassify.cpp Source/MainComponentMeasure.cpp Source/MainComponentPlayhead.cpp Source/TranscriptionViews.cpp Source/JobStrip.cpp Source/StemSeparationViews.cpp Source/MainCommands.cpp Source/Commands.cpp Source/PianoRoll.cpp Source/MidiFunctionsDrawer.cpp Source/AudioEditorPanel.cpp Source/ChannelStrip.cpp Source/Mixer.cpp Source/RackEditor.cpp Source/RackEditorNodeView.cpp Source/PresetList.cpp Source/PluginList.cpp Source/Browser.cpp Source/VisibilityPanel.cpp Source/AudioFileList.cpp Source/RenderDialog.cpp Source/BounceDialog.cpp ${ASSISTANT_SOURCES} ${SCORE_PRINT_SOURCES})
        target_link_libraries(ProjectSessionTests PRIVATE ComposerSession Composer::Style ClefScoreData verovio "-framework PDFKit")
        target_compile_definitions(ProjectSessionTests PRIVATE VEROVIO_RESOURCES="${VEROVIO_RESOURCES}")
        target_compile_definitions(ProjectSessionTests PRIVATE CLEF_SOURCE_ROOT="${CMAKE_SOURCE_DIR}")
        if(APPLE)
            target_sources(ProjectSessionTests PRIVATE Source/AraKeyMonitor.mm)
        endif()
        add_test(NAME ProjectSession COMMAND ProjectSessionTests)
        add_dependencies(ProjectSessionTests clef-mcp)
        add_test(NAME Assistant COMMAND ProjectSessionTests --assistant $<TARGET_FILE:clef-mcp>)
        add_test(NAME SessionRecoveryUI COMMAND ProjectSessionTests --recovery-ui)
        add_test(NAME SessionRecoveryStorage COMMAND ProjectSessionTests --recovery-storage)
        add_test(NAME FastSave COMMAND ProjectSessionTests --fast-save)
        set_tests_properties(FastSave PROPERTIES TIMEOUT 90)
        set_tests_properties(ProjectSession PROPERTIES TIMEOUT 90)
        clef_link_transcription(ProjectSessionTests)
        add_test(NAME Transcription COMMAND ProjectSessionTests --transcription)
        add_test(NAME TranscriptionTempo COMMAND ProjectSessionTests --transcription-tempo) # D139
        set_tests_properties(TranscriptionTempo PROPERTIES TIMEOUT 120)
        add_test(NAME Classify COMMAND ProjectSessionTests --classify)
        add_test(NAME MeasureLevels COMMAND ProjectSessionTests --measure)
        set_tests_properties(MeasureLevels PROPERTIES TIMEOUT 300 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        # D139: transcribes with Dettato's exported networks, which CI does not have.
        add_test(NAME TranscriptionWeights COMMAND ProjectSessionTests --transcription-weights)
        set_tests_properties(TranscriptionWeights PROPERTIES LABELS needs-weights SKIP_RETURN_CODE 77 TIMEOUT 600
            ENVIRONMENT "CLEF_DETTATO_MODELS=${DETTATO_MODELS_DIR}")
        add_test(NAME Stems COMMAND ProjectSessionTests --stems) # D146
        set_tests_properties(Stems PROPERTIES TIMEOUT 180 ENVIRONMENT "CLEF_DEMUCS_MODELS=${DEMUCS_MODELS_DIR}")
        add_test(NAME StemsWeights COMMAND ProjectSessionTests --stems-weights)
        set_tests_properties(StemsWeights PROPERTIES LABELS needs-weights SKIP_RETURN_CODE 77 TIMEOUT 300
            ENVIRONMENT "CLEF_DEMUCS_MODELS=${DEMUCS_MODELS_DIR}")
        add_test(NAME Orchestra COMMAND ProjectSessionTests --orchestra)
        add_test(NAME OrchestraUI COMMAND ProjectSessionTests --orchestra-ui)
        set_tests_properties(Orchestra OrchestraUI PROPERTIES TIMEOUT 60)
        add_test(NAME ChordLane COMMAND ProjectSessionTests --chords)
        add_test(NAME TranspositionSession COMMAND ProjectSessionTests --transposition)
        add_test(NAME MidiFunctionsSession COMMAND ProjectSessionTests --midi-functions)
        set_tests_properties(ChordLane PROPERTIES TIMEOUT 60)
        set_tests_properties(TranspositionSession PROPERTIES TIMEOUT 120)
        add_test(NAME Quarantine COMMAND ProjectSessionTests --quarantine)
        add_test(NAME TrackKindsSession COMMAND ProjectSessionTests --track-kinds)
        set_tests_properties(TrackKindsSession PROPERTIES TIMEOUT 60)
        add_test(NAME AudioEditingSession COMMAND ProjectSessionTests --audio-editing)
        set_tests_properties(AudioEditingSession PROPERTIES TIMEOUT 90 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        # The window checks share the app's existing construction-time assertions, like the ProjectSession test.
        add_test(NAME AudioEditingUI COMMAND ProjectSessionTests --audio-editing-ui)
        set_tests_properties(AudioEditingUI PROPERTIES TIMEOUT 90)
        # E08: the load test at 100 tracks, 30 s of playback. It prints its numbers and fails only on a crash, a build,
        # save or open that does not finish, or silent output (Specs/E08-Load-Test.md). Larger scales run locally.
        add_test(NAME LoadTest100 COMMAND ProjectSessionTests --load-test 100 30 50 1)
        # About 3 minutes in a local Debug build (163 s after F07); the runner is slower.
        set_tests_properties(LoadTest100 PROPERTIES TIMEOUT 900)
        # D135: audio diagnostics from injected block timings, driver counts, resets and device changes.
        add_test(NAME AudioDiagnostics COMMAND ProjectSessionTests --audio-diagnostics)
        set_tests_properties(AudioDiagnostics PROPERTIES TIMEOUT 120)
        add_test(NAME RecordingLatency COMMAND ProjectSessionTests --recording-latency) # D137
        set_tests_properties(RecordingLatency PROPERTIES TIMEOUT 120)
        add_test(NAME RecordingLatencyUI COMMAND ProjectSessionTests --recording-latency-ui)
        set_tests_properties(RecordingLatencyUI PROPERTIES TIMEOUT 120)
        add_test(NAME PlayheadUI COMMAND ProjectSessionTests --playhead-ui) # D143
        set_tests_properties(PlayheadUI PROPERTIES TIMEOUT 120)
        add_test(NAME InterfaceScale COMMAND ProjectSessionTests --interface-scale) # D145
        set_tests_properties(InterfaceScale PROPERTIES TIMEOUT 120)
        add_test(NAME TrackIcons COMMAND ProjectSessionTests --track-icons) # D149
        add_test(NAME InstrumentOutputsUI COMMAND ProjectSessionTests --instrument-outputs-ui) # D150
        set_tests_properties(TrackIcons PROPERTIES TIMEOUT 120)
        set_tests_properties(InstrumentOutputsUI PROPERTIES TIMEOUT 120)
        add_test(NAME LinkedTracksUI COMMAND ProjectSessionTests --linked-tracks-ui) # D151
        set_tests_properties(LinkedTracksUI PROPERTIES TIMEOUT 120)
        add_test(NAME VisibilityPanelUI COMMAND ProjectSessionTests --visibility-panel-ui) # D153
        set_tests_properties(VisibilityPanelUI PROPERTIES TIMEOUT 90)
        add_test(NAME AudioDiagnosticsUI COMMAND ProjectSessionTests --audio-diagnostics-ui)
        set_tests_properties(AudioDiagnosticsUI PROPERTIES TIMEOUT 120)
        # E08: the composer's own template with the real device and plugins (CLEF_LOAD_TEMPLATE); 77 = skipped.
        add_test(NAME LoadTemplate COMMAND ProjectSessionTests --load-template 10)
        set_tests_properties(LoadTemplate PROPERTIES TIMEOUT 3600 SKIP_RETURN_CODE 77 LABELS needs-plugins)
        # D70: fades and crossfades; the session checks fail on any assertion, the window checks share the app's.
        # D111: two projects on one engine, the tab shell, closing, quit and reopen.
    add_test(NAME ProjectTabs COMMAND ProjectSessionTests --project-tabs)
    set_tests_properties(ProjectTabs PROPERTIES TIMEOUT 120)
    # D85: DAWproject export, schema validation (the pinned bitwig/dawproject checkout), import and refusals.
        add_test(NAME DawProject COMMAND ProjectSessionTests --dawproject ${CMAKE_SOURCE_DIR}/.dependencies/dawproject)
        set_tests_properties(DawProject PROPERTIES TIMEOUT 90 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        add_test(NAME AudioFadesSession COMMAND ProjectSessionTests --audio-fades)
        set_tests_properties(AudioFadesSession PROPERTIES TIMEOUT 60 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        add_test(NAME AudioFadesUI COMMAND ProjectSessionTests --audio-fades-ui)
        add_test(NAME SelectedTracksUI COMMAND ProjectSessionTests --selected-tracks-ui)
        set_tests_properties(SelectedTracksUI PROPERTIES TIMEOUT 90)
        add_test(NAME AudioTakesUI COMMAND ProjectSessionTests --audio-takes-ui)
        set_tests_properties(AudioFadesUI PROPERTIES TIMEOUT 90)
        # D71: part-edge time stretch; the session checks fail on any assertion, the window checks share the app's.
        add_test(NAME StretchSession COMMAND ProjectSessionTests --stretch)
        # D112: range selection and its edits in the session model; fails on any assertion.
        add_test(NAME RangeSelectionSession COMMAND ProjectSessionTests --range)
        set_tests_properties(RangeSelectionSession PROPERTIES TIMEOUT 90 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        # D113: the timeline selection and its edits in the session model; fails on any assertion.
        add_test(NAME TimelineSelectionSession COMMAND ProjectSessionTests --timeline)
        set_tests_properties(TimelineSelectionSession PROPERTIES TIMEOUT 90 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        # D75: stretch modes in the session model; fails on any assertion.
        add_test(NAME StretchModesSession COMMAND ProjectSessionTests --stretch-modes)
        add_test(NAME StretchModesUI COMMAND ProjectSessionTests --stretch-modes-ui)
        set_tests_properties(StretchModesUI PROPERTIES TIMEOUT 90)
        set_tests_properties(StretchModesSession PROPERTIES TIMEOUT 90 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        set_tests_properties(StretchSession PROPERTIES TIMEOUT 90 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        # D73: audio quantise; the session checks fail on any assertion.
        add_test(NAME AudioQuantiseSession COMMAND ProjectSessionTests --audio-quantise)
        set_tests_properties(AudioQuantiseSession PROPERTIES TIMEOUT 120 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        add_test(NAME AudioQuantiseUI COMMAND ProjectSessionTests --audio-quantise-ui)
        set_tests_properties(AudioQuantiseUI PROPERTIES TIMEOUT 120)
        add_test(NAME AudioProcessSession COMMAND ProjectSessionTests --audio-process)
        set_tests_properties(AudioProcessSession PROPERTIES TIMEOUT 90 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        add_test(NAME AudioProcessUI COMMAND ProjectSessionTests --audio-process-ui)
        add_test(NAME GainCurveUI COMMAND ProjectSessionTests --gain-curve-ui)
        add_test(NAME GlueUI COMMAND ProjectSessionTests --glue-ui) # D79
        add_test(NAME RenderUI COMMAND ProjectSessionTests --render-ui) # D80
        add_test(NAME FreezeUI COMMAND ProjectSessionTests --freeze-ui) # D81
        add_test(NAME DisableUI COMMAND ProjectSessionTests --disable-ui) # D83
        add_test(NAME BounceUI COMMAND ProjectSessionTests --bounce-ui) # D82
        add_test(NAME MergeUI COMMAND ProjectSessionTests --merge-ui) # D127
        set_tests_properties(RenderUI PROPERTIES TIMEOUT 180)
        set_tests_properties(GlueUI PROPERTIES TIMEOUT 120)
        set_tests_properties(AudioProcessUI PROPERTIES TIMEOUT 120)
        # D112: the range gestures and commands in the window; the session checks fail on any assertion, the window
        # checks share the app's.
        # D86: the score lane in the MIDI editor; fails on any assertion.
        add_test(NAME ScoreLane COMMAND ProjectSessionTests --score-lane)
        set_tests_properties(ScoreLane PROPERTIES TIMEOUT 90)
        add_test(NAME MusicXml COMMAND ProjectSessionTests --musicxml)
        set_tests_properties(MusicXml PROPERTIES TIMEOUT 90)
        # D120: the printed score and its window.
        add_test(NAME ScorePrint COMMAND ProjectSessionTests --score-print)
        set_tests_properties(ScorePrint PROPERTIES TIMEOUT 180)
        add_test(NAME RangeSelectionUI COMMAND ProjectSessionTests --range-ui)
        set_tests_properties(RangeSelectionUI PROPERTIES TIMEOUT 90)
        # D113: the ruler gesture and the commands in the window.
        add_test(NAME TimelineSelectionUI COMMAND ProjectSessionTests --timeline-ui)
        set_tests_properties(TimelineSelectionUI PROPERTIES TIMEOUT 90)
        # Two Melodynes at once can fail to read the preferences they share and stop on an alert: RESOURCE_LOCK melodyne.
        # D87: ARA in the window. 77 = Melodyne not installed: the live checks are skipped, never passed.
        add_test(NAME AraUI COMMAND ProjectSessionTests --ara-ui)
        set_tests_properties(AraUI PROPERTIES TIMEOUT 240 SKIP_RETURN_CODE 77 LABELS needs-melodyne RESOURCE_LOCK melodyne)
        # D123: the track ARA slot in the window; the loaded half needs Melodyne.
        add_test(NAME TrackAraUI COMMAND ProjectSessionTests --track-ara-ui)
        set_tests_properties(TrackAraUI PROPERTIES TIMEOUT 120)
        add_test(NAME TrackAraUIMelodyne COMMAND ProjectSessionTests --track-ara-ui-melodyne)
        set_tests_properties(TrackAraUIMelodyne PROPERTIES TIMEOUT 240 SKIP_RETURN_CODE 77 LABELS needs-melodyne RESOURCE_LOCK melodyne)
        add_test(NAME StretchUI COMMAND ProjectSessionTests --stretch-ui)
        set_tests_properties(StretchUI PROPERTIES TIMEOUT 90)
        # D104: slip editing; the session checks fail on any assertion.
        add_test(NAME SlipSession COMMAND ProjectSessionTests --slip)
        set_tests_properties(SlipSession PROPERTIES TIMEOUT 90 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        add_test(NAME SlipUI COMMAND ProjectSessionTests --slip-ui)
        set_tests_properties(SlipUI PROPERTIES TIMEOUT 90)
        # D105: sample zoom; the window checks share the app's construction-time assertions.
        add_test(NAME SampleZoomUI COMMAND ProjectSessionTests --sample-zoom)
        set_tests_properties(SampleZoomUI PROPERTIES TIMEOUT 90)
        add_test(NAME Templates COMMAND ProjectSessionTests --templates)
        set_tests_properties(Templates PROPERTIES TIMEOUT 120 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        add_test(NAME ImportSession COMMAND ProjectSessionTests --import-session) # D148
        set_tests_properties(ImportSession PROPERTIES TIMEOUT 90 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        add_test(NAME FileImports COMMAND ProjectSessionTests --file-imports)
        set_tests_properties(FileImports PROPERTIES TIMEOUT 30 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        add_test(NAME D63Provenance COMMAND ProjectSessionTests --d63-provenance)
        set_tests_properties(D63Provenance PROPERTIES TIMEOUT 30)
        add_test(NAME D63Directions COMMAND ProjectSessionTests --d63-directions)
        set_tests_properties(D63Directions PROPERTIES TIMEOUT 30)
        add_test(NAME D63Playback COMMAND ProjectSessionTests --d63-playback)
        set_tests_properties(D63Playback PROPERTIES TIMEOUT 60)
        add_test(NAME PartSelection COMMAND ProjectSessionTests --part-selection)
        set_tests_properties(PartSelection PROPERTIES TIMEOUT 60)
        add_test(NAME D63Lanes COMMAND ProjectSessionTests --d63-lanes)
        set_tests_properties(D63Lanes PROPERTIES TIMEOUT 30)
        # F13: the channel stages' smoothing ownership. JUCE and Tracktion only, so a ThreadSanitizer build of this
        # target alone stays small (Evidence/F13-DSP-Control-Ownership.md).
        juce_add_console_app(DspControlTests PRODUCT_NAME "Clef DSP Control Tests")
        target_sources(DspControlTests PRIVATE Tests/DspControlTests.cpp)
        target_compile_features(DspControlTests PRIVATE cxx_std_20)
        target_include_directories(DspControlTests PRIVATE Source
            "${JUCE_SOURCE_DIR}/modules/juce_audio_processors_headless/format_types/VST3_SDK")
        target_compile_definitions(DspControlTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1 TRACKTION_LOG_ENABLED=0)
        target_link_libraries(DspControlTests PRIVATE tracktion::tracktion_core tracktion::tracktion_engine tracktion::tracktion_graph)
        add_test(NAME DspControl COMMAND DspControlTests)
        set_tests_properties(DspControl PROPERTIES TIMEOUT 120 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        # F14: Monitor FX route handoff to the device callback. JUCE, Tracktion and MonitorFx only, so a
        # ThreadSanitizer build of this target alone stays small (Evidence/F14-Monitor-FX-Publication.md).
        juce_add_console_app(MonitorFxPublicationTests PRODUCT_NAME "Clef Monitor FX Publication Tests")
        target_sources(MonitorFxPublicationTests PRIVATE Tests/MonitorFxPublicationTests.cpp Source/MonitorFx.cpp)
        target_compile_features(MonitorFxPublicationTests PRIVATE cxx_std_20)
        target_include_directories(MonitorFxPublicationTests PRIVATE Source
            "${JUCE_SOURCE_DIR}/modules/juce_audio_processors_headless/format_types/VST3_SDK")
        target_compile_definitions(MonitorFxPublicationTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1 TRACKTION_LOG_ENABLED=0)
        target_link_libraries(MonitorFxPublicationTests PRIVATE tracktion::tracktion_core tracktion::tracktion_engine tracktion::tracktion_graph)
        add_test(NAME MonitorFxPublication COMMAND MonitorFxPublicationTests)
        set_tests_properties(MonitorFxPublication PROPERTIES TIMEOUT 120 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        # Tracktion graph player: a node is queued once per block even when a pool thread dequeues early
        # (cmake/TracktionMidiSafety.cmake). JUCE and tracktion_graph only.
        juce_add_console_app(NodePlayerQueueTests PRODUCT_NAME "Clef Node Player Queue Tests")
        target_sources(NodePlayerQueueTests PRIVATE Tests/NodePlayerQueueTests.cpp Source/WorkerInterval.mm)
        # JUCE's modules see workgroups as Objective-C objects, which changes the names of its functions that take one.
        set_source_files_properties(Tests/NodePlayerQueueTests.cpp PROPERTIES COMPILE_OPTIONS "-xobjective-c++")
        target_compile_features(NodePlayerQueueTests PRIVATE cxx_std_20)
        target_compile_definitions(NodePlayerQueueTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
        target_link_libraries(NodePlayerQueueTests PRIVATE tracktion::tracktion_core tracktion::tracktion_graph)
        add_test(NAME NodePlayerQueue COMMAND NodePlayerQueueTests)
        set_tests_properties(NodePlayerQueue PROPERTIES TIMEOUT 60 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        # F15: part gain curve lifetime. JUCE, Tracktion and the gain curve model only, so address and thread
        # sanitizer builds of this target alone stay small (Evidence/F15-Gain-Curve-Lifetime.md).
        juce_add_console_app(PartGainLifetimeTests PRODUCT_NAME "Clef Part Gain Lifetime Tests")
        target_sources(PartGainLifetimeTests PRIVATE Tests/PartGainLifetimeTests.cpp Source/GainCurve.cpp Source/AudioQuantise.cpp)
        target_compile_features(PartGainLifetimeTests PRIVATE cxx_std_20)
        target_include_directories(PartGainLifetimeTests PRIVATE Source
            "${JUCE_SOURCE_DIR}/modules/juce_audio_processors_headless/format_types/VST3_SDK")
        target_compile_definitions(PartGainLifetimeTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1 TRACKTION_LOG_ENABLED=0)
        target_link_libraries(PartGainLifetimeTests PRIVATE tracktion::tracktion_core tracktion::tracktion_engine tracktion::tracktion_graph)
        add_test(NAME PartGainLifetime COMMAND PartGainLifetimeTests)
        set_tests_properties(PartGainLifetime PROPERTIES TIMEOUT 120 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        # Out-of-process plugin scan timeout, crash retry, clean cancel and serialization.
        juce_add_console_app(PluginScanTests PRODUCT_NAME "Clef Plugin Scan Tests")
        target_sources(PluginScanTests PRIVATE Tests/PluginScanTests.cpp Source/PluginScanGuard.cpp)
        target_compile_features(PluginScanTests PRIVATE cxx_std_20)
        target_include_directories(PluginScanTests PRIVATE Source
            "${JUCE_SOURCE_DIR}/modules/juce_audio_processors_headless/format_types/VST3_SDK")
        target_compile_definitions(PluginScanTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1 TRACKTION_LOG_ENABLED=0)
        target_link_libraries(PluginScanTests PRIVATE tracktion::tracktion_core tracktion::tracktion_engine tracktion::tracktion_graph)
        add_test(NAME PluginScan COMMAND PluginScanTests)
        set_tests_properties(PluginScan PROPERTIES TIMEOUT 60 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        juce_add_console_app(TransportTests PRODUCT_NAME "Composer Transport Tests")
        target_sources(TransportTests PRIVATE Tests/TransportTests.cpp Tests/TrackStatePlaybackTests.cpp Source/PianoRoll.cpp Source/AutomationLane.cpp Source/MarkerLanes.cpp Source/ChordLane.cpp)
        target_include_directories(TransportTests PRIVATE "${CMAKE_BINARY_DIR}/ComposerTracktion") # D150: the patched mute state
        target_link_libraries(TransportTests PRIVATE ComposerSession Composer::Style ClefScoreData)
        add_test(NAME Transport COMMAND TransportTests)
        add_test(NAME PlaybackStartup COMMAND TransportTests --play-startup)
        add_test(NAME LiveInputLatency COMMAND TransportTests --live-latency)
        add_test(NAME LiveChanges COMMAND TransportTests --live-changes)
        add_test(NAME PlaylistTiming COMMAND TransportTests --playlist-timing)
        set_tests_properties(PlaylistTiming PROPERTIES TIMEOUT 60 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure"
            LABELS needs-realtime)
        add_test(NAME TrackKinds COMMAND TransportTests --track-kinds)
        add_test(NAME AudioEditingPlayback COMMAND TransportTests --audio-editing)
        add_test(NAME AudioFadesPlayback COMMAND TransportTests --audio-fades)
        add_test(NAME StretchPlayback COMMAND TransportTests --stretch)
        add_test(NAME AudioQuantisePlayback COMMAND TransportTests --audio-quantise)
        set_tests_properties(AudioQuantisePlayback PROPERTIES TIMEOUT 120 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        # D75: every stretch mode rendered (attack timing, pitch); fails on any assertion.
        add_test(NAME StretchModesPlayback COMMAND TransportTests --stretch-modes)
        set_tests_properties(StretchModesPlayback PROPERTIES TIMEOUT 120 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        add_test(NAME TranspositionPlayback COMMAND TransportTests --transposition)
        set_tests_properties(TranspositionPlayback PROPERTIES TIMEOUT 120 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        add_test(NAME AudioProcessPlayback COMMAND TransportTests --audio-process)
        add_test(NAME GainCurvePlayback COMMAND TransportTests --gain-curve)
        # D79: glue renders. Undoing a part with region automation meets a Tracktion assertion (as Delete does).
        add_test(NAME GluePlayback COMMAND TransportTests --glue)
        set_tests_properties(GluePlayback PROPERTIES TIMEOUT 120)
        # D80: render, mixdown and stems; fails on any assertion.
        add_test(NAME RenderPlayback COMMAND TransportTests --render)
        set_tests_properties(RenderPlayback PROPERTIES TIMEOUT 300 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        # D81: freeze and unfreeze; fails on any assertion.
        # D141, D59.4: the IR Loader's response and an automated morph in offline renders; fails on any assertion.
        add_test(NAME OfflineEffectsPlayback COMMAND TransportTests --offline-effects)
        set_tests_properties(OfflineEffectsPlayback PROPERTIES TIMEOUT 300 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        # D59: a rack brought back by undo or redo plays again; fails on any assertion (the EditItem patch).
        add_test(NAME RackUndoPlayback COMMAND TransportTests --rack-undo)
        set_tests_properties(RackUndoPlayback PROPERTIES TIMEOUT 300 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        add_test(NAME FreezePlayback COMMAND TransportTests --freeze)
        set_tests_properties(FreezePlayback PROPERTIES TIMEOUT 300 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        add_test(NAME InstrumentOutputs COMMAND TransportTests --instrument-outputs)
        set_tests_properties(InstrumentOutputs PROPERTIES TIMEOUT 300 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        # D151: MIDI tracks linked to the instrument of another track; fails on any assertion.
        add_test(NAME LinkedTracks COMMAND TransportTests --linked-tracks)
        set_tests_properties(LinkedTracks PROPERTIES TIMEOUT 300 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        # D83: disable and enable tracks; fails on any assertion.
        add_test(NAME DisablePlayback COMMAND TransportTests --disable)
        set_tests_properties(DisablePlayback PROPERTIES TIMEOUT 300 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        # F17: muted hosted instruments during live playback; fails on any assertion.
        add_test(NAME InstrumentRecallPlayback COMMAND TransportTests --instrument-recall)
        set_tests_properties(InstrumentRecallPlayback PROPERTIES TIMEOUT 300 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        # E11: sample-rate conversion and metering against analytic references; fails on any assertion.
        add_test(NAME ConversionMetering COMMAND TransportTests --conversion)
        set_tests_properties(ConversionMetering PROPERTIES TIMEOUT 900 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        # E12: summing precision and automation timing; fails on any assertion.
        add_test(NAME MixAccuracy COMMAND TransportTests --mix-accuracy)
        set_tests_properties(MixAccuracy PROPERTIES TIMEOUT 900 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        # F18: invalid plugin output is contained offline and live; fails on any assertion.
        add_test(NAME InvalidSamplesPlayback COMMAND TransportTests --invalid-samples)
        set_tests_properties(InvalidSamplesPlayback PROPERTIES TIMEOUT 300 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        # D82: bounce in place; fails on any assertion.
        add_test(NAME BouncePlayback COMMAND TransportTests --bounce)
        set_tests_properties(BouncePlayback PROPERTIES TIMEOUT 300 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        # D127: mono merge and track inputs; fails on any assertion.
        add_test(NAME MergePlayback COMMAND TransportTests --merge)
        set_tests_properties(MergePlayback PROPERTIES TIMEOUT 300 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        add_test(NAME TrackInput COMMAND TransportTests --track-input)
        set_tests_properties(TrackInput PROPERTIES TIMEOUT 300 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        # D106: audio recording to disk through the hosted software device; fails on any assertion.
        add_test(NAME AudioRecording COMMAND TransportTests --audio-recording)
        add_test(NAME SessionRecovery COMMAND TransportTests --session-recovery)
        set_tests_properties(SessionRecovery PROPERTIES TIMEOUT 90)
        add_test(NAME AudioTakes COMMAND TransportTests --audio-takes)
        set_tests_properties(AudioRecording PROPERTIES TIMEOUT 120 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        # D87: ARA parts through Melodyne. 77 = Melodyne not installed: reported as skipped, never as passed.
        add_test(NAME AraPlayback COMMAND TransportTests --ara)
        set_tests_properties(AraPlayback PROPERTIES TIMEOUT 300 SKIP_RETURN_CODE 77 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure"
            LABELS needs-melodyne RESOURCE_LOCK melodyne)
        # D123: the track ARA slot with any VST3 ARA plugin (Melodyne required; VocAlign and RePitch when installed).
        add_test(NAME TrackAra COMMAND TransportTests --track-ara)
        set_tests_properties(TrackAra PROPERTIES TIMEOUT 300 SKIP_RETURN_CODE 77 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure"
            LABELS needs-melodyne RESOURCE_LOCK melodyne)
        set_tests_properties(AudioProcessPlayback PROPERTIES TIMEOUT 90 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        set_tests_properties(StretchPlayback PROPERTIES TIMEOUT 90 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        set_tests_properties(AudioFadesPlayback PROPERTIES TIMEOUT 60 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        set_tests_properties(AudioEditingPlayback PROPERTIES TIMEOUT 60 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        set_tests_properties(TrackKinds PROPERTIES TIMEOUT 60 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        # F06: ~27 s alone, so 60 s leaves room under ctest -j; any JUCE/Tracktion assertion fails the run.
        set_tests_properties(Transport PROPERTIES TIMEOUT 60 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
        set_tests_properties(PlaybackStartup PROPERTIES TIMEOUT 30 FAIL_REGULAR_EXPRESSION "JUCE Assertion failure")
    endif()
endif()
