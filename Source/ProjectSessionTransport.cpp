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
void ProjectSession::setTapTrigger(std::optional<tap::Trigger> trigger)
{
    tapTriggerState = std::move(trigger);
    tapControllerValue = 0;
    engine->getPropertyStorage().getPropertiesFile().setValue("tapTempoMidiTrigger",
        tapTriggerState ? tapTriggerState->toString() : juce::String());
    if (!tapSurface || !tapController) return;
    tapSurface->packed = tapTriggerState
        ? (tapTriggerState->controller ? 1 << 11 : 0) | (tapTriggerState->channel - 1) << 7 | tapTriggerState->number : -1;
    // Tracktion binds the controller to its input by device name and attaches it when the device appears.
    tapController->setMidiInputDevice(0, tapTriggerState ? tapTriggerState->device : juce::String());
}
void ProjectSession::learnTapTrigger(bool start)
{
    if (!tapLearn) tapLearn = std::make_unique<TapLearn>(*this);
    if (start) tapLearn->start(); else tapLearn->stop();
}
bool ProjectSession::learningTapTrigger() const { return tapLearn && !tapLearn->ears.empty(); }
bool ProjectSession::tapTriggerWants(const juce::MidiMessage& m) const
{
    const auto packed = tapSurface ? tapSurface->packed.load() : -1;
    if (packed < 0 || m.getChannel() != ((packed >> 7) & 15) + 1) return false;
    return (packed >> 11) ? m.isController() && m.getControllerNumber() == (packed & 127)
                          : m.isNoteOnOrOff() && m.getNoteNumber() == (packed & 127);
}
void ProjectSession::receiveTapMidi(const juce::MidiMessage& m)
{
    if (!tapTriggerState || !tapTriggerState->matches(m)) return;
    bool taps = m.isNoteOn();
    if (tapTriggerState->controller)
    {
        // A CC taps when it crosses up through 64, like a sustain pedal going down.
        taps = tapControllerValue < 64 && m.getControllerValue() >= 64;
        tapControllerValue = m.getControllerValue();
    }
    if (!taps) return;
    // JUCE stamps incoming MIDI on the same hi-res millisecond clock the keyboard taps use.
    const auto stamp = m.getTimeStamp() > 0 ? m.getTimeStamp() : juce::Time::getMillisecondCounterHiRes() * 0.001;
    tapTempo(stamp);
}

