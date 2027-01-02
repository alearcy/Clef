#include "ProjectPackage.h"
#include "NoteGestures.h"
#include "NotePreview.h"
#include "InlineNotes.h"
#include "VelocityEntry.h"
#include "Arrangement.h"
#include "MainComponent.h"
#include "TrackFilter.h"
#include "SettingsPanel.h"
#include "HostedInstrumentChecks.h"
#include "QuarantineChecks.h"
#include "LibrarySnapshotChecks.h"
namespace composer { struct StartupStorageChecks { static juce::PropertiesFile& properties(ProjectSession& s) { return s.engine->getPropertyStorage().getPropertiesFile(); }
    static juce::Result checkpoint(ProjectSession& s) { return s.writeRecoveryCheckpoint(); }
    static void expireRecovery(ProjectSession& s) { s.recoveryDue = 1; }
    static void waitRecovery(ProjectSession& s) { s.waitForRecoveryWorker(false); } }; }
#include <iostream>
#include <limits>
#include <stdexcept>

namespace composer
{
struct ArrangementChecks
{
    static void rename(Arrangement& a, const juce::ValueTree& track) { a.renameTrack(track); }
    static juce::PopupMenu heights(const Arrangement& a, const juce::ValueTree& track) { return a.heightMenu(track); }
    static juce::PopupMenu menu(const Arrangement& a, const juce::ValueTree& part) { return a.partMenu(part); }
    static juce::PopupMenu trackMenu(const Arrangement& a, const juce::ValueTree& track) { return a.trackMenu(track); }
    static void act(Arrangement& a, int action, const juce::ValueTree& part, const juce::ValueTree& track = {}, double start = 0)
    { a.performPartAction(action, part, track, start); }
};
}
using namespace composer;
void require(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}

#include "CommandChecks.h"
#include "TrackHeightChecks.h"
#include "TrackSearchChecks.h"
#include "TrackRenameChecks.h"
#include "TrackStateChecks.h"
#include "UIPerformanceChecks.h"
#include "LoadTestChecks.h"
#include "AudioDiagnosticsChecks.h"
#include "RecordingLatencyChecks.h"
#include "RecordingLatencyUIChecks.h"
#include "AudioDiagnosticsUIChecks.h"
#include "TrackColourChecks.h"
#include "PartRenameChecks.h"
#include "TrackRoutingChecks.h"
#include "TrackCreationChecks.h"
#include "TrackKindChecks.h"
#include "SidechainChecks.h"
#include "BuiltinFxChecks.h"
#include "RackChecks.h"
#include "RackMidiChecks.h"
#include "RackPerformanceChecks.h"
#include "D63ProvenanceProbe.h"
#include "ArticulationDirectionChecks.h"
#include "ArticulationPlaybackChecks.h"
#include "ArticulationAdvanceChecks.h"
#include "ArticulationSendsChecks.h"
#include "RackModulationChecks.h"
#include "RackPresetChecks.h"
#include "BrowserChecks.h"
#include "TrackFoldersChecks.h"
#include "ArrangementStateChecks.h"
#include "MixerChecks.h"
#include "ChannelStripChecks.h"
#include "ChromeAndToolsChecks.h"
#include "DocumentViewChecks.h"
#include "MasterTrackChecks.h"
#include "MidiChaseChecks.h"
#include "ControllerLaneChecks.h"
#include "MeterChecks.h"
#include "GridChecks.h"
#include "TempoTrackChecks.h"
#include "TimecodeChecks.h"
#include "MarkerChecks.h"
#include "DawProjectChecks.h"
#include "ProjectTabChecks.h"
#include "ChordChecks.h"
#include "OrchestraChecks.h"
#include "OrchestraUIChecks.h"
#include "TranspositionChecks.h"
#include "LocatorChecks.h"
#include "MultiPartChecks.h"
#include "FitViewChecks.h"
#include "InlineEditingChecks.h"
#include "MenuAnchorChecks.h"
#include "../Source/ChannelMutePlugin.h"
#include "AutomationChecks.h"
#include "ArticulationLaneChecks.h"
#include "ScoreLaneChecks.h"
#include "MusicXmlChecks.h"
#include "ScorePrintChecks.h"
#include "TakesChecks.h"
#include "FileImportChecks.h"
#include "DocumentStateChecks.h"
#include "AudioEditingChecks.h"
#include "AudioEditingUIChecks.h"
#include "VisibilityPanelUIChecks.h"
#include "AudioFadeChecks.h"
#include "AudioFadeUIChecks.h"
#include "SelectedTracksUIChecks.h"
#include "AudioTakesUIChecks.h"
#include "StretchChecks.h"
#include "RangeSelectionChecks.h"
#include "RangeSelectionUIChecks.h"
#include "TimelineSelectionChecks.h"
#include "TimelineSelectionUIChecks.h"
#include "AudioQuantiseChecks.h"
#include "AudioQuantiseUIChecks.h"
#include "StretchUIChecks.h"
#include "StretchModeChecks.h"
#include "StretchModeUIChecks.h"
#include "SlipChecks.h"
#include "SampleZoomChecks.h"
#include "AudioProcessChecks.h"
#include "AudioProcessUIChecks.h"
#include "GainCurveUIChecks.h"
#include "AraUIChecks.h"
#include "TrackAraUIChecks.h"
#include "GlueUIChecks.h"
#include "RenderUIChecks.h"
#include "FreezeUIChecks.h"
#include "DisableUIChecks.h"
#include "BounceUIChecks.h"
#include "MergeUIChecks.h"
#include "StemChecks.h"
#include "StepInput.h"
#include "MidiFunctionChecks.h"
#include "AssistantChecks.h"
#include "TemplateChecks.h"
#include "ImportSessionChecks.h"
#include "TranscriptionChecks.h"
#include "OrchestraAudioChecks.h"
#include "OrchestraExpressionChecks.h"
#include "TempoChecks.h"
#include "ClassifyChecks.h"
#include "MeasureChecks.h"
#include "PlayheadUIChecks.h"
#include "InterfaceScaleChecks.h"
#include "TrackIconChecks.h"
#include "InstrumentOutputUIChecks.h"
#include "LinkedTrackUIChecks.h"
#if ! JUCE_WINDOWS
 #include <sys/stat.h>
