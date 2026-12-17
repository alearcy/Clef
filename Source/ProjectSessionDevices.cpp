#include "ProjectSession.h"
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

namespace te = tracktion;
namespace composer
{
namespace
{
bool exclusiveMidiRoute(te::AudioTrack& track, const juce::Array<te::AudioTrack*>& tracks)
{
    const auto id = midiRoute(track);
    if (id.isEmpty()) return true;
    return std::none_of(tracks.begin(), tracks.end(), [&](auto* other) { return other != &track && midiRoute(*other) == id; });
}

bool allMidiInputs(const te::InputDevice& device)
{
    const auto* virtualInput = dynamic_cast<const te::VirtualMidiInputDevice*>(&device);
    return virtualInput && virtualInput->useAllInputs;
}
bool selectableMidiInput(const te::InputDevice& device)
{
    return device.getDeviceType() == te::InputDevice::physicalMidiDevice || allMidiInputs(device);
}
}

void ProjectSession::syncLiveInputFeedback()
{
    syncChordInput();
    if (!liveFeedback) liveFeedback = std::make_unique<LiveInputFeedback>();
    // Only a monitored or recording track is audible, so only then does a key light up.
    const auto target = isRecording() ? recordingTrack : juce::ValueTree {};
    const auto inputID = (isRecording() || monitoring (target)) ? midiInputID (target) : juce::String();

    std::vector<te::PhysicalMidiInputDevice*> available;
    juce::String anyID;
    const auto devices = engine->getDeviceManager().getMidiInDevices();
    for (const auto& device : devices)
        if (allMidiInputs (*device)) anyID = device->getDeviceID();
        else if (auto* physical = dynamic_cast<te::PhysicalMidiInputDevice*> (device.get()))
            available.push_back (physical);

    std::vector<te::PhysicalMidiInputDevice*> wanted;
    if (inputID.isNotEmpty())
        for (auto* device : available)
            if (inputID == anyID || device->getDeviceID() == inputID) wanted.push_back (device);

    // A vanished device must never be touched again: only current device objects are detached.
    std::erase_if (liveFeedbackDevices, [&] (auto* device)
    {
        if (std::find (available.begin(), available.end(), device) == available.end()) return true;
        if (std::find (wanted.begin(), wanted.end(), device) != wanted.end()) return false;
        device->removeListener (liveFeedback.get());
        return true;
    });
    for (auto* device : wanted)
        if (std::find (liveFeedbackDevices.begin(), liveFeedbackDevices.end(), device) == liveFeedbackDevices.end())
        {
            device->addListener (liveFeedback.get());
            liveFeedbackDevices.push_back (device);
        }
    if (inputID != liveFeedbackInput)
    {
        liveFeedbackInput = inputID;
        liveFeedback->clear();
    }
}

juce::Result ProjectSession::startStepListening()
{
    if (!edit || !clip) return juce::Result::fail ("Select a MIDI part before step input.");
    auto* track = dynamic_cast<te::AudioTrack*> (clip->getTrack());
    const auto id = track ? midiInputID (track->state) : juce::String();
    if (id.isEmpty()) return juce::Result::fail ("Choose a MIDI input for the track before step input.");
    stopStepListening();
    stepInputID = id;
    stepListeningOn = true;
    syncStepListeners();
    return juce::Result::ok();
}

void ProjectSession::syncStepListeners()
{
    std::vector<te::PhysicalMidiInputDevice*> available;
    juce::String anyID;
    for (const auto& device : engine->getDeviceManager().getMidiInDevices())
        if (allMidiInputs (*device)) anyID = device->getDeviceID();
        else if (auto* physical = dynamic_cast<te::PhysicalMidiInputDevice*> (device.get()))
            available.push_back (physical);
    // A vanished device is never touched again; its listener is retired, not destroyed.
    std::erase_if (stepListeners, [&] (auto& entry)
    {
        if (std::find (available.begin(), available.end(), entry.first) != available.end()) return false;
        retiredStepListeners.push_back (std::move (entry.second));
        return true;
    });
    if (!stepListeningOn) return;
    for (auto* device : available)
        if (stepInputID == anyID || device->getDeviceID() == stepInputID)
            if (std::none_of (stepListeners.begin(), stepListeners.end(), [device] (const auto& e) { return e.first == device; }))
            {
                auto listener = std::make_unique<StepListener>();
                device->addListener (listener.get());
                stepListeners.emplace_back (device, std::move (listener));
            }
}

void ProjectSession::stopStepListening()
{
    stepListeningOn = false;
    if ((stepListeners.empty() && retiredStepListeners.empty()) || !engine) return;
    std::vector<te::PhysicalMidiInputDevice*> available;
    for (const auto& device : engine->getDeviceManager().getMidiInDevices())
        if (auto* physical = dynamic_cast<te::PhysicalMidiInputDevice*> (device.get())) available.push_back (physical);
    for (auto& [device, listener] : stepListeners)
        if (std::find (available.begin(), available.end(), device) != available.end()) device->removeListener (listener.get());
        else retiredStepListeners.push_back (std::move (listener));
    stepListeners.clear();
    // A device that came back as the same object may still hold a retired listener: unhook it from every
    // live device (removing an absent listener is harmless).
    for (auto* device : available)
        for (auto& retired : retiredStepListeners) device->removeListener (retired.get());
}

std::vector<step::Event> ProjectSession::takeStepEvents (bool& missed)
{
    missed = false;
    std::vector<step::Event> events;
    if (!stepListeningOn) return events;
    syncStepListeners();
    for (auto& [device, listener] : stepListeners)
    {
        bool lost = false;
        auto more = listener->queue.pop (lost);
        missed |= lost;
        events.insert (events.end(), more.begin(), more.end());
    }
    return events;
}

juce::String ProjectSession::stepInputSettings() const
{
    return engine->getPropertyStorage().getPropertiesFile().getValue ("stepInput");
}

void ProjectSession::setStepInputSettings (const juce::String& text)
{
    auto& properties = engine->getPropertyStorage().getPropertiesFile();
    if (properties.getValue ("stepInput") == text) return;
    properties.setValue ("stepInput", text);
    properties.saveIfNeeded();
}

void ProjectSession::detachLiveInputFeedback()
{
    detachChordInput();
    if (!liveFeedback) return;
    const auto devices = engine->getDeviceManager().getMidiInDevices();
    for (const auto& device : devices)
        if (auto* physical = dynamic_cast<te::PhysicalMidiInputDevice*> (device.get()))
            if (std::find (liveFeedbackDevices.begin(), liveFeedbackDevices.end(), physical) != liveFeedbackDevices.end())
                physical->removeListener (liveFeedback.get());
    liveFeedbackDevices.clear();
}

std::array<bool, 128> ProjectSession::liveSoundingPitches() const
{
    std::array<bool, 128> result {};
    if (!liveFeedback) return result;
    for (size_t pitch = 0; pitch < result.size(); ++pitch)
        result[pitch] = liveFeedback->held[pitch].load (std::memory_order_relaxed) > 0;
    return result;
}

std::array<bool, 128> ProjectSession::auditionedPitches() const
{
    return auditioned;
}
juce::Result ProjectSession::selectAllAudioChannels(bool inputs)
{
    if (isRecording()) return juce::Result::fail("Stop MIDI recording before changing enabled audio channels.");
    const bool wasClean = !isModified();
    stop();
    auto& manager = engine->getDeviceManager().deviceManager;
    auto* device = manager.getCurrentAudioDevice();
    if (!device || !device->isOpen()) return juce::Result::fail("Open Audio settings and select an available interface first.");
    const auto count = inputs ? device->getInputChannelNames().size() : device->getOutputChannelNames().size();
    if (count == 0) return juce::Result::fail(inputs ? "This interface has no audio inputs." : "This interface has no audio outputs.");
    auto setup = manager.getAudioDeviceSetup();
    if ((inputs ? setup.inputDeviceName : setup.outputDeviceName).isEmpty())
        return juce::Result::fail(inputs ? "Select an input device in Audio settings first." : "Select an output device in Audio settings first.");
    auto& channels = inputs ? setup.inputChannels : setup.outputChannels;
    channels.clear(); channels.setRange(0, count, true);
    if (inputs) setup.useDefaultInputChannels = false;
    else setup.useDefaultOutputChannels = false;
    const auto error = manager.setAudioDeviceSetup(setup, true);
    audioInputCacheDirty = true;
    updateMidiInputs();
    if (wasClean) edit->resetChangedStatus();
    return error.isEmpty() ? juce::Result::ok() : juce::Result::fail(error);
}
std::vector<juce::MidiDeviceInfo> ProjectSession::audioInputs() const
{
    auto& devices = engine->getDeviceManager();
    auto& manager = devices.deviceManager;
    // The hosted device is an in-process software fixture, not a microphone.
    if (manager.getCurrentAudioDeviceType() != "Hosted Device" && !audioInputPermissionGranted()) return {};
    auto* hardware = manager.getCurrentAudioDevice();
    auto inputs = devices.getWaveInputDevices();
    const auto fingerprint = [&]
    {
        auto value = manager.getCurrentAudioDeviceType() + "\n" + manager.getAudioDeviceSetup().inputDeviceName;
        if (hardware && hardware->isOpen()) value += "\n" + hardware->getActiveInputChannels().toString(16);
        for (auto* input : inputs)
        {
            value += "\n" + input->getDeviceID() + (input->isEnabled() ? ":1" : ":0");
            for (const auto& channel : input->getChannels()) value += ":" + juce::String(channel.indexInDevice);
        }
        return value;
    };
    const auto current = fingerprint();
    if (!audioInputCacheDirty && hardware == audioInputCacheDevice && current == audioInputCacheFingerprint)
        return cachedAudioInputs;

    const AudioInputSnapshot snapshot(manager);
    // JUCE enables individual physical channels, while Tracktion may still group
    // them as stereo. Split partially enabled pairs so e.g. inputs 2 and 10 are
    // selectable without opening their disabled neighbours or enabling monitoring.
    for (;;)
    {
        auto partial = std::find_if(inputs.begin(), inputs.end(), [&](auto* input)
        {
            if (!input->isEnabled() || input->getChannels().size() != 2) return false;
            int active = 0;
            for (const auto& channel : input->getChannels()) if (snapshot.active[channel.indexInDevice]) ++active;
            return active == 1;
        });
        if (partial == inputs.end()) break;
        devices.setDeviceNumChannels(**partial, 1);
        devices.dispatchPendingUpdates();
        inputs = devices.getWaveInputDevices();
    }
    cachedAudioInputs.clear(); cachedAudioInputKeys.clear();
    for (auto* input : inputs)
        if (const auto key = audioInputKey(*input, snapshot); key.isNotEmpty())
        {
            cachedAudioInputs.push_back({(input->getChannels().size() == 1 ? "Mono: " : "Stereo: ") + input->getAliasOrName()
                + " (" + snapshot.deviceName + ")", key});
            cachedAudioInputKeys.emplace_back(input->getDeviceID(), key);
        }
    audioInputCacheDevice = hardware;
    audioInputCacheFingerprint = fingerprint();
    // An empty list is read while the device is still reconfiguring: do not keep it, or the inputs show as
    // unavailable until something else invalidates the cache.
    audioInputCacheDirty = cachedAudioInputs.empty();
    return cachedAudioInputs;
}
juce::String ProjectSession::audioInputID(const juce::ValueTree& target) const
{
    auto* track = resolveTrack(target);
    return track ? track->state["composerAudioInput"].toString() : juce::String();
}
juce::String ProjectSession::audioInputName(const juce::ValueTree& target) const
{
    const auto id = audioInputID(target);
    if (const int count = trackInputCount(target); count > 0) return juce::String(count) + (count == 1 ? " track" : " tracks");
    if (id.isEmpty()) return "None";
    auto& missingSince = audioInputMissingSince[id];
    for (const auto& input : audioInputs()) if (input.identifier == id) { missingSince = 0; return input.name; }
    auto* track = resolveTrack(target);
    const auto stored = track ? track->state["composerAudioInputName"].toString() : id;
    // A device change makes the list blink empty for a moment: while no input is listed at all, an input is only
    // called unavailable once it has been missing for a while. With other inputs listed it is gone now.
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (missingSince <= 0) missingSince = now;
    if (audioInputs().empty() && now - missingSince < 1500.0 && stored.isNotEmpty()) return stored;
    return "Unavailable: " + stored;
}
bool ProjectSession::audioMonitoring(const juce::ValueTree& target) const
{
    auto* track = resolveTrack(target);
    return track && static_cast<bool>(track->state["composerAudioMonitor"]);
}
juce::Result ProjectSession::setAudioInput(const juce::String& id, const juce::ValueTree& target)
{
    auto* track = resolveTrack(target);
    if (!track) return juce::Result::fail("Track no longer exists.");
    if (!trackKind::isAudio(track->state))
        return juce::Result::fail(trackKind::isMidi(track->state) ? trackKind::audioInputRefusal
                                                                 : "Routing channels and the master do not take a physical audio input.");
    if (isRecording()) return juce::Result::fail("Stop MIDI recording before changing audio input.");
    juce::String name;
    if (id.isNotEmpty())
    {
        for (const auto& input : audioInputs()) if (input.identifier == id) name = input.name;
        if (name.isEmpty()) return juce::Result::fail("Audio input unavailable. Enable its channels in Audio settings and check microphone permission.");
    }
    const bool sourced = trackInputBus(*track) != nullptr;
    if (id == audioInputID(target) && !sourced) return juce::Result::ok();
    stop();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Choose track audio input");
    if (sourced) removeTrackInputSources(*track);
    track->state.setProperty("composerAudioInput", id, &history);
    track->state.setProperty("composerAudioInputName", name, &history);
    // Changing source never starts monitoring a different signal without consent.
    track->state.setProperty("composerAudioMonitor", false, &history);
    updateAudioInputs();
    modified = true;
    return juce::Result::ok();
}
juce::Result ProjectSession::setAudioMonitoring(bool enabled, const juce::ValueTree& target)
{
    auto* track = resolveTrack(target);
    if (!track) return juce::Result::fail("Track no longer exists.");
    if (enabled && !trackKind::isAudio(track->state))
        return juce::Result::fail(trackKind::isMidi(track->state) ? trackKind::audioInputRefusal
                                                                 : "Routing channels and the master do not take a physical audio input.");
    if (isRecording()) return juce::Result::fail("Stop MIDI recording before changing audio monitoring.");
    if (enabled && trackDisabled(track->state)) return juce::Result::fail("Track is disabled. Enable it to monitor."); // D83
    if (enabled && trackInputBus(*track) == nullptr)
    {
        const auto inputs = audioInputs();
        if (std::none_of(inputs.begin(), inputs.end(), [&](const auto& d) { return d.identifier == audioInputID(target); }))
            return juce::Result::fail("Choose an available audio input first. Check Audio settings and microphone permission.");
        if (midiRoute(*track).isNotEmpty()) return juce::Result::fail("Choose an audio output before monitoring audio.");
    }
    if (audioMonitoring(target) == enabled) return juce::Result::ok();
    stop();
    edit->getUndoManager().beginNewTransaction("Change audio input monitoring");
    track->state.setProperty("composerAudioMonitor", enabled, &edit->getUndoManager());
    updateAudioInputs();
    modified = true;
    return juce::Result::ok();
}
juce::Result ProjectSession::setAudioInputChannels(const juce::String& id, int channels)
{
    if (isRecording()) return juce::Result::fail("Stop MIDI recording before configuring audio inputs.");
    if (channels != 1 && channels != 2) return juce::Result::fail("Choose mono or stereo.");
    auto& devices = engine->getDeviceManager();
    for (auto* input : devices.getWaveInputDevices())
        if (audioInputKey(*input) == id && id.isNotEmpty())
        {
            if (devices.getPossibleChannelGroupsForDevice(*input, 2).size() < channels)
                return juce::Result::fail("No adjacent input channel is available for this stereo pair.");
            stop();
            devices.setDeviceNumChannels(*input, static_cast<uint32_t>(channels));
            devices.dispatchPendingUpdates();
            audioInputCacheDirty = true;
            updateAudioInputs();
            return juce::Result::ok();
        }
    return juce::Result::fail("Audio input unavailable. Enable its channels in Audio settings.");
}
void ProjectSession::updateAudioInputs()
{
    if (!host->playbackInitialised || !isFront()) return;
    const bool wasClean = !isModified();
    auto& devices = engine->getDeviceManager();
    devices.deviceManager.dispatchPendingMessages();
    devices.dispatchPendingUpdates();
    allocatePlayback();
    const auto available = audioInputs();
    // Only audio tracks take physical audio input (D100); a MIDI track keeps an older saved route inactive.
    juce::Array<te::AudioTrack*> tracks;
    for (auto* track : channelTracks(*edit))
        if (trackKind::isAudio(track->state)) tracks.add(track);
    bool routingChanged = false;
    for (auto* input : edit->getAllInputDevices())
    {
        if (input->owner.getDeviceType() != te::InputDevice::waveDevice) continue;
        auto* wave = dynamic_cast<te::WaveInputDevice*>(&input->owner);
        if (!wave) continue;
        const auto cached = std::find_if(cachedAudioInputKeys.begin(), cachedAudioInputKeys.end(),
            [&](const auto& entry) { return entry.first == wave->getDeviceID(); });
        const auto key = cached == cachedAudioInputKeys.end() ? juce::String() : cached->second;
        const bool connected = key.isNotEmpty() && std::any_of(available.begin(), available.end(), [&](const auto& d) { return d.identifier == key; });
        // D106: a track of the running take records its input whether or not it monitors it; the graph
        // hears the input only when it monitors (composer::audioInputMatches).
        const auto takes = [&](te::AudioTrack& track)
        { return std::find(recordingAudioTracks.begin(), recordingAudioTracks.end(), track.state) != recordingAudioTracks.end(); };
        const auto matches = [&](te::AudioTrack& track)
        {
            return trackKind::isAudio(track.state) && track.state["composerAudioInput"].toString() == key
                && (static_cast<bool>(track.state["composerAudioMonitor"]) || takes(track));
        };
        for (auto target : input->getTargets())
        {
            auto* track = dynamic_cast<te::AudioTrack*>(te::findTrackForID(*edit, target));
            if (!connected || !track || !matches(*track))
            { const auto result = input->removeTarget(target, nullptr); routingChanged |= result.wasOk(); }
            else input->setRecordingEnabled(target, takes(*track));
        }
        for (auto* track : tracks)
            if (connected && matches(*track))
            {
                if (!input->getTargets().contains(track->itemID))
                { const auto result = input->setTarget(track->itemID, false, nullptr); routingChanged |= static_cast<bool>(result); }
                input->setRecordingEnabled(track->itemID, takes(*track));
            }
        input->owner.setMonitorMode(te::InputDevice::MonitorMode::on);
    }
    if (routingChanged) edit->restartPlayback();
    updateTrackInputs();
    edit->dispatchPendingUpdatesSynchronously();
    if (wasClean) edit->resetChangedStatus();
}
std::vector<juce::MidiDeviceInfo> ProjectSession::audioOutputs() const
{
    std::vector<juce::MidiDeviceInfo> result;
    auto& devices = engine->getDeviceManager();
    for (int i = 0; i < devices.getNumWaveOutDevices(); ++i)
        if (auto* device = devices.getWaveOutDevice(i); device && device->isEnabled())
            result.push_back({device->getAliasOrName(), device->getDeviceID()});
    return result;
}
juce::String ProjectSession::audioOutputID(const juce::ValueTree& target) const
{
    auto* track = resolveTrack(target);
    if (!track || track->getOutput().usesDefaultAudioOut()) return {};
    if (auto* device = dynamic_cast<te::WaveOutputDevice*>(track->getOutput().getOutputDevice(false)))
        return device->getDeviceID();
    return track->getOutput().getOutputDeviceID();
}
juce::String ProjectSession::audioOutputName(const juce::ValueTree& target) const
{
    auto* track = resolveTrack(target);
    if (!track) return "Unavailable track";
    if (track->getOutput().getDestinationTrack() != nullptr)
    {
        auto* destination = track->getOutput().getDestinationTrack();
        // The master is the mix end, not a subgroup: it is named without a "Bus:" prefix.
        if (trackRole::read(destination->state) == TrackRole::master) return destination->getName();
        return "Bus: " + destination->getName();
    }
    // A saved track destination that no longer resolves must stay visible, never silently reset.
    if (trackOutputUnresolved(target)) return "Unresolved bus destination";
    if (!midiRoute(*track).isEmpty()) return "External MIDI (legacy)";
    const auto id = audioOutputID(target);
    if (id.isEmpty())
    {
        if (auto* device = track->getOutput().getOutputDevice(false); device && device->isEnabled())
            return "Default: " + device->getAliasOrName();
        return "Default audio (unavailable)";
    }
    for (const auto& device : audioOutputs()) if (device.identifier == id) return device.name;
    return "Unavailable audio output";
}
juce::Result ProjectSession::setAudioOutput(const juce::String& id, const juce::ValueTree& target)
{
    auto* track = resolveTrack(target);
    if (!track) return juce::Result::fail("Track no longer exists.");
    if (id.isNotEmpty())
    {
        const auto available = audioOutputs();
        if (std::none_of(available.begin(), available.end(), [&](const auto& d) { return d.identifier == id; }))
            return juce::Result::fail("Audio output unavailable. Enable its channels in Audio settings.");
    }
    if (id == audioOutputID(target) && midiRoute(*track).isEmpty()) return juce::Result::ok();
    stop();
    edit->getUndoManager().beginNewTransaction("Choose track audio output");
    if (id.isEmpty())
    {
        routeToMainOutput(*track);
    }
    else
    {
        track->getOutput().setOutputToDeviceID(id);
        rememberOutputTrack(*track, nullptr);
    }
    edit->dispatchPendingUpdatesSynchronously();
    modified = true;
    return juce::Result::ok();
}
std::vector<juce::MidiDeviceInfo> ProjectSession::midiOutputs() const
{
    std::vector<juce::MidiDeviceInfo> result;
    auto& devices = engine->getDeviceManager();
    for (int i = 0; i < devices.getNumMidiOutDevices(); ++i)
        if (auto* device = devices.getMidiOutDevice(i))
            result.push_back({device->getName(), device->getDeviceID()});
    return result;
}
std::vector<juce::MidiDeviceInfo> ProjectSession::midiInputs() const
{
    std::vector<juce::MidiDeviceInfo> result;
    for (const auto& device : engine->getDeviceManager().getMidiInDevices())
        if (allMidiInputs(*device)) result.insert(result.begin(), {"Any", device->getDeviceID()});
        else if (device->getDeviceType() == te::InputDevice::physicalMidiDevice)
            result.push_back({device->getName(), device->getDeviceID()});
    return result;
}
juce::String ProjectSession::midiInputID(const juce::ValueTree& target) const
{
    auto* track = resolveTrack(target);
    return track ? track->state["composerMidiInput"].toString() : juce::String();
}
namespace
{
const juce::Identifier monitorModeID { "composerMonitorMode" }, legacyMonitorID { "composerMonitor" };
constexpr auto autoMonitoringKey = "autoMidiMonitoring";
// D67: documents without a mode map the D15 boolean: on stays On, anything else becomes Auto.
ProjectSession::MonitorMode storedMonitorMode(const juce::ValueTree& state)
{
    const auto mode = state[monitorModeID].toString();
    if (mode == "on") return ProjectSession::MonitorMode::on;
    if (mode == "off") return ProjectSession::MonitorMode::off;
    if (mode == "auto") return ProjectSession::MonitorMode::automatic;
    return static_cast<bool>(state[legacyMonitorID]) ? ProjectSession::MonitorMode::on : ProjectSession::MonitorMode::automatic;
}
}
juce::String ProjectSession::autoMonitoringName(AutoMonitoring mode)
{
    switch (mode)
    {
        case AutoMonitoring::manual: return "Manual";
        case AutoMonitoring::onArm: return "On arm";
        case AutoMonitoring::onSelection: return "On selection";
        case AutoMonitoring::onArmOrSelection: return "On arm or selection";
    }
    return {};
}
void ProjectSession::setAutoMonitoring(AutoMonitoring mode)
{
    if (mode == autoMonitoringState) return;
    autoMonitoringState = mode;
    auto& properties = engine->getPropertyStorage().getPropertiesFile();
    properties.setValue(autoMonitoringKey, static_cast<int>(mode));
    properties.saveIfNeeded();
    updateMidiInputs();
}
ProjectSession::MonitorMode ProjectSession::monitorMode(const juce::ValueTree& target) const
{
    auto* track = resolveTrack(target);
    return track ? storedMonitorMode(track->state) : MonitorMode::automatic;
}
bool ProjectSession::autoMonitoringLive(const juce::ValueTree& target) const
{
    auto* track = resolveTrack(target);
    if (!track || !trackKind::isMidi(track->state)
        || storedMonitorMode(track->state) != MonitorMode::automatic) return false;
    const auto mode = autoMonitoringState;
    const bool byArm = mode == AutoMonitoring::onArm || mode == AutoMonitoring::onArmOrSelection;
    const bool bySelection = mode == AutoMonitoring::onSelection || mode == AutoMonitoring::onArmOrSelection;
    if (byArm && static_cast<bool>(track->state["composerRecordArm"])) return true;
    // D06.3 follow-up: the chord editor and a chord take are heard through their listening track.
    if (mode != AutoMonitoring::manual && track->state == chordListeningTrack()) return true;
    if (!bySelection) return false;
    // A take keeps the selection it started with; selecting a folder leaves no active MIDI track.
    if (isRecording()) return track->state == autoMonitorSelectionAtRecord;
    return selectedFolderID.isEmpty() && track->state == selectedTrackIdentity();
}
bool ProjectSession::monitoring(const juce::ValueTree& target) const
{
    auto* track = resolveTrack(target);
    if (!track) return false;
    const auto mode = storedMonitorMode(track->state);
    // A track sharing its external MIDI destination never monitors (D21): ambiguous live routes stay off.
    return (mode == MonitorMode::on || (mode == MonitorMode::automatic && autoMonitoringLive(track->state)))
        && exclusiveMidiRoute(*track, channelTracks(*edit));
}
juce::Result ProjectSession::setMidiInput(const juce::String& id, const juce::ValueTree& target)
{
    auto* track = resolveTrack(target);
    if (!track) return juce::Result::fail("Create a track before choosing a MIDI input.");
    if (!trackKind::isMidi(track->state))
        return juce::Result::fail(trackKind::isAudio(track->state) ? trackKind::midiInputRefusal
                                                                  : "Routing channels and the master do not take MIDI or clip input.");
    if (id.isNotEmpty())
    {
        const auto available = midiInputs();
        if (std::none_of(available.begin(), available.end(), [&](const auto& d) { return d.identifier == id; }))
            return juce::Result::fail("MIDI input unavailable. Choose an available input.");
    }
    if (isRecording()) return juce::Result::fail("Stop recording before changing the input.");
    if (id == midiInputID(target)) return juce::Result::ok();
    stop();
    edit->getUndoManager().beginNewTransaction("Choose MIDI input");
    track->state.setProperty("composerMidiInput", id, &edit->getUndoManager());
    modified = true;
    updateMidiInputs();
    return juce::Result::ok();
}
void ProjectSession::setMonitorMode(MonitorMode mode, const juce::ValueTree& target)
{
    auto* track = resolveTrack(target);
    if (!track || !trackKind::isMidi(track->state)
        || isRecording() || monitorMode(target) == mode) return;
    if (mode != MonitorMode::off && trackDisabled(track->state)) return; // D83
    if (mode == MonitorMode::on && !exclusiveMidiRoute(*track, channelTracks(*edit))) return;
    // Monitoring is a live route change: recording is already excluded above, so playback
    // must keep running while the selected input is forwarded or released.
    auto& undo = edit->getUndoManager();
    undo.beginNewTransaction("Change MIDI monitoring");
    track->state.setProperty(monitorModeID, mode == MonitorMode::on ? "on" : mode == MonitorMode::off ? "off" : "auto", &undo);
    // Older builds read only the boolean: they see On as on and Auto/Off as their manual off.
    track->state.setProperty(legacyMonitorID, mode == MonitorMode::on, &undo);
    modified = true;
    updateMidiInputs();
}
void ProjectSession::cycleMonitorMode(const juce::ValueTree& target)
{
    const auto mode = monitorMode(target);
    setMonitorMode(mode == MonitorMode::automatic ? MonitorMode::on : mode == MonitorMode::on ? MonitorMode::off : MonitorMode::automatic, target);
}
bool ProjectSession::isRecording() const { return edit->getTransport().isRecording() || chordTakeOnly; }
void ProjectSession::updateMidiInputs()
{
    if (!host->playbackInitialised || !isFront()) return;
    if (recordingTrack.isValid()
        && (recordingInputs != juce::MidiInput::getAvailableDevices()
            || recordingOutputs != juce::MidiOutput::getAvailableDevices()))
    {
        stop();
        return;
    }
    auto& devices = engine->getDeviceManager();
    devices.deviceManager.dispatchPendingMessages();
    devices.dispatchPendingUpdates();
    // D100: MIDI input reaches MIDI tracks only.
    juce::Array<te::AudioTrack*> tracks;
    for (auto* track : channelTracks(*edit))
        if (trackKind::isMidi(track->state)) tracks.add(track);
    const auto midiDevices = devices.getMidiInDevices();
    juce::String anyID;
    for (const auto& device : midiDevices) if (allMidiInputs(*device)) anyID = device->getDeviceID();
    const bool usesAny = anyID.isNotEmpty() && std::any_of(tracks.begin(), tracks.end(), [&](auto* track)
        { return track->state["composerMidiInput"].toString() == anyID; });
    for (const auto& device : midiDevices)
        if (selectableMidiInput(*device))
        {
            const bool assigned = std::any_of(tracks.begin(), tracks.end(), [&](auto* track)
                { return track->state["composerMidiInput"].toString() == device->getDeviceID(); });
            if (assigned || (usesAny && device->getDeviceType() == te::InputDevice::physicalMidiDevice))
            {
                device->setMonitorMode(te::InputDevice::MonitorMode::on);
                device->setEnabled(true);
                // D66: a Replace or New take recording keeps its input from merging until Stop places the take.
                device->mergeRecordings = takeInput.get() != device.get();
                device->replaceExistingClips = false;
                device->updateRetrospectiveBufferLength(capture::windowSeconds); // D65
            }
        }
    allocatePlayback();
    for (auto* input : edit->getAllInputDevices())
    {
        if (!selectableMidiInput(input->owner)) continue;
        for (auto target : input->getTargets())
        {
            auto* track = te::findTrackForID(*edit, target);
            const bool wanted = track && (dynamic_cast<te::AudioTrack*>(track) == nullptr
                || exclusiveMidiRoute(*static_cast<te::AudioTrack*>(track), tracks))
                && track->state["composerMidiInput"].toString() == input->owner.getDeviceID()
                && (monitoring(track->state) || track->state == recordingTrack);
            if (!wanted) { const auto result = input->removeTarget(target, nullptr); juce::ignoreUnused(result); }
        }
        for (auto* track : tracks)
        {
            const bool recording = track->state == recordingTrack;
            if (!exclusiveMidiRoute(*track, tracks)
                || track->state["composerMidiInput"].toString() != input->owner.getDeviceID()
                || (!monitoring(track->state) && !recording)) continue;
            if (!input->getTargets().contains(track->itemID))
            {
                const auto result = input->setTarget(track->itemID, false, nullptr, 0);
                if (!result) continue;
            }
            input->setRecordingEnabled(track->itemID, recording);
        }
    }
    updateAudioInputs();
    syncLiveInputFeedback();
    syncMacroMidi();
    edit->dispatchPendingUpdatesSynchronously();
}
juce::Result ProjectSession::setMidiOutput(const juce::String& id, const juce::ValueTree& target)
{
    auto* track = resolveTrack(target);
    if (!track) return juce::Result::fail("Create a track before choosing a MIDI output.");
    // Only a hybrid channel can hold a legacy external MIDI destination; the master is audio only.
    if (!trackKind::isMidi(track->state))
        return juce::Result::fail(trackKind::isAudio(track->state) ? trackKind::instrumentRefusal
                                                                  : "Routing channels and the master do not take an external MIDI destination.");
    if (id.isNotEmpty())
        for (auto* other : channelTracks(*edit))
            if (other != track && midiRoute(*other) == id)
                return juce::Result::fail("MIDI output already belongs to " + other->getName()
                    + ". Choose a dedicated output; shared channels and pedals cannot be muted independently.");
    if (id == midiOutputID(target)) return juce::Result::ok();
    if (id.isNotEmpty())
    {
        auto* device = outputDevice(id);
        if (!device) return juce::Result::fail("MIDI destination unavailable. Choose an available output.");
        if (instrumentSlot(resolveTrack(target)))
            return juce::Result::fail("Remove the hosted instrument before choosing an external MIDI destination.");
        device->setEnabled(true);
        device = outputDevice(id);
        if (!device) return juce::Result::fail("MIDI destination disconnected.");
        if (const auto error = device->openDevice(); error.isNotEmpty()) return juce::Result::fail(error);
    }
    stop();
    edit->getUndoManager().beginNewTransaction("Route selected track");
    if (id.isEmpty())
    {
        routeToMainOutput(*resolveTrack(target));
    }
    else
    {
        resolveTrack(target)->getOutput().setOutputToDeviceID(id);
        rememberOutputTrack(*resolveTrack(target), nullptr);
    }
    stop();
    modified = true;
    return juce::Result::ok();
}
bool ProjectSession::checkMidiConnection()
{
    if (!host->playbackInitialised || !isFront()) return true;
    bool connected = true;
    for (auto* track : channelTracks(*edit))
    {
        const auto id = midiRoute(*track);
        if (id.isNotEmpty() && !outputDevice(id))
        {
            stop();
            // Legacy routes belong to the document. Missing hardware must not
            // silently rewrite them; explicit FX/audio selection performs migration.
            connected = false;
        }
    }
    return connected;
}
bool ProjectSession::canPlay() const
{
    // Transport navigation is valid even when the project currently has no
    // sounding source. Output routing must not make Play depend on a VI edit.
    return edit && edit->shouldPlay();
}
juce::Result ProjectSession::validateMidiOwnership() const
{
    const auto tracks = channelTracks(*edit);
    for (auto* track : tracks)
        if (!exclusiveMidiRoute(*track, tracks))
            return juce::Result::fail("Tracks share an external MIDI output. Choose a dedicated output for each track before playback or monitoring.");
    return juce::Result::ok();
}
}