bool ProjectSession::notePreview() const
{
    return engine->getPropertyStorage().getPropertiesFile().getBoolValue("notePreview", true);
}
void ProjectSession::setNotePreview(bool on)
{
    auto& properties = engine->getPropertyStorage().getPropertiesFile();
    properties.setValue("notePreview", on);
    properties.saveIfNeeded();
    if (!on) auditionKeyUpAll();
}
juce::Result ProjectSession::auditionReady(te::AudioTrack* targetTrack)
{
    if (targetTrack == nullptr) return juce::Result::fail("Select a track before auditioning its keys.");
    if (instrumentSlot(targetTrack) == nullptr && midiRoute(*targetTrack).isEmpty())
        return juce::Result::fail("Load an instrument on this track to hear the keys.");
    if (const auto link = trackLink(targetTrack->state); link && link->problem.isNotEmpty()) return juce::Result::fail(link->problem); // D151
    // The graph has to exist before a live note can travel through it; this is the same allocation
    // Play performs, so a press never waits for a first transport start. A context already allocated
    // by the host (a rendered graph) is used as it is, so auditioning never needs its own device.
    if (edit->getTransport().getCurrentPlaybackContext() == nullptr)
    {
        if (const auto result = initialisePlayback(); result.failed()) return result;
        allocatePlayback();
    }
    return juce::Result::ok();
}
void ProjectSession::auditionNoteOn(te::AudioTrack& targetTrack, int pitch, int velocity)
{
    const auto clamped = juce::jlimit(1, 127, velocity);
    targetTrack.injectLiveMidiMessage(juce::MidiMessage::noteOn(1, pitch, (juce::uint8) clamped), auditionSource);
    auditioned.push_back({ targetTrack.state, pitch, clamped });
}
juce::Result ProjectSession::auditionKeyDown(int pitch, int velocity)
{
    if (!notePreview()) return juce::Result::ok();
    if (edit == nullptr || !juce::isPositiveAndBelow(pitch, 128))
        return juce::Result::fail("Select a part before auditioning its keys.");
    // One key at a time: a glissando releases the previous key before the new one starts, so a press
    // can never leave a note hanging on the instrument.
    auditionKeyUpAll();
    auto* targetTrack = selectedTrack();
    if (const auto result = auditionReady(targetTrack); result.failed()) return result;
    auditionNoteOn(*targetTrack, pitch, velocity);
    return juce::Result::ok();
}
void ProjectSession::auditionNotes(const std::vector<AuditionNote>& notes)
{
    auditionKeyUpAll();
    if (edit == nullptr || !notePreview()) return;
    std::vector<AuditionNote> wanted;
    for (const auto& note : notes)
    {
        if (!juce::isPositiveAndBelow(note.pitch, 128)) continue;
        const auto same = std::find_if(wanted.begin(), wanted.end(), [&](const auto& w) { return w.pitch == note.pitch && w.track == note.track; });
        if (same == wanted.end()) wanted.push_back(note);
        else same->velocity = std::max(same->velocity, note.velocity);
    }
    std::vector<std::pair<juce::ValueTree, te::AudioTrack*>> targets; // null: this track cannot sound
    for (const auto& note : wanted)
    {
        auto found = std::find_if(targets.begin(), targets.end(), [&](const auto& t) { return t.first == note.track; });
        if (found == targets.end())
        {
            auto* target = resolveTrack(note.track);
            if (auditionReady(target).failed()) target = nullptr;
            found = targets.insert(targets.end(), { note.track, target });
        }
        if (found->second != nullptr) auditionNoteOn(*found->second, note.pitch, note.velocity);
    }
}
void ProjectSession::auditionKeyUp(int pitch)
{
    std::erase_if(auditioned, [&](const auto& note)
    {
        if (note.pitch != pitch) return false;
        if (auto* targetTrack = resolveTrack(note.track))
            targetTrack->injectLiveMidiMessage(juce::MidiMessage::noteOff(1, pitch), auditionSource);
        return true;
    });
}
void ProjectSession::auditionKeyUpAll()
{
    while (!auditioned.empty()) auditionKeyUp(auditioned.back().pitch);
}
void ProjectSession::updateRecordingPreview()
{
    if (!isRecording() || !recordingTrack.isValid()) { liveNotes.clear(); return; }
    auto* track = te::findTrackForID(*edit, te::EditItemID::fromProperty(recordingTrack, te::IDs::id));
    if (!track) return;
    for (auto* input : edit->getAllInputDevices())
        if (auto queue = input->getRecordingNotes(track->itemID))
        {
            // Match MidiInputDeviceInstanceBase::applyRecording before converting seconds to beats.
            auto adjustment = static_cast<te::MidiInputDevice&>(input->owner).getManualAdjustmentMs() * 0.001;
            if (input->context.getNodePlayHead() != nullptr)
                adjustment -= static_cast<double>(input->context.getLatencySamples()) / engine->getDeviceManager().getSampleRate();
            juce::MidiMessage message;
            // shortcut: Tracktion's 100-message visual queue may drop bursts; enlarge upstream if lossless previews are required.
            const auto pending = queue->getUsedSlots();
            for (uint32_t i = 0; i < pending && queue->pop(message); ++i)
            {
                const auto beat = edit->tempoSequence.toBeats(te::TimePosition::fromSeconds(message.getTimeStamp() + adjustment)).inBeats();
                const auto localBeat = std::max(0.0, beat - recordingStartBeat);
                if (message.isNoteOn())
                {
                    for (auto& note : liveNotes)
                        if (note.held && note.channel == message.getChannel() && note.value.pitch == message.getNoteNumber())
                        {
                            note.value.duration = std::max(1.0 / 960.0, localBeat - note.value.start);
                            note.held = false;
                        }
                    liveNotes.push_back({{localBeat, 0, message.getNoteNumber(), message.getVelocity()}, message.getChannel(), true});
                }
                else if (message.isNoteOff() || message.isAllNotesOff() || message.isAllSoundOff())
                    for (auto& note : liveNotes)
                        if (note.held && note.channel == message.getChannel()
                            && (!message.isNoteOff() || note.value.pitch == message.getNoteNumber()))
                        {
                            note.value.duration = std::max(1.0 / 960.0, localBeat - note.value.start);
                            note.held = false;
                            if (message.isNoteOff()) break;
                        }
            }
        }
}
std::optional<RecordingPreview> ProjectSession::recordingPreview() const
{
    if (!isRecording() || !recordingTrack.isValid()) return {};
    const auto tracks = channelTracks(*edit);
    for (int i = 0; i < tracks.size(); ++i)
        if (tracks[i]->state == recordingTrack)
        {
            RecordingPreview result;
            result.part = {{}, "Recording", i, recordingStartBeat, std::max(0.05, positionInBeats() - recordingStartBeat)};
            for (const auto& note : liveNotes)
            {
                auto value = note.value;
                if (note.held) value.duration = std::max(1.0 / 960.0, positionInBeats() - recordingStartBeat - value.start);
                // D90: the preview already shows only what the punch keeps.
                if (takePunch)
                {
                    const auto start = recordingStartBeat + value.start;
                    if (start < takePunch->start || start >= takePunch->end) continue;
                    value.duration = std::min(value.duration, takePunch->end - start);
                }
                result.notes.push_back({{}, value});
                result.part.length = std::max(result.part.length, value.start + value.duration);
            }
            return result;
        }
    return {};
}
const ProjectSession::ChannelIndex* ProjectSession::channelIndex() const
{
    if (edit == nullptr || !juce::MessageManager::existsAndIsCurrentThread()) return nullptr;
    if (const auto generation = editGeneration(); channelIndexRead.generation != generation)
    {
        channelIndexRead.tracks.clear();
        channelIndexRead.byID.clear();
        channelIndexRead.clips.clear();
        for (auto* track : channelTracks(*edit))
        {
            channelIndexRead.byID[track->itemID.getRawID()] = channelIndexRead.tracks.size();
            channelIndexRead.tracks.emplace_back(track);
            for (auto* item : track->getClips()) channelIndexRead.clips.emplace(item->itemID.getRawID(), item);
        }
        channelIndexRead.generation = generation;
    }
    return &channelIndexRead;
}
te::AudioTrack* ProjectSession::channelOf(const juce::ValueTree& identity) const { return identity.isValid() ? resolveTrack(identity) : nullptr; }
te::AudioTrack* ProjectSession::resolveTrack(const juce::ValueTree& target) const
{
    if (!target.isValid()) return selectedTrack();
    if (const auto* index = channelIndex())
        if (const auto found = index->byID.find(te::EditItemID::fromID(target).getRawID()); found != index->byID.end())
            if (auto* track = index->tracks[found->second].get(); track != nullptr && track->state == target) return track;
    for (auto* track : channelTracks(*edit))
        if (track->state == target) return track;
    return nullptr;
}
juce::ValueTree ProjectSession::armedTrackIdentity() const
{
    // D106: the armed MIDI track; audio tracks arm independently (armedAudioTracks).
    for (auto* track : channelTracks(*edit))
        if (static_cast<bool>(track->state["composerRecordArm"]) && !trackKind::isAudio(track->state)) return track->state;
    return {};
}
bool ProjectSession::recordArmed(const juce::ValueTree& target) const
{
    auto* track = target.isValid() ? resolveTrack(target) : nullptr;
    return track && static_cast<bool>(track->state["composerRecordArm"]);
}
std::vector<juce::ValueTree> ProjectSession::armedAudioTracks() const
{
    std::vector<juce::ValueTree> result;
    for (auto* track : channelTracks(*edit))
        if (static_cast<bool>(track->state["composerRecordArm"]) && trackKind::isAudio(track->state)) result.push_back(track->state);
    return result;
}
juce::ValueTree ProjectSession::recordingTarget() const
{
    const auto armed = armedTrackIdentity();
    return armed.isValid() ? armed : selectedTrackIdentity();
}
bool ProjectSession::recordingOn(const juce::ValueTree& target) const
{
    return isRecording() && target.isValid() && (target == recordingTrack
        || std::find(recordingAudioTracks.begin(), recordingAudioTracks.end(), target) != recordingAudioTracks.end());
}
juce::Result ProjectSession::toggleRecordArm(const juce::ValueTree& target)
{
    if (!target.isValid()) return juce::Result::fail("Track no longer exists.");
    auto* targetTrack = resolveTrack(target);
    if (!targetTrack) return juce::Result::fail("Track no longer exists.");
    if (static_cast<bool>(targetTrack->state["composerFrozen"])) return juce::Result::fail(frozenMessage); // D81
    if (trackDisabled(targetTrack->state)) return juce::Result::fail("Track is disabled. Enable it to record."); // D83
    if (!trackRole::acceptsClips(trackRole::read(targetTrack->state)))
        return juce::Result::fail("Routing channels and the master cannot be record targets.");
    if (isRecording()) return juce::Result::fail("Stop recording before changing the armed track.");
    edit->getUndoManager().beginNewTransaction("Arm recording track");
    // Arm follows the track selection: pressing REC on one of several selected tracks arms (or disarms) all of them.
    const bool enable = !recordArmed(target);
    std::vector<te::AudioTrack*> group { targetTrack };
    if (std::find(trackSelection.begin(), trackSelection.end(), target) != trackSelection.end())
        for (const auto& identity : trackSelection)
            if (auto* other = resolveTrack(identity); other != nullptr && other != targetTrack
                && trackRole::acceptsClips(trackRole::read(other->state))
                && !static_cast<bool>(other->state["composerFrozen"]) && !trackDisabled(other->state))
                group.push_back(other);
    // D106: audio tracks arm independently; a MIDI arm is exclusive among MIDI tracks, so the first MIDI track of the group wins.
    te::AudioTrack* midiTarget = nullptr;
    for (auto* track : group)
        if (!trackKind::isAudio(track->state)) { midiTarget = track; break; }
    for (auto* track : group)
        if (trackKind::isAudio(track->state))
            track->state.setProperty("composerRecordArm", enable, &edit->getUndoManager());
    if (midiTarget != nullptr)
        for (auto* track : channelTracks(*edit))
            if (!trackKind::isAudio(track->state))
                track->state.setProperty("composerRecordArm", enable && track == midiTarget, &edit->getUndoManager());
    modified = true;
    updateMidiInputs(); // D67: Auto tracks follow the arm
    // Automatic low latency follows the take, not the arm: reopening the device stalls the UI (about a second
    // on Core Audio), so an arm never touches it.
    return juce::Result::ok();
}
juce::Result ProjectSession::setRecordArm(const std::vector<juce::ValueTree>& targets, bool enabled)
{
    if (isRecording()) return juce::Result::fail("Stop recording before changing the armed track.");
    std::vector<te::AudioTrack*> tracks;
    for (const auto& identity : targets)
        if (auto* track = identity.isValid() ? resolveTrack(identity) : nullptr; track != nullptr
            && trackRole::acceptsClips(trackRole::read(track->state))
            && !static_cast<bool>(track->state["composerFrozen"]) && !trackDisabled(track->state))
            tracks.push_back(track);
    if (tracks.empty()) return juce::Result::fail("Choose a track that can record.");
    auto& history = edit->getUndoManager();
    if (!trackStateGesture) history.beginNewTransaction("Arm recording tracks");
    te::AudioTrack* midiTarget = nullptr;
    for (auto* track : tracks)
        if (!trackKind::isAudio(track->state)) { midiTarget = track; break; }
    for (auto* track : tracks)
        if (trackKind::isAudio(track->state) && static_cast<bool>(track->state["composerRecordArm"]) != enabled)
            track->state.setProperty("composerRecordArm", enabled, &history);
    if (midiTarget != nullptr)
        for (auto* track : channelTracks(*edit))
            if (!trackKind::isAudio(track->state))
            {
                const bool value = enabled && track == midiTarget;
                if (static_cast<bool>(track->state["composerRecordArm"]) != value) track->state.setProperty("composerRecordArm", value, &history);
            }
    modified = true;
    updateMidiInputs();
    return juce::Result::ok();
}
void ProjectSession::setTakeLowLatency(bool taking)
{
    if (std::exchange(lowLatencyTake, taking) == taking || !lowLatencyAuto) return;
    if (const auto result = updateLowLatency(); result.failed() && onLowLatencyFailed) onLowLatencyFailed(result.getErrorMessage());
}
juce::Result ProjectSession::record()
{
    if (isRecording()) return juce::Result::ok();
    cancelMidiPreview(); // D102: recording ends a pending MIDI function preview
    host->monitorFx().applyCompensation(); // D60: the master's route may have changed since the last publish.
    // D106: the armed audio tracks record with the armed MIDI track. With nothing armed, the selected track
    // records (D15), whichever kind it is.
    auto audioTargets = armedAudioTracks();
    auto target = armedTrackIdentity();
    if (!target.isValid() && audioTargets.empty() && !chordLaneArmed()) target = selectedTrackIdentity();
    if (target.isValid() && trackKind::isAudio(target)) { audioTargets = { target }; target = {}; }
    auto* track = target.isValid() ? resolveTrack(target) : nullptr;
    // D06: an armed chord lane records on its own when no track is armed: the transport plays
    // and only chords are written.
    if (chordLaneArmed() && !track && audioTargets.empty())
    {
        stop();
        if (auto result = play(); result.failed()) return result;
        stopAtEnd = false; // recording never stops at the project end
        beginChordTake();
        chordTakeOnly = true;
        return juce::Result::ok();
    }
    if (!track && audioTargets.empty()) return juce::Result::fail("Choose a MIDI track to record into.");
    if (track)
    {
        if (!trackKind::isMidi(track->state)) return juce::Result::fail("Choose a MIDI track to record into.");
        if (midiInputID(target).isEmpty()) return juce::Result::fail("Choose a MIDI input for the recording track.");
        const auto available = midiInputs();
        if (std::none_of(available.begin(), available.end(), [&](const auto& d) { return d.identifier == midiInputID(target); }))
            return juce::Result::fail("MIDI input disconnected. Choose an available input.");
        auto* plugin = instrument(track);
        const auto link = trackLink(track->state); // D151
        if (link && link->problem.isNotEmpty()) return juce::Result::fail(link->problem);
        const bool sounds = link || instrumentRackOf(*track) != nullptr || (plugin && plugin->getAudioPluginInstance());
        if (!sounds && midiRoute(*track).isEmpty())
            return juce::Result::fail("Load an instrument or choose a MIDI output for the recording track.");
    }
    if (auto result = checkAudioTargets(audioTargets); result.failed()) return result;
    if (punchOn && !punchRange()) return juce::Result::fail("Punch is on but has no range. Set punch in and out first.");
    stop();
    setTakeLowLatency(true); // D38: before the take's buffers and pool are sized
    if (auto result = preparePlayback(); result.failed()) { setTakeLowLatency(false); return result; }
    // D90: remember what the track holds, so Stop keeps only what the take punched in.
    takePunch = punchOn ? punchRange() : std::nullopt;
    captureCheckpoint = juce::File();
    if (!audioTargets.empty())
    {
        if (auto result = writeRecoveryCheckpoint(audioTargets); result.failed()
            && !std::exchange(recoveryFailed, true) && onRecoveryWarning)
            onRecoveryWarning(result.getErrorMessage());
    }
    notesBeforeTake.clear();
    partsBeforeTake.clear();
    clipsBeforeTake.clear();
    if (track)
    {
        // D66: Replace and New take let Tracktion record into a new part (one take per loop pass), which Stop
        // then places; Merge keeps Tracktion's own merge.
        takeMode = effectiveRecordMode(target);
        for (auto* item : track->getClips()) clipsBeforeTake.push_back(item->state);
        rememberNotesBeforeTransposedTake(*track); // D78
        if (takePunch)
            for (auto* item : track->getClips())
                if (auto* midi = dynamic_cast<te::MidiClip*>(item))
                {
                    partsBeforeTake.push_back(midi->state);
                    for (auto* note : midi->getSequence().getNotes()) notesBeforeTake.push_back(note->state);
                }
    }
    stopAtEnd = false;
    recordingInputs = juce::MidiInput::getAvailableDevices();
    recordingOutputs = juce::MidiOutput::getAvailableDevices();
    engine->getDeviceManager().setMidiDeviceScanIntervalSeconds(0);
    recordingTrack = track ? track->state : juce::ValueTree();
    autoMonitorSelectionAtRecord = selectedFolderID.isEmpty() ? selectedTrackIdentity() : juce::ValueTree();
    recordingStartBeat = positionInBeats();
    liveNotes.clear();
    prepareAudioTake(audioTargets);
    updateMidiInputs();
    // Recreate instances from their state before capture so pending route updates cannot stop a new take.
    edit->getTransport().freePlaybackContext();
    allocatePlayback();
    edit->getUndoManager().beginNewTransaction(track && audioTargets.empty() ? "Record MIDI" : "Record");
    // A take starts by locating too: the instrument needs the state in force at that position.
    refreshMidiChase();
    // D66: Replace and New take do not play what the take will replace: the target's parts still ahead of the
    // playhead (or under the loop) are muted while it records, and Stop unmutes them before placing it.
    // With punch they keep playing, so the lead-in before punch in is heard.
    takeMuted.clear();
    if (track && takeMode != takes::Mode::merge && !takePunch)
    {
        const auto loop = loopRangeInBeats();
        for (auto* item : track->getClips())
            if (auto* midi = dynamic_cast<te::MidiClip*>(item); midi && !midi->isMuted())
            {
                const auto range = edit->tempoSequence.toBeats(midi->getPosition().time);
                const bool ahead = loopEnabled ? range.getEnd().inBeats() > loop.startBeats && range.getStart().inBeats() < loop.endBeats
                                               : range.getEnd().inBeats() > recordingStartBeat;
                // Transient: never an undo step, so undoing the take cannot leave a part muted.
                if (ahead) { midi->state.setProperty(te::IDs::mute, true, nullptr); takeMuted.push_back(midi->state); }
            }
    }
    // Set last: rebuilding the inputs above reloads their saved merge settings.
    restoreTakeInput();
    if (track && takeMode != takes::Mode::merge)
        if (auto device = captureInput(target))
        {
            takeInput = device;
            takeInputMerge = device->mergeRecordings;
            takeInputReplace = device->replaceExistingClips;
            device->mergeRecordings = false;
            device->replaceExistingClips = false;
        }
    // Tracktion counts in before a take (countInMode); the gate keeps that pre-roll silent but for the click.
    // Armed before Tracktion pre-rolls, at the start it will pick: the loop start when looping, else the playhead.
    if (edit->getNumCountInBeats() > 0)
        countIn::silenceUntilSeconds.store(edit->tempoSequence.toTime(te::BeatPosition::fromBeats(
            loopEnabled ? loopRangeInBeats().startBeats : recordingStartBeat)).inSeconds(), std::memory_order_relaxed);
    else countIn::open();
    auto& recoveryInput = recording::Queue::instance().recoveryInput;
    recoveryInput = [this](const juce::String& id, const juce::File& file, double start, double rate, int channels)
    { registerRecoveryInput(id, file, start, rate, channels); };
    // D60/D137: after any low-latency buffer switch and context rebuild, apply the combined Monitor FX
    // and calibrated recording-latency adjustment for the buffer size this take actually records at.
    host->monitorFx().applyCompensation();
    edit->getTransport().record(false);
    recoveryInput = {};
    if (chordLaneArmed()) beginChordTake();
    if (edit->getNumCountInBeats() > 0)
        countIn::silenceUntilSeconds.store(edit->getTransport().getTimeWhenStarted().inSeconds(), std::memory_order_relaxed);
    startAutomationPass();
    if (!isRecording())
    {
        countIn::open();
        takePunch.reset();
        restoreTakeInput();
        unmuteTakeParts();
        recordingTrack = {};
        recordingAudioTracks.clear();
        audioClipsBeforeTake.clear();
        recording::Queue::instance().endTake();
        engine->getDeviceManager().setMidiDeviceScanIntervalSeconds(1);
        updateMidiInputs();
        setTakeLowLatency(false);
        return juce::Result::fail("Recording could not start. Check the input and Audio settings.");
    }
    modified = true;
    return juce::Result::ok();
}
te::AudioTrack* ProjectSession::selectedTrack() const
{
    if (auto* track = channelOf(activeTrack)) return track;
    return clip ? dynamic_cast<te::AudioTrack*>(clip->getTrack()) : nullptr;
}
te::ExternalPlugin* ProjectSession::instrument(te::AudioTrack* track) const
{
    if (!track) return nullptr;
    for (auto* p : track->pluginList)
        if (auto* external = dynamic_cast<te::ExternalPlugin*>(p); external
            && (external->isSynth() || static_cast<bool>(external->state.getProperty("composerInstrument")))) return external;
    return nullptr;
}
te::Plugin* ProjectSession::instrumentSlot(te::AudioTrack* track) const
{
    if (!track) return nullptr;
    if (auto* external = instrument(track)) return external;
    if (auto* rack = instrumentRackOf(*track)) return rack;
    return linkedTrack::linkOf(*track).node; // D151
}
juce::String ProjectSession::midiOutputID(const juce::ValueTree& target) const
{
    auto* track = resolveTrack(target);
    return track ? midiRoute(*track) : juce::String();
}
te::MidiOutputDevice* ProjectSession::outputDevice(const juce::String& id) const
{
    if (id.isEmpty()) return nullptr;
    auto& devices = engine->getDeviceManager();
    for (int i = 0; i < devices.getNumMidiOutDevices(); ++i)
        if (auto* device = devices.getMidiOutDevice(i); device->getDeviceID() == id) return device;
    return nullptr;
}
void ProjectSession::stop()
{
    // D53: an explicit Stop also ends playlist playback.
    if (playlistOn) setPlaylistPlayback(false);
    if (!edit) return;
    closeConductorPass();
    edit->dispatchPendingUpdatesSynchronously();
    // A native transport stop can already have committed clips before our timer runs.
    const bool wasRecording = isRecording() || !recordingAudioTracks.empty();
    if (!recordingAudioTracks.empty() && deviceFingerprint() != audioTakeDevice)
        recording::Queue::instance().raise(recording::Stop::deviceChanged);
    const bool chordOnly = std::exchange(chordTakeOnly, false);
    std::optional<te::TimePosition> audibleStop;
    if (isPlaying())
        if (auto* context = edit->getTransport().getCurrentPlaybackContext(); context && context->isPlaybackGraphAllocated())
            audibleStop = context->getPendingPositionChange().value_or(context->getAudibleTimelineTime());
    liveNotes.clear();
    auditionKeyUpAll();
    markAutomationStop(); // D62: the pass ends here; it lands after a take has committed its own step
    // A Stop during the count-in returns to where the music was to start, not into the count-in bars.
    const auto countInStart = countIn::silenceUntilSeconds.load(std::memory_order_relaxed);
    countIn::open();
    if (audibleStop && std::isfinite(countInStart) && audibleStop->inSeconds() < countInStart)
        audibleStop = te::TimePosition::fromSeconds(countInStart);
    edit->getTransport().stop(false, false, false);
    // Native Stop may leave the processing/latency-countdown position in transport state.
    // Keep the time actually heard; recording has already committed using its native sync point.
    if (audibleStop)
    {
        edit->getTransport().setPosition(*audibleStop);
        // An unchanged cached position emits no ValueTree event; reposition the native head too.
        if (auto* context = edit->getTransport().getCurrentPlaybackContext()) context->postPosition(*audibleStop);
    }
    stopAtEnd = false;
    // D06: the chords heard join the take's undo step; a chord-only take is a step of its own.
    if (chordTake) commitChordTake(wasRecording && !chordOnly && (recordingTrack.isValid() || !recordingAudioTracks.empty()));
    // D106: Tracktion has written the audio parts on Stop; place them, then the MIDI take as before.
    if (!recordingAudioTracks.empty())
    {
        finishAudioTake();
        if (wasRecording) modified = true;
        if (!recordingTrack.isValid())
        {
            takePunch.reset();
            engine->getDeviceManager().setMidiDeviceScanIntervalSeconds(1);
            updateMidiInputs();
        }
    }
    if (recordingTrack.isValid())
    {
        restoreTakeInput();
        unmuteTakeParts();
        // D78: the take sounded at played + offset; its notes are written at played − offset before they are placed.
        if (auto* track = wasRecording ? resolveTrack(recordingTrack) : nullptr) transposeRecordedTake(*track);
        else notesBeforeTransposedTake.clear();
        if (auto* track = wasRecording && takeMode != takes::Mode::merge ? resolveTrack(recordingTrack) : nullptr)
            applyRecordMode(*track, takeMode, clipsBeforeTake, takePunch);
        else if (wasRecording && takePunch) applyPunch();
        takePunch.reset();
        clipsBeforeTake.clear();
        if (wasRecording && activeTrack == recordingTrack)
            for (auto* track : channelTracks(*edit))
                if (track->state == recordingTrack)
                    for (auto* item : track->getClips())
                        if (auto* midi = dynamic_cast<te::MidiClip*>(item)) clip = midi;
        recordingTrack = {};
        engine->getDeviceManager().setMidiDeviceScanIntervalSeconds(1);
        if (wasRecording) { modified = true; restoreSelection(); }
        // D65: the take's notes are never offered to Capture.
        if (wasRecording) captureNotBefore = captureStreamNow().value_or(captureNotBefore);
        updateMidiInputs();
    }
    endAutomationPass();
    recoveryAfterStop |= wasRecording || chordOnly;
    captureCheckpoint = juce::File();
    setTakeLowLatency(false); // D38: the normal buffer returns once the take is placed
    for (auto* p : te::getAllPlugins(*edit, false)) p->midiPanic();
    for (auto* track : channelTracks(*edit))
        if (auto* device = outputDevice(midiRoute(*track)))
        {
            device->sendNoteOffMessages();
            for (int channel = 1; channel <= 16; ++channel)
            {
                device->fireMessage(juce::MidiMessage::controllerEvent(channel, 64, 0));
                device->fireMessage(juce::MidiMessage::allNotesOff(channel));
                device->fireMessage(juce::MidiMessage::allSoundOff(channel));
            }
        }
}
juce::Result ProjectSession::preparePlayback()
{
    if (const auto result = validateArticulationPlayback(); result.failed()) return result;
    if (const auto result = validateMidiOwnership(); result.failed()) return result;
    if (!canPlay()) return juce::Result::fail("This project is not available for playback.");
    if (auto result = initialisePlayback(); result.failed()) return result;
    if (!checkMidiConnection()) return juce::Result::fail("Legacy MIDI destination unavailable. Route retained; load VirtualExternal in FX 1 and configure its MIDI/audio return.");
    for (auto* track : channelTracks(*edit))
    {
        const auto id = midiRoute(*track);
        if (id.isNotEmpty())
        {
            auto* device = outputDevice(id);
            if (!device) return juce::Result::fail("MIDI destination unavailable.");
            device->setEnabled(true);
            device = outputDevice(id);
            if (!device) return juce::Result::fail("MIDI destination disconnected.");
            if (const auto error = device->openDevice(); error.isNotEmpty()) return juce::Result::fail(error);
        }
    }
    edit->dispatchPendingUpdatesSynchronously();
    allocatePlayback();
    for (auto* p : te::getAllPlugins(*edit, false)) p->midiPanic();
    // Looping is view state: keep the composer's choice instead of switching it off on every play.
    if (loopEnabled) applyLoopRange();
    edit->getTransport().looping = loopEnabled;
    return juce::Result::ok();
}
juce::Result ProjectSession::play() { return startPlayback(true); }
juce::Result ProjectSession::startPlayback(bool allowCountIn)
{
    if (auto result = preparePlayback(); result.failed()) return result;
    // F03: in "last start" mode an anchored run replays the passage from the position it began at;
    // moving the playhead clears that anchor, so a locate always wins.
    auto startBeat = positionInBeats();
    if (playStartModeState == PlayStartMode::previousStart && playAnchor.has_value())
    {
        if (beatIsReachable(*playAnchor)) startBeat = *playAnchor;
        else playAnchor.reset();
        if (std::abs(startBeat - positionInBeats()) > 1e-9)
            edit->getTransport().setPosition(edit->tempoSequence.toTime(te::BeatPosition::fromBeats(startBeat)));
    }
    // shortcut: no Play count-in while the loop is on (Tracktion jumps a looped Play into the loop); a roll-in would allow it.
    const int countBeats = allowCountIn && countInOnPlay() && !loopEnabled ? edit->getNumCountInBeats() : 0;
    const auto startTime = edit->tempoSequence.toTime(te::BeatPosition::fromBeats(startBeat));
    if (countBeats > 0) edit->getTransport().setPosition(edit->tempoSequence.toTime(te::BeatPosition::fromBeats(startBeat - countBeats)));
    // D31: publish the state that is in force at the play position before the first block runs.
    refreshMidiChase();
    // Always set: a gate left armed by a transport that stopped itself must never silence this run.
    if (countBeats > 0) countIn::silenceUntilSeconds.store(startTime.inSeconds(), std::memory_order_relaxed);
    else countIn::open();
    edit->getTransport().play(false);
    // Play clears the click range; set after it, the count-in bars click even with the metronome off.
    if (countBeats > 0)
        edit->setClickTrackRange({ edit->tempoSequence.toTime(te::BeatPosition::fromBeats(startBeat - countBeats)),
                                   edit->tempoSequence.toTime(te::BeatPosition::fromBeats(startBeat - 0.5)) });
    startAutomationPass();
    if (!isPlaying()) { countIn::open(); return juce::Result::fail("Playback could not start. Check Audio settings."); }
    playAnchor = startBeat;
    const auto project = projectRange();
    stopAtEnd = project.end > project.start && startBeat < project.end;
    return juce::Result::ok();
}
bool ProjectSession::isPlaying() const { return edit->getTransport().isPlaying(); }
bool ProjectSession::isLooping() const { return edit != nullptr && edit->getTransport().looping; }
locator::Range ProjectSession::automaticLoop() const
{
    // What the composer is working on: the selected part, otherwise the whole arrangement.
    locator::Range range;
    const auto selection = selectedPart();
    for (const auto& part : parts())
    {
        if (part.identity == selection) return { part.start, part.start + part.length };
        range.end = std::max(range.end, part.start + part.length);
    }
    return range;
}
void ProjectSession::applyLoopRange()
{
    if (edit == nullptr) return;
    // D90: the loop locators, else the automatic loop.
    const auto range = loopLocators().value_or(automaticLoop());
    if (!range.valid() || !beatIsReachable(range.start) || !beatIsReachable(range.end)) return;
    edit->getTransport().setLoopRange(edit->tempoSequence.toTime(te::BeatRange {
        te::BeatPosition::fromBeats(range.start), te::BeatPosition::fromBeats(range.end) }));
}
ProjectSession::LoopRange ProjectSession::loopRangeInBeats() const
{
    LoopRange result;
    if (edit == nullptr) return result;
    const auto range = edit->getTransport().getLoopRange();
    result.startBeats = edit->tempoSequence.toBeats(range.getStart()).inBeats();
    result.endBeats = edit->tempoSequence.toBeats(range.getEnd()).inBeats();
    return result;
}
juce::Result ProjectSession::setLooping(bool enabled)
{
    if (edit == nullptr) return juce::Result::fail("No composition is open.");
    if (enabled) applyLoopRange();
    loopEnabled = enabled;
    edit->getTransport().looping = enabled;
    return juce::Result::ok();
}
double ProjectSession::positionInBeats() const
{
    return edit->tempoSequence.toBeats(edit->getTransport().getPosition()).inBeats();
}
double ProjectSession::displayPositionInBeats() const
{
    const auto latency = isPlaying() ? host->monitorFx().compensationSeconds() : 0.0;
    if (latency <= 0) return positionInBeats();
    const auto heard = std::max(0.0, edit->getTransport().getPosition().inSeconds() - latency);
    return edit->tempoSequence.toBeats(te::TimePosition::fromSeconds(heard)).inBeats();
}
double ProjectSession::playheadSeconds() const
{
    const auto& transport = edit->getTransport();
    auto position = transport.getPosition();
    if (!isPlaying()) return position.inSeconds();
    // The same audible time the transport copies at 50 Hz. A locate still on its way to the audio thread counts as done;
    // a playlist's jump, posted ahead of the end of its block (D53), does not.
    if (auto* context = transport.getCurrentPlaybackContext(); context != nullptr && context->isPlaybackGraphAllocated())
    {
        const auto locate = playlistPosted ? std::nullopt : context->getPendingPositionChange();
        position = locate.value_or(context->getAudibleTimelineTime());
    }
    return std::max(0.0, position.inSeconds() - host->monitorFx().compensationSeconds());
}
int ProjectSession::masterOutputPair() const
{
    auto* track = edit != nullptr ? resolveTrack(masterTrackIdentity()) : nullptr;
    auto* output = track != nullptr ? dynamic_cast<te::WaveOutputDevice*>(track->getOutput().getOutputDevice(false)) : nullptr;
    if (output == nullptr) output = engine->getDeviceManager().getDefaultWaveOutDevice();
    if (output == nullptr || output->getChannels().getNumChannels() == 0) return -1;
    return output->getChannels()[0].indexInDevice / 2;
}
bool ProjectSession::beatIsReachable(double beat) const
{
    return std::isfinite(beat) && beat >= 0 && beat <= 1000000
        && edit->tempoSequence.toTime(te::BeatPosition::fromBeats(beat)) <= te::Edit::getMaximumEditEnd();
}
juce::Result ProjectSession::moveTransport(double beat)
{
    if (!beatIsReachable(beat))
        return juce::Result::fail("Position is outside the project range.");
    edit->getTransport().setPosition(edit->tempoSequence.toTime(te::BeatPosition::fromBeats(beat)));
    // F03: a locate invalidates the "last start" anchor; the next Play follows the playhead.
    playAnchor.reset();
    return juce::Result::ok();
}
juce::Result ProjectSession::seek(double beat)
{
    if (!beatIsReachable(beat))
        return juce::Result::fail("Position is outside the project range.");
    // A locate while playing keeps playing from the new position, without a count-in; the
    // stop/start pair releases notes and closes/reopens the automation pass. Recording still stops.
    const bool resume = isPlaying() && !isRecording();
    stop();
    auto result = moveTransport (beat);
    if (result.failed()) return result;
    if (resume) return startPlayback(false); // publishes the chase snapshot before the first block
    refreshMidiChase();
    return result;
}
juce::Result ProjectSession::scrub(double beat)
{
    // A drag repeats this call on every mouse move: while playing each move relocates the running
    // transport through seek(); a recording take is halted by the press's seek().
    if (isPlaying() || isRecording()) return seek(beat);
    // D31: the chase snapshot does not depend on the position; the press's seek() and play() publish it.
    return moveTransport (beat);
}
juce::Result ProjectSession::seekInSelectedPart(double localBeat)
{
    if (!clip || !std::isfinite(localBeat) || localBeat < 0 || localBeat > editorLengthInBeats())
        return juce::Result::fail("Position is outside the selected part.");
    return seek(editorOriginInBeats() + localBeat);
}
juce::Result ProjectSession::scrubInSelectedPart(double localBeat)
{
    if (!clip || !std::isfinite(localBeat) || localBeat < 0 || localBeat > editorLengthInBeats())
        return juce::Result::fail("Position is outside the selected part.");
    return scrub(editorOriginInBeats() + localBeat);
}
double ProjectSession::tempo() const
{
    return edit->tempoSequence.getBpmAt(edit->getTransport().getPosition());
}
juce::Result ProjectSession::setTempo(double bpm)
{
    if (!std::isfinite(bpm) || bpm < te::TempoSetting::minBPM || bpm > te::TempoSetting::maxBPM)
        return juce::Result::fail("Tempo must be between 20 and 300 BPM.");
    auto& setting = edit->tempoSequence.getTempoAt(edit->getTransport().getPosition());
    if (setting.getBpm() == bpm) return juce::Result::ok();
    stop();
    edit->getUndoManager().beginNewTransaction("Change tempo");
    applyTempo(bpm);
    return juce::Result::ok();
}
void ProjectSession::applyTempo(double bpm)
{
    // The segment's BPM moves every later beat in time; the playhead keeps its musical position.
    const auto beat = positionInBeats();
    const AudioTimeLock audioLock(*edit); // D05: audio parts stay in real time
    edit->tempoSequence.getTempoAt(edit->getTransport().getPosition()).setBpm(bpm);
    edit->getTransport().setPosition(edit->tempoSequence.toTime(te::BeatPosition::fromBeats(beat)));
    modified = true;
}
juce::Result ProjectSession::tapTempo(double seconds)
{
    if (!std::isfinite(seconds)) return juce::Result::fail("Invalid tap time.");
    if (tapEdit != edit.get()) { tapSequence.reset(); tapInhibitor.reset(); tapEdit = edit.get(); }
    if (conductorOn)
    {
        if (isPlaying() && !isRecording()) conductTap(seconds);
        return juce::Result::ok();
    }
    tapSequence.add(seconds);
    if (tapSequence.taps() == 1) tapInhibitor.reset();
    if (onTap) onTap();
    const auto bpm = tapSequence.bpm(timeSignatureAt(positionInBeats()).denominator);
    if (!bpm || edit->tempoSequence.getTempoAt(edit->getTransport().getPosition()).getBpm() == *bpm)
        return juce::Result::ok();
    // One sequence, one undo step: later taps join the transaction while nothing else has started one.
    auto& undo = edit->getUndoManager();
    if (!tapInhibitor || undo.getCurrentTransactionName() != "Tap tempo")
    {
        undo.beginNewTransaction("Tap tempo");
        tapInhibitor.emplace(*edit);
    }
    applyTempo(*bpm);
    return juce::Result::ok();
}