#endif

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI initialiseJuce;
    // UI13: the checks never run the message loop, so a transition would stay where it started.
    composer::style::motion::setEnabled(false);
    const auto directory = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("ComposerSessionTests-" + juce::Uuid().toString());
    try
    {
        if (argc > 1 && juce::String(argv[1]) == "--templates")
        {
            composer::checkTemplates(directory);
            composer::checkTemplateTools(directory);
            directory.deleteRecursively();
            std::cout << "PASS: D110 project templates and tools\n";
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--import-session")
        {
            composer::ImportSessionChecks::run(directory, argc > 2 ? juce::File(argv[2]) : juce::File());
            directory.deleteRecursively();
            std::cout << "PASS: D148 import from another session\n";
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--project-tabs")
        {
            composer::ProjectTabChecks::check(directory);
            directory.deleteRecursively();
            std::cout << "PASS: D111 project tabs\n";
            return 0;
        }
        if (argc > 2 && juce::String(argv[1]) == "--dawproject")
        {
            composer::DawProjectChecks::run(directory, juce::File(argv[2]));
            directory.deleteRecursively();
            std::cout << "PASS: D85 DAWproject import and export\n";
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--file-imports")
        {
            composer::checkFileImports(directory);
            composer::checkDocumentState(directory);
            {
                // A project above the preset limit (plugin, ARA and impulse-response state) saves, reopens and has a recovery copy.
                const auto payload = juce::String::repeatedString("x", 70 * 1024 * 1024);
                const auto document = directory.getChildFile("Large.clefproject");
                ProjectSession large(directory.getChildFile("LargeSettings"));
                tracktion::Engine::getEngines().getLast()->getActiveEdits().getEdits()[0]->state.setProperty("composerTestPayload", payload, nullptr);
                require(composer::StartupStorageChecks::checkpoint(large).wasOk()
                        && recovery::available(large.recoveryDirectory()).size() == 1, "A large project has a recovery copy that can be read back");
                require(large.save(document).wasOk() && projectPackage::editFile(document).getSize() > documentXml::maximumPresetBytes
                        && !large.isModified(), "A large project saves");
                ProjectSession reopened(directory.getChildFile("LargeReopened"));
                const auto result = reopened.open(document);
                require(result.wasOk() && tracktion::Engine::getEngines().getLast()->getActiveEdits().getEdits()[0]->state["composerTestPayload"].toString() == payload,
                        ("A large project reopens with its state: " + result.getErrorMessage()).toRawUTF8());
            }
            directory.deleteRecursively();
            std::cout << "PASS: untrusted file imports\n";
            return 0;
        }
        if (argc > 2 && juce::String(argv[1]) == "--assistant")
        {
            composer::checkAssistant(directory, juce::File(argv[2]));
            if (argc > 3) composer::renderAssistant(directory, juce::File(argv[3]));
            directory.deleteRecursively();
            std::cout << "PASS: D89 assistant and MCP checks\n";
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--fast-save")
        {
            checkHostedInstrument(directory.getChildFile("Hosted"), false);
            // F20: verify selective flush, periodic autosave background worker, and cancellation on manual save
            // with 20 simulated heavy external plugins (each taking 10 ms and writing 128 KB of state).
            struct HeavyInstrument : HeldNoteInstrument
            {
                std::atomic<int> heavyDelayMs { 10 };
                size_t payloadBytes = 128 * 1024;
                void getStateInformation(juce::MemoryBlock& block) override
                {
                    ++stateReads;
                    if (const int ms = heavyDelayMs.load(); ms > 0) juce::Thread::sleep(ms);
                    block.setSize(sizeof(float) + payloadBytes, true);
                    const auto value = gain->get();
                    std::memcpy(block.getData(), &value, sizeof(value));
                }
                void setStateInformation(const void* data, int size) override
                {
                    if (size >= static_cast<int>(sizeof(float)))
                    {
                        float value = 0.5f;
                        std::memcpy(&value, data, sizeof(value));
                        gain->setValue(value);
                    }
                }
            };
            ProjectSession session(directory.getChildFile("FastSaveStorage"));
            auto& engine = *tracktion::Engine::getEngines().getLast();
            std::vector<HeavyInstrument*> instances;
            engine.getPluginManager().createPluginInstance = [&](const juce::PluginDescription& description, double, int, juce::String&)
                -> std::unique_ptr<juce::AudioPluginInstance>
            {
                if (description.name != "D08 test instrument") return {};
                auto inst = std::make_unique<HeavyInstrument>();
                instances.push_back(inst.get());
                return inst;
            };
            juce::PluginDescription description;
            HeldNoteInstrument().fillInPluginDescription(description);
            require(session.setOpenPluginOnLoad(false).wasOk(), "F20: disable auto-open plugin windows");
            constexpr int count = 20;
            for (int i = 0; i < count; ++i)
            {
                if (i > 0) require(session.addTrack().wasOk(), "F20: add track");
                require(session.selectTrack(i) && session.loadInstrument(description).wasOk(), "F20: load heavy instrument");
            }
            require(static_cast<int>(instances.size()) == count, "F20: all 20 heavy instruments created");
            const auto totalReads = [&]
            {
                int sum = 0;
                for (auto* inst : instances) sum += inst->stateReads.load();
                return sum;
            };
            const auto resetReads = [&] { for (auto* inst : instances) inst->stateReads = 0; };
            const auto project = directory.getChildFile("Heavy20.clefproject");
            resetReads();
            const auto tInitial = juce::Time::getMillisecondCounterHiRes();
            require(session.save(project).wasOk() && !session.isModified(), "F20: initial save of 20 heavy instruments");
            const auto initialMs = juce::Time::getMillisecondCounterHiRes() - tInitial;
            require(totalReads() == count, "F20: initial save flushes all 20 newly created instruments once");

            // Add a MIDI note (no plugin touched) and save again: 0 plugin flushes.
            std::vector<juce::ValueTree> notes;
            require(session.selectTrack(0) && session.addNotes({ { 0, 1, 60, 90 } }, notes).wasOk(), "F20: edit MIDI note");
            resetReads();
            const auto tFast = juce::Time::getMillisecondCounterHiRes();
            require(session.save(project).wasOk() && !session.isModified(), "F20: fast manual save after MIDI edit");
            const auto fastSaveMs = juce::Time::getMillisecondCounterHiRes() - tFast;
            require(totalReads() == 0, "F20: manual save skips all 20 untouched heavy plugins");

            // Periodic autosave after MIDI edit: 0 plugin flushes on message thread, valid checkpoint in background.
            require(session.addNotes({ { 1, 1, 62, 90 } }, notes).wasOk(), "F20: edit MIDI before periodic autosave");
            resetReads();
            StartupStorageChecks::expireRecovery(session);
            const auto tAuto = juce::Time::getMillisecondCounterHiRes();
            require(session.pollRecovery().isEmpty(), "F20: trigger periodic autosave");
            const auto autoMessageThreadMs = juce::Time::getMillisecondCounterHiRes() - tAuto;
            require(totalReads() == 0, "F20: periodic autosave skips all 20 untouched heavy plugins");
            StartupStorageChecks::waitRecovery(session);
            require(session.pollRecovery().isEmpty(), "F20: collect periodic autosave result");
            require(recovery::available(session.recoveryDirectory()).size() == 1, "F20: periodic autosave published valid checkpoint");

            // Manual save while a periodic autosave is in flight cancels the worker cleanly and retires recovery.
            require(session.addNotes({ { 2, 1, 64, 90 } }, notes).wasOk(), "F20: edit MIDI before overlapping save");
            StartupStorageChecks::expireRecovery(session);
            require(session.pollRecovery().isEmpty(), "F20: start background autosave");
            require(session.save(project).wasOk() && !session.isModified(), "F20: manual save cancels in-flight autosave");
            require(recovery::available(session.recoveryDirectory()).empty(), "F20: recovery retired after manual save");

            // Open 1 plugin editor, edit its state, close editor: periodic autosave flushes ONLY that 1 plugin once;
            // subsequent autosave and manual save flush 0 plugins, and reopen preserves the edited gain.
            auto& edit = *engine.getActiveEdits().getEdits().getLast();
            auto* firstPlugin = tracktion::getAudioTracks(edit)[0]->pluginList.findFirstPluginOfType<tracktion::ExternalPlugin>();
            require(firstPlugin != nullptr, "F20: locate first external plugin");
            firstPlugin->showWindowExplicitly();
            instances[0]->gain->setValue(0.91f);
            firstPlugin->windowState->closeWindowExplicitly();
            resetReads();
            StartupStorageChecks::expireRecovery(session);
            require(session.pollRecovery().isEmpty(), "F20: autosave detects closed edited plugin via sync");
            StartupStorageChecks::waitRecovery(session);
            require(session.isModified() && instances[0]->stateReads.load() == 1 && totalReads() == 1,
                "F20: autosave flushes closed edited plugin once without double flush");
            resetReads();
            StartupStorageChecks::expireRecovery(session);
            require(session.pollRecovery().isEmpty(), "F20: second autosave tick");
            StartupStorageChecks::waitRecovery(session);
            require(totalReads() == 0, "F20: second autosave does not re-flush already-flushed closed plugin");
            require(session.save(project).wasOk() && totalReads() == 0, "F20: manual save does not re-flush already-flushed closed plugin");

            instances.clear();
            require(session.open(project).wasOk() && static_cast<int>(instances.size()) == count, "F20: reopen 20-plugin project");
            require(std::abs(instances[0]->gain->get() - 0.91f) < 0.001f, "F20: edited plugin state survived fast save and reopen");
            engine.getPluginManager().createPluginInstance = {};
            directory.deleteRecursively();
            std::cout << "PASS: F20 fast save and autosave (initial 20-plugin save=" << initialMs
                      << " ms, untouched save=" << fastSaveMs
                      << " ms, periodic autosave message thread=" << autoMessageThreadMs << " ms)\n";
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--recovery-storage")
        {
            HeldNoteInstrument* processor = nullptr;
            ProjectSession session(directory.getChildFile("RecoveryStorage"));
            auto& engine = *tracktion::Engine::getEngines()[0];
            auto& device = engine.getDeviceManager().getHostedAudioDeviceInterface();
            tracktion::HostedAudioDeviceInterface::Parameters parameters;
            parameters.inputChannels = 2; parameters.outputChannels = 2;
            parameters.sampleRate = 48000; parameters.blockSize = 128;
            device.initialise(parameters);
            device.prepareToPlay(parameters.sampleRate, parameters.blockSize);
            require(session.initialisePlayback().wasOk(), "Start the software device");
            engine.getPluginManager().createPluginInstance = [&](const juce::PluginDescription& description, double, int, juce::String&)
                -> std::unique_ptr<juce::AudioPluginInstance>
            {
                if (description.name != "D08 test instrument") return {};
                auto instance = std::make_unique<HeldNoteInstrument>();
                processor = instance.get();
                return instance;
            };
            juce::PluginDescription description;
            HeldNoteInstrument().fillInPluginDescription(description);
            require(session.setOpenPluginOnLoad(false).wasOk(), "Run the hosted fixture without opening an editor window");
            require(session.loadInstrument(description).wasOk() && processor, "Host an instrument with serializable state");
            processor->gain->setValueNotifyingHost(0.73f);
            std::vector<juce::ValueTree> notes;
            require(session.addNotes({ { 1, 0.5, 64, 91 } }, notes).wasOk(), "Change the document");
            const auto midi = session.trackIdentity(0);
            require(session.routeToNewBus({ midi }).wasOk(), "Set unsaved track routing");
            const auto busName = session.trackName(session.trackOutputDestination(midi));
            require(busName.isNotEmpty() && session.play().wasOk(), "Start playback through the group bus");
            const auto selection = session.selectedPart();
            const auto undo = session.undoDescription();
            require(composer::StartupStorageChecks::checkpoint(session).wasOk(), "Publish a checkpoint");
            const auto copies = recovery::available(session.recoveryDirectory());
            require(copies.size() == 1 && session.isModified() && session.undoDescription() == undo
                    && session.selectedPart() == selection && session.file() == juce::File() && session.isPlaying(),
                    "Checkpoint preserves edit state and playback");
            const auto blocks = processor->blocks.load();
            juce::AudioBuffer<float> audio(2, parameters.blockSize);
            audio.clear();
            juce::MidiBuffer midiBuffer;
            for (int i = 0; i < 20; ++i) device.processBlock(audio, midiBuffer);
            require(processor->blocks.load() > blocks, "Hosted audio continues after the checkpoint");
            const auto location = copies[0].checkpoint;
            const auto slot = location.getParentDirectory();
            const auto project = projectPackage::editFile(location).loadFileAsString();
            require(slot.setReadOnly(true), "Make checkpoint storage fail on write");
            const auto failed = composer::StartupStorageChecks::checkpoint(session);
            slot.setReadOnly(false);
            require(failed.failed() && recovery::available(session.recoveryDirectory()).size() == 1
                    && projectPackage::editFile(location).loadFileAsString() == project, "Storage failure retains the last valid copy");
            require(composer::StartupStorageChecks::checkpoint(session).wasOk()
                    && recovery::available(session.recoveryDirectory()).size() == 1, "Checkpoint retries successfully after storage recovers");
            const auto checkpoint = recovery::available(session.recoveryDirectory()).front().checkpoint;
            const auto work = directory.getChildFile("Storage-work");
            require(recovery::stageOpen(checkpoint, work), "Prepare a fresh working package");
            // Use a second session so adopting the candidate cannot retire the original instance's slot.
            ProjectSession reopened(directory.getChildFile("ReopenedStorage"));
            auto& reopenEngine = *tracktion::Engine::getEngines().getLast();
            reopenEngine.getPluginManager().createPluginInstance = engine.getPluginManager().createPluginInstance;
            bool done = false;
            auto result = juce::Result::fail("Recovery did not finish");
            auto loader = reopened.openAsync(work, [&](juce::Result r) { result = r; done = true; }, checkpoint);
            for (int i = 0; i < 400 && !done; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(25);
            require(result.wasOk() && processor && std::abs(processor->gain->get() - 0.73f) < 1.0e-6f,
                    "Recovery restores the plug-in's unsaved state");
            require(reopened.trackName(reopened.trackOutputDestination(reopened.trackIdentity(0))) == busName,
                    "Recovery preserves the unsaved track route");
            session.retireRecovery();
            directory.deleteRecursively();
            std::cout << "PASS: recovery publication, storage failure and retry\n";
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--recovery-ui")
        {
            composer::LibrarySnapshotChecks::checkRecovery(directory, argc > 2 ? juce::File(argv[2]) : juce::File());
            directory.deleteRecursively();
            std::cout << "PASS: startup recovery commands and Continue\n";
            return 0;
        }
        if (argc > 2 && juce::String(argv[1]) == "--library-snapshots")
        {
            composer::LibrarySnapshotChecks::run(directory, juce::File(argv[2]));
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--audio-editing")
        {
            composer::AudioEditingChecks::run(directory);
            directory.getChildFile("Locked").setReadOnly(false);
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--audio-fades")
        {
            composer::AudioFadeChecks::run(directory);
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--audio-quantise")
        {
            composer::AudioQuantiseChecks::run(directory);
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--stretch-modes-ui")
        {
            composer::StretchModeUIChecks::run(directory, argc > 2 ? juce::File(argv[2]) : juce::File());
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--stretch-modes")
        {
            composer::StretchModeChecks::run(directory);
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--range")
        {
            composer::RangeSelectionChecks::run(directory);
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--record-modes") // D62 alone: its timing is worth running many times
        {
            composer::AutomationChecks::runRecordModes(directory);
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--timeline")
        {
            composer::TimelineSelectionChecks::run(directory);
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--stretch")
        {
            composer::StretchChecks::run(directory);
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--render-ui")
        {
            composer::RenderUIChecks::run(directory, argc > 2 ? juce::File(argv[2]) : juce::File());
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--bounce-ui")
        {
            composer::BounceUIChecks::run(directory, argc > 2 ? juce::File(argv[2]) : juce::File());
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--merge-ui")
        {
            composer::MergeUIChecks::run(directory, argc > 2 ? juce::File(argv[2]) : juce::File());
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--disable-ui")
        {
            composer::DisableUIChecks::run(directory, argc > 2 ? juce::File(argv[2]) : juce::File());
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--freeze-ui")
        {
            composer::FreezeUIChecks::run(directory, argc > 2 ? juce::File(argv[2]) : juce::File());
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--glue-ui")
        {
            composer::GlueUIChecks::run(directory, argc > 2 ? juce::File(argv[2]) : juce::File());
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--gain-curve-ui")
        {
            composer::GainCurveUIChecks::run(directory, argc > 2 ? juce::File(argv[2]) : juce::File());
            directory.deleteRecursively();
            return 0;
        }
        // D135: --audio-diagnostics-device [buffer] [instrument us per block] on the default device; 77 = skipped.
        if (argc > 1 && juce::String(argv[1]) == "--audio-diagnostics-device")
        {
            const auto code = composer::AudioDiagnosticsDeviceChecks::run(directory, argc > 2 ? juce::String(argv[2]).getIntValue() : 64,
                                                                          argc > 3 ? juce::String(argv[3]).getDoubleValue() : 12000.0);
            directory.deleteRecursively();
            return code;
        }
        if (argc > 1 && juce::String(argv[1]) == "--audio-diagnostics-ui")
        {
            composer::AudioDiagnosticsUIChecks::run(directory, argc > 2 ? juce::File(argv[2]) : juce::File());
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--audio-process-ui")
        {
            composer::AudioProcessUIChecks::run(directory, argc > 2 ? juce::File(argv[2]) : juce::File());
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && (juce::String(argv[1]) == "--track-ara-ui" || juce::String(argv[1]) == "--track-ara-ui-melodyne"))
        {
            const int result = composer::TrackAraUIChecks::run(directory, argc > 2 ? juce::File(argv[2]) : juce::File(), juce::String(argv[1]).endsWith("melodyne"));
            directory.deleteRecursively();
            return result; // 77: Melodyne is not installed (the -melodyne half)
        }
        if (argc > 1 && juce::String(argv[1]) == "--ara-ui")
        {
            const int result = composer::AraUIChecks::run(directory, argc > 2 ? juce::File(argv[2]) : juce::File());
            directory.deleteRecursively();
            return result; // 77: Melodyne is not installed
        }
        if (argc > 1 && juce::String(argv[1]) == "--audio-process")
        {
            composer::AudioProcessChecks::run(directory);
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--slip")
        {
            composer::SlipChecks::run(directory);
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--sample-zoom")
        {
            composer::SampleZoomChecks::run(directory, argc > 2 ? juce::File(argv[2]) : juce::File());
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--slip-ui")
        {
            composer::SlipUIChecks::run(directory, argc > 2 ? juce::File(argv[2]) : juce::File());
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--audio-quantise-ui")
        {
            composer::AudioQuantiseUIChecks::run(directory, argc > 2 ? juce::File(argv[2]) : juce::File());
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--range-ui")
        {
            composer::RangeSelectionUIChecks::run(directory, argc > 2 ? juce::File(argv[2]) : juce::File());
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--timeline-ui")
        {
            composer::TimelineSelectionUIChecks::run(directory, argc > 2 ? juce::File(argv[2]) : juce::File());
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--stretch-ui")
        {
            composer::StretchUIChecks::run(directory, argc > 2 ? juce::File(argv[2]) : juce::File());
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 2 && juce::String(argv[1]) == "--ui-performance-project")
        {
            composer::UIPerformanceChecks::runProject(juce::File(juce::String(argv[2])), argc > 3 ? juce::String(argv[3]) : juce::String());
            directory.deleteRecursively();
            return 0;
        }
        // E08: --load-test <tracks> [seconds] [instrument us per block] [instrument MB]
        if (argc > 2 && juce::String(argv[1]) == "--load-test")
        {
            composer::LoadTestChecks::run(directory, juce::String(argv[2]).getIntValue(), argc > 3 ? juce::String(argv[3]).getDoubleValue() : 600.0,
                                          argc > 4 ? juce::String(argv[4]).getDoubleValue() : 50.0, argc > 5 ? juce::String(argv[5]).getDoubleValue() : 4.0);
            directory.deleteRecursively();
            return 0;
        }
        // D137: --recording-latency-device <output> <input> <rate> <buffers...> on the real interface; 77 = skipped.
        if (argc > 1 && juce::String(argv[1]) == "--recording-latency-device")
        {
            juce::Array<int> buffers;
            for (int i = 5; i < argc; ++i) buffers.add(juce::String(argv[i]).getIntValue());
            const auto code = composer::RecordingLatencyDeviceChecks::run(directory, argc > 2 ? juce::String(argv[2]).getIntValue() : 3,
                argc > 3 ? juce::String(argv[3]).getIntValue() : 1, argc > 4 ? juce::String(argv[4]).getDoubleValue() : 48000.0,
                buffers.isEmpty() ? juce::Array<int> { 64, 128, 256 } : buffers);
            directory.deleteRecursively();
            return code;
        }
        if (argc > 1 && juce::String(argv[1]) == "--recording-latency-ui")
        {
            composer::RecordingLatencyUIChecks::run(directory, argc > 2 ? juce::File(argv[2]) : juce::File());
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--instrument-outputs-ui")
        {
            composer::InstrumentOutputUIChecks::run(directory, argc > 2 ? juce::File(argv[2]) : juce::File());
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--linked-tracks-ui")
        {
            composer::LinkedTrackUIChecks::run(directory, argc > 2 ? juce::File(argv[2]) : juce::File());
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--track-icons")
        {
            composer::TrackIconChecks::run(directory, argc > 2 ? juce::File(argv[2]) : juce::File());
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--interface-scale")
        {
            composer::InterfaceScaleChecks::run(directory, argc > 2 ? juce::File(argv[2]) : juce::File());
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--playhead-ui")
        {
            composer::PlayheadUIChecks::run(directory, argc > 2 ? juce::File(argv[2]) : juce::File());
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--recording-latency")
        {
            composer::RecordingLatencyChecks::run(directory);
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--audio-diagnostics")
        {
            composer::AudioDiagnosticsChecks::run(directory);
            composer::AudioDiagnosticsPlaybackChecks::run(directory);
            directory.deleteRecursively();
            return 0;
        }
        // E08: --load-template [minutes]; the project is CLEF_LOAD_TEMPLATE. 77 = skipped without one.
        if (argc > 1 && juce::String(argv[1]) == "--load-template")
        {
            const auto code = composer::LoadTestChecks::runTemplate(directory, juce::File(juce::SystemStats::getEnvironmentVariable("CLEF_LOAD_TEMPLATE", {})),
                                                                    argc > 2 ? juce::String(argv[2]).getDoubleValue() : 10.0);
            directory.deleteRecursively();
            return code;
        }
        if (argc > 1 && juce::String(argv[1]) == "--ui-performance")
        {
            composer::UIPerformanceChecks::run(directory, argc > 2 ? juce::String(argv[2]) : juce::String());
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--audio-takes-ui")
        {
            composer::AudioTakesUIChecks::run(directory, argc > 2 ? juce::File(argv[2]) : juce::File());
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--selected-tracks-ui")
        {
            composer::SelectedTracksUIChecks::run(directory);
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--audio-fades-ui")
        {
            composer::AudioFadeUIChecks::run(directory, argc > 2 ? juce::File(argv[2]) : juce::File());
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--audio-editing-ui")
        {
            composer::AudioEditingUIChecks::run(directory, argc > 2 ? juce::File(argv[2]) : juce::File());
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--visibility-panel-ui")
        {
            composer::VisibilityPanelUIChecks::run(directory, argc > 2 ? juce::File(argv[2]) : juce::File());
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--score-lane")
        {
            composer::ScoreLaneChecks::run(directory, argc > 2 ? juce::File(argv[2]) : juce::File());
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--score-print")
        {
            composer::ScorePrintChecks::run(directory, argc > 2 ? juce::File(argv[2]) : juce::File());
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--musicxml")
        {
            composer::MusicXmlChecks::run(directory, argc > 2 ? juce::File(argv[2]) : juce::File());
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--track-kinds")
        {
            composer::TrackKindChecks::run(directory, argc > 2 ? juce::File(argv[2]) : juce::File());
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--quarantine")
        {
            composer::checkQuarantine(directory);
            composer::QuarantineUIChecks::run(directory, argc > 2 ? juce::File(argv[2]) : juce::File());
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--transposition")
        {
            checkTransposition(directory);
            directory.deleteRecursively();
            std::cout << "D78 transposition checks passed\n";
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--transcription")
        {
            composer::checkTranscription(directory);
            directory.deleteRecursively();
            std::cout << "D131 transcription checks passed\n";
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--transcription-tempo")
        {
            composer::checkTranscriptionTempo(directory);
            directory.deleteRecursively();
            std::cout << "D139 tempo checks passed\n";
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--stems")
        {
            composer::StemChecks::run(directory);
            directory.deleteRecursively();
            std::cout << "D146 stem checks passed\n";
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--stems-weights")
        {
            const auto status = composer::StemChecks::runWeights(directory);
            directory.deleteRecursively();
            return status;
        }
        if (argc > 1 && juce::String(argv[1]) == "--measure")
        {
            composer::checkMeasure(directory);
            directory.deleteRecursively();
            std::cout << "D134 measure checks passed\n";
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--classify")
        {
            composer::checkClassify(directory);
            directory.deleteRecursively();
            std::cout << "D132 classify checks passed\n";
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--transcription-weights")
        {
            const auto status = composer::checkTranscriptionWeights(directory);
            directory.deleteRecursively();
            return status;
        }
        if (argc > 1 && juce::String(argv[1]) == "--orchestra")
        {
            composer::OrchestraChecks::run(directory);
            composer::OrchestraAudioChecks::session(directory);
            composer::OrchestraExpressionChecks::run(directory);
            composer::OrchestraAudioChecks::store();
            composer::OrchestraAudioChecks::speed(directory);
            directory.deleteRecursively();
            std::cout << "Orchestra checks passed\n";
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--orchestra-ui")
        {
            composer::OrchestraUIChecks::run(directory, argc > 2 ? juce::File(argv[2]) : juce::File());
            composer::OrchestraAudioChecks::ui(directory, argc > 2 ? juce::File(argv[2]) : juce::File());
            directory.deleteRecursively();
            std::cout << "Orchestra UI checks passed\n";
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--chords")
        {
            checkChords(directory);
            directory.deleteRecursively();
            std::cout << "Chord checks passed\n";
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--midi-functions")
        {
            composer::MidiFunctionChecks::run(directory);
            directory.deleteRecursively();
            std::cout << "MIDI function checks passed\n";
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--takes")
        {
            composer::TakesChecks::run(directory);
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--part-selection")
        {
            composer::PartSelectionChecks::run(directory, argc > 2 ? juce::File(argv[2]) : juce::File());
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--d63-lanes")
        {
            composer::RackEditorChecks::runCompoundSendsUI(directory, argc > 2 ? juce::File(argv[2]) : juce::File());
            composer::ArticulationLaneChecks::checkPasteAfterRulerLocate(directory);
            composer::ArticulationLaneChecks::run(directory, argc > 2 ? juce::File(argv[2]) : juce::File());
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--d63-playback")
        {
            composer::checkArticulationAdvance(directory);
            composer::checkArticulationAdvanceRender(directory);
            composer::checkControllerRampAdvanceRender(directory);
            composer::checkImmediateLiveSends(directory);
            composer::checkArticulationSends(directory);
            composer::checkHostedSendsEdits(directory);
            composer::checkArticulationPlayback(directory);
            composer::checkArticulationRender(directory);
            composer::checkArticulationOpaquePath(directory);
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--d63-directions")
        {
            composer::checkArticulationDirections(directory);
            composer::checkArticulationLifecycle(directory);
            composer::checkArticulationIdentityAndBase(directory);
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--d63-provenance")
        {
            const bool needsReplan = composer::probeD63Provenance(directory);
            directory.deleteRecursively();
            return needsReplan ? 2 : 0;
        }
        checkMenuAnchoring();
        composer::AutomationChecks::run(directory);
        checkTrackStates(directory);
        checkTrackRenaming(directory);
        checkTrackHeights(directory);
        checkTrackSearch(directory);
        checkTrackColours(directory);
        checkRandomLaneColours(directory);
        checkPartRenaming(directory);
        checkTrackRouting(directory, argc > 2 && juce::String(argv[1]) == "--render-commands" ? juce::File(argv[2]) : juce::File());
        checkTrackCreation(directory);
        composer::SidechainChecks::run(directory);
        composer::BuiltinFxChecks::run(directory); // D139-D141
        composer::RackChecks::run(directory);
        composer::RackMidiChecks::run(directory);
        composer::RackPerformanceChecks::run(directory);
        composer::RackModulationChecks::run(directory);
        composer::RackPresetChecks::run(directory);
        composer::BrowserChecks::run(directory);
        composer::RackEditorChecks::run(directory);
        checkFolderDragAndSelection(directory);
        checkMultiTrackDrag(directory);
        checkCopyPartsDrag(directory);
        checkTrackFolders(directory, argc > 2 && juce::String(argv[1]) == "--render-commands" ? juce::File(argv[2]) : juce::File());
        checkPartRenameCommand(directory);
        ChannelStripChecks::run(directory, argc > 2 && juce::String(argv[1]) == "--render-commands" ? juce::File(argv[2]) : juce::File());
        CommandChecks::run(directory, argc > 2 && juce::String(argv[1]) == "--render-commands" ? juce::File(argv[2]) : juce::File());
        ChromeChecks::run(directory, argc > 2 && juce::String(argv[1]) == "--render-commands" ? juce::File(argv[2]) : juce::File());
        DocumentViewChecks::run(directory);
        checkMasterTrack(directory);
        checkMasterPinnedRows(directory);
        checkMasterPinnedLayout(directory);
        checkMidiChase(directory);
        checkMeters(directory);
        checkGrid(directory);
        checkTempoTrack(directory);
        composer::TimecodeChecks::run(directory);
        checkMarkers(directory);
        checkChords(directory);
        composer::LocatorChecks::run(directory);
        composer::MultiPartChecks::run(directory);
        composer::TakesChecks::run(directory);
        composer::FitViewChecks::run(directory);
        composer::ArrangementStateChecks::run(directory, argc > 2 && juce::String(argv[1]) == "--render-commands" ? juce::File(argv[2]) : juce::File());
        composer::MixerChecks::run(directory, argc > 2 && juce::String(argv[1]) == "--render-commands" ? juce::File(argv[2]) : juce::File());
        composer::InlineEditingChecks::run(directory);
        checkControllerLanes(directory);
        checkControllerPointEditing(directory);
        checkControllerCurvature(directory);
        checkControllerCurvatureGestures(directory);
        checkMasterMonoCommand(directory, argc > 2 && juce::String(argv[1]) == "--render-commands" ? juce::File(argv[2]) : juce::File());
        {
            MainComponent main(directory.getChildFile("EditorUI"));
            main.setSize(1240, 1200); // D121: tall enough for the mixer to have room to resize
            PianoRoll* roll = nullptr;
            Arrangement* arrangement = nullptr;
            juce::Button* toggle = nullptr;
            juce::Button* close = nullptr;
            juce::Button* sequencer = nullptr;
            juce::Button* mixerToggle = nullptr;
            for (auto* child : main.getChildren())
            {
                if (auto* r = dynamic_cast<PianoRoll*>(child)) roll = r;
                if (auto* a = dynamic_cast<Arrangement*>(child)) arrangement = a;
                if (auto* b = dynamic_cast<juce::Button*>(child); b && b->getTitle() == "Editor") toggle = b;
                if (auto* b = dynamic_cast<juce::Button*>(child); b && b->getTitle() == "Close mixer") close = b;
                if (auto* b = dynamic_cast<juce::Button*>(child); b && b->getTitle() == "Sequencer") sequencer = b;
                if (auto* b = dynamic_cast<juce::Button*>(child); b && b->getTitle() == "Mixer") mixerToggle = b;
            }
            require(roll && arrangement && toggle && !roll->isVisible(), "Editor starts closed with bottom toggle");
            arrangement->onOpenEditor();
            require(roll->isVisible(), "Explicit open shows editor");
            // D121: the divider resizes the Mixer, the lower panel's only content.
            require(mixerToggle != nullptr, "MIXER sits in the transport bar");
            mixerToggle->onClick();
            require(mixerToggle->getToggleState() && roll->isVisible(), "The Mixer opens below the Editor");
            juce::Component* divider = nullptr;
            for (auto* child : main.getChildren())
                if (child->getTitle() == "Resize mixer") divider = child;
            require(divider != nullptr && divider->isVisible(), "Mixer divider exists");
            const auto y = divider->getY();
            const auto event = [&](float y)
            {
                const juce::Point<float> point(20, y);
                return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point,
                    juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 1.0f, 0, 0, 0, 0,
                    divider, divider, juce::Time::getCurrentTime(), point, juce::Time::getCurrentTime(), 1, true);
            };
            divider->mouseDown(event(5));
            divider->mouseDrag(event(-45));
            const auto raised = divider->getY();
            divider->mouseDrag(event(65)); // relative to the raised divider: 10 below where the drag started
            require(raised < y && divider->getY() > raised, "Dragging the divider resizes the mixer");
            require(sequencer != nullptr, "SEQUENCER sits in the view switch");
            sequencer->onClick();
            require(!roll->isVisible() && !toggle->getToggleState() && sequencer->getToggleState(), "SEQUENCER closes the Editor");
            main.refresh();
            require(!roll->isVisible(), "Refresh does not reopen closed editor");
            require(close && close->isVisible(), "The close glyph belongs to the open mixer");
            close->onClick();
            require(!mixerToggle->getToggleState() && !close->isVisible() && !divider->isVisible(), "X closes the mixer");
            toggle->onClick();
            require(roll->isVisible() && toggle->getToggleState(), "EDITOR opens the Editor");
        }
        {
            ProjectSession session(directory);
            Arrangement arrangement(session);
            arrangement.setSize(1100, 400);
            juce::Viewport* viewport = nullptr;
            juce::Button* draw = nullptr;
            int tools = 0;
            for (auto* child : arrangement.getChildren())
            {
                if (auto* v = dynamic_cast<juce::Viewport*>(child)) viewport = v;
                // D91: the fit and scroll-bar zoom buttons are ToolButtons too; the tools share radio group 2.
                if (auto* b = dynamic_cast<composer::style::ToolButton*>(child); b && b->getRadioGroupId() == 2)
                {
                    ++tools;
                    if (b->getTitle() == "Draw tool") draw = b;
                }
            }
            require(viewport && draw && tools == 8, "Arrangement carries the eight independent tools (D61.3 Shape, D79 Glue, D112 Range)");
            int opens = 0;
            arrangement.onOpenEditor = [&] { ++opens; };
            arrangement.onChanged = [&] { arrangement.refresh(); };
            auto* timeline = viewport->getViewedComponent();
            const auto click = [&](juce::Point<float> point, int count)
            {
                return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point,
                    juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 1.0f, 0, 0, 0, 0,
                    timeline, timeline, juce::Time::getCurrentTime(), point, juce::Time::getCurrentTime(), count, false);
            };
            // The part starts at beat 0 behind the fixed column, so sample inside its real bounds.
            const float partX = static_cast<float>(arrangement.trackColumnWidth() + 20);
            const float emptyX = static_cast<float>(arrangement.trackColumnWidth() + 30 * 18);
            const float laneY = 34.0f + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight; // ruler + D42 tempo row + inset
            timeline->mouseDown(click({partX, laneY}, 1));
            timeline->mouseUp(click({partX, laneY}, 1));
            require(opens == 0, "Single click does not open editor");
            timeline->mouseDoubleClick(click({partX, laneY}, 2));
            require(opens == 1, "Part double-click opens editor");
            const auto count = session.parts().size();
            draw->onClick();
            timeline->mouseDown(click({emptyX, laneY}, 1));
            require(session.parts().size() == count + 1 && opens == 1,
                "Arrangement Draw creates a part without opening editor");
            timeline->mouseDoubleClick(click({emptyX + 300, laneY}, 2));
            require(opens == 1, "Empty space double-click does not open editor");
        }
        {
            ProjectSession session(directory.getChildFile("PartMenu"));
            Arrangement arrangement(session);
            arrangement.setSize(1100, 400);
            arrangement.onChanged = [&] { arrangement.refresh(); };
            int opens = 0, errors = 0;
            arrangement.onOpenEditor = [&] { ++opens; };
            arrangement.onError = [&](auto) { ++errors; };
            const auto source = session.selectedPart();
            const auto track = session.selectedTrackIdentity();
            auto menu = ArrangementChecks::menu(arrangement, source);
            juce::StringArray labels;
            for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
                if (!it.getItem().isSeparator)
                {
                    labels.add(it.getItem().text);
                    // D68's split, D69's quantise, D102's four functions, D106's Mute Part, D82's Bounce in Place Again,
                    // D139's Adjust Transcription and D154's Orchestrate have no default key: they show their live binding once one is assigned.
                    require(it.getItem().shortcutKeyDescription.isNotEmpty() || (it.getItem().itemID >= 7 && it.getItem().itemID <= 13)
                                || it.getItem().itemID == command::mutePart || it.getItem().itemID == command::bounceAgain
                                || it.getItem().itemID == command::adjustTranscription || it.getItem().itemID == command::orchestrate,
                            "Every part menu action displays its shortcut");
                }
            require(labels == juce::StringArray{"Copy", "Open in Piano Roll", "Rename Part...", "Duplicate", "Mute Part", "Split at Playhead", "Glue Parts", juce::String::fromUTF8("Bounce in Place\xe2\x80\xa6"), "Bounce in Place Again", juce::String::fromUTF8("Orchestrate\xe2\x80\xa6"), juce::String::fromUTF8("Split chord into tracks\xe2\x80\xa6"), "Quantise pitch to scale", "Quantize", "Humanize", "Transpose", "Note operator", "Strum", juce::String::fromUTF8("Adjust Transcription\xe2\x80\xa6"), "Delete", "Paste"},
                "Part menu exposes the requested actions and Paste");
            require(!session.canPastePart() && session.pastePart(0, 0).failed(), "Empty clipboard cannot paste");
            ArrangementChecks::act(arrangement, 1, source);
            require(session.canPastePart() && !session.isModified() && !session.canUndo(),
                "Copy alone neither changes the document nor creates history");
            std::vector<juce::ValueTree> notes;
            require(session.addNotes({{1, 2, 64, 95}}, notes).wasOk(), "Prepare copied MIDI content");
            ArrangementChecks::act(arrangement, 1, source);
            auto changed = session.notes();
            changed[0].value.pitch = 72;
            require(session.editNotes(changed).wasOk(), "Edit source after Copy");
            require(session.addTrack().wasOk(), "Paste destination track");
            const auto destination = session.selectedTrackIdentity();
            ArrangementChecks::act(arrangement, 5, {}, destination, 24);
            const auto pasted = session.selectedPart();
            require(pasted != source && session.parts().back().track == 1 && session.parts().back().start == 24
                && session.parts().back().length == 16 && session.notes()[0].value == NoteValue{1, 2, 64, 95},
                "Paste uses an independent snapshot at the target track and beat");
            require(session.undo() && session.parts().size() == 1, "Paste undoes in one step");
            require(session.pastePart(99, 0).failed() && session.pastePart(0, -1).failed()
                && session.pastePart(0, std::numeric_limits<double>::quiet_NaN()).failed() && session.canRedo(),
                "Invalid paste is atomic and preserves redo");
            require(session.redo() && session.parts().size() == 2, "Paste redoes in one step");
            ArrangementChecks::act(arrangement, 2, source);
            require(opens == 1 && session.selectedPart() == source, "Open targets the captured part");
            require(session.selectPart(pasted), "Change selection before duplicate callback");
            ArrangementChecks::act(arrangement, 3, source);
            require(session.parts().size() == 3 && session.selectedTrackIdentity() == track
                && session.selectedPartStartInBeats() == 16 && session.notes()[0].value.pitch == 72,
                "Duplicate targets source and appends after it without opening editor");
            require(opens == 1 && session.undo() && session.parts().size() == 2 && session.redo(),
                "Duplicate has one undo transaction");
            juce::Viewport* viewport = nullptr;
            for (auto* child : arrangement.getChildren())
                if (auto* v = dynamic_cast<juce::Viewport*>(child)) viewport = v;
            require(viewport != nullptr, "Part context timeline exists");
            auto* timeline = viewport->getViewedComponent();
            // Beat-to-pixel position from the live track column, not a remembered 130-pixel header.
            const auto beatX = [&](double beat)
            { return static_cast<float>(arrangement.trackColumnWidth() + juce::roundToInt(beat * 18) + 10); };
            const auto popupClick = [&](juce::Point<float> point)
            {
                return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point,
                    juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier), 1.0f, 0, 0, 0, 0,
                    timeline, timeline, juce::Time::getCurrentTime(), point, juce::Time::getCurrentTime(), 1, false);
            };
            timeline->mouseDown(popupClick({beatX(0), 34.0f + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight}));
            require(session.selectedPart() == source && opens == 1 && session.parts().size() == 3,
                "Right-click selects the hit part without opening or creating content");
            juce::PopupMenu::dismissAllActiveMenus();
            timeline->mouseUp(popupClick({beatX(3), 34.0f + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight}));
            require(session.selectedPartStartInBeats() == 0, "Popup click cannot start part movement");
            viewport->setViewPosition(200, 0);
            timeline->mouseDown(popupClick({beatX(24), 34.0f + static_cast<float>(trackHeight::normal) + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight}));
            require(session.selectedPart() == pasted, "Scrolled popup targets the visible part");
            juce::PopupMenu::dismissAllActiveMenus();
            timeline->mouseDown(popupClick({beatX(42), 34.0f + static_cast<float>(trackHeight::normal) + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight}));
            juce::PopupMenu::dismissAllActiveMenus();
            require(session.parts().size() == 3 && opens == 1, "Empty-space popup does not draw a part or open editor");
            ArrangementChecks::act(arrangement, 4, source);
            require(session.parts().size() == 2, "Delete removes captured source, not selection");
            ArrangementChecks::act(arrangement, 2, source);
            ArrangementChecks::act(arrangement, 1, source);
            ArrangementChecks::act(arrangement, 3, source);
            ArrangementChecks::act(arrangement, 4, source);
            require(opens == 1 && errors == 4 && session.parts().size() == 2, "Stale targets fail safely");
            require(session.undo() && session.selectPart(source) && session.notes()[0].value.pitch == 72,
                "Delete undoes in one step with original content");
            require(session.deleteTrack(destination).wasOk(), "Remove captured paste destination");
            const auto count = session.parts().size();
            ArrangementChecks::act(arrangement, 5, {}, destination, 32);
            require(errors == 5 && session.parts().size() == count, "Stale paste track cannot redirect to another track");
            ArrangementChecks::act(arrangement, 5, {}, track, 40);
            require(session.notes()[0].value.pitch == 64, "Clipboard survives source edits and stale actions");
        }
        {
            ProjectSession session(directory.getChildFile("PartKeys"));
            Arrangement arrangement(session);
            arrangement.setSize(1100, 400);
            arrangement.onChanged = [&] { arrangement.refresh(); };
            int opens = 0;
            arrangement.onOpenEditor = [&] { ++opens; };
            juce::Viewport* viewport = nullptr;
            for (auto* child : arrangement.getChildren())
                if (auto* v = dynamic_cast<juce::Viewport*>(child)) viewport = v;
            require(viewport != nullptr, "Keyboard test finds the timeline");
            auto* timeline = viewport->getViewedComponent();
            const auto click = [&](juce::Point<float> point)
            {
                const auto time = juce::Time::getCurrentTime();
                const auto event = juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point,
                    juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 1.0f, 0, 0, 0, 0,
                    timeline, timeline, time, point, time, 1, false);
                timeline->mouseDown(event);
                timeline->mouseUp(event);
            };
            const auto command = [](int key) { return juce::KeyPress(key, juce::ModifierKeys::commandModifier, 0); };
            // Clicks map beats through the live track column instead of a remembered 130-pixel header.
            const auto beatX = [&](double beat)
            { return static_cast<float>(arrangement.trackColumnWidth() + juce::roundToInt(beat * 18) + 10); };
            const auto original = session.selectedPart();
            click({beatX(0), 34.0f + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight});
            require(!timeline->keyPressed(juce::KeyPress('D'))
                && !timeline->keyPressed(juce::KeyPress('D', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0)),
                "Unadvertised modifier combinations do not duplicate");
            require(timeline->keyPressed(command('C')) && session.canPastePart() && !session.isModified(),
                "Command-C copies the clicked part without dirtying it");
            require(timeline->keyPressed(juce::KeyPress(juce::KeyPress::returnKey))
                && opens == 1 && session.selectedPart() == original, "Return opens the selected part");
            require(timeline->keyPressed(command('D')) && session.parts().size() == 2
                && session.selectedPartStartInBeats() == 16, "Command-D duplicates the part");
            require(timeline->keyPressed(juce::KeyPress(juce::KeyPress::backspaceKey))
                && session.parts().size() == 1 && session.musicalTrackCount() == 1,
                "Backspace after duplication deletes the part, not its track");
            require(session.undo() && session.parts().size() == 2, "Keyboard deletion is undoable");
            click({beatX(16), 34.0f + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight});
            require(timeline->keyPressed(juce::KeyPress(juce::KeyPress::deleteKey)) && session.parts().size() == 1,
                "Forward Delete also deletes the clicked part");
            require(session.addTrack().wasOk() && session.seek(40).wasOk(), "Select a paste track and playhead");
            click({20, 34.0f + static_cast<float>(trackHeight::normal) + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight});
            require(timeline->keyPressed(command('V')) && session.parts().back().track == 1
                && session.selectedPartStartInBeats() == 40, "Command-V pastes on selected track at playhead");
            require(session.undo() && session.parts().size() == 1, "Keyboard paste is one undo step");
            click({20, 34.0f + static_cast<float>(trackHeight::normal) + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight});
            require(!timeline->keyPressed(command('D')) && !timeline->keyPressed(command('C')),
                "Track header focus does not run selected-part commands");
            require(timeline->keyPressed(juce::KeyPress(juce::KeyPress::backspaceKey)) && session.musicalTrackCount() == 1,
                "Header Backspace still deletes an empty track");
            // Native text editing keeps Backspace inside the field: the inline name editor stands in
            // for the removed arrangement start field.
            juce::TextEditor* nameEditor = nullptr;
            for (auto* child : timeline->getChildren())
                if (auto* e = dynamic_cast<juce::TextEditor*>(child); e && e->getTitle() == "Track name") nameEditor = e;
            require(nameEditor != nullptr, "Keyboard test finds the inline name editor");
            session.selectTrack(0);
            arrangement.performCommand(command::renameTrack);
            nameEditor->setText("Violin", false);
            nameEditor->selectAll();
            require(nameEditor->keyPressed(juce::KeyPress(juce::KeyPress::backspaceKey))
                && nameEditor->getText().isEmpty() && session.parts().size() == 1
                && session.musicalTrackCount() == 1, "Text editor Backspace edits text, not parts or tracks");
            nameEditor->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
            click({beatX(0), 34.0f + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight});
            require(timeline->keyPressed(juce::KeyPress(juce::KeyPress::backspaceKey))
                && session.parts().empty() && session.musicalTrackCount() == 1,
                "Keyboard deletion of final part preserves its track");
            require(!timeline->keyPressed(command('D')) && !timeline->keyPressed(juce::KeyPress(juce::KeyPress::returnKey)),
                "Missing selected part cannot duplicate or open");
        }
        {
            ProjectSession session(directory);
            require(session.notes().empty() && !session.isModified(), "New document starts empty and clean");
            std::vector<juce::ValueTree> identities;
            require(session.addNotes({ { 1, 2, 60, 80 }, { 2, 3, 67, 90 } }, identities).wasOk(), "Insert two notes");
            require(identities.size() == 2 && session.isModified(), "Expose stable Tracktion identities");
            auto initial = session.notes();
            auto moved = movedNotes(initial, 16, -100, -100);
            require(moved[0].value.start == 0 && moved[1].value.start == 1
                        && moved[0].value.pitch == 0 && moved[1].value.pitch == 7,
                    "Clamp group movement without changing intervals");
            require(session.editNotes(moved).wasOk() && session.notes()[0].value == moved[0].value, "Commit movement");
            require(session.undo() && session.notes()[0].value == initial[0].value
                        && session.notes()[1].value == initial[1].value, "Undo group in one step");
            auto invalid = moved;
            invalid.back().value.duration = std::numeric_limits<double>::quiet_NaN();
            require(session.editNotes(invalid).failed() && session.notes()[0].value == initial[0].value,
                    "Non-finite batch leaves state unchanged");
            require(session.redo() && session.notes()[1].value == moved[1].value, "Invalid edit retains redo");
            require(paintStepStart(1, 1.25, 1) == 1 && paintStepStart(1, 2.75, 1) == 2 && paintStepStart(1, 0.5, 1) == 0
                        && paintStepStart(1, 1.25, 0.25) == 1.25,
                    "A Paint stroke steps by the note length, so notes longer than the grid never overlap");
            auto resized = resizedNotes(moved, 16, 100);
            require(resized[0].value.duration - moved[0].value.duration
                        == resized[1].value.duration - moved[1].value.duration,
                    "Group resize preserves duration differences");
            const auto resizedEnd = std::max(resized[0].value.start + resized[0].value.duration,
                                            resized[1].value.start + resized[1].value.duration);
            require(session.editNotes(resized).wasOk()
                        && std::abs(session.lengthInBeats() - resizedEnd) < 1.0e-9
                        && std::abs(session.parts().front().start) < 1.0e-9,
                    "D37: a group resize past the end grows the part and keeps its start");
            require(session.undo() && std::abs(session.lengthInBeats() - 16) < 1.0e-9
                        && session.notes()[0].value == moved[0].value,
                    "D37: one undo reverts the resize and the part growth together");
            require(session.redo() && std::abs(session.lengthInBeats() - resizedEnd) < 1.0e-9,
                    "D37: redo restores the grown part and the notes");
            require(session.deleteNotes({identities[0], juce::ValueTree("Missing")}).failed()
                        && session.notes().size() == 2, "Reject partial deletion");
            require(session.deleteNotes(identities).wasOk() && session.notes().empty(), "Delete selection");
            require(session.undo() && session.notes().size() == 2, "Undo deletion");
            require(session.editNotes({session.notes()[0], session.notes()[0]}).failed(), "Reject repeated identity");
            auto beforeSave = session.notes();
            const auto file = directory.getChildFile("Phrase.composer");
            require(session.save(file).wasOk() && projectPackage::exists(file) && !session.isModified(), "Atomic save");
            // D97: the saved document is the one launch reopens; the setting and the crash mark are per computer.
            using Mode = ProjectSession::StartupMode;
            require(session.lastDocument() == file && session.startupMode() == Mode::chooser,
                    "D98: a save is remembered and the chooser is the default startup");
            require(session.setStartupMode(Mode::reopenLast).wasOk() && session.startupMode() == Mode::reopenLast
                        && session.setStartupMode(Mode::empty).wasOk() && session.startupMode() == Mode::empty
                        && session.setStartupMode(Mode::chooser).wasOk() && session.startupMode() == Mode::chooser,
                    "D98: the startup setting is kept");
            session.markStartupLoad(file);
            require(session.startupLoadInterrupted() && session.interruptedStartupDocument() == file,
                    "D98: a launch load leaves a mark naming its document until it ends");
            session.markStartupLoad({});
            require(!session.startupLoadInterrupted(), "D97: a finished launch load clears its mark");
            {
                // D98: newest first, one entry per document, ten at most; removal and clearing touch only the list.
                const auto top = session.recentDocuments();
                require(!top.empty() && top.front().file == file && top.front().opened.toMilliseconds() > 0,
                        "D98: the saved document leads the recent list with its time");
                std::vector<juce::File> extra;
                for (int i = 0; i < 12; ++i)
                {
                    extra.push_back(directory.getChildFile("Recent" + juce::String(i) + ".composer"));
                    require(session.save(extra.back()).wasOk(), "D98: recent fixture");
                }
                require(session.save(extra[5]).wasOk(), "D98: save an older entry again");
                auto recents = session.recentDocuments();
                require(static_cast<int>(recents.size()) == ProjectSession::maximumRecentDocuments
                            && recents[0].file == extra[5] && recents[1].file == extra[11]
                            && std::count_if(recents.begin(), recents.end(), [&](const auto& r) { return r.file == extra[5]; }) == 1
                            && std::none_of(recents.begin(), recents.end(), [&](const auto& r) { return r.file == file; }),
                        "D98: reopening moves an entry to the top without duplicating it; the oldest drop off");
                require(session.removeRecentDocument(extra[11]).wasOk() && session.recentDocuments().size() == 9
                            && projectPackage::exists(extra[11]) && session.removeRecentDocument(extra[11]).failed(),
                        "D98: removing an entry keeps the file and a second removal fails");
                require(session.clearRecentDocuments().wasOk() && session.recentDocuments().empty()
                            && session.lastDocument() == juce::File(), "D98: clearing empties the list");
                // A computer that only has D97's values starts from them.
                auto& properties = StartupStorageChecks::properties(session);
                properties.removeValue("recentDocuments");
                properties.removeValue("startupMode");
                properties.setValue("lastDocument", file.getFullPathName());
                properties.setValue("reopenLastSession", false);
                properties.setValue("startupLoadInProgress", true);
                require(session.recentDocuments().size() == 1 && session.lastDocument() == file
                            && session.startupMode() == Mode::empty && session.interruptedStartupDocument() == file,
                        "D98: the D97 last document, switch and crash flag carry over");
                properties.setValue("reopenLastSession", true);
                require(session.startupMode() == Mode::chooser, "D98: the D97 switch on (its default) takes the chooser default");
                session.markStartupLoad({});
                properties.removeValue("reopenLastSession");
                require(session.save(file).wasOk() && session.lastDocument() == file && session.startupMode() == Mode::chooser
                            && !session.startupLoadInterrupted(), "D98: back to the fixture document and defaults");
            }
            {
                const auto listed = directory.getChildFile("PluginList.composer");
                require(listed.replaceWithText("<EDIT><TRACK name=\"Strings Hi\"><PLUGIN type=\"vst\" name=\"Spitfire BBCSO\"/>"
                                               "<PLUGIN type=\"volume\"/></TRACK><RACKTYPES><RACK name=\"Horns\">"
                                               "<PLUGIN type=\"vst\" name=\"Kontakt 7\"/></RACK></RACKTYPES></EDIT>"), "D97 plugin list fixture");
                const auto plugins = ProjectSession::activePlugins(listed);
                require(plugins.size() == 2 && plugins[0].plugin == "Spitfire BBCSO" && plugins[0].place == "Strings Hi"
                            && plugins[1].plugin == "Kontakt 7" && plugins[1].place == "Rack Horns",
                        "D97: the loading list names each external plugin with its track or rack");
                require(ProjectSession::activePlugins(directory.getChildFile("Missing.composer")).empty(), "D97: a missing file lists nothing");
            }
            juce::MemoryBlock savedBytes;
            require(projectPackage::editFile(file).loadFileAsData(savedBytes), "Read saved bytes");
            require(session.newComposition(false).wasOk() && session.parts().empty() && session.musicalTrackCount() == 0,
                    "A new document has no track and no part");
            require(session.newComposition().wasOk() && session.notes().empty(), "Replace with empty document");
            require(session.open(file).wasOk() && session.notes().size() == 2 && !session.isModified(), "Reopen document");
            require(session.notes()[0].value == beforeSave[0].value && session.notes()[1].value == beforeSave[1].value,
                    "Persist pitch, timing, duration and velocity");
            require(!session.canUndo(), "Newly opened document starts a new history");
            auto broken = directory.getChildFile("Broken.composer");
            require(broken.replaceWithText("not a project"), "Create malformed input");
            require(session.open(broken).failed() && session.notes()[0].value == beforeSave[0].value
                        && session.file() == file, "Failed load preserves current composition");
            require(session.addNotes({{0, 1, 200, 80}}, identities).failed(), "Validate pitch");
            require(session.save(directory.getChildFile("missing/sub/No.composer")).failed()
                        && session.file() == file, "Failed save preserves current path");
            juce::MemoryBlock afterFailure;
            require(projectPackage::editFile(file).loadFileAsData(afterFailure) && afterFailure == savedBytes, "Failed save preserves existing file");
            for (auto bad : std::vector<NoteValue> { {-1,1,60,80}, {0,0,60,80}, {0,1,-1,80},
                                                    {0,1,60,0}, {0,1,60,128} })
                require(session.addNotes({bad}, identities).failed(), "Reject invalid note input");
        }
        {
            ProjectSession session(directory.getChildFile("LeftEdgeResize"));
            require(session.addPart(0, 0).wasOk(), "Left-edge part fixture");
            std::vector<juce::ValueTree> identities;
            require(session.addNotes({ { 1, 2, 60, 80 }, { 4, 3, 64, 90 } }, identities).wasOk(),
                    "Left-edge notes fixture");
            const auto initial = session.notes();
            auto left = resizedNotesFromStart(initial, session.lengthInBeats(), 1);
            require(std::abs(left[0].value.start - 2) < 1e-9 && std::abs(left[0].value.duration - 1) < 1e-9
                    && std::abs(left[0].value.start + left[0].value.duration - 3) < 1e-9
                    && std::abs(left[1].value.start - 5) < 1e-9 && std::abs(left[1].value.duration - 2) < 1e-9
                    && std::abs(left[1].value.start + left[1].value.duration - 7) < 1e-9,
                    "Left-edge group resize keeps every right edge fixed");
            auto clamped = resizedNotesFromStart(initial, session.lengthInBeats(), 1000);
            require(std::abs(clamped[0].value.start + clamped[0].value.duration - 3) < 1e-9
                    && std::abs(clamped[1].value.start + clamped[1].value.duration - 7) < 1e-9
                    && clamped[0].value.duration >= 1.0 / 960.0 && clamped[1].value.duration >= 1.0 / 960.0,
                    "Left-edge resize clamps at the minimum duration without moving right edges");
            auto untouched = resizedNotesFromStart(initial, session.lengthInBeats(),
                                                    std::numeric_limits<double>::quiet_NaN());
            require(untouched[0].value == initial[0].value && untouched[1].value == initial[1].value,
                    "Non-finite left-edge resize leaves the group unchanged");
            require(session.editNotes(left).wasOk() && session.undo()
                    && session.notes()[0].value == initial[0].value,
                    "Left-edge resize commits and undoes in one step");
        }
        {
            ProjectSession session(directory.getChildFile("NoteDrivenModelGrowth"));
            std::vector<juce::ValueTree> identities;
            require(session.addNotes({ { 15.0, 2.0, 60, 80 } }, identities).wasOk(),
                    "D37: a note may be inserted past the current end");
            require(std::abs(session.lengthInBeats() - 17.0) < 1e-9
                        && std::abs(session.parts().front().start) < 1e-9,
                    "D37: insertion past the end grows the part to the note end");
            require(session.undo() && std::abs(session.lengthInBeats() - 16.0) < 1e-9
                        && session.notes().empty(),
                    "D37: one undo reverts insertion and growth");
            require(session.redo() && std::abs(session.lengthInBeats() - 17.0) < 1e-9,
                    "D37: redo restores insertion and growth");
        }
        {
            ProjectSession session(directory.getChildFile("NoteDrivenLeftGrowth"));
            require(session.addPart(0, 8, 16).wasOk(), "D37: part away from zero");
            require(session.selectPart(session.parts().back().identity), "D37: select the offset part");
            std::vector<juce::ValueTree> identities;
            require(session.addNotes({ { 1.0, 1.0, 60, 80 }, { 4.0, 1.0, 64, 90 } }, identities).wasOk(),
                    "D37: notes inside the offset part");
            auto notes = session.notes();
            notes[0].value.start = -2.0;
            require(session.editNotes(notes).wasOk(), "D37: move a note before the part start");
            const auto part = session.parts().back();
            require(std::abs(part.start - 6.0) < 1e-9 && std::abs(part.length - 18.0) < 1e-9,
                    "D37: the part grows left without moving its end");
            require(std::abs(session.notes()[0].value.start - 0.0) < 1e-9
                        && std::abs(session.notes()[1].value.start - 6.0) < 1e-9,
                    "D37: every local note start shifts so absolute positions stay fixed");
            require(session.undo() && std::abs(session.parts().back().start - 8.0) < 1e-9
                        && std::abs(session.parts().back().length - 16.0) < 1e-9
                        && std::abs(session.notes()[0].value.start - 1.0) < 1e-9,
                    "D37: one undo reverts left growth and the note shift");
        }
        {
            ProjectSession session(directory.getChildFile("NoteDrivenLeftWall"));
            std::vector<juce::ValueTree> wallNotes;
            require(session.addNotes({ { 1.0, 1.0, 60, 80 } }, wallNotes).wasOk(), "D37: origin fixture");
            auto notes = session.notes();
            notes[0].value.start = -1.0;
            require(session.editNotes(notes).failed() && std::abs(session.parts().front().start) < 1e-9
                        && std::abs(session.notes()[0].value.start - 1.0) < 1e-9,
                    "D37: a part at zero cannot grow before the project origin");
        }
        {
            ProjectSession session(directory.getChildFile("NoteDrivenLoop"));
            std::vector<juce::ValueTree> loopNotes;
            require(session.addNotes({ { 14.0, 1.0, 60, 80 } }, loopNotes).wasOk(), "D37: loop fixture");
            require(session.setLooping(true).wasOk(), "D37: loop the whole part");
            auto notes = session.notes();
            notes[0].value.duration = 3.0;
            require(session.editNotes(notes).wasOk()
                        && std::abs(session.lengthInBeats() - 17.0) < 1e-9
                        && std::abs(session.loopRangeInBeats().endBeats - 17.0) < 1e-9,
                    "D37: a whole-part loop follows note-driven growth");
        }
        {
            // Glue, copy and paste of notes (composer fixes 2026-12-21).
            ProjectSession session(directory.getChildFile("NoteGlue"));
            require(session.addPart(0, 0, 16).wasOk(), "Glue fixture");
            std::vector<juce::ValueTree> ids;
            require(session.addNotes({ { 1, 1, 60, 70 }, { 3, 2, 60, 90 }, { 8, 1, 60, 80 }, { 2, 1, 64, 80 } }, ids).wasOk(), "Glue notes");
            require(session.nextNoteOfPitch(ids[0]) == ids[1] && !session.nextNoteOfPitch(ids[2]).isValid()
                    && !session.nextNoteOfPitch(ids[3]).isValid(), "The next note of the same pitch is found");
            require(session.glueNotes({ ids[0], ids[1], ids[3] }).wasOk() && session.notes().size() == 3, "Two notes of one pitch become one");
            const auto glued = session.notes();
            require(std::any_of(glued.begin(), glued.end(), [](const auto& n)
                    { return n.value.pitch == 60 && std::abs(n.value.start - 1) < 1e-6 && std::abs(n.value.duration - 4) < 1e-6 && n.value.velocity == 70; }),
                    "The glued note runs from the first start to the last end with the first velocity");
            require(session.undo() && session.notes().size() == 4, "Glue is one undo step");
            require(session.copyNotes({ ids[0], ids[3] }).wasOk() && session.canPasteNotes(), "Copy two notes");
            std::vector<juce::ValueTree> pasted;
            require(session.pasteNotes(10, pasted).wasOk() && pasted.size() == 2 && session.notes().size() == 6, "Paste them");
            const auto after = session.notes();
            const auto has = [&](double start, int pitch)
            { return std::any_of(after.begin(), after.end(), [&](const auto& n) { return n.value.pitch == pitch && std::abs(n.value.start - start) < 1e-6; }); };
            require(has(10, 60) && has(11, 64), "The paste keeps the notes' spacing from its start");
            require(session.undo() && session.notes().size() == 4, "Paste is one undo step");
        }
        {
            // D92 scissors.
            ProjectSession session(directory.getChildFile("Scissors"));
            require(session.addPart(0, 0, 16).wasOk(), "Scissors fixture");
            std::vector<juce::ValueTree> ids;
            require(session.addNotes({ { 2, 4, 60, 80 }, { 10, 3, 64, 90 } }, ids).wasOk(), "Scissors notes");
            require(session.splitNotes({ ids[0] }, { 4.0 }).wasOk() && session.notes().size() == 3, "A note is cut in two");
            auto cut = session.notes();
            const auto adjacent = [&](double start, double duration)
            { return std::any_of(cut.begin(), cut.end(), [&](const auto& n)
              { return n.value.pitch == 60 && n.value.velocity == 80 && std::abs(n.value.start - start) < 1e-6
                    && std::abs(n.value.duration - duration) < 1e-6; }); };
            require(adjacent(2, 2) && adjacent(4, 2), "The pieces are adjacent and keep pitch and velocity");
            require(session.undo() && session.notes().size() == 2, "One undo restores the cut note");
            require(session.splitNotes({ ids[0] }, { 2.0005, 6.0 }).wasOk() && session.notes().size() == 2,
                    "Cuts nearer than a tick to an edge are ignored");
            require(session.splitNotes({ ids[0] }, { 3.0, 4.0, 5.0 }).wasOk() && session.notes().size() == 5,
                    "A stroke cuts at every beat in one step");
            require(session.undo() && session.notes().size() == 2, "A stroke is one undo");
            const auto part = session.parts().back().identity;
            const auto baseline = session.parts().size();
            require(session.splitCrossesNotes({ part }, { 4.0 }) && !session.splitCrossesNotes({ part }, { 8.0 }),
                    "Crossing notes are detected");
            const auto find = [&](double start, double length) -> std::optional<PartInfo>
            {
                for (const auto& p : session.parts())
                    if (std::abs(p.start - start) < 1e-9 && std::abs(p.length - length) < 1e-9) return p;
                return std::nullopt;
            };
            const auto splitResult = session.splitParts({ part }, { 4.0 }, true);
            require(splitResult.wasOk() && session.parts().size() == baseline + 1, "A part is cut in two");
            auto lhs = find(0, 4), rhs = find(4, 12);
            require(lhs && rhs && lhs->track == rhs->track, "The pieces are adjacent on one track");
            const auto left = session.notes(lhs->identity), right = session.notes(rhs->identity);
            require(left.size() == 1 && std::abs(left[0].value.duration - 2) < 1e-6
                    && right.size() == 2 && std::abs(right[0].value.start) < 1e-6 && std::abs(right[0].value.duration - 2) < 1e-6
                    && std::abs(right[1].value.start - 6) < 1e-6, "Cutting notes splits the crossing note across the parts");
            require(session.undo() && session.parts().size() == baseline && session.notes().size() == 2, "One undo restores the part");
            require(session.splitParts({ part }, { 4.0 }, false).wasOk(), "Keep-whole cut");
            lhs = find(0, 4);
            rhs = find(4, 12);
            require(lhs && rhs, "Keep-whole pieces exist");
            const auto keptLeft = session.notes(lhs->identity), keptRight = session.notes(rhs->identity);
            require(keptLeft.size() == 1 && std::abs(keptLeft[0].value.duration - 4) < 1e-6
                    && keptRight.size() == 1 && std::abs(keptRight[0].value.start - 6) < 1e-6,
                    "Keeping notes whole leaves the crossing note in the left part only");
        }
        {
            ProjectSession session(directory.getChildFile("PartResize"));
            require(session.addPart(0, 0, 16).wasOk(), "Part resize fixture");
            std::vector<juce::ValueTree> identities;
            require(session.addNotes({ { 2, 4, 60, 80 }, { 10, 3, 64, 90 } }, identities).wasOk(),
                    "Part resize notes");
            const auto before = session.parts().back();
            const auto notesBefore = session.notes();
            require(session.setLooping(true).wasOk(), "Loop the part before resizing");
            require(session.resizePart(before.identity, 20).wasOk(), "Resize a MIDI part at its end");
            require(std::abs(session.loopRangeInBeats().endBeats - 20) < 1e-9,
                    "An active loop follows the resized part end");
            require(session.setLooping(false).wasOk(), "Release the loop after the resize check");
            const auto lengthened = session.parts().back();
            require(lengthened.start == before.start && lengthened.track == before.track
                    && lengthened.name == before.name && std::abs(lengthened.length - 20) < 1e-9
                    && session.lengthInBeats() == 20, "Resize keeps the start, track and name");
            require(session.notes()[0].value == notesBefore[0].value
                    && session.notes()[1].value == notesBefore[1].value,
                    "Resize never moves the notes");
            require(session.undo() && std::abs(session.parts().back().length - 16) < 1e-9,
                    "One undo restores the part length");
            require(session.redo() && std::abs(session.parts().back().length - 20) < 1e-9,
                    "Redo restores the part length");
            // A note ending exactly at the new boundary is preserved; one crossing it blocks.
            require(session.resizePart(before.identity, 13).wasOk()
                    && std::abs(session.parts().back().length - 13) < 1e-9,
                    "A note ending at the new boundary allows the trim");
            require(session.resizePart(before.identity, 12.5).failed()
                    && std::abs(session.parts().back().length - 13) < 1e-9
                    && session.notes()[1].value == notesBefore[1].value,
                    "A note beyond the new boundary blocks the trim without touching the model");
            require(session.undo() && std::abs(session.parts().back().length - 20) < 1e-9,
                    "A blocked trim leaves no history entry");
            require(session.redo() && std::abs(session.parts().back().length - 13) < 1e-9,
                    "The last successful trim remains redoable");
            for (auto invalid : { 0.0, -1.0, std::numeric_limits<double>::quiet_NaN(), 1000001.0 })
                require(session.resizePart(before.identity, invalid).failed(), "Reject an invalid part length");
            const auto file = directory.getChildFile("PartResize.composer");
            require(session.save(file).wasOk() && session.newComposition().wasOk()
                    && session.open(file).wasOk() && std::abs(session.parts().back().length - 13) < 1e-9
                    && session.notes()[0].value == notesBefore[0].value,
                    "A resized part saves and reopens with its notes");
        }
        {
            // Non-destructive MIDI left-edge trim (matching audio): hides earlier notes via clip offset,
            // reveals them on re-extend, and opens empty pickup space when extended past original content start.
            ProjectSession session(directory.getChildFile("MidiLeftTrim"));
            require(session.newComposition().wasOk(), "Left-trim fixture");
            const auto part = session.selectedPart();
            require(session.movePart(part, 0, 4.0).wasOk() && session.resizePart(part, 8.0).wasOk(), "Part at 4..12");
            std::vector<juce::ValueTree> added;
            require(session.addNotes({ { 0.5, 1.0, 60, 90 }, { 3.0, 1.0, 64, 100 } }, added).wasOk(), "Seed notes at 4.5 and 7.0");
            require(session.setControllerPoints(part, 1, { { 0.5, 40, 0.0 }, { 3.0, 100, 0.0 } }).wasOk(), "Seed CC1 at 4.5 and 7.0");

            // Shorten from left: 4..12 -> 6..12; note at 4.5 hidden, note at 7.0 sits at part-local 1.0.
            require(session.trimPartStart(part, 6.0).wasOk(), "Shorten MIDI part from left");
            const auto trimmed = session.parts().front();
            require(std::abs(trimmed.start - 6.0) < 1e-6 && std::abs(trimmed.length - 6.0) < 1e-6, "Trim moves start and keeps end fixed");
            const auto visibleNotes = session.notes(part);
            require(visibleNotes.size() == 1 && visibleNotes[0].value.pitch == 64 && std::abs(visibleNotes[0].value.start - 1.0) < 1e-6,
                    "Earlier note is hidden non-destructively and visible note stays at project beat 7");
            require(session.notes().size() == 1 && std::abs(session.notes()[0].value.start - 1.0) < 1e-6,
                    "Editor notes match part-local beat on left-trimmed MIDI part");
            require(session.notesForStart(part, 4.0).size() == 2, "Preview notes keep hidden note for live reveal");
            const auto visibleCc = session.controllerPoints(part, 1);
            require(visibleCc.size() == 1 && std::abs(visibleCc[0].beat - 1.0) < 1e-6 && visibleCc[0].value == 100,
                    "Earlier CC is hidden non-destructively and visible CC stays at project beat 7");

            // Right-edge resize, note add/edit, CC edit and splitCrossesNotes work accurately with lead > 0.
            require(session.resizePart(part, 2.5).wasOk() && std::abs(session.parts().front().length - 2.5) < 1e-6,
                    "Right-edge resize on a left-trimmed part measures note end from trimmed start");
            require(session.resizePart(part, 1.5).failed(), "Right-edge resize still blocks cutting the visible note at local 1..2");
            require(session.resizePart(part, 6.0).wasOk(), "Restore length to 6");
            std::vector<juce::ValueTree> extra;
            require(session.addNotes({ { 2.0, 1.0, 67, 88 } }, extra).wasOk(), "Add note at local 2.0 (project 8.0)");
            require(session.notes(part).size() == 2 && std::abs(session.notes(part)[1].value.start - 2.0) < 1e-6,
                    "Added note lands at exact project beat on trimmed part");
            require(session.splitCrossesNotes({ part }, { 7.5 }) && !session.splitCrossesNotes({ part }, { 6.5 }),
                    "splitCrossesNotes uses content origin on left-trimmed MIDI part");
            require(session.setControllerPoints(part, 1, { { 1.0, 110, 0.0 } }).wasOk(), "Edit visible CC on trimmed part");
            require(session.undo() && session.undo(), "Undo CC edit and added note");

            // Save and reopen preserves the trimmed start, offset and hidden note.
            const auto file = directory.getChildFile("MidiLeftTrim.composer");
            require(session.save(file).wasOk() && session.newComposition().wasOk() && session.open(file).wasOk(),
                    "Save and reopen left-trimmed MIDI part");
            const auto reopened = session.parts().front();
            require(std::abs(reopened.start - 6.0) < 1e-6 && std::abs(reopened.length - 6.0) < 1e-6
                    && session.notes(reopened.identity).size() == 1 && std::abs(session.notes(reopened.identity)[0].value.start - 1.0) < 1e-6,
                    "Reopened MIDI part keeps trimmed bounds and visible notes");

            // Lengthening back left to 4.0 reveals the hidden note and CC completely intact.
            require(session.trimPartStart(reopened.identity, 4.0).wasOk(), "Reveal hidden MIDI notes by dragging left edge back");
            const auto revealed = session.notes(reopened.identity);
            require(revealed.size() == 2 && revealed[0].value.pitch == 60 && std::abs(revealed[0].value.start - 0.5) < 1e-6
                    && revealed[1].value.pitch == 64 && std::abs(revealed[1].value.start - 3.0) < 1e-6,
                    "Hidden note reappears at exact original position");
            const auto revealedCc = session.controllerPoints(reopened.identity, 1);
            require(revealedCc.size() == 2 && std::abs(revealedCc[0].beat - 0.5) < 1e-6 && revealedCc[0].value == 40,
                    "Hidden CC reappears at exact original position");

            // Extending left past original content start (4 -> 2) adds empty space while keeping project beats fixed.
            require(session.trimPartStart(reopened.identity, 2.0).wasOk(), "Extend MIDI part left past content start");
            const auto extended = session.parts().front();
            require(std::abs(extended.start - 2.0) < 1e-6 && std::abs(extended.length - 10.0) < 1e-6,
                    "Extending past content start grows length and keeps end fixed");
            const auto extendedNotes = session.notes(reopened.identity);
            require(extendedNotes.size() == 2 && std::abs(extendedNotes[0].value.start - 2.5) < 1e-6
                    && std::abs(extendedNotes[1].value.start - 5.0) < 1e-6,
                    "Notes stay at exact project beats 4.5 and 7.0 when extending left");
            require(session.undo() && std::abs(session.parts().front().start - 4.0) < 1e-6
                    && std::abs(session.notes(reopened.identity)[0].value.start - 0.5) < 1e-6,
                    "One undo restores extending left past content start");
            require(session.undo() && std::abs(session.parts().front().start - 6.0) < 1e-6
                    && session.notes(reopened.identity).size() == 1,
                    "One undo restores hiding note on left trim");
        }
        {
            ProjectSession session(directory);
            std::vector<juce::ValueTree> added;
            const auto first = session.selectedPart();
            require(session.addNotes({{1, 2, 60, 84}}, added).wasOk(), "First part notes");
            require(session.addTrack().wasOk() && session.musicalTrackCount() == 2, "Add second track");
            require(session.addPart(1, 8, 8).wasOk(), "Second part at beat eight");
            const auto second = session.selectedPart();
            require(session.addNotes({{0.5, 1.25, 67, 96}}, added).wasOk(), "Second part notes");
            require(session.movePart(second, 0, 20).wasOk(), "Move part in time and between tracks");
            auto all = session.parts();
            require(all.size() == 2 && all.back().start == 20 && all.back().track == 0
                        && session.notes()[0].value.start == 0.5, "Movement retains clip-local notes");
            require(session.undo(), "Undo part movement");
            all = session.parts();
            require(all.back().start == 8 && all.back().track == 1, "Undo restores track and beat in one step");
            require(session.redo(), "Redo movement");
            require(session.movePart(second, 0, 24).wasOk() && session.parts().back().start == 24,
                    "Move within the same track");
            require(session.undo() && session.parts().back().start == 20, "Undo same-track movement");
            require(session.movePart(second, 5, 0).failed()
                        && session.movePart(second, 0, std::numeric_limits<double>::infinity()).failed(), "Reject invalid moves");
            require(session.duplicatePart(second).wasOk() && session.parts().size() == 3, "Duplicate part");
            const auto copy = session.selectedPart();
            auto copied = session.notes();
            copied[0].value.pitch = 72;
            require(session.editNotes(copied).wasOk(), "Edit duplicate independently");
            require(session.selectPart(second) && session.notes()[0].value.pitch == 67, "Original remains unchanged");
            require(session.selectPart(copy) && session.deletePart(copy).wasOk() && session.parts().size() == 2,
                    "Delete selected clip and restore a live selection");
            require(session.undo() && session.parts().size() == 3 && session.selectPart(copy)
                        && session.notes()[0].value.pitch == 72, "Undo restores duplicate and its notes");
            require(session.redo() && session.parts().size() == 2 && session.selectedPart().isValid(), "Redo deletion keeps live selection");
            require(session.deletePart(first).wasOk() && session.deletePart(second).wasOk()
                && session.parts().empty() && !session.selectedPart().isValid(), "Delete the final remaining part");
            require(session.undo() && session.parts().size() == 1 && session.selectPart(second), "Undo restores final part");
            require(session.undo() && session.parts().size() == 2, "Restore first clip");
            require(session.selectPart(first), "Select restored clip");
            require(session.editNotes({{session.notes()[0].identity, {1, 2, 60, 84}}}).wasOk(), "No-op note edit");
            const auto project = directory.getChildFile("Arrangement.composer");
            require(session.save(project).wasOk(), "Save two-part project");
            const auto before = session.parts();
            require(session.newComposition().wasOk() && session.open(project).wasOk(), "Reopen two-part project");
            all = session.parts();
            require(all.size() == 2 && session.musicalTrackCount() == 2, "Retain tracks and parts");
            for (size_t i = 0; i < all.size(); ++i)
                require(all[i].start == before[i].start && all[i].length == before[i].length
                            && all[i].track == before[i].track, "Retain arrangement positions");
            const auto midiFile = directory.getChildFile("Arrangement.mid");
            require(session.exportMidi(midiFile).wasOk() && !session.isModified(), "Export does not dirty the project");
            juce::FileInputStream stream(midiFile);
            juce::MidiFile midi;
            require(midi.readFrom(stream), "Read exported MIDI");
            int noteCount = 0;
            for (int t = 0; t < midi.getNumTracks(); ++t)
            {
                auto* sequence = midi.getTrack(t);
                for (int e = 0; e < sequence->getNumEvents(); ++e)
                {
                    auto* event = sequence->getEventPointer(e);
                    if (!event->message.isNoteOn()) continue;
                    ++noteCount;
                    const bool low = event->message.getNoteNumber() == 60;
                    const double start = event->message.getTimeStamp() / midi.getTimeFormat();
                    const double duration = (event->noteOffObject->message.getTimeStamp() - event->message.getTimeStamp()) / midi.getTimeFormat();
                    require(std::abs(start - (low ? 1 : 20.5)) < 0.0002
                                && std::abs(duration - (low ? 2 : 1.25)) < 0.0002
                                && event->message.getVelocity() == (low ? 84 : 96), "Export retains absolute note timing and velocity");
                }
            }
            require(noteCount == 2, "Export all notes exactly once");
            require(session.importMidi(midiFile).wasOk() && session.isModified() && session.file() == juce::File(), "Import as unsaved project");
            int importedNotes = 0;
            for (const auto& part : session.parts())
            {
                session.selectPart(part.identity);
                importedNotes += static_cast<int>(session.notes().size());
            }
            require(importedNotes == 2, "Import both parts from MIDI");
            const auto identity = session.selectedPart();
            const auto bad = directory.getChildFile("Malformed.mid");
            require(bad.replaceWithText("invalid"), "Create malformed MIDI");
            require(session.importMidi(bad).failed() && session.selectedPart() == identity, "Failed import preserves project");
            require(session.exportMidi(directory.getChildFile("missing/sub/No.mid")).failed()
                        && session.selectedPart() == identity, "Failed MIDI export preserves project");
            // A schema-1 document must remain readable, while future schemas must not replace the current edit.
            auto xml = juce::XmlDocument::parse(projectPackage::editFile(project));
            require(xml != nullptr, "Read project XML");
            xml->setAttribute("composerSchemaVersion", 1);
            const auto legacy = directory.getChildFile("Legacy.composer");
            require(xml->writeTo(legacy) && session.open(legacy).wasOk(), "Read legacy schema");
            const auto savedIdentity = session.selectedPart();
            xml->setAttribute("composerSchemaVersion", 99);
            const auto future = directory.getChildFile("Future.composer");
            require(xml->writeTo(future) && session.open(future).failed() && session.selectedPart() == savedIdentity,
                    "Reject future schema without replacing edit");
        }
        {
            ProjectSession session(directory);
            const auto source = directory.getChildFile("Channels.mid");
            juce::MidiFile midi;
            midi.setTicksPerQuarterNote(480);
            juce::MidiMessageSequence sequence;
            sequence.addEvent(juce::MidiMessage::tempoMetaEvent(600000));
            auto tempo = juce::MidiMessage::tempoMetaEvent(750000); tempo.setTimeStamp(1920); sequence.addEvent(tempo);
            sequence.addEvent(juce::MidiMessage::timeSignatureMetaEvent(4, 4));
            auto on = juce::MidiMessage::noteOn(7, 64, static_cast<juce::uint8>(99)); on.setTimeStamp(240); sequence.addEvent(on);
            auto off = juce::MidiMessage::noteOff(7, 64); off.setTimeStamp(720); sequence.addEvent(off);
            auto controller = juce::MidiMessage::controllerEvent(7, 64, 127); controller.setTimeStamp(120); sequence.addEvent(controller);
            midi.addTrack(sequence);
            { juce::FileOutputStream out(source); require(midi.writeTo(out, 0), "Write format-0 fixture"); }
            require(session.importMidi(source).wasOk(), "Import format 0, channel and tempo changes");
            const auto exported = directory.getChildFile("Channels-export.mid");
            require(session.exportMidi(exported).wasOk(), "Export imported channel data");
            juce::FileInputStream in(exported); juce::MidiFile roundtrip;
            require(roundtrip.readFrom(in), "Read channel roundtrip");
            bool foundNote = false, foundController = false;
            for (int t = 0; t < roundtrip.getNumTracks(); ++t)
                for (int e = 0; e < roundtrip.getTrack(t)->getNumEvents(); ++e)
                {
                    const auto& msg = roundtrip.getTrack(t)->getEventPointer(e)->message;
                    if (msg.isNoteOn()) foundNote = msg.getChannel() == 7 && msg.getNoteNumber() == 64 && msg.getVelocity() == 99;
                    if (msg.isController() && msg.getControllerNumber() == 64)
                        foundController |= msg.getChannel() == 7 && msg.getControllerValue() == 127;
                }
            require(foundNote && foundController, "Preserve MIDI channel and sustain events");
            juce::MidiMessageSequence tempos;
            roundtrip.findAllTempoEvents(tempos);
            require(tempos.getNumEvents() == 2 && std::abs(tempos.getEventPointer(1)->message.getTimeStamp()
                        / roundtrip.getTimeFormat() - 4) < 0.0002, "Retain tempo-map positions");
            // D43 replaced the old 4/4-only guard: a 3/4 file is imported and its meter is kept.
            auto otherMeter = sequence;
            auto threeFourSignature = juce::MidiMessage::timeSignatureMetaEvent(3, 4);
            threeFourSignature.setTimeStamp(0);
            otherMeter.addEvent(threeFourSignature);
            otherMeter.sort();
            juce::MidiFile threeFour; threeFour.setTicksPerQuarterNote(480); threeFour.addTrack(otherMeter);
            const auto otherMeterFile = directory.getChildFile("Channels-OtherMeter.mid");
            require(otherMeterFile.deleteFile() || !otherMeterFile.exists(), "Clear the other-meter fixture");
            { juce::FileOutputStream out(otherMeterFile); require(threeFour.writeTo(out), "Write 3/4 fixture"); }
            require(session.importMidi(otherMeterFile).wasOk(), "Import a 3/4 file instead of rejecting it");
            require(session.timeSignatureAt(0).numerator == 3 && session.timeSignatureAt(0).denominator == 4,
                    "Keep the imported meter");
            const auto current = session.selectedPart();
            juce::MidiMessageSequence unpaired; unpaired.addEvent(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(80)));
            juce::MidiFile missingOff; missingOff.setTicksPerQuarterNote(480); missingOff.addTrack(unpaired);
            const auto missing = directory.getChildFile("MissingOff.mid");
            { juce::FileOutputStream out(missing); require(missingOff.writeTo(out), "Write unpaired-note fixture"); }
            require(session.importMidi(missing).failed() && session.selectedPart() == current, "Reject unpaired note without data loss");
        }
        {
            ProjectSession session(directory);
            require(session.addTrack().wasOk() && session.undo() && session.musicalTrackCount() == 1,
                    "Undo new track in one step");
            require(session.redo() && session.musicalTrackCount() == 2, "Redo new track");
            require(session.addPart(1, 1000000, 16).failed(), "Reject parts beyond the engine time limit");
            std::vector<juce::ValueTree> ids;
            require(session.addNotes({{0, 2, 60, 80}, {1, 2, 60, 90}}, ids).wasOk(), "Editor can retain overlapping notes");
            const auto target = directory.getChildFile("Protected.mid");
            require(target.replaceWithText("previous contents"), "Create existing export destination");
            require(session.exportMidi(target).failed() && target.loadFileAsString() == "previous contents",
                    "Ambiguous MIDI overlap must not truncate notes or overwrite a file");
            require(session.newComposition().wasOk(), "Reset overlap fixture");
            require(session.addNotes({{0, 0.000001, 60, 80}}, ids).wasOk(), "Retain sub-tick note in project");
            require(session.exportMidi(target).failed() && target.loadFileAsString() == "previous contents",
                    "Sub-tick export fails without silent note loss");
        }
        {
            ProjectSession session(directory);
            const auto file = directory.getChildFile("Hybrid.composer");
            require(session.save(file).wasOk(), "Save hybrid base");
            auto xml = juce::XmlDocument::parse(projectPackage::editFile(file));
            auto* track = xml->getChildByName("TRACK");
            require(track != nullptr, "Native audio track");
            auto* audio = track->createNewChildElement("AUDIOCLIP");
            audio->setAttribute("id", "9001");
            audio->setAttribute("name", "Missing audio fixture");
            audio->setAttribute("start", 2.0);
            audio->setAttribute("length", 1.5);
            audio->setAttribute("source", directory.getChildFile("Missing.wav").getFullPathName());
            auto* plugin = track->createNewChildElement("PLUGIN");
            plugin->setAttribute("id", "9002");
            plugin->setAttribute("type", "vst");
            plugin->setAttribute("name", "Absent instrument fixture");
            plugin->setAttribute("filename", "/missing/Absent.vst3");
            plugin->setAttribute("composerInstrument", 1);
            plugin->setAttribute("state", "opaque-preset-state");
            require(xml->writeTo(projectPackage::editFile(file)) && session.open(file).wasOk(), "Open mixed MIDI/audio with missing instrument");
            const auto listed = session.parts();
            // D05: the audio clip is listed as an audio part, marked missing; the MIDI part stays the only MIDI one.
            require(listed.size() == 2 && std::count_if(listed.begin(), listed.end(), [](const auto& p) { return !p.audio; }) == 1
                && std::any_of(listed.begin(), listed.end(), [](const auto& p) { return p.audio && p.missing; })
                && session.instrumentName().contains("missing")
                && session.pluginWarnings().contains("Absent"), "Missing instrument visible with recovery guidance");
            require(session.save(file).wasOk(), "Resave missing instrument and audio");
            xml = juce::XmlDocument::parse(projectPackage::editFile(file));
            track = xml->getChildByName("TRACK");
            audio = track->getChildByName("AUDIOCLIP");
            require(audio && audio->getDoubleAttribute("start") == 2 && audio->getDoubleAttribute("length") == 1.5
                && audio->getStringAttribute("source").contains("Missing.wav"), "Preserve audio source and placement");
            bool retained = false;
            for (auto* child : track->getChildIterator())
                if (child->hasTagName("PLUGIN") && child->getStringAttribute("name") == "Absent instrument fixture")
                    retained = child->getStringAttribute("state") == "opaque-preset-state";
            require(retained, "Missing plugin opaque state retained");
            const auto identity = session.selectedPart();
            juce::PluginDescription missing;
            missing.name = "Failed replacement"; missing.isInstrument = true;
            missing.pluginFormatName = "VST3"; missing.fileOrIdentifier = "/missing/Failed.vst3";
            require(session.loadInstrument(missing).failed() && session.selectedPart() == identity
                && session.instrumentName().contains("Absent"), "Failed replacement retains old instrument and project");
            const auto hybridTrack = session.selectedTrackIdentity();
            auto& fixtureEdit = *tracktion::Engine::getEngines()[0]->getActiveEdits().getEdits()[0];
            tracktion::getAudioTracks(fixtureEdit)[0]->getOutput().setOutputToDeviceID("D11 preserved route");
            require(session.deleteTrack(hybridTrack).wasOk() && session.pluginWarnings().isEmpty(), "Delete hybrid track and instrument");
            require(session.undo() && session.selectPart(identity) && session.instrumentName().contains("Absent")
                && hybridTrack.getChildWithName(tracktion::IDs::AUDIOCLIP).isValid()
                && tracktion::getAudioTracks(fixtureEdit)[0]->getOutput().getOutputDeviceID() == "D11 preserved route",
                "Restore hybrid audio, routing and instrument");
            require(session.save(file).wasOk(), "Save restored hybrid track");
            xml = juce::XmlDocument::parse(projectPackage::editFile(file));
            retained = false;
            for (auto* child : xml->getChildByName("TRACK")->getChildIterator())
                if (child->hasTagName("PLUGIN") && child->getStringAttribute("name") == "Absent instrument fixture")
                    retained = child->getStringAttribute("state") == "opaque-preset-state";
            require(retained, "Deletion undo retains opaque instrument state");
            require(session.removeInstrument().wasOk() && session.instrumentName() == "None", "Remove missing instrument");
            require(session.undo() && session.instrumentName().contains("Absent"), "Undo restores missing instrument");
            require(session.redo() && session.instrumentName() == "None", "Redo removes instrument");
            xml = juce::XmlDocument::parse(projectPackage::editFile(file));
            xml->getChildByName("TRACK")->getChildByName("AUDIOCLIP")->setAttribute("length", -1.0);
            const auto invalid = directory.getChildFile("InvalidAudio.composer");
            require(xml->writeTo(invalid) && session.open(invalid).failed() && session.selectedPart() == identity,
                "Invalid audio rejects whole replacement");
        }
        {
            ProjectSession session(directory);
            const auto first = session.selectedTrackIdentity();
            const auto firstPart = session.selectedPart();
            std::vector<juce::ValueTree> notes;
            require(session.addNotes({{0, 2, 64, 95}}, notes).wasOk(), "Track deletion note fixture");
            require(session.addTrack().wasOk(), "Second track for context targeting");
            const auto second = session.selectedTrackIdentity();
            require(session.trackHasParts(first) && !session.trackHasParts(second)
                && !session.trackHasParts(juce::ValueTree("Missing")), "Only populated live tracks need deletion confirmation");
            require(session.renameTrack(first, "  Strings  ").wasOk() && session.trackNames()[0] == "Strings"
                && session.selectedTrackIdentity() == second, "Rename clicked track without changing selected track");
            require(session.undo() && session.trackNames()[0] == "Piano", "Undo track rename");
            require(session.renameTrack(first, "  ").failed() && session.redo()
                && session.trackNames()[0] == "Strings", "Blank name preserves track and redo");
            require(session.deleteTrack(first).wasOk() && session.musicalTrackCount() == 1
                && session.selectedTrackIdentity() == second && session.notes().empty(), "Delete nonselected track and recover piano roll");
            require(session.undo() && session.musicalTrackCount() == 2 && session.selectPart(firstPart)
                && session.notes().size() == 1 && session.notes()[0].value.pitch == 64,
                "Undo restores deleted track and notes");
            require(session.redo() && session.musicalTrackCount() == 1 && session.notes().empty(), "Redo track deletion");
            require(session.deleteTrack(first).failed(), "Stale track identity cannot delete another track");
            // D29: a document always keeps its master, so the empty project is the empty musical list.
            require(session.deleteTrack(second).wasOk() && session.musicalTrackCount() == 0
                && session.hasMasterTrack() && session.trackNames().size() == 1
                && !session.selectedTrackIdentity().isValid() // the strip shows its empty state, not the master
                && !session.selectedPart().isValid() && session.selectedTrackIndex() == -1
                && session.parts().empty(), "Final track deletion leaves an empty project");
            require(session.notes().empty() && session.lengthInBeats() == 0 && session.selectedPartStartInBeats() == 0
                && session.midiOutputID().isEmpty() && session.instrumentName() == "None" && session.canPlay(),
                "Empty project exposes safe editor and routing state");
            require(session.addNotes({{0, 1, 60, 80}}, notes).failed()
                && session.editNotes({{firstPart, {0, 1, 60, 80}}}).failed()
                && session.deleteNotes({firstPart}).failed() && session.seekInSelectedPart(0).failed()
                && session.setMidiOutput({}).failed() && session.addPart(0, 0).failed(),
                "Empty project rejects stale editing and routing actions");
            require(session.undo() && session.musicalTrackCount() == 1
                && session.trackHasParts(session.selectedTrackIdentity()) == false && session.parts().empty(),
                "Undo restores empty final track");
            require(session.redo() && session.musicalTrackCount() == 0 && session.hasMasterTrack(),
                "Redo removes final track again");
            const auto file = directory.getChildFile("DeletedTracks.composer");
            require(session.save(file).wasOk() && session.open(file).wasOk()
                && session.musicalTrackCount() == 0 && session.hasMasterTrack() && session.parts().empty()
                && !session.selectedPart().isValid(),
                "Save and reopen a zero-track project");
            require(session.addTrack().wasOk() && session.selectedTrackIdentity().isValid()
                && !session.selectedPart().isValid() && session.addPart(0, 0).wasOk()
                && session.addNotes({{0, 1, 72, 90}}, notes).wasOk(), "Recover from empty project by adding track and part");
            const auto restoredTrack = session.selectedTrackIdentity();
            require(session.deleteTrack(restoredTrack).wasOk() && session.musicalTrackCount() == 0,
                "Delete populated final track");
            require(session.undo() && session.notes().size() == 1 && session.notes()[0].value.pitch == 72
                && session.redo() && session.musicalTrackCount() == 0,
                "Undo and redo populated final track deletion");
        }
        {
            ProjectSession session(directory);
            const auto track = session.selectedTrackIdentity();
            const auto part = session.selectedPart();
            std::vector<juce::ValueTree> notes;
            require(session.addNotes({{0, 2, 67, 85}}, notes).wasOk(), "Final-part notes fixture");
            require(session.deletePart(part).wasOk() && session.musicalTrackCount() == 1
                && session.selectedTrackIdentity() == track && !session.selectedPart().isValid()
                && session.notes().empty() && !session.trackHasParts(track), "Final-part deletion keeps its empty track");
            require(session.deletePart(part).failed(), "Stale part deletion is rejected");
            require(session.undo() && session.selectedPart() == part && session.notes().size() == 1
                && session.notes()[0].value.pitch == 67, "Undo restores final part and notes");
            require(session.redo() && session.parts().empty(), "Redo deletes final part");
            const auto file = directory.getChildFile("EmptyTrack.composer");
            require(session.save(file).wasOk() && session.open(file).wasOk()
                && session.musicalTrackCount() == 1 && session.parts().empty()
                && !session.selectedPart().isValid() && session.selectedTrackIdentity().isValid(),
                "Reopen a track without any MIDI parts");
            require(session.addPart(0, 0).wasOk() && session.selectedPart().isValid(), "Create a new part on the retained track");
        }
        {
            ProjectSession session(directory);
            const auto part = session.selectedPart();
            const juce::Rectangle<float> area(100, 20, 160, 14);
            require(notePreview(session.notes(part), 16, area).empty(), "Empty part has no preview");
            std::vector<juce::ValueTree> ids;
            require(session.addNotes({{2, 4, 60, 80}, {2, 1, 64, 80}, {2, 0.01, 67, 80}, {8, 8, 72, 80}}, ids).wasOk(),
                    "Known preview chord, short and long note fixture");
            const auto marks = notePreview(session.notes(part), 16, area);
            require(marks.size() == 4 && marks[0].getX() == 120 && marks[0].getWidth() == 40
                && marks[1].getX() == 120 && marks[1].getWidth() == 10
                && marks[2].getWidth() == 1 && marks[3].getRight() == area.getRight()
                && marks[0].getY() > marks[1].getY() && marks[1].getY() > marks[2].getY()
                && marks[2].getY() > marks[3].getY(), "Preview maps local beats, durations and ascending pitch");
            require(session.addPart(0, 24).wasOk() && session.notes().empty()
                && session.notes(part).size() == 4 && session.selectedPart() != part,
                "Preview query reads unselected part without changing selection");
            require(session.notes(juce::ValueTree("Missing")).empty(), "Stale preview identity is safe");
            require(session.selectPart(part), "Select fixture for editing");
            auto changed = session.notes();
            changed[0].value = {4, 2, 65, 80};
            require(session.editNotes({changed[0]}).wasOk(), "Edit preview fixture");
            auto hasMovedMark = [&] {
                for (const auto& mark : notePreview(session.notes(part), 16, area))
                    if (mark.getX() == 140 && mark.getWidth() == 20) return true;
                return false;
            };
            require(hasMovedMark(),
                "Preview observes note movement and resizing");
            require(session.undo() && notePreview(session.notes(part), 16, area) == marks,
                "Preview observes undo");
            require(session.redo() && hasMovedMark(),
                "Preview observes redo");
            require(session.deleteNotes(ids).wasOk() && notePreview(session.notes(part), 16, area).empty()
                && session.undo(), "Preview observes deletion and restoration");
            const auto before = notePreview(session.notes(part), 16, area);
            const auto file = directory.getChildFile("Preview.composer");
            require(session.save(file).wasOk() && session.open(file).wasOk()
                && notePreview(session.notes(), 16, area) == before, "Preview survives save/reopen");
            auto clipped = notePreview({{{}, {-1, 3, 60, 80}}, {{}, {15, 4, 72, 80}}, {{}, {16, 1, 80, 80}}}, 16, area);
            require(clipped.size() == 2 && clipped[0].getX() == area.getX()
                && clipped[1].getRight() == area.getRight(), "Preview clips notes at both part boundaries");
            const auto scaled = notePreview(session.notes(), 16, {200, 20, 320, 14});
            require(std::any_of(scaled.begin(), scaled.end(), [](const auto& mark) {
                return mark.getX() == 280 && mark.getWidth() == 40;
            }), "Preview follows translated and scaled part bounds");
            const auto single = notePreview({{{}, {0, 16, 60, 80}}}, 16, area);
            require(single.size() == 1 && single[0].getWidth() == 160
                && std::abs(single[0].getCentreY() - area.getCentreY()) < 0.001,
                "Single long note is centred and legible");
        }
        // Keep 250 px in the viewport for these gestures, clear of the sticky master and zoom strip.
        constexpr int trackGestureHeight = 36 + 340 + ZoomScrollBars::thickness;
        {
            ProjectSession session(directory);
            for (int i = 0; i < 12; ++i) require(session.addTrack().wasOk(), "Scrollable track fixture");
            require(session.addPart(0, 80).wasOk(), "Far-away part enables horizontal scroll");
            Arrangement arrangement(session);
            arrangement.setSize(1000, trackGestureHeight);
            arrangement.onChanged = [&] { arrangement.refresh(); };
            juce::Viewport* viewport = nullptr;
            for (auto* child : arrangement.getChildren())
                if (auto* found = dynamic_cast<juce::Viewport*>(child)) viewport = found;
            require(viewport != nullptr, "Arrangement viewport exists");
            const auto before = arrangement.createComponentSnapshot(arrangement.getLocalBounds());
            viewport->setViewPosition(400, 0);
            require(viewport->getViewPositionX() == 400, "Fixture scrolled horizontally");
            const auto after = arrangement.createComponentSnapshot(arrangement.getLocalBounds());
            for (int y = 74; y < 200; ++y)
                for (int x = 0; x < 130; ++x)
                    require(before.getPixelAt(x, y) == after.getPixelAt(x, y),
                            "Track column pixels stay fixed during horizontal scroll");
            viewport->setViewPosition(400, trackHeight::normal * 5);
            auto* timeline = viewport->getViewedComponent();
            const juce::Point<float> point(410, static_cast<float>(24 + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight + trackHeight::normal * 6 + 10));
            const juce::MouseEvent click(juce::Desktop::getInstance().getMainMouseSource(), point,
                juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 1.0f, 0, 0, 0, 0,
                timeline, timeline, juce::Time::getCurrentTime(), point, juce::Time::getCurrentTime(), 1, false);
            timeline->mouseDown(click);
            require(session.selectedTrackIndex() == 6,
                    "Fixed header selects aligned track after horizontal and vertical scrolling");
        }
        {
            ProjectSession session(directory);
            const auto originalPart = session.selectedPart();
            const auto originalNames = session.trackNames();
            const auto originalParts = session.parts();
            Arrangement arrangement(session);
            arrangement.setSize(1000, trackGestureHeight + style::trackBandHeight); // D101: the track band moves the empty column down
            arrangement.onChanged = [&] { arrangement.refresh(); };
            juce::Viewport* viewport = nullptr;
            for (auto* child : arrangement.getChildren())
                if (auto* found = dynamic_cast<juce::Viewport*>(child)) viewport = found;
            require(viewport != nullptr, "Quick creation viewport");
            auto* timeline = viewport->getViewedComponent();
            // D101 reverses D93's "no +": the track band's "+" is the one button in the timeline; it opens
            // the creation menu (registry commands) and never creates a track itself.
            int creationButtons = 0;
            for (auto* child : timeline->getChildren())
                if (auto* button = dynamic_cast<juce::Button*>(child)) creationButtons += button->getTitle() == "Add track" ? 1 : 100;
            require(creationButtons == 1, "The track band's \"+\" is the timeline's only button");
            const auto doubleClick = [&](juce::Point<float> point, int clicks = 2,
                                         int modifiers = juce::ModifierKeys::leftButtonModifier)
            {
                const juce::MouseEvent event(juce::Desktop::getInstance().getMainMouseSource(), point,
                    juce::ModifierKeys(modifiers), 1.0f, 0, 0, 0, 0, timeline, timeline,
                    juce::Time::getCurrentTime(), point, juce::Time::getCurrentTime(), clicks, false);
                timeline->mouseDown(event);
                timeline->mouseDoubleClick(event);
                timeline->mouseUp(event);
            };
            doubleClick({60, 40.0f + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight}); // the name: the glyph opens the D149 picker
            // Canvas, beyond the fixed column: a double-click here must not create a track.
            doubleClick({static_cast<float>(arrangement.trackColumnWidth() + 20), 100.0f + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight});
            doubleClick({10, 10});
            doubleClick({10, 110.0f + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight}, 1);
            doubleClick({10, 110.0f + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight}, 2, juce::ModifierKeys::rightButtonModifier);
            juce::PopupMenu::dismissAllActiveMenus();
            require(session.trackNames() == originalNames, "Headers, canvas, ruler, single and right clicks do not create tracks");
            doubleClick({10, 110.0f + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight});
            require(session.musicalTrackCount() == 2 && session.selectedTrackIndex() == 1
                && session.trackNames()[1] == "Track 2", "Double-click appends exactly one default selected track");
            require(session.parts().size() == originalParts.size()
                && session.parts()[0].identity == originalPart && session.parts()[0].track == 0
                && session.selectedPart() == originalPart, "Quick creation preserves existing parts");
            require(session.undo() && session.trackNames() == originalNames && session.redo()
                && session.musicalTrackCount() == 2, "Double-click has one undoable creation transaction");
            arrangement.refresh();
            arrangement.performCommand(command::addTrack);
            require(session.musicalTrackCount() == 3 && session.selectedTrackIndex() == 2,
                    "Add track command uses shared creation and selects the appended track");
            require(session.undo() && session.musicalTrackCount() == 2 && session.redo()
                && session.musicalTrackCount() == 3, "Add track command undo/redo");
            const auto names = session.trackNames();
            const auto file = directory.getChildFile("QuickTracks.composer");
            require(session.save(file).wasOk() && session.open(file).wasOk()
                && session.trackNames() == names && session.parts().size() == originalParts.size()
                && session.parts()[0].track == 0, "Quick tracks retain order and parts through save/reopen");
            for (int i = 0; i < 12; ++i) require(session.addTrack().wasOk(), "Quick creation scroll fixture");
            require(session.addPart(0, 80).wasOk(), "Quick creation horizontal scroll fixture");
            arrangement.refresh();
            const int columnBefore = arrangement.trackColumnWidth();
            viewport->setViewPosition(400, timeline->getHeight());
            require(arrangement.trackColumnWidth() == columnBefore,
                    "Horizontal scrolling keeps the fixed track column width");
            const int count = session.musicalTrackCount();
            doubleClick({410, static_cast<float>(24 + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight + count * trackHeight::normal + 18)});
            require(session.musicalTrackCount() == count + 1, "Scrolled empty-column double-click creates one track");
            const auto last = session.selectedTrackIdentity();
            require(session.deleteTrack(last).wasOk(), "Delete appended track");
            arrangement.refresh();
            while (session.musicalTrackCount() > 0)
            {
                if (!session.selectedTrackIdentity().isValid() || session.selectedTrackIdentity() == session.masterTrackIdentity()) require(session.selectTrack(0), "Select a musical channel");
                require(session.deleteTrack(session.selectedTrackIdentity()).wasOk(), "Empty project fixture");
            }
            arrangement.refresh();
            viewport->setViewPosition(0, 0);
            arrangement.performCommand(command::addTrack);
            require(session.musicalTrackCount() == 1 && session.selectedTrackIndex() == 0,
                    "Add track command creates the first track");
            require(session.undo() && session.musicalTrackCount() == 0 && session.hasMasterTrack(),
                "Undo restores empty project");
            arrangement.refresh();
            doubleClick({10, 100.0f + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight});
            require(session.musicalTrackCount() == 1 && session.selectedTrackIndex() == 0,
                    "Empty-column double-click creates first track");
        }
        {
            ProjectSession session(directory);
            const auto first = session.selectedTrackIdentity();
            const auto part = session.selectedPart();
            std::vector<juce::ValueTree> notes;
            require(session.addNotes({{0, 1, 64, 90}}, notes).wasOk(), "Batch deletion note fixture");
            require(session.addTrack().wasOk(), "Batch empty track");
            const auto second = session.selectedTrackIdentity();
            require(session.addTrack().wasOk() && session.addPart(2, 4).wasOk(), "Batch populated track");
            const auto third = session.selectedTrackIdentity();
            require(session.addTrack().wasOk(), "Batch survivor");
            const auto survivor = session.selectedTrackIdentity();
            require(session.selectTrack(0) && session.selectTrack(2, true)
                && session.selectedTrackIdentities() == std::vector<juce::ValueTree>{first, second, third}
                && session.selectedTrackIdentity() == third, "Shift selects ordered range and active endpoint");
            require(session.selectTrack(1, true) && session.selectedTrackIdentities().size() == 2,
                    "Shift shrinks range around original anchor");
            require(session.selectTrack(2) && session.selectTrack(0, true)
                && session.selectedTrackIdentities() == std::vector<juce::ValueTree>{first, second, third},
                    "Shift selects range backwards");
            require(!session.selectTrack(99, true) && session.selectedTrackIdentities().size() == 3,
                    "Invalid selection preserves range");
            const auto names = session.trackNames();
            require(session.deleteTracks({first, juce::ValueTree("stale")}).failed()
                && session.trackNames() == names && session.selectedTrackIdentities().size() == 3,
                    "Batch validates every target before mutation");
            require(session.deleteTracks({}).failed(), "Reject empty deletion batch");
            require(session.deleteTracks({first, second, third, first}).wasOk()
                && session.musicalTrackCount() == 1 && !session.selectedTrackIdentity().isValid()
                && session.trackIdentity(0) == survivor
                && session.parts().empty(), "Batch removes captured tracks once and leaves nothing selected");
            require(session.undo() && session.trackNames() == names && session.parts().size() == 2
                && session.notes(part).size() == 1 && session.notes(part)[0].value.pitch == 64,
                    "One undo restores whole batch and notes in original order");
            require(session.redo() && session.musicalTrackCount() == 1 && session.parts().empty(),
                    "One redo deletes whole batch");
            require(session.selectPart(part) == false && session.selectedTrackIdentities().size() == 1,
                    "Stale part selection does not replace recovered selection");
            const auto file = directory.getChildFile("BatchDelete.composer");
            require(session.save(file).wasOk() && session.open(file).wasOk() && session.musicalTrackCount() == 1
                && session.selectedTrackIdentities().size() == 1, "Batch deletion persists and open resets selection");
        }
        {
            ProjectSession session(directory);
            require(session.addTrack().wasOk(), "Range gesture empty track");
            const auto empty = session.selectedTrackIdentity();
            Arrangement arrangement(session);
            arrangement.setSize(1000, trackGestureHeight);
            arrangement.onChanged = [&] { arrangement.refresh(); };
            juce::Viewport* viewport = nullptr;
            for (auto* child : arrangement.getChildren())
                if (auto* found = dynamic_cast<juce::Viewport*>(child)) viewport = found;
            require(viewport != nullptr, "Range gesture viewport");
            auto* timeline = viewport->getViewedComponent();
            const auto headerClick = [&](int row, bool shift)
            {
                const juce::Point<float> point(10, static_cast<float>(24 + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight + row * trackHeight::normal + 10));
                const juce::MouseEvent event(juce::Desktop::getInstance().getMainMouseSource(), point,
                    juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier
                        | (shift ? juce::ModifierKeys::shiftModifier : 0)), 1.0f, 0, 0, 0, 0,
                    timeline, timeline, juce::Time::getCurrentTime(), point, juce::Time::getCurrentTime(), 1, false);
                timeline->mouseDown(event);
                timeline->mouseUp(event); // a click inside a multi-selection selects on release
            };
            headerClick(0, false);
            headerClick(1, true);
            require(session.selectedTrackIdentities().size() == 2, "Shift header gesture selects two tracks");
            headerClick(1, false);
            require(timeline->keyPressed(juce::KeyPress(juce::KeyPress::backspaceKey))
                && session.musicalTrackCount() == 1 && session.trackName(empty).isEmpty(),
                    "Empty selection deletes immediately without dialog");
        }
        {
            ProjectSession session(directory);
            const auto part = session.selectedPart();
            Arrangement arrangement(session);
            arrangement.setSize(1000, 300);
            arrangement.onChanged = [&] { arrangement.refresh(); };
            int seeks = 0;
            arrangement.onSeek = [&] { ++seeks; };
            juce::Viewport* viewport = nullptr;
            for (auto* child : arrangement.getChildren())
                if (auto* found = dynamic_cast<juce::Viewport*>(child)) viewport = found;
            require(viewport != nullptr, "Playhead drag viewport");
            auto* timeline = viewport->getViewedComponent();
            const auto rulerEvent = [&](juce::Point<float> point)
            {
                return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point,
                    juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 1.0f, 0, 0, 0, 0,
                    timeline, timeline, juce::Time::getCurrentTime(), point, juce::Time::getCurrentTime(), 1, false);
            };
            // Beat positions come from the live fixed column width, not a remembered 130 pixels.
            const float column = static_cast<float>(arrangement.trackColumnWidth());
            const auto beatAt = [column](double beat) { return column + static_cast<float>(beat * 18.0); };
            // D113: a click on the ruler locates the playhead on release; only the playhead's grip scrubs.
            timeline->mouseDown(rulerEvent({beatAt(4), 10.0f}));
            require(std::abs(session.positionInBeats()) < 1e-6 && seeks == 0, "Ruler press alone does not seek");
            timeline->mouseUp(rulerEvent({beatAt(4), 10.0f}));
            require(std::abs(session.positionInBeats() - 4) < 1e-6 && seeks == 1, "Ruler click seeks and reports navigation");
            timeline->mouseDown(rulerEvent({beatAt(4), 10.0f}));
            timeline->mouseDrag(rulerEvent({beatAt(8.5), 10.0f}));
            require(std::abs(session.positionInBeats() - 8.5) < 1e-6 && seeks == 3, "Playhead drag follows the pointer");
            timeline->mouseDrag(rulerEvent({beatAt(12), 10.0f}));
            require(std::abs(session.positionInBeats() - 12) < 1e-6 && seeks == 4, "Playhead drag seeks continuously");
            timeline->mouseUp(rulerEvent({beatAt(12), 10.0f}));
            timeline->mouseDrag(rulerEvent({beatAt(2), 10.0f}));
            require(std::abs(session.positionInBeats() - 12) < 1e-6 && seeks == 4, "Dragging after release does not seek");
            require(!session.isModified() && !session.canUndo() && session.selectedPart() == part,
                    "Ruler drag leaves musical history and selection unchanged");
            timeline->mouseDown(rulerEvent({column + 20.0f, 34.0f + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight}));
            timeline->mouseDrag(rulerEvent({column + 56.0f, 34.0f + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight}));
            timeline->mouseUp(rulerEvent({column + 56.0f, 34.0f + locator::bandHeight + session.tempoTrackHeight() + style::trackBandHeight}));
            require(std::abs(session.parts()[0].start - 2) < 1e-6 && std::abs(session.positionInBeats() - 12) < 1e-6,
                    "Drag that starts on a part still moves the part without seeking");
            // D113: a drag elsewhere on the ruler selects time and leaves the playhead where it is.
            timeline->mouseDown(rulerEvent({beatAt(2), 10.0f}));
            timeline->mouseDrag(rulerEvent({beatAt(6), 10.0f}));
            timeline->mouseUp(rulerEvent({beatAt(6), 10.0f}));
            require(session.timelineSelection() && std::abs(session.positionInBeats() - 12) < 1e-6 && seeks == 4,
                    "Ruler drag away from the playhead selects timeline time without seeking");
        }
        {
            ProjectSession session(directory.getChildFile("RollKeybed"));
            require(session.addPart(0, 0).wasOk(), "Keybed part");
            PianoRoll roll(session);
            roll.setSize(900, 520);
            roll.refresh();
            juce::Image image(juce::Image::ARGB, roll.getWidth(), roll.getHeight(), true);
            { juce::Graphics g(image); roll.paintEntireComponent(g, false); }
            // The initial scroll puts C5 at the top of the keybed column, which starts below the ruler.
            // The keybed is a piano keyboard: seven equal white keys per octave with narrower black
            // keys over them, while the rows stay semitones and carry the pitch class as a tint.
            const auto keybed = roll.keybedBounds();
            require(! keybed.isEmpty(), "The keybed keeps its own column geometry");
            const juce::Rectangle<int> keyArea(keybed.getX(), keybed.getY() - (127 - 72) * 18, keybed.getWidth(), 128 * 18);
            const auto keyOf = [&keyArea](int pitch) { return style::keybedKeyBounds(keyArea, pitch, 0, 127, 18); };
            const auto rowOf = [&keyArea](int pitch) { return style::pitchRowBounds(keyArea, pitch, 0, 127, 18); };
            const auto cKey = keyOf(60);
            const auto cRow = rowOf(60);
            require(cKey && cRow && std::abs(cKey->getBottom() - static_cast<float>(cRow->getBottom())) < 0.01f
                    && std::abs(keyOf(62)->getHeight() - 18.0f * 12.0f / 7.0f) <= 1.0f
                    && std::abs(keyOf(61)->getHeight() - 22.5f) < 0.01f
                    && std::abs(keyOf(61)->getWidth() - keybed.getWidth() * 0.57f) < 0.01f,
                    "Piano-roll keybed paints a piano: equal white keys per octave and narrower black keys");
            // A black key's own row, a white key's exposed band, and the deck beside the black keys.
            require(image.getPixelAt(keybed.getX() + 2, juce::roundToInt(keyOf(61)->getCentreY())) == style::colours::background
                    && image.getPixelAt(keybed.getX() + 2, keybed.getY() + 190) == style::colours::capLight
                    && image.getPixelAt(keybed.getX() + 70, keybed.getY() + 230) == style::colours::capLight,
                    "Piano-roll keybed paints white and black keys from the shared kit");
            // The editor grid carries the pitch class: a white key's row is lighter than a black key's.
            const auto gridRowPixel = [&image, &keybed](int pitch)
            { return image.getPixelAt(keybed.getRight() + 12, keybed.getY() + (72 - pitch) * 18 + 9); }; // past the 3-pixel out-of-scale edge
            const auto gridRowTopPixel = [&image, &keybed](int pitch)
            { return image.getPixelAt(keybed.getRight() + 5, keybed.getY() + (72 - pitch) * 18); };
            // D06.3: with the scale rows on (the default), C#, outside C major, takes the faint red tint.
            require(gridRowPixel(62) != gridRowPixel(61) && gridRowPixel(62) != style::colours::canvas
                    && gridRowPixel(61) != style::colours::canvas && gridRowPixel(61).getRed() > style::colours::canvas.getRed()
                    && gridRowPixel(61).getRed() > gridRowPixel(61).getGreen() - 8,
                    "Piano-roll rows are dark for black keys and light for white keys; out-of-scale rows take the faint red");
            require(image.getPixelAt(keybed.getRight() + 2, keybed.getY() + (72 - 61) * 18 + 9) == style::colours::outOfScale
                        && image.getPixelAt(keybed.getRight() + 2, keybed.getY() + (72 - 62) * 18 + 9) == gridRowPixel(62),
                    "An out-of-scale row carries the red edge at the grid's visible left; an in-scale row does not");
            // The C-B seal sits on the B row's top edge; the C#-C edge above C stays plain.
            require(gridRowTopPixel(59) == style::colours::background.darker(0.6f)
                    && gridRowTopPixel(64) == style::colours::canvas
                    && gridRowTopPixel(60) == gridRowPixel(60),
                    "Piano-roll seals C-B and F-E and never the C#-C edge");
        }
        {
            ProjectSession session(directory.getChildFile("RollKeybedAudition"));
            require(session.addPart(0, 0).wasOk(), "Keybed audition part");
            const auto beforeUndo = session.canUndo(), beforeModified = session.isModified();
            // The samples read the key bodies: the D06.3 scale marks are off here.
            session.setChordRollView({ chord::Fold::off, false });
            PianoRoll roll(session);
            roll.setSize(900, 520);
            roll.refresh();
            juce::String status;
            roll.onStatus = [&status](juce::String text) { status = text; };
            juce::Component* keys = nullptr;
            juce::Component* canvas = nullptr;
            for (auto* child : roll.getChildren())
            {
                if (child->getTitle() == "MIDI pitches") keys = child;
                if (auto* viewport = dynamic_cast<juce::Viewport*>(child)) canvas = viewport->getViewedComponent();
            }
            require(keys != nullptr && canvas != nullptr, "Keybed and note area exist for the audition");
            // The keybed column reads left-to-right as a velocity ramp: loud at the left edge, soft at
            // the right, strictly falling in between.
            bool ramp = PianoRoll::keybedVelocity(0.0f, 64) == 127
                && PianoRoll::keybedVelocity(63.0f, 64) == 1
                && PianoRoll::keybedVelocity(-20.0f, 64) == 127
                && PianoRoll::keybedVelocity(400.0f, 64) == 1;
            for (int x = 1; x < 63; ++x)
                ramp = ramp && PianoRoll::keybedVelocity((float) x - 1.0f, 64) >= PianoRoll::keybedVelocity((float) x, 64);
            require(ramp, "Keybed velocity falls from the left edge to the right edge");
            const juce::Rectangle<int> keyArea(0, -(127 - 72) * 18, keys->getWidth(), 128 * 18);
            const auto c4 = style::keybedKeyBounds(keyArea, 60, 0, 127, 18);
            require(c4.has_value(), "Keybed C4 key is painted");
            const auto keyEvent = [keys](juce::Point<float> point, bool down)
            {
                return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point,
                    juce::ModifierKeys(down ? juce::ModifierKeys::leftButtonModifier : 0), 1.0f, 0, 0, 0, 0,
                    keys, keys, juce::Time::getCurrentTime(), point, juce::Time::getCurrentTime(), 1, false);
            };
            const auto render = [&roll]
            {
                juce::Image image(juce::Image::ARGB, roll.getWidth(), roll.getHeight(), true);
                { juce::Graphics g(image); roll.paintEntireComponent(g, false); }
                return image;
            };
            // A press lights the key in the part's track colour and reports why it cannot sound here:
            // the headless test has no audio output and no instrument, but the key still answers.
            const auto keybed = roll.keybedBounds();
            const auto c4Sample = juce::Point<int>(keybed.getRight() - 4, keybed.getY() + juce::roundToInt(c4->getCentreY()));
            require(render().getPixelAt(c4Sample.x, c4Sample.y) == style::colours::capLight,
                "The untouched C4 key is the plain deck");
            keys->mouseDown(keyEvent(c4->getCentre(), true));
            require(render().getPixelAt(c4Sample.x, c4Sample.y) == session.trackColour(session.trackIdentity(0)),
                "Pressing a key lights it in the part's track colour");
            require(status.containsIgnoreCase("instrument") || status.containsIgnoreCase("audio"),
                "A press with nothing to play it through explains itself in the status bar");
            // The transport tick recomputes the key lights every frame; a track with nothing to play it
            // through must still show the pressed key.
            roll.setPlayhead(0);
            require(render().getPixelAt(c4Sample.x, c4Sample.y) == session.trackColour(session.trackIdentity(0)),
                "The pressed key stays lit on the transport tick without an instrument");
            keys->mouseUp(keyEvent(c4->getCentre(), false));
            require(render().getPixelAt(c4Sample.x, c4Sample.y) == style::colours::capLight,
                "Releasing the key returns it to the deck");
            require(session.canUndo() == beforeUndo && session.isModified() == beforeModified,
                "Keybed audition never enters the history or dirties the document");
            // Hovering a note-area row lights the same pitch on the keys without sounding anything.
            const auto d4 = style::keybedKeyBounds(keyArea, 62, 0, 127, 18);
            require(d4.has_value(), "Keybed D4 key is painted");
            const auto d4Sample = juce::Point<int>(keybed.getRight() - 4, keybed.getY() + juce::roundToInt(d4->getCentreY()));
            const auto rowY = static_cast<float>((127 - 62) * 18 + 9);
            const auto canvasEvent = [canvas](juce::Point<float> point)
            {
                return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point,
                    juce::ModifierKeys(), 1.0f, 0, 0, 0, 0, canvas, canvas, juce::Time::getCurrentTime(),
                    point, juce::Time::getCurrentTime(), 1, false);
            };
            require(render().getPixelAt(d4Sample.x, d4Sample.y) == style::colours::capLight,
                "The untouched D4 key is the plain deck");
            canvas->mouseMove(canvasEvent({ 300.0f, rowY }));
            require(render().getPixelAt(d4Sample.x, d4Sample.y) != style::colours::capLight
                    && render().getPixelAt(d4Sample.x, d4Sample.y) != session.trackColour(session.trackIdentity(0)),
                "Hovering the D4 row lights the D4 key with its own cue");
            const auto auditioned = session.auditionedPitches();
            require(std::none_of(auditioned.begin(), auditioned.end(), [](bool lit) { return lit; }),
                "Hovering the editor never sounds a note");
            canvas->mouseExit(canvasEvent({ 300.0f, rowY }));
            require(render().getPixelAt(d4Sample.x, d4Sample.y) == style::colours::capLight,
                "Leaving the note area clears the key cue");
        }
        {
            ProjectSession session(directory.getChildFile("RollScrub"));
            require(session.addPart(0, 0).wasOk(), "Piano-roll scrub part");
            const bool couldUndo = session.canUndo(), wasModified = session.isModified();
            PianoRoll roll(session);
            roll.setSize(900, 520);
            roll.refresh();
            juce::Component* ruler = nullptr;
            for (auto* child : roll.getChildren())
                if (child->getTitle().startsWith("Bars and grid")) ruler = child;
            require(ruler != nullptr, "Piano-roll ruler exists");
            const auto rulerEvent = [&](juce::Point<float> point)
            {
                return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point,
                    juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 1.0f, 0, 0, 0, 0,
                    ruler, ruler, juce::Time::getCurrentTime(), point, juce::Time::getCurrentTime(), 1, false);
            };
            ruler->mouseDown(rulerEvent({176.0f, 10.0f}));
            require(std::abs(session.positionInBeats() - 2) < 1e-6, "Piano-roll ruler press seeks");
            ruler->mouseDrag(rulerEvent({484.0f, 10.0f}));
            require(std::abs(session.positionInBeats() - 5.5) < 1e-6, "Piano-roll ruler drag follows the pointer");
            ruler->mouseUp(rulerEvent({484.0f, 10.0f}));
            ruler->mouseDrag(rulerEvent({88.0f, 10.0f}));
            require(std::abs(session.positionInBeats() - 5.5) < 1e-6, "Piano-roll drag after release does not seek");
            require(session.canUndo() == couldUndo && session.isModified() == wasModified,
                    "Piano-roll ruler drag leaves musical history clean");
        }
        checkHostedInstrument(directory, false);
        if (argc > 1 && juce::String(argv[1]) == "--native-instruments")
        {
            juce::AudioPluginFormatManager formats;
            juce::addDefaultFormatsToManager(formats);
            ProjectSession session(directory);
            require(session.initialisePlayback().wasOk(), "Native installed-instrument clock");
            juce::MessageManager::getInstance()->runDispatchLoopUntil(500);
            for (auto* format : formats.getFormats())
            {
                const auto file = format->getName() == "VST3" ? "/Library/Audio/Plug-Ins/VST3/Zebra2.vst3"
                    : "AudioUnit:Synths/aumu,dls ,appl";
                juce::OwnedArray<juce::PluginDescription> descriptions;
                format->findAllTypesForFile(descriptions, file);
                require(!descriptions.isEmpty(), "Discover installed test instrument");
                auto description = *descriptions[0];
                require(description.isInstrument, "Detected instrument");
                require(session.loadInstrument(description).wasOk(), "Load installed instrument");
                for (int i = 0; i < 600 && session.isLoadingInstrument(); ++i)
                    juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
                require(session.instrumentName().contains(description.name), "Instrument loaded on selected track");
                std::vector<juce::ValueTree> notes;
                require(session.addNotes({{0, 2, 60, 90}}, notes).wasOk(), "Instrument passage");
                const auto project = directory.getChildFile("Native-" + format->getName() + ".composer");
                require(session.save(project).wasOk() && !session.isModified(), "Save hosted instrument cleanly");
                require(session.play().wasOk(), "Hosted playback needs no external MIDI output");
                juce::MessageManager::getInstance()->runDispatchLoopUntil(300);
                require(session.isPlaying() && session.positionInBeats() > 0, "Native hosted transport advances");
                session.stop();
                juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
                require(session.newComposition().wasOk() && session.open(project).wasOk()
                    && session.instrumentName().contains(description.name) && session.pluginWarnings().isEmpty(),
                    "Reopen installed instrument without missing state");
                require(session.showInstrumentEditor().wasOk(), "Create native plugin editor");
                juce::MessageManager::getInstance()->runDispatchLoopUntil(200);
                require(session.removeInstrument().wasOk() && session.undo()
                    && session.instrumentName().contains(description.name), "Undo native instrument removal");
                std::cout << "Native " << format->getName() << " loading/playback/state/editor lifecycle PASS; listening NOT VERIFIED\n";
                require(session.newComposition().wasOk(), "Reset native test");
            }
        }
        directory.deleteRecursively();
        std::cout << "PASS: session, gestures, arrangement, undo/redo, schema compatibility, MIDI roundtrip and failed IO\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        directory.deleteRecursively();
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
