#include "ProjectSession.h"
#include "Orchestra.h"
#include "AraSourceRate.h"
#include "TrackDisable.h"
#include "AudioRecordQueue.h"
#include "SessionRecovery.h"
#include "TrackFilter.h"
#include "ChordPlayback.h"
#include "ChordInput.h"
#include "RandomColours.h"
#include "ArticulationValidation.h"
#include "AudioInputRouting.h"
#include "InputTrimPlugin.h"
#include "MidiChaseState.h"
#include "CountIn.h"
#include "StereoWidthPlugin.h"
#include "BuiltinFx.h"
#include "PartGainPlugin.h"
#include "ChannelMutePlugin.h"
#include "ParameterAction.h"
#include "RackModulatorNodes.h"
#include <ComposerStyle.h>
#include "AudioInputPermission.h"
#include "PluginWindow.h"
#include "PluginQuarantine.h"
#include "DocumentXml.h"
#include "ProjectPackage.h"
#include "AudioFades.h"
#include <array>
#include <map>
#include <cmath>
#include <tuple>
#include <utility>
#include <stdexcept>
#include <unordered_set>
#include "ProjectSessionHelpers.h"
#include "OutputChannels.h"

namespace te = tracktion;
namespace composer
{
juce::String midiRoute(te::AudioTrack& track)
{
    if (auto* device = dynamic_cast<te::MidiOutputDevice*>(track.getOutput().getOutputDevice(false)))
        return device->getDeviceID();
    const auto id = track.getOutput().getOutputDeviceID();
    // Tracktion's native MIDI output IDs retain their type even while the device is absent.
    return id.startsWith("midiout_") ? id : juce::String();
}
double clipBeats(const te::Clip& clip)
{
    return clip.edit.tempoSequence.toBeats(clip.getPosition().time).getLength().inBeats();
}

bool validPartRange(te::Edit& edit, double start, double length)
{
    return std::isfinite(start) && std::isfinite(length) && start >= 0 && length > 0
        && start + length <= 1000000
        && edit.tempoSequence.toTime(te::BeatPosition::fromBeats(start + length)) <= te::Edit::getMaximumEditEnd();
}

// FX sends only: a D58 sidechain feed is never found, edited or removed through the sends API.
te::AuxSendPlugin* findAuxSend(te::AudioTrack& track, int bus)
{
    for (auto* plugin : track.pluginList)
        if (auto* send = dynamic_cast<te::AuxSendPlugin*>(plugin))
            if (send->getBusNumber() == bus && !sidechain::tagged(send->state))
                return send;
    return nullptr;
}

te::AuxReturnPlugin* findAuxReturn(te::AudioTrack& track)
{
    for (auto* plugin : track.pluginList)
        if (auto* ret = dynamic_cast<te::AuxReturnPlugin*>(plugin))
            return ret;
    return nullptr;
}

int auxBusOf(te::AuxReturnPlugin& ret) { return ret.busNumber.get(); }

ProjectSession::ProjectSession(const juce::File& settingsDirectory)
    : ProjectSession(std::make_shared<EngineHost>(settingsDirectory)) {}

ProjectSession::ProjectSession(std::shared_ptr<EngineHost> shared)
    : host(std::move(shared)), quarantine(host->quarantine), engine(host->engine.get())
{
    morphFollower.startTimerHz(20);
    gainStageFollower.startTimerHz(20);
    // D111: the new project is the front one from here, so building it publishes to nobody else's graph.
    activate();
    if (!std::exchange(host->launchChecked, true)
        && quarantine->adoptedAtLaunch() && !interruptedStartupDocument().isAChildOf(recoveryDirectory())) markStartupLoad({});
    const auto result = newComposition();
    if (result.failed())
    {
        deactivate();
        throw std::runtime_error(result.getErrorMessage().toStdString());
    }
    host->monitorFx(); // D60: once a master route exists
}

// D111: engine-wide state belongs to the front project: device listeners, plugin editor hooks, the TAP
// surface, Monitor FX's master route and the application preferences this project caches.
void ProjectSession::activate()
{
    if (isFront()) return;
    if (host->front != nullptr) host->front->deactivate();
    host->front = this;
    composer::araSource::atEngineRate = [this](const juce::File& original)
    {
        // Tracktion builds the playback graph (and sets a part up in its plugin) on its own, before the session
        // gets to: the first ask for a file on the message thread makes its copy.
        const bool onMessageThread = juce::MessageManager::existsAndIsCurrentThread();
        const auto key = original.getFullPathName();
        const auto rate = onMessageThread ? araTargetRate() : 0.0;
        const auto root = onMessageThread ? mediaRoot().getFullPathName() : juce::String();
        {
            const std::scoped_lock hold(araRateLock);
            if (onMessageThread && (araRateMemoRate != rate || araRateMemoRoot != root))
            {
                araRateCopies.clear();
                araRateMemoRate = rate;
                araRateMemoRoot = root;
            }
            if (const auto found = araRateCopies.find(key); found != araRateCopies.end()) return found->second;
        }
        if (onMessageThread) (void) makeAraRateCopy(original);
        const std::scoped_lock hold(araRateLock);
        const auto found = araRateCopies.find(key);
        return found != araRateCopies.end() ? found->second : original;
    };
    auto& hooks = *host->hooks;
    // F03: the windows Tracktion creates for plugin editors hand unconsumed keys to the project.
    hooks.key = [this](const juce::KeyPress& key) { return onPluginWindowKey && onPluginWindowKey(key); };
    hooks.header = [this](const juce::ValueTree& plugin) -> std::unique_ptr<juce::Component>
    { return pluginWindowHeader && canSidechain(plugin) ? pluginWindowHeader(plugin) : nullptr; };
    hooks.shown = [this](te::Plugin& plugin)
    {
        pluginsShownSinceSave.addIfNotAlreadyThere(plugin.itemID);
        pluginsNeedingFlush.addIfNotAlreadyThere(plugin.itemID);
    };
    hooks.embed = [this](te::Plugin& plugin) { return embeddedPluginEditor ? embeddedPluginEditor(plugin) : nullptr; };
    hooks.recordingFile = [this](te::Track& track, const juce::String& extension) { return newRecordingFile(track, extension); };
    hooks.quarantined = [this](const juce::String& notice) { if (onPluginQuarantined) onPluginQuarantined(notice); };
    hooks.masterOutputPair = [this] { return masterOutputPair(); };
    hooks.monitorChanged = [this] { if (onMonitorFxChanged) onMonitorFxChanged(); };

    auto& properties = engine->getPropertyStorage().getPropertiesFile();
    // The click level is an application setting kept by the engine's property storage, so a new
    // session starts where the composer left it.
    metronomeGain = juce::jlimit(0.2f, 1.0f, static_cast<float>(static_cast<double>(
        engine->getPropertyStorage().getProperty(te::SettingID::lastClickTrackLevel,
            juce::Decibels::decibelsToGain(metronomeDefaultDb)))));
    // D31: chase is on until the composer turns it off; the preference belongs to the application.
    midiChaseEnabledState = properties.getBoolValue("chaseMidiStateOnLocate", true);
    // D70: the anti-click edge fades, an application preference read when the playback graph is built.
    audioFades::antiClick = properties.getBoolValue(audioFades::settingKey, false);
    // D67: the automatic monitoring mode is an application preference, default On arm or selection.
    autoMonitoringState = static_cast<AutoMonitoring>(juce::jlimit(0, 3,
        properties.getIntValue("autoMidiMonitoring", static_cast<int>(AutoMonitoring::onArmOrSelection))));
    loadLatencySettings();
    {
        auto* surface = new TapSurface(engine->getExternalControllerManager(), *this);
        tapSurface = surface;
        tapController = engine->getExternalControllerManager().addController(surface);
        setTapTrigger(tap::Trigger::fromString(properties.getValue("tapTempoMidiTrigger")));
    }
    loadViewPresetMidiTriggers();
    refreshViewTriggerListeners();
    engine->getDeviceManager().addChangeListener(this);
    engine->getDeviceManager().deviceManager.addChangeListener(this);
    engine->getPluginManager().knownPluginList.addChangeListener(this); // D87: a scan can bring an ARA plugin back
    if (edit == nullptr) return; // still being constructed

    chase::Registry::instance().clear();
    chordPlayback::Registry::instance().clear();
    transpose::Registry::instance().clear();
    audioInputCacheDirty = true;
    const bool wasClean = !isModified();
    edit->setClickTrackVolume(metronomeGain);
    if (wasClean) edit->resetChangedStatus();
    // The device may have changed while this project was behind.
    reconcileAra();
    reconcileRouting();
    refreshMidiChase();
    refreshTransposition();
    updateLowLatency();
    updateAudioInputs();
    edit->dispatchPendingUpdatesSynchronously();
    allocatePlayback();
    host->monitorFx().publish();
}

void ProjectSession::deactivate()
{
    if (!isFront()) return;
    endTrackStateGesture();
    stop();
    stopStepListening(); // D103: no device may keep calling a listener of a project that is behind
    tapLearn.reset();
    viewTriggerHub.reset();
    viewPresetLearnSlot = 0;
    armMacroMap({}, {});
    detachLiveInputFeedback();
    resetMeterClient();
    if (edit != nullptr)
        for (auto* plugin : te::getAllPlugins(*edit, false))
            if (plugin->windowState != nullptr) plugin->windowState->closeWindowExplicitly();
    engine->getPluginManager().knownPluginList.removeChangeListener(this);
    engine->getDeviceManager().removeChangeListener(this);
    engine->getDeviceManager().deviceManager.removeChangeListener(this);
    if (tapController) engine->getExternalControllerManager().deleteController(tapController);
    tapController = nullptr;
    tapSurface = nullptr;
    // The device's normal buffer comes back; the preference is reloaded on return.
    const bool manual = std::exchange(lowLatencyManual, false);
    const bool automatic = std::exchange(lowLatencyAuto, false);
    updateLowLatency();
    lowLatencyManual = manual;
    lowLatencyAuto = automatic;
    if (edit != nullptr) edit->getTransport().freePlaybackContext();
    *host->hooks = {};
    host->front = nullptr;
}

bool ProjectSession::isFront() const { return host->front == this; }

void ProjectSession::allocatePlayback()
{
    if (isFront()) edit->getTransport().ensureContextAllocated();
}

ProjectSession::~ProjectSession()
{
    composer::araSource::atEngineRate = nullptr;
    instrumentLoaded = nullptr; // D89: its listener is already gone
    // An async open's Edit not yet adopted goes while the engine exists; the owner released the loader
    // handle (joining its thread) before destroying the session.
    if (pendingOpen) { const std::scoped_lock hold(pendingOpen->lock); pendingOpen->edit.reset(); }
    cancelAudioImport(); // D05: the job's thread stops and removes what it wrote
    quantiseJobs.reset(); // D73: render and detection threads stop
    resetMeterClient();
    endTrackStateGesture(); cancelInstrumentLoad(); detachLiveInputFeedback(); stop();
    tapInhibitor.reset(); // declared before `edit`, so it would outlive it
    midiPreviewState.reset(); // D102: its undo hold must not outlive the edit
    stopStepListening(); // D103: no device may keep calling a listener that is about to go
    tapLearn.reset();
    viewTriggerHub.reset();
    releaseMacroListeners();
    automationTouch.reset();
    deactivate();
    // The edit is destroyed after the members declared below it, and resolves its clips' files while it goes:
    // from here it resolves against the root as it is now, and reads no member that is already gone.
    if (edit) edit->filePathResolver = [root = mediaRoot()](const juce::String& stored) { return projectPackage::resolve(root, stored); };
    waitForRecoveryWorker(true);
    forgetUntitledMedia();
}
void ProjectSession::changeListenerCallback(juce::ChangeBroadcaster* source)
{
    if (source == &engine->getPluginManager().knownPluginList) { reconcileAra(); return; }
    // D106: a device, rate or input change stops an audio take first, keeping what it recorded.
    if (!recordingAudioTracks.empty() && deviceFingerprint() != audioTakeDevice) stop();
    audioInputCacheDirty = true;
    refreshViewTriggerListeners();
    const auto result = updateLowLatency();
    if (result.failed()) lowLatencyError = result.getErrorMessage();
}

juce::Result ProjectSession::initialisePlayback()
{
    auto& devices = engine->getDeviceManager();
    if (!host->playbackInitialised)
    {
        // D65: every MIDI input keeps the last minute for Capture MIDI.
        engine->getPropertyStorage().setProperty(te::SettingID::retrospectiveRecord, capture::windowSeconds);
        devices.initialise(0, 2);
        devices.setMidiDeviceScanIntervalSeconds(1);
        host->playbackInitialised = true;
    }
    // Device start/reconfiguration defers Tracktion's clock and graph setup.
    // Finish it on the message thread before a caller allocates/starts a context.
    devices.deviceManager.dispatchPendingMessages();
    devices.dispatchPendingUpdates();
    auto* device = devices.deviceManager.getCurrentAudioDevice();
    if (!device || !device->isOpen() || device->getActiveOutputChannels().isZero())
        return juce::Result::fail("No audio output available. Open Audio settings and choose an available device.");
    return updateLowLatency();
}
std::unique_ptr<juce::AudioDeviceSelectorComponent> ProjectSession::createAudioSettings()
{
    stop();
    // Keep settings available when initialisation fails so the user can recover.
    initialisePlayback();
    return std::make_unique<juce::AudioDeviceSelectorComponent>(engine->getDeviceManager().deviceManager,
        0, 512, 0, 512, false, false, false, false);
}
juce::String ProjectSession::midiOutputOwner(const juce::String& deviceID, const juce::ValueTree& exceptTrack) const
{
    if (deviceID.isEmpty()) return {};
    for (auto* track : channelTracks(*edit))
        if (track->state != exceptTrack && midiRoute(*track) == deviceID) return track->getName();
    return {};
}

std::unique_ptr<juce::PluginListComponent> ProjectSession::createPluginSettings()
{
    stop();
    auto& manager = engine->getPluginManager();
    return std::make_unique<juce::PluginListComponent>(manager.pluginFormatManager, manager.knownPluginList,
        engine->getPropertyStorage().getAppCacheFolder().getChildFile("PluginScanDeadMansPedal"),
        &engine->getPropertyStorage().getPropertiesFile(), true);
}
juce::AudioPluginFormatManager& ProjectSession::pluginFormatManager() { return engine->getPluginManager().pluginFormatManager; }
juce::KnownPluginList& ProjectSession::knownPluginList() { return engine->getPluginManager().knownPluginList; }
juce::File ProjectSession::pluginScanDeadMansPedal() const
{
    return engine->getPropertyStorage().getAppCacheFolder().getChildFile("PluginScanDeadMansPedal");
}
std::vector<std::pair<juce::AudioPluginFormat*, juce::FileSearchPath>> ProjectSession::startupPluginScanTargets()
{
    std::vector<std::pair<juce::AudioPluginFormat*, juce::FileSearchPath>> targets;
    auto& properties = engine->getPropertyStorage().getPropertiesFile();
    for (auto* format : engine->getPluginManager().pluginFormatManager.getFormats())
    {
        const auto name = format->getName();
        if (name == "AudioUnit" || name == "VST3")
            targets.emplace_back(format, juce::PluginListComponent::getLastSearchPath(properties, *format));
    }
    return targets;
}
juce::Array<juce::PluginDescription> ProjectSession::instruments() const
{
    juce::Array<juce::PluginDescription> result;
    for (const auto& description : engine->getPluginManager().knownPluginList.getTypes())
        if (description.isInstrument && (description.pluginFormatName == "VST3" || description.pluginFormatName == "AudioUnit"))
            result.add(description);
    return result;
}
juce::String ProjectSession::instrumentName(const juce::ValueTree& target) const
{
    auto* track = resolveTrack(target);
    if (track != nullptr) if (const auto link = trackLink(track->state)) return link->label(); // D151
    if (auto* p = instrument(track)) return p->getName() + (p->isMissing() ? " (missing)" : "");
    if (auto* rack = track != nullptr ? instrumentRackOf(*track) : nullptr) return rack->type->rackName.get();
    return "None";
}
juce::String ProjectSession::pluginWarnings() const
{
    juce::StringArray missing;
    for (auto* track : channelTracks(*edit))
        for (auto* p : track->pluginList)
            if (p->isMissing()) missing.add(track->getName() + ": " + p->getName());
    juce::StringArray warnings;
    if (!missing.isEmpty()) warnings.add("Missing plugins: " + missing.joinIntoString(", ")
        + ". State retained. Install the plugin and reopen, or replace it using FX 1.");
    for (auto* track : channelTracks(*edit))
        if (const auto route = midiRoute(*track); route.isNotEmpty())
            warnings.add(track->getName() + ": legacy MIDI route retained (" + route
                + "). To migrate, choose VirtualExternal in FX 1 (replaces this route), then configure MIDI and audio return in its editor.");
    for (auto* track : channelTracks(*edit))
        if (trackOutputUnresolved(track->state))
            warnings.add(track->getName() + ": saved bus destination is missing. Routing stays unresolved until you choose an output.");
    return warnings.joinIntoString("\n");
}
void ProjectSession::synchronisePluginState()
{
    for (auto* p : te::getAllPlugins(*edit, true))
    {
        // Some plugins (Kontakt) write different bytes on every flush, and report parameter changes after
        // loading, with nothing changed. A state difference therefore counts only for a plugin whose editor
        // was open since the last save or open: the editor is where the composer changes a plugin itself.
        const bool showing = p->windowState != nullptr && p->windowState->isWindowShowing();
        const bool couldBeEdited = showing || pluginsShownSinceSave.contains(p->itemID);
        if (!couldBeEdited) continue;
        if (!showing && !pluginsNeedingFlush.contains(p->itemID)) continue;
        const auto before = p->state.createCopy();
        p->flushPluginStateToValueTree();
        if (!showing) pluginsNeedingFlush.removeAllInstancesOf(p->itemID);
        if (!before.isEquivalentTo(p->state)) modified = true;
    }
    edit->getUndoManager().dispatchPendingMessages();
}
bool ProjectSession::isModified() const
{
    // F03: the session's own flag is the authority. Tracktion's own changed flag is raised by work
    // the app performs on its own outside the model — the running window's transport, MIDI and
    // device upkeep — so it reported a project as dirty within a second of saving it and asked the
    // composer to save again on quit. A genuine plugin-state change is still caught where it
    // matters, by synchronisePluginState() at every discard decision.
    return modified;
}
void ProjectSession::setPlayStartMode(PlayStartMode mode)
{
    // Document view state: no undo step and no dirty flag, like the editor panel.
    playStartModeState = mode;
}
void ProjectSession::cancelInstrumentLoad()
{
    stopTimer();
    pendingInstrument = nullptr;
    pendingTrack = {};
    addingToRack = false;
    loadStatus.clear();
    instrumentQueue.clear();
    finishInstrumentStep(juce::Result::fail("The instrument load was cancelled."));
}
void ProjectSession::finishInstrumentStep(const juce::Result& result)
{
    instrumentStep.clear();
    if (auto done = std::exchange(instrumentLoaded, nullptr)) done(result);
}
void ProjectSession::loadInstrumentStep(const juce::PluginDescription& description, const juce::ValueTree& identity,
                                        const juce::String& step, std::function<void(juce::Result)> done)
{
    if (pendingInstrument) return done(juce::Result::fail("An instrument is still loading."));
    instrumentStep = step;
    instrumentLoaded = std::move(done);
    // A plugin that loads at once has already reported by the time this returns.
    if (const auto result = loadInstrument(description, { identity }); result.failed()) finishInstrumentStep(result);
}
juce::Result ProjectSession::loadInstrument(const juce::PluginDescription& description,
                                           const std::vector<juce::ValueTree>& tracks)
{
    if (pendingInstrument) return juce::Result::fail("An instrument is still loading.");
    instrumentQueue.clear();
    for (const auto& identity : tracks)
        if (auto* track = resolveTrack(identity); track != nullptr && trackKind::isMidi(track->state) && !trackFrozen(identity) && !trackDisabled(identity)) // D81, D83
            instrumentQueue.push_back(identity);
    if (instrumentQueue.empty()) return juce::Result::fail("Choose MIDI tracks for the instrument.");
    queuedInstrument = description;
    const auto first = instrumentQueue.front();
    instrumentQueue.erase(instrumentQueue.begin());
    // The loader targets the active track; swapping only that keeps the composer's selection intact.
    const auto previous = std::exchange(activeTrack, first);
    const auto result = loadInstrument(description);
    activeTrack = previous;
    if (result.failed()) instrumentQueue.clear();
    return result;
}
juce::Result ProjectSession::loadInstrument(const juce::PluginDescription& description)
{
    if (!selectedTrack()) return juce::Result::fail("Create a track before loading an instrument.");
    if (!trackKind::isMidi(selectedTrack()->state))
        return juce::Result::fail(trackKind::isAudio(selectedTrack()->state) ? trackKind::instrumentRefusal
                                                                            : "Routing channels and the master host audio effects, not instruments.");
    if (!description.isInstrument || (description.pluginFormatName != "VST3" && description.pluginFormatName != "AudioUnit"))
        return juce::Result::fail("Choose a VST3 or Audio Unit instrument.");
    if (trackDisabled(selectedTrack()->state)) return juce::Result::fail(trackDisable::message); // D83
    if (pendingInstrument) return juce::Result::fail("An instrument is still loading.");
    // Loading keeps the transport running: Tracktion rebuilds the graph and D31 chases held notes.
    engine->getPluginManager().knownPluginList.addType(description);
    pendingInstrument = edit->getPluginCache().createNewPlugin(te::ExternalPlugin::xmlTypeName, description);
    if (!pendingInstrument) return juce::Result::fail("Instrument creation failed; the previous instrument is retained.");
    pendingInstrument->state.setProperty("composerInstrument", true, nullptr);
    pendingTrack = selectedTrack()->state;
    pendingInstrument->initialiseFully();
    loadStarted = juce::Time::getMillisecondCounterHiRes();
    loadStatus = "Loading " + description.name + "...";
    timerCallback();
    if (pendingInstrument) startTimer(50);
    return loadStatus.startsWith("Failed") ? juce::Result::fail(loadStatus) : juce::Result::ok();
}
void ProjectSession::placeInstrument()
{
    auto* plugin = dynamic_cast<te::ExternalPlugin*>(pendingInstrument.get());
    for (auto* track : channelTracks(*edit))
        if (track->state == pendingTrack)
        {
            // D59.3a: a slot holding an instrument rack takes the new instrument inside the rack.
            if (auto* rack = instrumentRackOf(*track))
            {
                edit->getUndoManager().beginNewTransaction("Add instrument to rack");
                pendingInstrument->state.removeProperty("composerInstrument", nullptr);
                // D150: with output channels the rack came with them, so its one instrument is replaced and the
                // channels keep their numbers. An instrument chosen in the rack itself still joins it.
                te::Plugin* only = nullptr;
                int instruments = 0;
                for (auto* node : rack->type->getPlugins()) if (node->isSynth()) { only = node; ++instruments; }
                const bool replaces = !addingToRack && instruments == 1 && !outputChannel::channelsOf(*track).empty();
                if (replaces ? !replaceRackInstrument(*track, *rack->type, *only, *pendingInstrument)
                             : !addToInstrumentRack(*rack->type, *pendingInstrument))
                {
                    loadStatus = "Failed to add " + plugin->getName() + " to the rack.";
                    break;
                }
                // D151: in a linked track's rack it takes the place of the link.
                if (const auto link = linkedTrack::linkOf(*track))
                {
                    const auto fed = removeLinkNode(*track);
                    for (const auto* connection : rack->type->getConnections())
                        if (connection->destID.get() == plugin->itemID && connection->destPin.get() == 0) { rack->type->removeConnection(connection->sourceID.get(), connection->sourcePin.get(), plugin->itemID, 0); break; }
                    for (const auto& [source, pin] : fed) rack->type->addConnection(source, pin, plugin->itemID, 0);
                }
                adoptLinks(*track, plugin);
                if (!replaces) adoptOutputs(*track, *rack->type, *pendingInstrument);
                reconcileOutputs();
                modified = true;
                loadStatus = "Added " + plugin->getName() + " to " + rack->type->rackName.get();
                if (instrumentQueue.empty()) showOnLoad(*plugin);
                break;
            }
            edit->getUndoManager().beginNewTransaction("Replace instrument");
            if (auto* old = instrumentSlot(track)) { old->windowState->closeWindowExplicitly(); old->deleteFromParent(); pruneSidechains(); }
            track->pluginList.insertPlugin(pendingInstrument, 0, nullptr);
            adoptLinks(*track, plugin); // D151
            // Instruments are the first FX slot, independent of an existing audio destination.
            if (midiRoute(*track).isNotEmpty()) routeToMainOutput(*track);
            modified = true;
            loadStatus = "Loaded " + plugin->getName();
            // A multi-track load opens only the last instrument's window.
            if (instrumentQueue.empty()) showOnLoad(*plugin);
            break;
        }
}
void ProjectSession::timerCallback()
{
    auto* plugin = dynamic_cast<te::ExternalPlugin*>(pendingInstrument.get());
    if (!plugin) return;
    if (!plugin->getAudioPluginInstance() && plugin->isInitialisingAsync()
        && juce::Time::getMillisecondCounterHiRes() - loadStarted < 30000) return;
    stopTimer();
    if (!plugin->getAudioPluginInstance())
    {
        loadStatus = "Failed to load instrument: " + plugin->getLoadError() + ". Previous instrument retained.";
        pendingInstrument = nullptr;
        pendingTrack = {};
        addingToRack = false;
        instrumentQueue.clear();
        finishInstrumentStep(juce::Result::fail(loadStatus));
        return;
    }
    if (instrumentStep.isEmpty()) placeInstrument();
    else runUndoStep(instrumentStep, [this] { placeInstrument(); return !loadStatus.startsWith("Failed"); });
    pendingInstrument = nullptr;
    pendingTrack = {};
    addingToRack = false;
    finishInstrumentStep(loadStatus.startsWith("Failed") ? juce::Result::fail(loadStatus) : juce::Result::ok());
    // D93: a multi-track load continues with the next track once this one has finished.
    while (!instrumentQueue.empty())
    {
        const auto next = instrumentQueue.front();
        instrumentQueue.erase(instrumentQueue.begin());
        if (resolveTrack(next) == nullptr) continue;
        const auto previous = std::exchange(activeTrack, next);
        const auto result = loadInstrument(queuedInstrument);
        activeTrack = previous;
        if (result.wasOk()) break;
    }
}
juce::Result ProjectSession::removeInstrument()
{
    if (trackFrozen(selectedTrackIdentity())) return juce::Result::fail(frozenMessage); // D81
    cancelInstrumentLoad();
    if (auto* rack = selectedTrack() != nullptr ? instrumentRackOf(*selectedTrack()) : nullptr)
    {
        // The rack's definition goes with its one instance; undo restores both.
        stop();
        edit->getUndoManager().beginNewTransaction("Remove instrument rack");
        const auto result = removeInstrumentRack(*rack);
        reconcileOutputs();
        pruneSidechains();
        modified = true;
        return result;
    }
    if (selectedTrack() != nullptr && linkedTrack::linkOf(*selectedTrack())) return unlinkInstrument(selectedTrackIdentity()); // D151
    if (auto* p = instrument(selectedTrack()))
    {
        stop();
        edit->getUndoManager().beginNewTransaction("Remove instrument");
        p->windowState->closeWindowExplicitly();
        p->deleteFromParent();
        pruneSidechains();
        stop();
        modified = true;
    }
    return juce::Result::ok();
}
juce::Result ProjectSession::showInstrumentEditor()
{
    // D151: a linked track opens the window of the instrument it plays, in a rack or not.
    const auto link = selectedTrack() != nullptr ? linkedTrack::linkOf(*selectedTrack()) : linkedTrack::Link();
    if (link) if (const auto state = trackLink(selectedTrack()->state); state->problem.isNotEmpty()) return juce::Result::fail(state->problem);
    auto* host = link ? linkedTrack::trackOf(*edit, link) : selectedTrack();
    if (!link && host != nullptr && instrumentRackOf(*host) != nullptr)
        return juce::Result::fail("An instrument rack is edited in the FX Racks tab.");
    if (host != nullptr && trackDisabled(host->state)) return juce::Result::fail(trackDisable::message); // D83
    auto* p = link ? dynamic_cast<te::ExternalPlugin*>(linkedTrack::instrumentOf(*edit, link)) : instrument(host);
    if (p && p->isDisabled()) return juce::Result::fail(quarantineMessage(p->getName(), quarantine->reason(p->getIdentifierString())));
    if (!p || !p->getAudioPluginInstance()) return juce::Result::fail("Instrument unavailable. Scan plugins and load or replace the instrument.");
    p->showWindowExplicitly();
    return juce::Result::ok();
}
void ProjectSession::applyMetronome()
{
    if (edit == nullptr) return;
    const bool wasClean = !isModified();
    metronomeEnabledState = false;
    edit->clickTrackEnabled = false;
    edit->clickTrackEmphasiseBars = true;
    edit->setClickTrackVolume(metronomeGain);
    if (wasClean) edit->resetChangedStatus();
}
ProjectSession::CountIn ProjectSession::countIn() const
{
    const int stored = engine->getPropertyStorage().getProperty(te::SettingID::countInMode);
    return stored == static_cast<int>(te::Edit::CountIn::oneBar) ? CountIn::oneBar
         : stored == static_cast<int>(te::Edit::CountIn::twoBar) ? CountIn::twoBars : CountIn::off;
}
juce::Result ProjectSession::setCountIn(CountIn bars)
{
    if (isPlaying() || isRecording()) return juce::Result::fail("Stop the transport before changing the count-in.");
    // Tracktion's own setting: its Record counts in from it, and Play reads the same bars.
    engine->getPropertyStorage().setProperty(te::SettingID::countInMode, static_cast<int>(
        bars == CountIn::oneBar ? te::Edit::CountIn::oneBar : bars == CountIn::twoBars ? te::Edit::CountIn::twoBar : te::Edit::CountIn::none));
    return juce::Result::ok();
}
std::vector<juce::Colour> ProjectSession::favouriteColours() const
{
    std::vector<juce::Colour> colours;
    for (const auto& token : juce::StringArray::fromTokens(applicationSettings().getValue("favouriteColours"), ",", ""))
        if (token.trim().isNotEmpty() && colours.size() < static_cast<size_t>(maximumFavouriteColours))
            colours.push_back(juce::Colour::fromString(token.trim()));
    return colours;
}
void ProjectSession::setFavouriteColours(const std::vector<juce::Colour>& colours)
{
    juce::StringArray tokens;
    for (const auto& colour : colours)
        if (tokens.size() < maximumFavouriteColours && !tokens.contains(colour.toString())) tokens.add(colour.toString());
    applicationSettings().setValue("favouriteColours", tokens.joinIntoString(","));
    applicationSettings().saveIfNeeded();
}
bool ProjectSession::openPluginOnLoad() const
{
    return engine->getPropertyStorage().getPropertiesFile().getBoolValue("openPluginOnLoad", true);
}
juce::Result ProjectSession::setOpenPluginOnLoad(bool open)
{
    auto& properties = engine->getPropertyStorage().getPropertiesFile();
    properties.setValue("openPluginOnLoad", open);
    return properties.saveIfNeeded() ? juce::Result::ok() : juce::Result::fail("The plugin setting could not be saved.");
}
bool ProjectSession::followPlayhead() const
{
    if (!host->followPlayhead)
        host->followPlayhead = engine->getPropertyStorage().getPropertiesFile().getBoolValue("followPlayhead", true);
    return *host->followPlayhead;
}
juce::Result ProjectSession::setFollowPlayhead(bool follow)
{
    auto& properties = engine->getPropertyStorage().getPropertiesFile();
    properties.setValue("followPlayhead", follow);
    host->followPlayhead = follow;
    return properties.saveIfNeeded() ? juce::Result::ok() : juce::Result::fail("The playhead setting could not be saved.");
}
bool ProjectSession::continuousScrolling() const
{
    if (!host->continuousScrolling)
        host->continuousScrolling = engine->getPropertyStorage().getPropertiesFile().getBoolValue("continuousScrolling", false);
    return *host->continuousScrolling;
}
juce::Result ProjectSession::setContinuousScrolling(bool continuous)
{
    auto& properties = engine->getPropertyStorage().getPropertiesFile();
    properties.setValue("continuousScrolling", continuous);
    host->continuousScrolling = continuous;
    return properties.saveIfNeeded() ? juce::Result::ok() : juce::Result::fail("The playhead setting could not be saved.");
}
void ProjectSession::showOnLoad(te::Plugin& plugin)
{
    if (!isFront() || !openPluginOnLoad()) return;
    // D139-D141: Clef's own effects have their editor at once. The picker closes asynchronously, and
    // Tracktion refuses a window while it is still modal, so the window opens on the next message.
    if (builtinFx::isType(plugin.getPluginType()))
    {
        juce::MessageManager::callAsync([alive = std::weak_ptr<int>(lifetime), safe = te::SafeSelectable<te::Plugin>(plugin)]
        { if (!alive.expired() && safe != nullptr) safe->showWindowExplicitly(); });
        return;
    }
    auto* external = dynamic_cast<te::ExternalPlugin*>(&plugin);
    if (external == nullptr) return;
    if (external->getAudioPluginInstance() && juce::Component::getCurrentlyModalComponent() == nullptr)
    {
        external->showWindowExplicitly();
        return;
    }
    // The window opens once the plugin has its instance (an effect can still be initialising on a background
    // thread) and no modal component is up: the plugin picker closes asynchronously after a choice, and
    // Tracktion quietly refuses a plugin window while it is still modal. The wait (up to 30 s) holds only a
    // weak reference: a closed session or a removed plugin ends it, and it never outlives the Edit.
    struct Poll
    {
        static void run(std::weak_ptr<int> alive, ProjectSession* session, te::SafeSelectable<te::ExternalPlugin> plugin, int attempts)
        {
            juce::Timer::callAfterDelay(100, [alive, session, plugin, attempts]
            {
                if (alive.expired() || plugin == nullptr) return;
                const bool ready = plugin->getAudioPluginInstance() != nullptr;
                if (ready && juce::Component::getCurrentlyModalComponent() == nullptr)
                {
                    if (session->isFront() && session->openPluginOnLoad()) plugin->showWindowExplicitly();
                    return;
                }
                if (attempts > 0 && (ready || plugin->isInitialisingAsync())) run(alive, session, plugin, attempts - 1);
            });
        }
    };
    Poll::run(lifetime, this, te::makeSafeRef(*external), 300);
}
bool ProjectSession::countInOnPlay() const
{
    return engine->getPropertyStorage().getPropertiesFile().getBoolValue("countInOnPlay", false);
}
juce::Result ProjectSession::setCountInOnPlay(bool onPlay)
{
    auto& properties = engine->getPropertyStorage().getPropertiesFile();
    properties.setValue("countInOnPlay", onPlay);
    return properties.saveIfNeeded() ? juce::Result::ok() : juce::Result::fail("The count-in setting could not be saved.");
}
juce::Result ProjectSession::setMetronomeEnabled(bool enabled)
{
    if (edit == nullptr) return juce::Result::fail("No composition is open.");
    const bool wasClean = !isModified();
    metronomeEnabledState = enabled;
    edit->clickTrackEnabled = enabled;
    // A downbeat accent is what makes a click useful to a composer; it is not a user setting.
    edit->clickTrackEmphasiseBars = true;
    if (wasClean) edit->resetChangedStatus();
    return juce::Result::ok();
}
double ProjectSession::metronomeVolumeDb() const
{
    return juce::Decibels::gainToDecibels(static_cast<double>(metronomeGain));
}
juce::Result ProjectSession::setMetronomeVolumeDb(double db)
{
    if (edit == nullptr) return juce::Result::fail("No composition is open.");
    if (!std::isfinite(db)) return juce::Result::fail("Metronome level must be a finite number.");
    const bool wasClean = !isModified();
    // Tracktion clamps the click gain to 0.2..1.0; mirror it so the stored setting tells the truth.
    const auto gain = static_cast<float>(juce::Decibels::decibelsToGain(juce::jlimit(metronomeMinimumDb, 0.0, db)));
    metronomeGain = juce::jlimit(0.2f, 1.0f, gain);
    edit->setClickTrackVolume(metronomeGain);
    if (wasClean) edit->resetChangedStatus();
    return juce::Result::ok();
}
int ProjectSession::legatoOverlapTicks() const
{
    return std::clamp(engine->getPropertyStorage().getPropertiesFile().getIntValue("legatoOverlapTicks", 0), 0, 960);
}
juce::Result ProjectSession::setLegatoOverlapTicks(int ticks)
{
    if (ticks < 0 || ticks > 960) return juce::Result::fail("Legato overlap: 0 to 960 ticks.");
    auto& properties = engine->getPropertyStorage().getPropertiesFile();
    properties.setValue("legatoOverlapTicks", ticks);
    properties.saveIfNeeded();
    return juce::Result::ok();
}
juce::Result ProjectSession::setMidiChaseEnabled (bool enabled)
{
    midiChaseEnabledState = enabled;
    auto& properties = engine->getPropertyStorage().getPropertiesFile();
    properties.setValue ("chaseMidiStateOnLocate", enabled);
    properties.saveIfNeeded();
    refreshMidiChase();
    updateLowLatency();
    return juce::Result::ok();
}
void ProjectSession::refreshMidiChase()
{
    if (!isFront()) return; // D111: the playback registries describe the front project only
    auto& registry = chase::Registry::instance();
    if (edit == nullptr) { registry.clear(); refreshChordPlayback(); return; }
    for (auto* track : channelTracks(*edit))
    {
        const auto trackID = track->itemID.getRawID();
        if (! midiChaseEnabledState) { registry.publish (trackID, {}); continue; }
        std::vector<te::MidiClip*> clips;
        for (auto* item : track->getClips())
            if (auto* midi = dynamic_cast<te::MidiClip*> (item)) clips.push_back (midi);
        registry.publish (trackID, clips.empty() ? nullptr : chase::build (clips));
    }
    registry.sweep();
    // D06.2: the same moments (a document, a play start, a locate) republish the chords of Play via.
    refreshChordPlayback();
}

juce::Result ProjectSession::newComposition(bool starterPianoPart)
{
    endTrackStateGesture();
    // te::createEmptyEdit with Tracktion's default track only when the starter part needs it.
    const auto id = te::ProjectItemID::createNewID({});
    te::Edit::Options options { *engine, te::loadEditFromFile(*engine, {}, id), id };
    options.numAudioTracks = starterPianoPart ? 1 : 0;
    auto candidate = te::Edit::createEdit(std::move(options));
    if (!candidate)
        return juce::Result::fail("Could not create the composition.");
    candidate->tempoSequence.getTempo(0)->setBpm(120);
    te::MidiClip::Ptr midi;
    if (starterPianoPart)
    {
        candidate->ensureNumberOfAudioTracks(1);
        auto* track = channelTracks(*candidate)[0];
        track->setName("Piano");
        midi = te::insertMIDIClip(*track, "MIDI part", candidate->tempoSequence.toTime(
            te::BeatRange { te::BeatPosition::fromBeats(0), te::BeatPosition::fromBeats(16) }));
        if (!midi)
            return juce::Result::fail("Could not create the MIDI part.");
    }
    candidate->state.setProperty("composerSchemaVersion", 3, nullptr);
    // Track construction during Undo must not lazily create the scene tree through the undo manager.
    candidate->getSceneList();
    candidate->getUndoManager().clearUndoHistory();
    candidate->resetChangedStatus();
    cancelInstrumentLoad();
    stop();
    resetMeterClient();
    clip = nullptr;
    if (isFront()) // D111: a project loading behind leaves the front one's registries alone
    {
        chase::Registry::instance().clear();
        chordPlayback::Registry::instance().clear();
        transpose::Registry::instance().clear();
    }
    chordAuditioned.clear();
    auditioned.clear();
    armMacroMap({}, {}); // D59.2: map mode listens to the old edit's parameters
    automationTouch.reset(); lastTouched = nullptr; // D61: the touch watcher listens to the old edit
    endTrackStateGesture(); tapSequence.reset(); tapInhibitor.reset(); // F06: no undo hold may outlive the old edit
    midiPreviewState.reset(); // D102: the preview's undo hold belongs to the old edit
    cancelAudioImport(); // D05: an import belongs to the old document
    waitForRecoveryWorker(true);
    forgetUntitledMedia();
    edit = std::move(candidate);
    emptyDocument = true;
    ++openedDocuments;
    documentFile = juce::File();
    installMediaResolver(*edit);
    adoptCrossfades(*edit); // D70: older overlaps keep summing
    adoptEarlierStretch(*edit); // D75: a stretch kept as Tracktion's speed becomes the part's ratio
    resumeWarpRenders(); // D73: a warped copy missing on open is rendered again; D75: a stretched one too
    resetCapture(); // D65: nothing played into another document is offered here
    unavailableArticulationsReported.clear();
    midi::opaqueMidiEncountered = false;
    watchParameterTouches();
    clip = midi;
    // D29: every composition owns exactly one master channel; a brand-new document starts clean.
    ensureMasterTrack();
    neutraliseEngineMaster();
    assignTrackKinds();
    edit->getUndoManager().clearUndoHistory();
    edit->resetChangedStatus();
    masterCreated = false;
    setActiveTrack(clip ? clip->getTrack()->state : juce::ValueTree());
    documentFile = juce::File();
    // Loop state belongs to the document view, never to a new or reopened composition.
    loopEnabled = false;
    edit->getTransport().looping = false;
    applyMetronome();
    edit->resetChangedStatus();
    modified = false;
    retireRecovery();
    pluginsShownSinceSave.clear(); // plugin editors count again from here
    pluginsNeedingFlush.clear();
    resetDocumentViewState();
    refreshMidiChase();
    updateLowLatency();
    return juce::Result::ok();
}

std::vector<PartInfo> ProjectSession::parts() const
{
    // Asked on every paint, hit test and pointer move: the list is read again only once the edit has changed.
    if (!juce::MessageManager::existsAndIsCurrentThread()) return readParts();
    if (const auto generation = editGeneration(); partsGeneration != generation)
    {
        partsRead = readParts();
        partsGeneration = generation;
        partsPresence.first = ~std::uint64_t {};
    }
    // A file's presence is not in the edit: it is asked again at most twice a second, and at once after the
    // presence cache is cleared (an import, a relink, a finished render).
    if (const auto now = juce::Time::getMillisecondCounterHiRes(); partsPresence.first != mediaPresence.epoch || now - partsPresence.second > 500.0)
    {
        for (auto& part : partsRead)
            if (part.audio) part.missing = mediaMissing(part.identity[te::IDs::source].toString(), now);
        partsPresence = { mediaPresence.epoch, now };
    }
    return partsRead;
}
std::vector<PartInfo> ProjectSession::readParts() const
{
    std::vector<PartInfo> result;
    auto tracks = channelTracks(*edit);
    for (int i = 0; i < tracks.size(); ++i)
        for (auto* item : tracks[i]->getClips())
            if (item->state.hasProperty(audioTakes::segmentOfID)) continue; // D76: a host's comp, not a part
            else if (auto* midi = dynamic_cast<te::MidiClip*>(item))
                result.push_back({ midi->state, midi->getName(), i,
                    edit->tempoSequence.toBeats(midi->getPosition().time.getStart()).inBeats(), clipBeats(*midi) });
            else if (auto* wave = dynamic_cast<te::WaveAudioClip*>(item))
                result.push_back({ wave->state, wave->getName(), i,
                    edit->tempoSequence.toBeats(wave->getPosition().time.getStart()).inBeats(), clipBeats(*wave), true,
                    mediaMissing(wave->state[te::IDs::source].toString()) });
    for (auto& part : result) part.muted = static_cast<bool>(part.identity[te::IDs::mute]); // D106
    if (edit->state.getChildWithName(orchestra::listID).isValid()) for (auto& part : result) part.linked = orchestra::linkOf(part.identity).linked(); // D154
    return result;
}
juce::StringArray ProjectSession::trackNames() const
{
    juce::StringArray names;
    for (auto* track : channelTracks(*edit)) names.add(track->getName());
    return names;
}
int ProjectSession::musicalTrackCount() const
{
    int count = 0;
    for (auto* track : channelTracks(*edit))
        if (trackRole::read(track->state) != TrackRole::master) ++count;
    return count;
}
bool ProjectSession::trackHasParts(const juce::ValueTree& identity) const
{
    if (auto* track = channelOf(identity)) return !track->getClips().isEmpty();
    return false;
}
juce::String ProjectSession::trackName(const juce::ValueTree& identity) const
{
    if (auto* track = channelOf(identity)) return track->getName();
    return {};
}
juce::ValueTree ProjectSession::selectedTrackIdentity() const { auto* track = selectedTrack(); return track ? track->state : juce::ValueTree(); }
int ProjectSession::selectedTrackIndex() const
{
    return channelTracks(*edit).indexOf(selectedTrack());
}
juce::ValueTree ProjectSession::trackIdentity(int index) const
{
    if (const auto* known = channelIndex())
    {
        if (!juce::isPositiveAndBelow(index, known->tracks.size())) return {};
        if (auto* track = known->tracks[static_cast<size_t>(index)].get()) return track->state;
    }
    const auto tracks = channelTracks(*edit);
    return juce::isPositiveAndBelow(index, tracks.size()) ? tracks[index]->state : juce::ValueTree();
}
void ProjectSession::setActiveTrack(const juce::ValueTree& identity)
{
    const auto before = selectedTrackIdentity();
    const bool folderBefore = selectedFolderID.isNotEmpty();
    selectedFolderID.clear();
    activeTrack = trackAnchor = identity;
    trackSelection.clear();
    if (identity.isValid()) trackSelection.push_back(identity);
    refreshAutoMonitoringAfterSelection(before, folderBefore);
}
void ProjectSession::restoreTrackSelection(const TrackSelection& saved)
{
    const auto before = selectedTrackIdentity();
    const bool folderBefore = selectedFolderID.isNotEmpty();
    activeTrack = saved.active;
    trackAnchor = saved.anchor;
    trackSelection = saved.tracks;
    refreshAutoMonitoringAfterSelection(before, folderBefore);
}
void ProjectSession::refreshAutoMonitoringAfterSelection(const juce::ValueTree& before, bool folderBefore)
{
    // D67: selection moves Auto monitoring at once; other selection changes cost nothing.
    if (autoMonitoringState != AutoMonitoring::onSelection && autoMonitoringState != AutoMonitoring::onArmOrSelection) return;
    if (before != selectedTrackIdentity() || folderBefore != selectedFolderID.isNotEmpty()) updateMidiInputs();
}
bool ProjectSession::selectTrack(int index, bool extend)
{
    const auto identity = trackIdentity(index);
    if (!identity.isValid()) return false;
    if (!extend) { setActiveTrack(identity); return true; }
    std::vector<juce::ValueTree> order;
    for (auto* track : channelTracks(*edit)) order.push_back(track->state);
    return selectTrackRange(order, identity);
}
bool ProjectSession::selectTrackRange(const std::vector<juce::ValueTree>& shown, const juce::ValueTree& identity)
{
    const auto to = std::find(shown.begin(), shown.end(), identity);
    if (to == shown.end()) return false;
    const auto from = std::find(shown.begin(), shown.end(), trackAnchor);
    setActiveTrack(identity);
    if (from == shown.end()) return true;
    trackAnchor = *from;
    trackSelection.assign(std::min(from, to), std::max(from, to) + 1);
    return true;
}
void ProjectSession::selectTracksOfParts()
{
    for (const auto& part : selectedArrangementParts())
        if (const auto* found = findAnyPart(part))
            if (const auto track = found->getTrack()->state; std::find(trackSelection.begin(), trackSelection.end(), track) == trackSelection.end())
                trackSelection.push_back(track);
}
te::Clip* ProjectSession::findClip(const juce::ValueTree& identity) const
{
    // The index answers on the message thread; a clip it does not know yet (or no longer) is looked for in full.
    if (const auto* index = channelIndex())
        if (const auto found = index->clips.find(te::EditItemID::fromID(identity).getRawID()); found != index->clips.end())
            if (auto* item = found->second.get(); item != nullptr && item->state == identity) return item;
    for (auto* track : channelTracks(*edit))
        for (auto* item : track->getClips())
            if (item->state == identity) return item;
    return nullptr;
}
te::MidiClip* ProjectSession::findPart(const juce::ValueTree& identity) const
{
    return identity.isValid() ? dynamic_cast<te::MidiClip*>(findClip(identity)) : nullptr;
}
juce::ValueTree ProjectSession::selectedPart() const { return clip ? clip->state : juce::ValueTree(); }
bool ProjectSession::selectPart(const juce::ValueTree& identity)
{
    if (partFrozen(identity)) return false; // D81: a frozen part is not selected or edited
    takeInEditor.reset(); // D66: selecting a part returns the editor to the comp
    if (auto* found = findPart(identity))
    {
        rangeSelected.reset();
        clip = found;
        partSelection = { identity };
        setActiveTrack(found->getTrack()->state);
        return true;
    }
    // D05: an audio part is selected in the arrangement only; the MIDI editor shows no part.
    if (auto* audio = findAudioPart(identity))
    {
        rangeSelected.reset();
        clip = nullptr;
        partSelection = { identity };
        setActiveTrack(audio->getTrack()->state);
        return true;
    }
    return false;
}
std::vector<juce::ValueTree> ProjectSession::selectedParts() const
{
    if (!clip) return {};
    if (std::find(partSelection.begin(), partSelection.end(), clip->state) == partSelection.end())
        return { clip->state };
    std::vector<juce::ValueTree> result;
    for (const auto& part : parts())
        if (!part.audio && std::find(partSelection.begin(), partSelection.end(), part.identity) != partSelection.end())
            result.push_back(part.identity);
    return result;
}
bool ProjectSession::isPartSelected(const juce::ValueTree& identity) const
{
    const auto selection = selectedArrangementParts();
    return identity.isValid() && std::find(selection.begin(), selection.end(), identity) != selection.end();
}
bool ProjectSession::selectParts(const std::vector<juce::ValueTree>& identities, const juce::ValueTree& active)
{
    std::vector<juce::ValueTree> valid;
    for (const auto& identity : identities)
        if (findAnyPart(identity) && !partFrozen(identity) && std::find(valid.begin(), valid.end(), identity) == valid.end())
            valid.push_back(identity);
    if (valid.empty()) return false;
    takeInEditor.reset();
    rangeSelected.reset();
    partSelection = valid;
    const auto chosen = std::find(valid.begin(), valid.end(), active) != valid.end() ? active : valid.front();
    activeAudioPart = chosen;
    // D05: the active part is the MIDI editor's; with audio parts only, the editor shows none.
    juce::ValueTree editorPart = findPart(chosen) ? chosen : juce::ValueTree();
    for (const auto& identity : valid) if (!editorPart.isValid() && findPart(identity)) editorPart = identity;
    clip = editorPart.isValid() ? findPart(editorPart) : nullptr;
    setActiveTrack(findAnyPart(chosen)->getTrack()->state);
    if (clip && partVisibility(editorPart) != PartVisibility::shown) setPartVisibility(editorPart, PartVisibility::shown);
    return true;
}
void ProjectSession::clearPartSelection()
{
    takeInEditor.reset();
    partSelection.clear();
    activeAudioPart = {};
    clip = nullptr;
    partsDeselected = true;
}
bool ProjectSession::setActivePart(const juce::ValueTree& identity)
{
    // The whole selection, audio parts included (D73: double-click on one of several audio parts makes it the guide).
    if (!isPartSelected(identity)) return false;
    const auto selection = selectedArrangementParts();
    return selectParts(selection, identity);
}
namespace
{
const juce::Identifier editorVisibilityId ("composerEditorVisibility");
const juce::Identifier editorShowsAudioId ("composerEditorShowsAudio");
}
bool ProjectSession::editorShowsAudio(const juce::ValueTree& track) const { return track.isValid() && static_cast<bool>(track[editorShowsAudioId]); }
void ProjectSession::setEditorShowsAudio(const juce::ValueTree& track, bool audio)
{
    if (!track.isValid() || editorShowsAudio(track) == audio) return;
    auto state = track;
    if (audio) state.setProperty(editorShowsAudioId, true, nullptr); else state.removeProperty(editorShowsAudioId, nullptr);
    modified = true;
}
ProjectSession::PartVisibility ProjectSession::partVisibility(const juce::ValueTree& identity) const
{
    const auto value = identity[editorVisibilityId].toString();
    return value == "ghost" ? PartVisibility::ghost : value == "hidden" ? PartVisibility::hidden : PartVisibility::shown;
}
juce::Result ProjectSession::setPartVisibility(const juce::ValueTree& identity, PartVisibility visibility)
{
    auto* part = findPart(identity);
    if (!part) return juce::Result::fail("Part no longer exists.");
    if (partVisibility(identity) == visibility) return juce::Result::ok();
    if (visibility != PartVisibility::shown && clip && part == clip.get())
    {
        // The active role moves to the next shown part after this one, wrapping around.
        const auto selection = selectedParts();
        const auto at = std::find(selection.begin(), selection.end(), identity) - selection.begin();
        juce::ValueTree next;
        for (size_t step = 1; step < selection.size() && !next.isValid(); ++step)
        {
            const auto& candidate = selection[(static_cast<size_t>(at) + step) % selection.size()];
            if (partVisibility(candidate) == PartVisibility::shown) next = candidate;
        }
        if (!next.isValid()) return juce::Result::fail("At least one part must stay shown in the MIDI editor.");
        clip = findPart(next);
        setActiveTrack(clip->getTrack()->state);
    }
    auto state = part->state;
    if (visibility == PartVisibility::shown) state.removeProperty(editorVisibilityId, nullptr);
    else state.setProperty(editorVisibilityId, visibility == PartVisibility::ghost ? "ghost" : "hidden", nullptr);
    modified = true;
    return juce::Result::ok();
}
std::vector<te::MidiClip*> ProjectSession::editorParts(bool includeGhosts) const
{
    std::vector<te::MidiClip*> result;
    for (const auto& identity : selectedParts())
    {
        const auto visibility = partVisibility(identity);
        auto* part = findPart(identity);
        if (part == clip.get() || visibility == PartVisibility::shown || (includeGhosts && visibility == PartVisibility::ghost))
            result.push_back(part);
    }
    return result;
}
double ProjectSession::editorOriginInBeats() const
{
    if (!clip) return 0;
    const auto read = [this]
    {
        auto origin = selectedPartStartInBeats();
        for (auto* part : editorParts(true)) origin = std::min(origin, partStartInBeats(*part));
        return origin;
    };
    if (!juce::MessageManager::existsAndIsCurrentThread()) return read();
    // Part positions, visibility and the tempo map are edit state: a change bumps the generation.
    auto& cached = editorOriginRead;
    if (const auto generation = editGeneration(); cached.generation != generation || cached.active != clip.get() || cached.selection != partSelection)
        cached = { generation, clip.get(), partSelection, read() };
    return cached.origin;
}
double ProjectSession::editorLengthInBeats() const
{
    if (!clip) return 0;
    const auto origin = editorOriginInBeats();
    double end = origin;
    for (auto* part : editorParts(true)) end = std::max(end, partStartInBeats(*part) + clipBeats(*part));
    return end - origin;
}
juce::ValueTree ProjectSession::partOfNote(const juce::ValueTree& note) const
{
    // A note lives under its clip's SEQUENCE, or under TAKES/SEQUENCE once the clip has takes.
    for (auto tree = note.getParent(); tree.isValid(); tree = tree.getParent())
        if (tree.hasType(te::IDs::MIDICLIP)) return tree;
    return {};
}
juce::Result ProjectSession::moveParts(const std::vector<juce::ValueTree>& identities, int trackOffset, double beatOffset)
{
    for (const auto& candidate : identities) if (partFrozen(candidate)) return juce::Result::fail(frozenMessage); // D81
    const auto tracks = channelTracks(*edit);
    struct Move { te::Clip* part; te::MidiClip* midi; int track; double start; };
    std::vector<Move> moves;
    // D154: a linked part goes where its source goes, on its own track.
    const auto among = [&identities](const juce::ValueTree& part) { return std::find(identities.begin(), identities.end(), part) != identities.end(); };
    std::vector<juce::ValueTree> following;
    for (const auto& identity : identities)
    {
        if (const auto link = orchestra::linkOf(identity); link.linked())
        {
            if (!among(orchestra::sourceOf(link.item))) return juce::Result::fail(orchestra::linkedMessage);
            continue;
        }
        else if (link.source)
            for (const auto& linked : orchestra::linkedParts(identity))
            {
                if (partFrozen(linked) && std::abs(beatOffset) >= 1.0e-9) return juce::Result::fail(frozenMessage);
                following.push_back(linked);
            }
        auto* part = findAnyPart(identity);
        if (!part) return juce::Result::fail("Part no longer exists.");
        auto* midi = dynamic_cast<te::MidiClip*>(part);
        const auto track = tracks.indexOf(dynamic_cast<te::AudioTrack*>(part->getTrack())) + trackOffset;
        const auto start = edit->tempoSequence.toBeats(part->getPosition().getStart()).inBeats() + beatOffset;
        if (track < 0 || track >= tracks.size() || !validPartRange(*edit, start, clipBeats(*part)))
            return juce::Result::fail("Invalid track or part start.");
        if (static_cast<bool>(tracks[track]->state["composerFrozen"])) return juce::Result::fail(frozenMessage); // D81
        if (!trackRole::acceptsClips(trackRole::read(tracks[track]->state)))
            return juce::Result::fail("Routing channels and the master cannot hold MIDI or audio parts.");
        if (midi && trackKind::isAudio(tracks[track]->state)) return juce::Result::fail(trackKind::midiPartRefusal);
        if (!midi && linkedTrack::linkOf(*tracks[track])) return juce::Result::fail(linkedAudioMessage); // D151
        moves.push_back({ part, midi, track, start });
    }
    if (moves.empty() || (trackOffset == 0 && std::abs(beatOffset) < 1.0e-9)) return juce::Result::ok();
    if (std::abs(beatOffset) >= 1.0e-9)
        for (const auto& linked : following)
            if (auto* part = findPart(linked))
                moves.push_back({ part, part, tracks.indexOf(dynamic_cast<te::AudioTrack*>(part->getTrack())), partStartInBeats(*part) + beatOffset });
    std::vector<directions::Part> articulationMoves;
    for (const auto& move : moves)
    {
        if (!move.midi) continue;
        auto p = directions::describe(*move.midi);
        p.end = move.start + (p.end - p.start); p.start = move.start; p.track = tracks[move.track]->state;
        articulationMoves.push_back(std::move(p));
    }
    if (auto result = directions::preflight(*edit, articulationMoves); result.failed()) return result;
    const bool anyMidi = std::any_of(moves.begin(), moves.end(), [](const Move& m) { return m.midi != nullptr; });
    const bool anyAudio = std::any_of(moves.begin(), moves.end(), [](const Move& m) { return m.midi == nullptr; });
    beginTransaction(anyMidi && anyAudio ? "Move parts" : anyAudio ? "Move audio parts" : "Move MIDI parts");
    for (const auto& move : moves)
    {
        // D05: an audio part keeps its length in seconds; a MIDI part its length in beats.
        const auto startTime = edit->tempoSequence.toTime(te::BeatPosition::fromBeats(move.start));
        const auto range = move.midi ? edit->tempoSequence.toTime(te::BeatRange { te::BeatPosition::fromBeats(move.start),
                                           te::BeatPosition::fromBeats(move.start + clipBeats(*move.part)) })
                                     : te::TimeRange(startTime, move.part->getPosition().getLength());
        if (move.part->getTrack() != tracks[move.track] && !move.part->moveTo(*tracks[move.track]))
            return juce::Result::fail("Could not move the part.");
        move.part->setPosition({ range, move.part->getPosition().offset });
    }
    if (anyAudio) reconcileCrossfades(); // D70
    if (clip) setActiveTrack(clip->getTrack()->state);
    modified = true;
    return juce::Result::ok();
}
void ProjectSession::restoreSelection()
{
    const auto track = activeTrack;
    // D81: frozen parts are neither selected nor shown in the editor.
    partSelection.erase(std::remove_if(partSelection.begin(), partSelection.end(), [this](const auto& id) { return partFrozen(id); }), partSelection.end());
    if (clip && partFrozen(clip->state)) clip = nullptr;
    if (partFrozen(activeAudioPart)) activeAudioPart = {};
    partsDeselected = partsDeselected && !clip && partSelection.empty();
    if (!partsDeselected && (!clip || !findPart(clip->state)))
    {
        clip = nullptr;
        // D46: the active part left the selection; the next remaining shown part takes its role.
        for (const auto visibility : { PartVisibility::shown, PartVisibility::ghost, PartVisibility::hidden })
            for (const auto& identity : partSelection)
                if (!clip && findPart(identity) && partVisibility(identity) == visibility) clip = findPart(identity);
        if (clip && partVisibility(clip->state) != PartVisibility::shown) clip->state.removeProperty(editorVisibilityId, nullptr);
        // D05: a selection of audio parts only keeps the editor empty; otherwise the first MIDI part.
        const bool audioSelected = std::any_of(partSelection.begin(), partSelection.end(), [this](const auto& id) { return findAudioPart(id) != nullptr; });
        if (!clip && !audioSelected)
            for (const auto& part : parts())
                if (!part.audio && !partFrozen(part.identity)) { clip = findPart(part.identity); break; }
    }
    const auto tracks = channelTracks(*edit);
    const auto exists = [&tracks](const juce::ValueTree& state)
    { return std::any_of(tracks.begin(), tracks.end(), [&state](auto* current) { return current->state == state; }); };
    if (exists(track))
    {
        // Several selected tracks stay selected through a cut or an undo, as far as they still exist.
        auto kept = trackSelection;
        kept.erase(std::remove_if(kept.begin(), kept.end(), [&](const auto& state) { return !exists(state); }), kept.end());
        const auto anchor = exists(trackAnchor) ? trackAnchor : track;
        const bool several = kept.size() > 1 && std::find(kept.begin(), kept.end(), track) != kept.end();
        setActiveTrack(track);
        if (several) restoreTrackSelection({ track, anchor, std::move(kept) });
        return;
    }
    setActiveTrack(clip ? clip->getTrack()->state : (tracks.isEmpty() ? juce::ValueTree() : tracks[0]->state));
}
te::RackInstance* instrumentRackOf(te::AudioTrack& track)
{
    for (auto* plugin : track.pluginList)
        if (auto* rack = dynamic_cast<te::RackInstance*>(plugin); rack != nullptr && static_cast<bool>(rack->state["composerInstrument"]))
            return rack;
    return nullptr;
}
int ProjectSession::trackHeight(const juce::ValueTree& identity) const
{
    const auto value = identity.getProperty(trackHeight::property);
    // XML-backed ValueTrees restore attributes as strings, including our integer property.
    if (value.isString())
    {
        const auto text = value.toString();
        if (text.isEmpty() || text.length() > 3 || !text.containsOnly("0123456789"))
            return trackHeight::normal;
    }
    else if (!(value.isInt() || value.isInt64() || value.isDouble())) return trackHeight::normal;
    const double height = static_cast<double>(value);
    return std::isfinite(height) && height >= trackHeight::minimum && height <= trackHeight::maximum
        && height == std::floor(height) ? static_cast<int>(height) : trackHeight::normal;
}
juce::Result ProjectSession::setTrackHeight(const juce::ValueTree& identity, int height)
{
    return setTrackHeights({ { identity, height } });
}
juce::Result ProjectSession::setTrackHeights(const std::vector<std::pair<juce::ValueTree, int>>& heights)
{
    std::vector<std::pair<te::AudioTrack*, int>> changes;
    for (const auto& [identity, height] : heights)
    {
        if (height < trackHeight::minimum || height > trackHeight::maximum)
            return juce::Result::fail("Track height is outside the supported range.");
        const auto tracks = channelTracks(*edit);
        const auto found = std::find_if(tracks.begin(), tracks.end(), [&](auto* track) { return track->state == identity; });
        if (found == tracks.end()) return juce::Result::fail("Track no longer exists.");
        if (trackHeight(identity) != height) changes.emplace_back(*found, height);
    }
    if (changes.empty()) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Resize track");
    std::vector<juce::ValueTree> closeInline;
    for (const auto& [track, height] : changes)
    {
        track->state.setProperty(trackHeight::property, height, &history);
        if (height < trackHeight::presets[3] && inlineEditing(track->state))
            closeInline.push_back(track->state);
    }
    history.beginNewTransaction();
    if (!closeInline.empty()) setInlineEditing(closeInline, false);
    modified = true;
    return juce::Result::ok();
}
namespace
{
const juce::Identifier inlineEditingId ("composerInlineEditing"), inlineVelocityId ("composerInlineVelocity"),
    inlineVelocityHeightId ("composerInlineVelocityHeight"), inlinePreviousHeightId ("composerInlinePrevHeight");
}
int ProjectSession::inlineVelocityHeight(const juce::ValueTree& identity) const
{
    // XML-backed trees restore the attribute as a string; anything unreadable falls back to the default.
    return juce::jlimit(inlineVelocityMinimum, inlineVelocityMaximum,
                        identity[inlineVelocityHeightId].toString().getIntValue() > 0
                            ? identity[inlineVelocityHeightId].toString().getIntValue() : inlineVelocityDefault);
}
void ProjectSession::setInlineVelocityHeight(const juce::ValueTree& identity, int height)
{
    height = juce::jlimit(inlineVelocityMinimum, inlineVelocityMaximum, height);
    if (!canAcceptMidiParts(identity) || inlineVelocityHeight(identity) == height) return;
    auto track = identity;
    track.setProperty(inlineVelocityHeightId, height, nullptr);
    modified = true;
}
bool ProjectSession::inlineEditing(const juce::ValueTree& identity) const
{
    return canAcceptMidiParts(identity) && static_cast<bool>(identity[inlineEditingId]);
}
bool ProjectSession::inlineVelocityLane(const juce::ValueTree& identity) const
{
    return inlineEditing(identity) && static_cast<bool>(identity[inlineVelocityId]);
}
void ProjectSession::setInlineEditing(const std::vector<juce::ValueTree>& identities, bool on)
{
    constexpr int jumboHeight = trackHeight::presets[4];
    for (auto identity : identities)
        if (canAcceptMidiParts(identity) && inlineEditing(identity) != on)
        {
            if (on)
            {
                const int current = trackHeight(identity);
                if (current < jumboHeight)
                {
                    identity.setProperty(inlinePreviousHeightId, current, nullptr);
                    identity.setProperty(trackHeight::property, jumboHeight, nullptr);
                }
                else
                {
                    identity.removeProperty(inlinePreviousHeightId, nullptr);
                }
                identity.setProperty(inlineEditingId, true, nullptr);
            }
            else
            {
                if (identity.hasProperty(inlinePreviousHeightId))
                {
                    const int previous = identity[inlinePreviousHeightId].toString().getIntValue();
                    if (trackHeight(identity) == jumboHeight && previous >= trackHeight::minimum && previous < jumboHeight)
                        identity.setProperty(trackHeight::property, previous, nullptr);
                    identity.removeProperty(inlinePreviousHeightId, nullptr);
                }
                identity.removeProperty(inlineEditingId, nullptr);
            }
            modified = true;
        }
}
void ProjectSession::setInlineVelocityLane(const std::vector<juce::ValueTree>& identities, bool on)
{
    for (auto identity : identities)
        if (inlineEditing(identity) && inlineVelocityLane(identity) != on)
        {
            if (on) identity.setProperty(inlineVelocityId, true, nullptr);
            else identity.removeProperty(inlineVelocityId, nullptr);
            modified = true;
        }
}
bool ProjectSession::trackMuted(const juce::ValueTree& target) const
{
    if (target.isValid()) if (auto* track = resolveTrack(target)) return track->isMuted(false);
    return false;
}
bool ProjectSession::trackSoloed(const juce::ValueTree& target) const
{
    if (target.isValid()) if (auto* track = resolveTrack(target)) return track->isSolo(false);
    return false;
}
void ProjectSession::beginTrackStateGesture(bool solo, const juce::String& name)
{
    endTrackStateGesture();
    edit->getUndoManager().beginNewTransaction(name.isNotEmpty() ? name : solo ? "Paint track solo" : "Paint track mute");
    trackStateGesture = std::make_unique<te::Edit::UndoTransactionInhibitor>(*edit);
    gestureSolo = solo;
}
void ProjectSession::endTrackStateGesture()
{
    if (!trackStateGesture) return;
    trackStateGesture.reset();
    gestureSolo.reset();
    edit->getUndoManager().beginNewTransaction();
}
void ProjectSession::beginChannelGesture(const juce::String& name)
{
    endTrackStateGesture();
    channelGesture = true;
    edit->getUndoManager().beginNewTransaction(name);
    // The inhibitor keeps Tracktion's idle transaction timer from splitting one drag.
    trackStateGesture = std::make_unique<te::Edit::UndoTransactionInhibitor>(*edit);
    gestureSolo.reset();
}
void ProjectSession::endChannelGesture()
{
    if (!channelGesture) return;
    channelGesture = false;
    endTrackStateGesture();
    automationGestureEnded(); // D62: Touch ends with the drag
    releaseHeldAutomation(); // D61: the curve takes over again at the end of the drag
}
juce::Result ProjectSession::setTrackState(const std::vector<juce::ValueTree>& targets, bool solo, bool enabled)
{
    if (targets.empty()) return juce::Result::fail("No tracks selected.");
    for (const auto& target : targets)
        if (!target.isValid() || !resolveTrack(target)) return juce::Result::fail("Track no longer exists.");
    if (gestureSolo && *gestureSolo != solo) endTrackStateGesture();
    auto& history = edit->getUndoManager();
    if (!trackStateGesture) history.beginNewTransaction(solo ? "Change track solo" : "Change track mute");
    for (const auto& target : targets)
    {
        if ((solo ? trackSoloed(target) : trackMuted(target)) == enabled) continue;
        // AudioTrack's CachedValues deliberately have no UndoManager. Write their
        // authoritative Tracktion properties with the Edit history, not a UI flag.
        auto state = target;
        state.setProperty(solo ? te::IDs::solo : te::IDs::mute, enabled, &history);
        modified = true;
    }
    if (!trackStateGesture) history.beginNewTransaction();
    return juce::Result::ok();
}
bool ProjectSession::trackHasCustomColour(const juce::ValueTree& target) const
{
    if (auto* track = resolveTrack(target))
        return track->getColour().getAlpha() > 0;
    return false;
}
juce::Colour ProjectSession::trackColour(const juce::ValueTree& target) const
{
    auto* track = resolveTrack(target);
    if (track == nullptr) return defaultTrackColour;
    if (const auto colour = track->getColour(); colour.getAlpha() > 0)
        return colour;
    // D150: an output channel without a colour of its own wears its instrument's.
    if (const auto owner = outputInstrument(track->state); owner.isValid()) return trackColour(owner);
    // Tracktion stores the colour through IDs::colour with the Edit UndoManager;
    // missing values and explicit transparent values both mean "no custom colour".
    // D52: derived, never written: leaving the folder or recolouring it updates the child.
    for (auto id = track->state[trackFolder::trackProperty].toString(); id.isNotEmpty(); id = folder(id).parent)
        if (const auto info = folder(id); info.colour.getAlpha() > 0) return info.colour;
    return defaultTrackColour;
}
bool ProjectSession::trackHasColour(const juce::ValueTree& target) const
{
    if (trackHasCustomColour(target)) return true;
    if (const auto owner = outputInstrument(target); owner.isValid()) return trackHasColour(owner);
    for (auto id = trackFolder(target); id.isNotEmpty(); id = folder(id).parent)
        if (folder(id).colour.getAlpha() > 0) return true;
    return false;
}
juce::Result ProjectSession::setTrackColour(const juce::ValueTree& identity, const juce::Colour& colour)
{
    if (colour.getAlpha() != 0xff) return juce::Result::fail("Track colour must be opaque.");
    for (auto* track : channelTracks(*edit))
        if (track->state == identity)
        {
            if (track->getColour() == colour) return juce::Result::ok();
            auto& history = edit->getUndoManager();
            history.beginNewTransaction("Choose track colour");
            track->setColour(colour);
            history.beginNewTransaction();
            modified = true;
            return juce::Result::ok();
        }
    return juce::Result::fail("Track no longer exists.");
}
juce::Result ProjectSession::resetTrackColour(const juce::ValueTree& identity)
{
    for (auto* track : channelTracks(*edit))
        if (track->state == identity)
        {
            if (!trackHasCustomColour(identity)) return juce::Result::ok();
            auto& history = edit->getUndoManager();
            history.beginNewTransaction("Reset track colour");
            track->setColour(juce::Colour());
            history.beginNewTransaction();
            modified = true;
            return juce::Result::ok();
        }
    return juce::Result::fail("Track no longer exists.");
}
juce::Result ProjectSession::setTrackColours(const std::vector<juce::ValueTree>& identities, const juce::Colour& colour)
{
    if (colour.getAlpha() != 0xff) return juce::Result::fail("Track colour must be opaque.");
    std::vector<te::AudioTrack*> targets;
    for (auto* track : channelTracks(*edit))
        if (std::find(identities.begin(), identities.end(), track->state) != identities.end() && track->getColour() != colour) targets.push_back(track);
    if (targets.empty()) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction(targets.size() == 1 ? "Choose track colour" : "Choose track colours");
    for (auto* track : targets) track->setColour(colour);
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}
juce::Result ProjectSession::resetTrackColours(const std::vector<juce::ValueTree>& identities)
{
    std::vector<te::AudioTrack*> targets;
    for (auto* track : channelTracks(*edit))
        if (std::find(identities.begin(), identities.end(), track->state) != identities.end() && trackHasCustomColour(track->state)) targets.push_back(track);
    if (targets.empty()) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction(targets.size() == 1 ? "Reset track colour" : "Reset track colours");
    for (auto* track : targets) track->setColour(juce::Colour());
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}
juce::Result ProjectSession::randomiseTrackColours(const std::vector<juce::ValueTree>& identities)
{
    std::vector<te::AudioTrack*> targets;
    for (auto* track : channelTracks(*edit))
        if (std::find(identities.begin(), identities.end(), track->state) != identities.end()) targets.push_back(track);
    if (targets.empty()) return juce::Result::fail("Select one or more tracks first.");
    const auto colours = randomColours(targets.size());
    auto& history = edit->getUndoManager();
    history.beginNewTransaction(targets.size() == 1 ? "Random track colour" : "Random track colours");
    for (size_t i = 0; i < targets.size(); ++i) targets[i]->setColour(colours[i]);
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}
juce::Result ProjectSession::renameTrack(const juce::ValueTree& identity, const juce::String& name)
{
    const auto trimmed = name.trim();
    if (trimmed.isEmpty()) return juce::Result::fail("Enter a track name.");
    for (auto* track : channelTracks(*edit))
        if (track->state == identity)
        {
            if (trackRole::read(track->state) == TrackRole::master) return juce::Result::fail("The master keeps its name.");
            if (track->getName() == trimmed) return juce::Result::ok();
            edit->getUndoManager().beginNewTransaction("Rename track");
            track->setName(trimmed);
            // The aux bus name follows an FX return so sends read the same channel name.
            if (auto* ret = findAuxReturn(*track)) edit->setAuxBusName(auxBusOf(*ret), trimmed);
            modified = true;
            return juce::Result::ok();
        }
    return juce::Result::fail("Track no longer exists.");
}
juce::Result ProjectSession::deleteTrack(const juce::ValueTree& identity)
{
    return deleteTracks({identity});
}
juce::Result ProjectSession::deleteTracks(const std::vector<juce::ValueTree>& identities, bool disconnectIncoming)
{
    if (identities.empty()) return juce::Result::fail("Select a track to delete.");
    const auto all = channelTracks(*edit);
    juce::Array<te::AudioTrack*> targets;
    for (const auto& identity : identities)
    {
        te::AudioTrack* found = nullptr;
        for (auto* track : all) if (track->state == identity) { found = track; break; }
        if (!found) return juce::Result::fail("Track no longer exists.");
        // The master is the end of the signal path: it is never deleted, only replaced by a
        // document that has none (a legacy project reopened).
        if (trackRole::read(found->state) == TrackRole::master)
            return juce::Result::fail("The master track cannot be deleted.");
        targets.addIfNotAlreadyThere(found);
    }
    // Never cut incoming routes silently: name the sources and require an explicit disconnect.
    if (!disconnectIncoming)
        for (auto* track : targets)
        {
            const auto targetRole = trackRole::read(track->state);
            if (targetRole == TrackRole::hybrid) continue;
            juce::StringArray incoming;
            for (auto* other : all)
            {
                if (other == track || targets.contains(other)) continue;
                if (targetRole == TrackRole::bus && other->getOutput().getDestinationTrack() == track)
                    incoming.add(other->getName());
                if (targetRole == TrackRole::fx || targetRole == TrackRole::bus)
                    if (auto* ret = findAuxReturn(*track); ret != nullptr && findAuxSend(*other, auxBusOf(*ret)) != nullptr)
                        incoming.addIfNotAlreadyThere(other->getName());
            }
            if (!incoming.isEmpty())
                return juce::Result::fail(juce::String(targetRole == TrackRole::fx ? "FX return " : "Bus ")
                    + "\"" + track->getName() + "\" still receives from " + incoming.joinIntoString(", ")
                    + ". Disconnect those routes explicitly before deleting it.");
        }
    edit->getUndoManager().beginNewTransaction(identities.size() == 1 ? "Delete track" : "Delete tracks");
    return deleteTracksInTransaction(identities, disconnectIncoming);
}
juce::Result ProjectSession::deleteTracksInTransaction(const std::vector<juce::ValueTree>& identities, bool disconnectIncoming)
{
    const auto all = channelTracks(*edit);
    juce::Array<te::AudioTrack*> targets;
    for (const auto& identity : identities)
        for (auto* track : all) if (track->state == identity) { targets.addIfNotAlreadyThere(track); break; }
    // D150: an instrument's output channels go with it.
    for (int i = 0, count = targets.size(); i < count; ++i)
        for (auto* channel : outputChannel::channelsOf(*targets[i])) targets.addIfNotAlreadyThere(channel);
    // Defensive: no path (folder deletion included) may remove the master channel.
    targets.removeIf([](auto* track) { return trackRole::read(track->state) == TrackRole::master; });
    if (targets.isEmpty()) return juce::Result::ok();
    stop();
    for (auto* track : targets)
    {
        if (pendingTrack == track->state) cancelInstrumentLoad();
        for (auto* plugin : track->pluginList) plugin->flushPluginStateToValueTree();
        if (auto* plugin = instrument(track)) plugin->windowState->closeWindowExplicitly();
    }
    if (disconnectIncoming)
        for (auto* track : targets)
        {
            if (trackRole::read(track->state) == TrackRole::bus)
                for (auto* other : channelTracks(*edit))
                    if (other != track && other->getOutput().getDestinationTrack() == track)
                        routeToMainOutput(*other);
            if (const auto kind = trackRole::read(track->state); kind == TrackRole::fx || kind == TrackRole::bus)
                if (auto* ret = findAuxReturn(*track))
                    for (auto* other : channelTracks(*edit))
                        if (other != track)
                            if (auto* send = findAuxSend(*other, auxBusOf(*ret)))
                                send->deleteFromParent();
        }
    // The selection left after the delete is what the user still has selected, never a stand-in such as the master.
    std::vector<juce::ValueTree> survivors;
    for (const auto& selected : trackSelection)
        if (std::none_of(targets.begin(), targets.end(), [&](auto* track) { return track->state == selected; }))
            survivors.push_back(selected);
    const bool activeDeleted = std::any_of(targets.begin(), targets.end(), [&](auto* track) { return track->state == activeTrack; });
    for (auto* track : targets)
        for (auto* linked : linkedTrack::tracksOf(*track)) // D151: they stay, and say what they lost
        {
            linkedTrack::linkOf(*linked).node->state.setProperty(rackNode::linkNameID, track->getName(), &edit->getUndoManager());
            if (!targets.contains(linked) && trackFrozen(linked->state)) thawTrack(*linked, &edit->getUndoManager()); // its file goes with the instrument
        }
    for (auto* track : targets) for (auto* part : track->getClips()) orchestrationLoses(part->state); // D154
    for (auto* track : targets) if (outputChannel::is(track->state)) detachOutput(*track);
    for (auto* track : targets) edit->deleteTrack(track);
    // D58: a deleted source or host takes its sidechain links with it, in this undo step.
    pruneSidechains();
    // Deleting a channel shifts the ordinals of every channel after it.
    reconcileRouting();
    resetMeterClient();
    restoreSelection();
    if (activeDeleted) setActiveTrack(survivors.empty() ? juce::ValueTree() : survivors.front());
    modified = true;
    return updateLowLatency();
}
}