void ProjectSession::setConductorEnabled(bool on)
{
    if (!on) closeConductorPass();
    conductorOn = on;
}
std::vector<conductor::Point> ProjectSession::tempoPoints() const
{
    std::vector<conductor::Point> points;
    for (auto* setting : edit->tempoSequence.getTempos())
        points.push_back({ setting->getStartBeat().inBeats(), setting->getBpm(), setting->getCurve() });
    return points;
}
juce::Result ProjectSession::setTempoPoints(const std::vector<conductor::Point>& map, const juce::String& undoName)
{
    if (map.empty() || map.front().beat != 0)
        return juce::Result::fail("The tempo map must start at beat 0.");
    for (size_t i = 0; i < map.size(); ++i)
    {
        const auto& p = map[i];
        if (!std::isfinite(p.beat) || !std::isfinite(p.bpm) || p.bpm < tempo::minBpm || p.bpm > tempo::maxBpm)
            return juce::Result::fail("Tempo must be between 20 and 300 BPM.");
        if (i > 0 && p.beat <= map[i - 1].beat)
            return juce::Result::fail("Tempo points must be in increasing beat order.");
        if (p.beat > edit->tempoSequence.toBeats(te::Edit::getMaximumEditEnd()).inBeats())
            return juce::Result::fail("Tempo point is past the end of the project.");
    }
    closeConductorPass();
    if (map == tempoPoints()) return juce::Result::ok();
    auto& undo = edit->getUndoManager();
    undo.beginNewTransaction(undoName);
    writeTempoMap(map);
    undo.beginNewTransaction();
    return juce::Result::ok();
}
void ProjectSession::conductTap(double seconds)
{
    if (conductorPass && seconds - conductorPass->lastTap > tap::resetSeconds) closeConductorPass();
    if (!conductorPass)
    {
        conductorPass = ConductorPass { edit.get(), tempoPoints() };
        conductorPass->inhibitor.emplace(*edit);
        tapSequence.reset();
    }
    auto& pass = *conductorPass;
    tapSequence.add(seconds);
    if (onTap) onTap();
    const auto position = positionInBeats();
    const auto denominator = timeSignatureAt(position).denominator;
    pass.unit = 4.0 / denominator;
    pass.lastTap = seconds;
    pass.lastBeat = std::round(position / pass.unit) * pass.unit;
    const auto bpm = tapSequence.bpm(denominator);
    if (!bpm) return;
    conductor::addTap(pass.taps, pass.lastBeat, *bpm);
    if (pass.taps.size() == 1) edit->getUndoManager().beginNewTransaction("Conductor");
    writeTempoMap(conductor::punch(pass.original, pass.taps, std::nullopt));
}
void ProjectSession::closeConductorPass()
{
    auto pass = std::exchange(conductorPass, std::nullopt);
    // A pass that wrote nothing, or belongs to a document that is gone, leaves the map alone.
    if (!pass || pass->taps.empty() || pass->edit != edit.get()) return;
    writeTempoMap(conductor::punch(pass->original, pass->taps, pass->taps.back().beat + pass->unit));
}
void ProjectSession::updateTapState(double seconds)
{
    if (tapInhibitor && (tapEdit != edit.get() || tapSequence.taps() == 0 || seconds - tapSequence.times.back() > tap::resetSeconds))
        tapInhibitor.reset();
    if (!conductorPass) return;
    if (conductorPass->edit != edit.get()) { conductorPass.reset(); return; }
    // A loop wrap or a seek back lands well before the last tapped beat.
    if (!isPlaying() || isRecording() || seconds - conductorPass->lastTap > tap::resetSeconds
        || positionInBeats() < conductorPass->lastBeat - conductorPass->unit)
        closeConductorPass();
}
void ProjectSession::writeTempoMap(const std::vector<conductor::Point>& map)
{
    // Parts stay on their beats. Stopped, the playhead keeps its beat; playing, it keeps its time:
    // relocating a running transport makes Tracktion re-strike every held note (D41 taps).
    const auto beat = positionInBeats();
    auto& sequence = edit->tempoSequence;
    const AudioTimeLock audioLock(*edit); // D05: audio parts stay in real time
    te::EditTimecodeRemapperSnapshot snap;
    snap.savePreChangeState(*edit);
    for (int i = sequence.getNumTempos(); --i > 0;) sequence.removeTempo(i, false);
    sequence.getTempo(0)->set(te::BeatPosition(), map.front().bpm, map.front().curve, false);
    for (size_t i = 1; i < map.size(); ++i)
        sequence.insertTempo(te::BeatPosition::fromBeats(map[i].beat), map[i].bpm, map[i].curve);
    snap.remapEdit(*edit);
    if (!isPlaying()) edit->getTransport().setPosition(sequence.toTime(te::BeatPosition::fromBeats(beat)));
    modified = true;
}

std::vector<meter::Change> ProjectSession::timeSignatures() const
{
    std::vector<meter::Change> changes;
    if (!edit) return changes;
    for (auto* setting : edit->tempoSequence.getTimeSigs())
        if (setting != nullptr)
            changes.push_back({ setting->getStartBeat().inBeats(), setting->numerator.get(), setting->denominator.get() });
    return changes;
}

meter::Change ProjectSession::timeSignatureAt(double beat) const
{
    // The map has to outlive the lookup: changeAt returns a pointer into it.
    const auto changes = timeSignatures();
    if (const auto* change = meter::changeAt(changes, beat)) return *change;
    return {};
}

std::vector<meter::Bar> ProjectSession::barsInRange(double fromBeat, double toBeat) const
{
    return meter::barsBetween(timeSignatures(), fromBeat, toBeat);
}

juce::Result ProjectSession::toggleRulerRow(timecode::Format format)
{
    const auto next = timecode::toggled(rulerRowsState, format);
    if (!next) return juce::Result::fail("The ruler keeps at least one row.");
    rulerRowsState = *next;
    return juce::Result::ok();
}
namespace
{
const juce::StringArray rateIDs { "fps23976", "fps24", "fps25", "fps2997", "fps2997drop", "fps30", "fps50", "fps5994", "fps5994drop", "fps60" };
}

timecode::Rate ProjectSession::timecodeRate() const
{
    const auto index = edit ? rateIDs.indexOf(edit->state["composerTimecodeRate"].toString()) : -1;
    return index >= 0 ? timecode::rates[static_cast<size_t>(index)] : timecode::Rate::fps25;
}

juce::String ProjectSession::timecodeStart() const
{
    const auto saved = edit ? edit->state["composerTimecodeStart"].toString() : juce::String();
    return timecode::parse(saved.toStdString(), timecodeRate()) ? saved : juce::String("00:00:00:00");
}

std::int64_t ProjectSession::timecodeStartFrame() const
{
    const auto fields = timecode::parse(timecodeStart().toStdString(), timecodeRate());
    return fields ? timecode::frameOf(*fields, timecodeRate()) : 0;
}

juce::Result ProjectSession::setTimecode(timecode::Rate rate, const juce::String& start)
{
    if (!edit) return juce::Result::fail("No composition is open.");
    const auto fields = timecode::parse(start.trim().toStdString(), rate);
    if (!fields)
        return juce::Result::fail("The start timecode must be hh:mm:ss:ff below 24 hours, with frames below "
                                  + juce::String(timecode::nominal(rate))
                                  + (timecode::isDrop(rate) ? "; drop-frame skips the first " + juce::String(timecode::dropped(rate)) + " frames of each minute except every tenth." : juce::String(".")));
    const auto label = juce::String(timecode::text(*fields, rate));
    if (rate == timecodeRate() && label == timecodeStart()) return juce::Result::ok();
    auto& undo = edit->getUndoManager();
    undo.beginNewTransaction("Change timecode");
    edit->state.setProperty("composerTimecodeRate", rateIDs[static_cast<int>(rate)], &undo);
    edit->state.setProperty("composerTimecodeStart", label, &undo);
    modified = true;
    return juce::Result::ok();
}

double ProjectSession::secondsAtBeat(double beat) const
{
    return edit->tempoSequence.toTime(te::BeatPosition::fromBeats(std::max(0.0, beat))).inSeconds();
}

double ProjectSession::beatAtSeconds(double seconds) const
{
    return edit->tempoSequence.toBeats(te::TimePosition::fromSeconds(std::max(0.0, seconds))).inBeats();
}

double ProjectSession::displaySampleRate() const
{
    if (const auto rate = engine->getDeviceManager().getSampleRate(); rate > 0) lastSampleRate = rate;
    return lastSampleRate;
}

juce::String ProjectSession::formatPosition(timecode::Format format, double beat) const
{
    beat = std::max(0.0, beat);
    switch (format)
    {
        case timecode::Format::bars:
        {
            meter::Bar bar;
            if (!meter::barAt(timeSignatures(), beat, bar)) return "1.1.000";
            // Beats count in the meter's denominator; ticks are Tracktion's 960 per quarter.
            const auto unit = 4.0 / bar.denominator;
            const auto offset = (beat - bar.start) / unit + 1.0e-9;
            const auto ticks = static_cast<int>(std::floor((offset - std::floor(offset)) * 960.0 * unit));
            return juce::String(bar.number) + "." + juce::String(static_cast<int>(offset) + 1) + "."
                 + juce::String(ticks).paddedLeft('0', 3);
        }
        case timecode::Format::timecode:
        {
            const auto rate = timecodeRate();
            return timecode::text(timecode::fieldsOf(timecode::frameAt(secondsAtBeat(beat), rate, timecodeStartFrame()), rate), rate);
        }
        case timecode::Format::time: return timecode::clock(secondsAtBeat(beat));
        case timecode::Format::samples: return juce::String(timecode::sampleAt(secondsAtBeat(beat), displaySampleRate()));
    }
    return {};
}

std::optional<double> ProjectSession::parsePosition(timecode::Format format, const juce::String& input) const
{
    const auto text = input.trim();
    if (text.isEmpty()) return std::nullopt;
    switch (format)
    {
        case timecode::Format::bars:
        {
            // bar[.beat[.tick]], 1-based bar and beat, beats in the bar's denominator.
            const auto parts = juce::StringArray::fromTokens(text, ".", "");
            if (parts.size() > 3 || !parts.joinIntoString("").containsOnly("0123456789")) return std::nullopt;
            const int number = parts[0].getIntValue(), beatIndex = parts.size() > 1 ? parts[1].getIntValue() : 1,
                      ticks = parts.size() > 2 ? parts[2].getIntValue() : 0;
            if (number < 1 || number > 100000 || beatIndex < 1) return std::nullopt;
            // No bar is longer than 64/1, so bar `number` starts before number * 256 beats.
            const auto bars = meter::barsBetween(timeSignatures(), 0, number * 256.0);
            const auto it = std::find_if(bars.begin(), bars.end(), [number](const meter::Bar& bar) { return bar.number == number; });
            if (it == bars.end()) return std::nullopt;
            const auto found = *it;
            const auto unit = 4.0 / found.denominator;
            const auto offset = (beatIndex - 1) * unit + ticks / 960.0;
            if (offset >= found.length - 1.0e-9) return std::nullopt;
            return found.start + offset;
        }
        case timecode::Format::timecode:
        {
            const auto rate = timecodeRate();
            const auto fields = timecode::parse(text.toStdString(), rate);
            if (!fields) return std::nullopt;
            auto frame = timecode::frameOf(*fields, rate);
            // A label before the start belongs to the next day, so 00:00:10:00 after 23:59:00:00 stays reachable.
            if (frame < timecodeStartFrame()) frame += timecode::framesPerDay(rate);
            return beatAtSeconds(timecode::secondsAt(frame, rate, timecodeStartFrame()));
        }
        case timecode::Format::time:
        {
            const auto seconds = timecode::parseClock(text.toStdString());
            return seconds ? std::optional<double>(beatAtSeconds(*seconds)) : std::nullopt;
        }
        case timecode::Format::samples:
            if (!text.containsOnly("0123456789")) return std::nullopt;
            return beatAtSeconds(static_cast<double>(text.getLargeIntValue()) / displaySampleRate());
    }
    return std::nullopt;
}

void ProjectSession::setGridSetting(grid::Setting setting)
{
    if (grid::isValue(setting.value)) gridState = setting;
}

int ProjectSession::gridValue(double beat, double pixelsPerBeat) const
{
    return grid::resolve(gridState, pixelsPerBeat, meter::barLength(timeSignatureAt(beat)));
}

double ProjectSession::gridStep(double beat, double pixelsPerBeat) const
{
    if (gridState.mode == grid::Mode::free) return 0;
    meter::Bar containing;
    const auto length = meter::barAt(timeSignatures(), beat, containing) ? containing.length : 4.0;
    return grid::step(gridValue(beat, pixelsPerBeat), gridState.feel, length);
}

double ProjectSession::snapToGrid(double beat, double pixelsPerBeat, grid::Rounding rounding) const
{
    if (gridState.mode == grid::Mode::free) return beat;
    return grid::snap(timeSignatures(), gridValue(beat, pixelsPerBeat), gridState.feel, beat, rounding);
}

std::vector<double> ProjectSession::gridLines(double fromBeat, double toBeat, double pixelsPerBeat) const
{
    if (gridState.mode == grid::Mode::free)
        return grid::lines(timeSignatures(), 16, grid::Feel::straight, fromBeat, toBeat);
    return grid::lines(timeSignatures(), gridValue(fromBeat, pixelsPerBeat), gridState.feel, fromBeat, toBeat);
}

juce::Result ProjectSession::setTimeSignature(double beat, int numerator, int denominator)
{
    if (!edit) return juce::Result::fail("No composition is open.");
    if (!meter::isValid(numerator, denominator))
        return juce::Result::fail("A time signature needs 1-64 beats over 1, 2, 4, 8, 16 or 32.");
    if (!std::isfinite(beat) || beat < 0 || beat > 1000000.0)
        return juce::Result::fail("The time signature position is outside the project.");
    // Tracktion snaps time signatures to whole beats, so the beat axis and the bar grid stay aligned.
    const auto snapped = std::round(beat);
    auto& sequence = edit->tempoSequence;
    te::TimeSigSetting::Ptr setting;
    for (auto* existing : sequence.getTimeSigs())
        if (existing != nullptr && std::abs(existing->getStartBeat().inBeats() - snapped) < 1.0e-6)
        {
            setting = existing;
            break;
        }
    // One transaction: inserting the change and choosing its meter undo as a single action.
    edit->getUndoManager().beginNewTransaction("Change time signature");
    const AudioTimeLock audioLock(*edit); // D05: audio parts stay in real time
    if (setting == nullptr) setting = sequence.insertTimeSig(te::BeatPosition::fromBeats(snapped));
    if (setting == nullptr) return juce::Result::fail("The time signature could not be created.");
    setting->numerator = numerator;
    setting->denominator = denominator;
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::removeTimeSignature(double beat)
{
    if (!edit) return juce::Result::fail("No composition is open.");
    if (!std::isfinite(beat)) return juce::Result::fail("The time signature position is outside the project.");
    const auto snapped = std::round(beat);
    auto& sequence = edit->tempoSequence;
    for (int index = 1; index < sequence.getNumTimeSigs(); ++index)
        if (auto* setting = sequence.getTimeSig(index))
            if (std::abs(setting->getStartBeat().inBeats() - snapped) < 1.0e-6)
            {
                edit->getUndoManager().beginNewTransaction("Remove time signature");
                const AudioTimeLock audioLock(*edit); // D05: audio parts stay in real time
                sequence.removeTimeSig(index);
                modified = true;
                return juce::Result::ok();
            }
    return juce::Result::fail("There is no time signature change in that bar.");
}
}
