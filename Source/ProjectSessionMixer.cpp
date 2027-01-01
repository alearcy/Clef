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
#include "BuiltinFx.h"
#include "BuiltinEqPlugin.h"
#include "BuiltinCompressorPlugin.h"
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
void ensureSidechainInputs(te::RackType&, bool needed); // D59.4, ProjectSessionRacks.cpp
te::RackType::Ptr createRackType(te::Edit&, const juce::String& name, int macros);
juce::ValueTree remappedRackTree(te::Edit&, const juce::ValueTree& presetRack); // D59.5
namespace
{
// The trim stage is identified by its plugin type, never by chain position.
inputTrim::InputTrimPlugin* findInputTrim(te::AudioTrack& track)
{
    for (auto* plugin : track.pluginList)
        if (auto* trim = dynamic_cast<inputTrim::InputTrimPlugin*>(plugin))
            return trim;
    return nullptr;
}

int inputTrimIndex(te::AudioTrack& track);

stereoWidth::StereoWidthPlugin* findWidthStage(te::AudioTrack& track)
{
    for (auto* plugin : track.pluginList)
        if (auto* stage = dynamic_cast<stereoWidth::StereoWidthPlugin*>(plugin))
            return stage;
    return nullptr;
}

// Width follows the trim, so the chain stays: input, trim, width, inserts, pan/fader, meter.
int widthStageIndex(te::AudioTrack& track)
{
    int index = 0;
    for (auto* plugin : track.pluginList)
    {
        if (dynamic_cast<inputTrim::InputTrimPlugin*>(plugin) != nullptr) return index + 1;
        ++index;
    }
    return inputTrimIndex(track);
}

// Trim precedes the instrument and the inserts. An FX return's input is the aux-bus sum, which
// the Aux Return plugin adds, so the trim stage must sit after it to colour that signal too.
int inputTrimIndex(te::AudioTrack& track)
{
    int index = 0;
    for (auto* plugin : track.pluginList)
    {
        if (dynamic_cast<te::AuxReturnPlugin*>(plugin) != nullptr) return index + 1;
        ++index;
    }
    return 0;
}

// The master monitoring stage is identified by its plugin type, never by chain position.
masterMono::MasterMonoPlugin* findMasterMono(te::AudioTrack& track)
{
    for (auto* plugin : track.pluginList)
        if (auto* stage = dynamic_cast<masterMono::MasterMonoPlugin*>(plugin))
            return stage;
    return nullptr;
}

// The mono fold follows the fader and precedes the meter, so the meter reads what is heard.
// -1 appends after every other plugin when no meter exists yet.
int masterMonoIndex(te::AudioTrack& track)
{
    int index = 0;
    for (auto* plugin : track.pluginList)
    {
        if (dynamic_cast<te::LevelMeterPlugin*>(plugin) != nullptr) return index;
        ++index;
    }
    return -1;
}

// Aux Return has no factory or accessor; its bus number is the persisted cached value.
juce::ValueTree createPluginState(const char* xmlTypeName, int bus)
{
    auto state = te::createValueTree(te::IDs::PLUGIN, te::IDs::type, xmlTypeName);
    state.setProperty(te::IDs::busNum, bus, nullptr);
    return state;
}
// Index of a plugin in the serial chain; -1 when it is not part of this track.
int pluginChildIndex(te::PluginList& list, te::Plugin& plugin)
{
    for (int i = 0; i < list.state.getNumChildren(); ++i)
        if (list.state.getChild(i) == plugin.state)
            return i;
    return -1;
}

// PluginList::insertPlugin() numbers the chain by plugin, while ValueTree::moveChild() numbers
// the list state children (which also hold MODIFIERS, OUTPUTDEVICES and CLIPSLOTS). Mixing the
// two silently appends a plugin after the meter instead of before the fader.
int pluginListIndex(te::PluginList& list, te::Plugin& plugin)
{
    int index = 0;
    for (auto* candidate : list)
    {
        if (candidate == &plugin) return index;
        ++index;
    }
    return -1;
}

int faderIndex(te::AudioTrack& track)
{
    auto* fader = track.getVolumePlugin();
    return fader != nullptr ? pluginChildIndex(track.pluginList, *fader) : -1;
}

int faderPluginIndex(te::AudioTrack& track)
{
    auto* fader = track.getVolumePlugin();
    return fader != nullptr ? pluginListIndex(track.pluginList, *fader) : -1;
}
}
void ProjectSession::resetMeterClient()
{
    meterClients.clear();
}
ProjectSession::MeterReading ProjectSession::trackMeter(const juce::ValueTree& identity, int reader)
{
    MeterReading reading;
    auto found = std::find_if(meterClients.begin(), meterClients.end(),
        [&](const auto& c) { return c->track == identity && c->reader == reader; });
    // Polled per strip at 25 Hz: a client whose plugin is still this live channel's first level
    // meter is kept without resolving the track, which walks every channel.
    const auto stillFirstMeter = [&]
    {
        const auto& meterState = (*found)->plugin->state;
        if (edit == nullptr || !identity.isValid() || sidechain::tagged(identity) || !identity.isAChildOf(edit->state)
            || meterState.getParent() != identity) return false;
        for (const auto& child : identity)
            if (child == meterState) return true;
            else if (child.hasType(te::IDs::PLUGIN) && child[te::IDs::type].toString() == te::LevelMeterPlugin::xmlTypeName) return false;
        return false;
    };
    if (found == meterClients.end() || !stillFirstMeter())
    {
        auto* track = resolveTrack(identity);
        auto* meter = edit == nullptr || track == nullptr ? nullptr : track->pluginList.findFirstPluginOfType<te::LevelMeterPlugin>();
        if (found != meterClients.end() && (meter == nullptr || (*found)->measurer != &meter->measurer))
            meterClients.erase(found);
        if (meter == nullptr) return reading;
        found = std::find_if(meterClients.begin(), meterClients.end(),
            [&](const auto& c) { return c->track == identity && c->reader == reader; });
        if (found == meterClients.end())
        {
            auto created = std::make_unique<MeterClient>();
            created->plugin = meter;
            created->measurer = &meter->measurer;
            created->track = identity;
            created->reader = reader;
            meter->measurer.addClient(created->client);
            meterClients.push_back(std::move(created));
            found = std::prev(meterClients.end());
        }
    }
    auto& client = (*found)->client;
    reading.leftDb = client.getAndClearAudioLevel(0).dB;
    reading.rightDb = client.getAndClearAudioLevel(1).dB;
    // Tracktion's getAndClearOverload reports a pending clear request, not an overload: a peak at
    // or above full scale is the clip.
    reading.clipped = std::max(reading.leftDb, reading.rightDb) >= 0.0;
    return reading;
}
// Creates an audio channel with its role and name already in the state, so one undo
// removes the whole channel instead of leaving a half-configured track behind.
te::AudioTrack* ProjectSession::insertChannel(const juce::String& name, TrackRole channelRole, juce::Colour colour, TrackKind musicalKind)
{
    juce::ValueTree state(te::IDs::TRACK);
    state.setProperty(te::IDs::name, name, nullptr);
    if (channelRole != TrackRole::hybrid)
        state.setProperty(trackRole::property, trackRole::toString(channelRole), nullptr);
    else
        state.setProperty(trackKind::property, trackKind::toString(musicalKind), nullptr);
    // Non-master channels are inserted before the master, so the master stays the last model
    // channel and the model order keeps matching the musical order the composer sees.
    auto point = te::TrackInsertPoint::getEndOfTracks(*edit);
    if (channelRole != TrackRole::master)
        for (auto* existing : channelTracks(*edit))
            if (trackRole::read(existing->state) == TrackRole::master)
            {
                point = te::TrackInsertPoint(*existing, true);
                break;
            }
    auto inserted = edit->insertTrack(point, state, nullptr);
    auto* track = dynamic_cast<te::AudioTrack*>(inserted.get());
    if (track == nullptr) return nullptr;
    track->pluginList.addDefaultTrackPlugins(false);
    // Tracktion's own setter writes the colour in its stored form, inside the caller's transaction.
    if (colour.getAlpha() > 0) track->setColour(colour);
    // A new MIDI track listens to every connected MIDI input ("Any") until the composer picks one.
    if (channelRole == TrackRole::hybrid && musicalKind == TrackKind::midi)
        if (const auto inputs = midiInputs(); !inputs.empty() && inputs.front().name == "Any")
            track->state.setProperty("composerMidiInput", inputs.front().identifier, nullptr);
    // Every new channel feeds the master, exactly like the channels migrated into it; only the
    // master itself feeds the hardware output.
    if (channelRole != TrackRole::master) routeToMainOutput(*track);
    // Inserting a channel shifts the ordinal numbers Tracktion uses for track outputs.
    reconcileRouting();
    return track;
}
juce::String ProjectSession::nextChannelName(TrackRole kind) const
{
    // MIDI and audio tracks number among musical channels; FX and buses among their own role, never by
    // aux bus, because D58 sidechain buses take bus numbers too.
    int number = 1;
    for (auto* other : channelTracks(*edit))
    {
        const auto existing = trackRole::read(other->state);
        if (kind == TrackRole::hybrid ? existing != TrackRole::master && existing != TrackRole::output : existing == kind) ++number;
    }
    const juce::String prefix = kind == TrackRole::fx ? "FX " : kind == TrackRole::bus ? "Bus " : "Track ";
    return prefix + juce::String(number);
}
// FX and bus channels both own an Aux Return, so both can receive sends (D93).
te::AudioTrack* ProjectSession::insertRoutingChannel(const juce::String& name, TrackRole kind, juce::Colour colour)
{
    const int bus = nextFreeAuxBus(*edit);
    auto plugin = edit->getPluginCache().createNewPlugin(createPluginState(te::AuxReturnPlugin::xmlTypeName, bus));
    if (plugin == nullptr) return nullptr;
    auto* track = insertChannel(name, kind, colour);
    if (track == nullptr) return nullptr;
    track->pluginList.insertPlugin(plugin, 0, nullptr);
    edit->setAuxBusName(bus, track->getName());
    return track;
}
juce::Result ProjectSession::addTrack()
{
    NewTracks request;
    return addTracks(request);
}
juce::Result ProjectSession::addAudioTrack()
{
    NewTracks request;
    request.kind = TrackKind::audio;
    return addTracks(request);
}
juce::Result ProjectSession::addFxTrack()
{
    NewTracks request;
    request.role = TrackRole::fx;
    return addTracks(request);
}
juce::Result ProjectSession::addBusTrack()
{
    NewTracks request;
    request.role = TrackRole::bus;
    return addTracks(request);
}
juce::Result ProjectSession::addTracks(const NewTracks& request, std::vector<juce::ValueTree>* created)
{
    if (request.role == TrackRole::master) return juce::Result::fail("A document has exactly one master.");
    if (request.count < 1 || request.count > 64) return juce::Result::fail("Create between 1 and 64 tracks.");
    auto* output = request.output.isValid() ? resolveTrack(request.output) : nullptr;
    if (request.output.isValid() && (output == nullptr || trackRole::read(output->state) != TrackRole::bus))
        return juce::Result::fail("The chosen output bus no longer exists.");
    const bool folder = request.folder && request.role == TrackRole::hybrid;
    if (request.role != TrackRole::hybrid) stopTake();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction(request.count == 1 ? "New track" : "New tracks");
    const auto base = request.baseName.trim();
    std::vector<juce::ValueTree> made;
    for (int i = 0; i < request.count; ++i)
    {
        const auto name = base.isEmpty() ? nextChannelName(request.role)
                        : request.count == 1 ? base : base + " " + juce::String(i + 1);
        auto* track = request.role == TrackRole::hybrid ? insertChannel(name, request.role, request.colour, request.kind)
                                                        : insertRoutingChannel(name, request.role, request.colour);
        if (track == nullptr) { history.undoCurrentTransactionOnly(); return juce::Result::fail("Unable to create the track."); }
        made.push_back(track->state);
    }
    if (request.newBus)
        output = insertRoutingChannel(base.isEmpty() ? nextChannelName(TrackRole::bus) : base + " Bus", TrackRole::bus);
    if (output != nullptr)
        for (const auto& identity : made)
            if (auto* track = resolveTrack(identity); track != nullptr && !routingWouldCycle(*track, *output))
                routeOutputTo(*track, *output);
    if (folder)
    {
        auto list = folderList(true);
        const auto folderID = nextFolderId();
        juce::ValueTree definition(trackFolder::folder);
        definition.setProperty(trackFolder::id, folderID, nullptr);
        definition.setProperty(trackFolder::name, base.isEmpty() ? juce::String("Folder") : base, nullptr);
        if (request.colour.getAlpha() > 0)
            definition.setProperty(trackFolder::colour, static_cast<juce::int64>(request.colour.getARGB()), nullptr);
        list.addChild(definition, -1, &history);
        for (auto identity : made) identity.setProperty(trackFolder::trackProperty, folderID, &history);
        selectedFolderID = folderID;
    }
    setActiveTrack(made.front());
    modified = true;
    if (created != nullptr) *created = made;
    return juce::Result::ok();
}
void ProjectSession::routeOutputTo(te::AudioTrack& source, te::AudioTrack& destination)
{
    source.getOutput().setOutputToTrack(&destination);
    // Re-resolve even when the saved destination string is unchanged: a route that was
    // unresolved after a reopen becomes valid again when the user reselects the bus.
    source.getOutput().updateOutput();
    rememberOutputTrack(source, &destination);
}
juce::Result ProjectSession::sendToNewChannel(const std::vector<juce::ValueTree>& sources, TrackRole kind)
{
    if (kind != TrackRole::fx && kind != TrackRole::bus) return juce::Result::fail("Sends feed FX or bus tracks.");
    std::vector<te::AudioTrack*> senders;
    for (const auto& identity : sources)
        if (auto* track = resolveTrack(identity); track != nullptr && trackRole::acceptsSends(trackRole::read(track->state)) && !linkedTrack::linkOf(*track))
            senders.push_back(track);
    if (senders.empty()) return juce::Result::fail("Select a track that can send.");
    stopTake();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction(kind == TrackRole::fx ? "Send to new FX track" : "Send to new bus");
    auto* destination = insertRoutingChannel(nextChannelName(kind), kind);
    auto* ret = destination != nullptr ? findAuxReturn(*destination) : nullptr;
    if (ret == nullptr) { history.undoCurrentTransactionOnly(); return juce::Result::fail("Unable to create the track."); }
    const int bus = auxBusOf(*ret);
    for (auto* track : senders)
        if (!insertSend(*track, bus, false)) { history.undoCurrentTransactionOnly(); return juce::Result::fail("Unable to create the aux send."); }
    // The composer is still working on the sources, so the first one stays selected.
    setActiveTrack(senders.front()->state);
    modified = true;
    return juce::Result::ok();
}
juce::Result ProjectSession::routeToNewBus(const std::vector<juce::ValueTree>& sources)
{
    std::vector<te::AudioTrack*> routed;
    for (const auto& identity : sources)
        if (auto* track = resolveTrack(identity); track != nullptr && trackRole::read(track->state) != TrackRole::master && !linkedTrack::linkOf(*track))
            routed.push_back(track);
    if (routed.empty()) return juce::Result::fail("Select the tracks to route to a new bus.");
    // The common name prefix, trimmed back to a word boundary: "Violins 1", "Violins 2" -> "Violins Bus".
    auto prefix = routed.front()->getName();
    for (auto* track : routed)
        while (prefix.isNotEmpty() && !track->getName().startsWith(prefix)) prefix = prefix.dropLastCharacters(1);
    if (routed.size() > 1 && prefix != routed.front()->getName())
        prefix = prefix.trimEnd().trimCharactersAtEnd("0123456789-_ ").trimEnd();
    stopTake();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Route to new bus");
    auto* bus = insertRoutingChannel(prefix.isEmpty() ? nextChannelName(TrackRole::bus) : prefix + " Bus", TrackRole::bus);
    if (bus == nullptr) { history.undoCurrentTransactionOnly(); return juce::Result::fail("Unable to create the bus."); }
    for (auto* track : routed) routeOutputTo(*track, *bus);
    setActiveTrack(bus->state);
    modified = true;
    return juce::Result::ok();
}
void ProjectSession::assignTrackKinds()
{
    for (auto* track : channelTracks(*edit))
    {
        if (trackRole::read(track->state) != TrackRole::hybrid || track->state.hasProperty(trackKind::property)) continue;
        bool midiParts = false;
        for (auto* item : track->getClips()) midiParts = midiParts || dynamic_cast<te::MidiClip*>(item) != nullptr;
        const bool audio = track->state["composerAudioInput"].toString().isNotEmpty() && instrumentSlot(track) == nullptr && !midiParts;
        // A MIDI track keeps an older audio input and its monitoring flag in the state, inactive (D100).
        track->state.setProperty(trackKind::property, trackKind::toString(audio ? TrackKind::audio : TrackKind::midi), nullptr);
    }
}
void ProjectSession::ensureBusReturns()
{
    // D93: buses saved before they could receive sends gain their aux return at open time.
    for (auto* track : channelTracks(*edit))
        if (trackRole::read(track->state) == TrackRole::bus && findAuxReturn(*track) == nullptr)
            if (auto plugin = edit->getPluginCache().createNewPlugin(
                    createPluginState(te::AuxReturnPlugin::xmlTypeName, nextFreeAuxBus(*edit))))
            {
                track->pluginList.insertPlugin(plugin, 0, nullptr);
                edit->setAuxBusName(auxBusOf(*findAuxReturn(*track)), track->getName());
            }
}
juce::ValueTree ProjectSession::masterTrackIdentity() const
{
    if (edit == nullptr) return {};
    for (auto* track : channelTracks(*edit))
        if (trackRole::read(track->state) == TrackRole::master) return track->state;
    return {};
}
bool ProjectSession::hasMasterTrack() const { return masterTrackIdentity().isValid(); }
bool ProjectSession::neutraliseEngineMaster()
{
    // D80 (composer, 2026-11-20): Tracktion's own master volume stage starts at -3 dB and is no composer control, so
    // everything played sat 3 dB under the faders and the stems did not sum to the mix. It is held at 0 dB and
    // centred; the Master channel (D29) is the composer's master. An import-time conversion, like the master.
    if (edit == nullptr) return false;
    auto master = edit->getMasterVolumePlugin();
    if (master == nullptr) return false;
    const bool changed = std::abs(master->getVolumeDb()) > 1.0e-4f || std::abs(master->getPan()) > 1.0e-4f;
    if (changed)
    {
        master->setVolumeDb(0.0f);
        master->setPan(0.0f);
    }
    return changed;
}
bool ProjectSession::ensureMasterTrack()
{
    if (edit == nullptr || hasMasterTrack()) return false;
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Create master track");
    auto* master = insertChannel(masterTrackName, TrackRole::master);
    if (master == nullptr) return false;
    // The monitoring stage always exists, so the MONO control has a stable model target.
    const auto stageState = te::createValueTree(te::IDs::PLUGIN, te::IDs::type, masterMono::xmlTypeName);
    if (auto stage = edit->getPluginCache().createNewPlugin(stageState))
    {
        stage->initialiseFully();
        master->pluginList.insertPlugin(stage, masterMonoIndex(*master), nullptr);
    }
    // Every channel that fed the hardware directly now feeds the master. Channels with an explicit
    // interface output, an explicit bus route or a legacy MIDI route keep that route untouched.
    for (auto* track : channelTracks(*edit))
    {
        if (track == master || track->getOutput().getDestinationTrack() != nullptr) continue;
        const auto savedName = track->getOutput().state.getChildWithName(te::IDs::DEVICE)
            .getProperty(te::IDs::name).toString();
        // A default output belongs to the master now. A saved "track N" route that no longer
        // resolves was aimed at the master this document is missing, so it returns to it too.
        if (track->getOutput().usesDefaultAudioOut() || savedName.startsWith("track "))
            routeToMainOutput(*track);
    }
    masterCreated = true;
    modified = true;
    return true;
}
void ProjectSession::routeToMainOutput(te::AudioTrack& track)
{
    auto* master = resolveTrack(masterTrackIdentity());
    if (master != nullptr && master != &track)
    {
        track.getOutput().setOutputToTrack(master);
        track.getOutput().updateOutput();
        rememberOutputTrack(track, master);
        return;
    }
    track.getOutput().setOutputToDefaultDevice(false);
    track.getOutput().updateOutput();
    rememberOutputTrack(track, nullptr);
}
void ProjectSession::rememberOutputTrack(te::AudioTrack& track, te::AudioTrack* destination)
{
    // Recorded with the undo manager so the route's intent undoes with the route itself.
    auto& history = edit->getUndoManager();
    if (destination != nullptr)
        track.state.setProperty(outputTrack::property, destination->state[te::IDs::id].toString(), &history);
    else
        track.state.removeProperty(outputTrack::property, &history);
}
void ProjectSession::reconcileRouting()
{
    if (edit == nullptr) return;
    gatherOutputs(); // D150: before the ordinals are read
    const auto tracks = channelTracks(*edit);
    for (auto* track : tracks)
    {
        const auto id = track->state[outputTrack::property].toString();
        if (id.isEmpty()) continue;
        te::AudioTrack* destination = nullptr;
        for (auto* candidate : tracks)
            if (candidate->state[te::IDs::id].toString() == id) destination = candidate;
        // Only a saved channel route is re-resolved. An explicit interface output keeps whatever
        // the composer or an older document chose for it.
        const auto savedName = track->getOutput().state.getChildWithName(te::IDs::DEVICE)
            .getProperty(te::IDs::name).toString();
        if (!savedName.startsWith("track ")) continue;
        // A vanished destination stays unresolved instead of being re-pointed somewhere else.
        if (destination == nullptr || destination == track) continue;
        if (track->getOutput().getDestinationTrack() == destination) continue;
        if (auto device = track->getOutput().state.getOrCreateChildWithName(te::IDs::DEVICE, nullptr); device.isValid())
            device.setProperty(te::IDs::name, "track " + juce::String(destination->getAudioTrackNumber()), nullptr);
        track->getOutput().updateOutput();
    }
}
bool ProjectSession::masterMono() const
{
    auto* track = resolveTrack(masterTrackIdentity());
    auto* stage = track != nullptr ? findMasterMono(*track) : nullptr;
    return stage != nullptr && stage->isMono();
}
juce::Result ProjectSession::setMasterMono(bool shouldBeMono)
{
    auto* track = resolveTrack(masterTrackIdentity());
    if (track == nullptr) return juce::Result::fail("This document has no master track.");
    auto* stage = findMasterMono(*track);
    if (stage != nullptr && stage->isMono() == shouldBeMono) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    if (!channelGesture) history.beginNewTransaction("Master mono");
    if (stage == nullptr)
    {
        const auto stageState = te::createValueTree(te::IDs::PLUGIN, te::IDs::type, masterMono::xmlTypeName);
        auto plugin = edit->getPluginCache().createNewPlugin(stageState);
        if (plugin == nullptr) return juce::Result::fail("Master mono stage could not be created.");
        plugin->initialiseFully();
        track->pluginList.insertPlugin(plugin, masterMonoIndex(*track), nullptr);
        stage = findMasterMono(*track);
        if (stage == nullptr) return juce::Result::fail("Master mono stage could not be created.");
    }
    stage->setMono(shouldBeMono);
    if (!channelGesture) history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}
ProjectSession::TrackRole ProjectSession::role(const juce::ValueTree& identity) const
{
    if (auto* track = channelOf(identity)) return trackRole::read(track->state);
    return TrackRole::hybrid;
}
bool ProjectSession::canHoldParts(const juce::ValueTree& identity) const
{
    auto* track = resolveTrack(identity);
    return track != nullptr && trackRole::acceptsClips(trackRole::read(track->state));
}
bool ProjectSession::canAcceptMidiParts(const juce::ValueTree& identity) const
{
    auto* track = resolveTrack(identity);
    return track != nullptr && trackKind::isMidi(track->state);
}
std::vector<juce::ValueTree> ProjectSession::fxTracks() const
{
    std::vector<juce::ValueTree> result;
    for (auto* track : channelTracks(*edit))
        if (trackRole::read(track->state) == TrackRole::fx) result.push_back(track->state);
    return result;
}
std::vector<juce::ValueTree> ProjectSession::busTracks() const
{
    std::vector<juce::ValueTree> result;
    for (auto* track : channelTracks(*edit))
        if (trackRole::read(track->state) == TrackRole::bus) result.push_back(track->state);
    return result;
}
std::vector<ProjectSession::FxBus> ProjectSession::fxBuses() const
{
    std::vector<FxBus> result;
    for (auto* track : channelTracks(*edit))
        if (const auto kind = trackRole::read(track->state); kind == TrackRole::fx || kind == TrackRole::bus)
            if (auto* ret = findAuxReturn(*track))
                result.push_back({ auxBusOf(*ret), track->state, track->getName() });
    return result;
}
std::vector<ProjectSession::FxBus> ProjectSession::sendDestinations(const juce::ValueTree& identity) const
{
    std::vector<FxBus> result;
    auto* source = resolveTrack(identity);
    if (source == nullptr || !trackRole::acceptsSends(trackRole::read(source->state))) return result;
    for (const auto& entry : fxBuses())
        if (auto* destination = resolveTrack(entry.track); destination != nullptr && !routingWouldCycle(*source, *destination))
            result.push_back(entry);
    return result;
}
double ProjectSession::trackGainDb(const juce::ValueTree& identity) const
{
    auto* track = resolveTrack(identity);
    auto* fader = track != nullptr ? track->getVolumePlugin() : nullptr;
    return fader != nullptr ? static_cast<double>(fader->getVolumeDb()) : 0.0;
}
juce::Result ProjectSession::setTrackGainDb(const juce::ValueTree& identity, double db)
{
    auto* track = resolveTrack(identity);
    auto* fader = track != nullptr ? track->getVolumePlugin() : nullptr;
    if (fader == nullptr) return juce::Result::fail("Track no longer exists.");
    if (!std::isfinite(db) || db < -100.0 || db > 24.0)
        return juce::Result::fail("Track gain must be between -100 and +24 dB.");
    const auto previous = static_cast<double>(fader->getVolumeDb());
    if (std::abs(previous - db) < 0.0005) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    // A drag is one gesture: nested transactions would split it into many undo steps.
    if (!channelGesture) history.beginNewTransaction("Track gain");
    ParameterAction::perform(history, fader->volParam, [&] { fader->setVolumeDb(static_cast<float>(db)); });
    if (!channelGesture) history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}
double ProjectSession::trackPan(const juce::ValueTree& identity) const
{
    auto* track = resolveTrack(identity);
    auto* fader = track != nullptr ? track->getVolumePlugin() : nullptr;
    return fader != nullptr ? static_cast<double>(fader->getPan()) : 0.0;
}
double ProjectSession::channelValue(ChannelParameter parameter, const juce::ValueTree& identity) const
{
    if (parameter == ChannelParameter::gain) return trackGainDb(identity);
    if (parameter == ChannelParameter::pan) return trackPan(identity);
    if (parameter == ChannelParameter::width) return trackWidth(identity);
    return inputTrimDb(identity);
}
juce::Result ProjectSession::offsetChannels(ChannelParameter parameter,
                                            const std::vector<std::pair<juce::ValueTree, double>>& origins, double delta)
{
    const auto [low, high] = parameter == ChannelParameter::gain ? std::pair { faderMinimumDb, faderMaximumDb }
                           : parameter == ChannelParameter::pan ? std::pair { -1.0, 1.0 }
                           : parameter == ChannelParameter::width ? std::pair { minimumWidth, maximumWidth }
                           : std::pair { trimMinimumDb, trimMaximumDb };
    const bool own = !channelGesture;
    if (own) beginChannelGesture("Gang channels");
    auto result = juce::Result::ok();
    for (const auto& [track, origin] : origins)
    {
        const auto value = std::clamp(origin + delta, low, high);
        const auto step = parameter == ChannelParameter::gain ? setTrackGainDb(track, value)
                        : parameter == ChannelParameter::pan ? setTrackPan(track, value)
                        : parameter == ChannelParameter::width ? setTrackWidth(track, value)
                        : setInputTrimDb(track, value);
        if (step.failed()) result = step;
    }
    if (own) endChannelGesture();
    return result;
}
juce::Result ProjectSession::setTrackPan(const juce::ValueTree& identity, double pan)
{
    auto* track = resolveTrack(identity);
    auto* fader = track != nullptr ? track->getVolumePlugin() : nullptr;
    if (fader == nullptr) return juce::Result::fail("Track no longer exists.");
    if (!std::isfinite(pan) || pan < -1.0 || pan > 1.0)
        return juce::Result::fail("Track pan must be between hard left and hard right.");
    const auto previous = static_cast<double>(fader->getPan());
    if (std::abs(previous - pan) < 0.0005) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    if (!channelGesture) history.beginNewTransaction("Track pan");
    ParameterAction::perform(history, fader->panParam, [&] { fader->setPan(static_cast<float>(pan)); });
    if (!channelGesture) history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}
juce::Array<juce::PluginDescription> ProjectSession::effects() const
{
    juce::Array<juce::PluginDescription> result;
    for (const auto& description : engine->getPluginManager().knownPluginList.getTypes())
        if (!description.isInstrument && (description.pluginFormatName == "VST3" || description.pluginFormatName == "AudioUnit"))
            result.add(description);
    result.addArray(builtinFx::descriptions()); // D139-D141: Clef's own effects list like any plugin
    return result;
}
namespace
{
// Serial effect inserts are every hosted external plugin that is not the hybrid VI slot, plus
// the D59 racks, which sit in the same serial block.
std::vector<te::Plugin*> effectPlugins(te::AudioTrack& track)
{
    std::vector<te::Plugin*> result;
    for (auto* plugin : track.pluginList)
    {
        if (auto* external = dynamic_cast<te::ExternalPlugin*>(plugin))
        {
            if (!static_cast<bool>(external->state["composerInstrument"])) result.push_back(external);
        }
        else if (auto* rack = dynamic_cast<te::RackInstance*>(plugin); rack != nullptr && !static_cast<bool>(rack->state["composerInstrument"])
                 && !rack->state[outputChannel::instanceID]) // D150: an output channel's source, not an insert
            result.push_back(plugin);
        else if (builtinFx::isType(plugin->getPluginType())) // D139-D141
            result.push_back(plugin);
    }
    return result;
}
bool missingPlugin(te::Plugin& plugin)
{
    auto* external = dynamic_cast<te::ExternalPlugin*>(&plugin);
    // D81: a frozen track's plugins are unloaded on purpose.
    return external != nullptr && external->isProcessingEnabled() && external->isMissing();
}
}
// Shared with ProjectSessionRacks.cpp, which reports each rack's insert slot.
std::vector<te::Plugin*> serialInserts(te::AudioTrack& track) { return effectPlugins(track); }
juce::StringArray ProjectSession::effectNames(const juce::ValueTree& identity) const
{
    juce::StringArray names;
    if (auto* track = resolveTrack(identity))
        for (auto* plugin : effectPlugins(*track))
            names.add(plugin->getName() + (missingPlugin(*plugin) ? " (missing)" : ""));
    return names;
}
ProjectSession::EqCurve ProjectSession::eqCurve(const juce::ValueTree& identity, int points) const
{
    EqCurve curve;
    auto* track = resolveTrack(identity);
    if (track == nullptr || points < 2) return curve;
    const auto plugins = effectPlugins(*track);
    for (size_t slot = 0; slot < plugins.size(); ++slot)
        if (auto* eq = dynamic_cast<builtinFx::EqualizerPlugin*>(plugins[slot]))
        {
            curve.present = true;
            curve.slot = static_cast<int>(slot);
            curve.active = eq->isEnabled() && eq->anyBandOn();
            curve.db.resize(static_cast<size_t>(points), 0.0f);
            if (curve.active)
            {
                // One design per band, then the exact response at every point.
                const auto rate = eq->currentSampleRate();
                std::vector<composer::eq::Biquad> sections;
                for (const auto& band : eq->allSettings())
                {
                    if (!band.enabled) continue;
                    int count = 0;
                    const auto designed = composer::eq::design(band, band.gainDb, rate, count);
                    sections.insert(sections.end(), designed.begin(), designed.begin() + count);
                }
                for (int p = 0; p < points; ++p)
                {
                    const auto hz = std::min(20.0 * std::pow(1000.0, static_cast<double>(p) / (points - 1)), 0.4999 * rate);
                    double db = 0.0;
                    for (const auto& c : sections) db += composer::eq::magnitudeDb(c, 2.0 * composer::eq::pi * hz / rate);
                    curve.db[static_cast<size_t>(p)] = static_cast<float>(db);
                }
            }
            break;
        }
    return curve;
}
float ProjectSession::gainReductionDb(const juce::ValueTree& identity) const
{
    float deepest = 0.0f;
    if (auto* track = resolveTrack(identity))
        for (auto* plugin : effectPlugins(*track))
            if (auto* compressor = dynamic_cast<builtinFx::CompressorPlugin*>(plugin); compressor != nullptr && compressor->isEnabled())
                deepest = juce::jmin(deepest, compressor->liveReductionDb());
    return deepest;
}
juce::Result ProjectSession::loadEffect(const juce::PluginDescription& description, const juce::ValueTree& identity,
                                         int beforeSlot)
{
    auto* track = resolveTrack(identity);
    if (track == nullptr) return juce::Result::fail("Track no longer exists.");
    if (beforeSlot >= 0 && insertFrozen(identity, beforeSlot)) return juce::Result::fail(frozenMessage); // D81: live inserts only
    if (linkedTrack::linkOf(*track)) return juce::Result::fail(linkedChannelMessage); // D151
    if (trackDisabled(track->state)) return juce::Result::fail(trackDisable::message); // D83
    const bool builtin = builtinFx::isBuiltin(description);
    if (!builtin && (description.isInstrument || (description.pluginFormatName != "VST3" && description.pluginFormatName != "AudioUnit")))
        return juce::Result::fail("Choose a VST3 or Audio Unit audio effect.");
    const auto existing = effectPlugins(*track);
    if (beforeSlot < -1 || beforeSlot > static_cast<int>(existing.size()))
        return juce::Result::fail("The insert slot no longer exists.");
    // Loading keeps the transport running; Tracktion rebuilds the graph around the new insert.
    if (!builtin) engine->getPluginManager().knownPluginList.addType(description);
    auto plugin = builtin ? edit->getPluginCache().createNewPlugin(te::createValueTree(te::IDs::PLUGIN, te::IDs::type, builtinFx::typeOf(description)))
                          : edit->getPluginCache().createNewPlugin(te::ExternalPlugin::xmlTypeName, description);
    if (plugin == nullptr) return juce::Result::fail("Effect creation failed; the previous chain is retained.");
    // Serial inserts sit before the fader, so the trim, the meter and the sends see the processed
    // signal. The insertion index is a plugin position, not a list-state child index.
    int index = faderPluginIndex(*track);
    if (beforeSlot >= 0 && beforeSlot < static_cast<int>(existing.size()))
        index = pluginListIndex(track->pluginList, *existing[static_cast<size_t>(beforeSlot)]);
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Load audio effect");
    plugin->initialiseFully();
    track->pluginList.insertPlugin(plugin, index < 0 ? track->pluginList.size() : index, nullptr);
    modified = true;
    showOnLoad(*plugin);
    return juce::Result::ok();
}
juce::Result ProjectSession::addRack(const juce::ValueTree& identity)
{
    auto* track = resolveTrack(identity);
    if (track == nullptr) return juce::Result::fail("Track no longer exists.");
    if (trackDisabled(track->state)) return juce::Result::fail(trackDisable::message); // D83
    if (linkedTrack::linkOf(*track)) return juce::Result::fail(linkedChannelMessage); // D151
    stopTake();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("New rack");
    auto type = createRackType(*edit, "Rack " + juce::String(edit->getRackList().size() + 1), newRackMacros);
    if (type == nullptr) return juce::Result::fail("The rack could not be created.");
    auto plugin = edit->getPluginCache().createNewPlugin(te::RackInstance::create(*type));
    if (plugin == nullptr) { history.undoCurrentTransactionOnly(); return juce::Result::fail("The rack could not be created."); }
    const int index = faderPluginIndex(*track);
    track->pluginList.insertPlugin(plugin, index < 0 ? track->pluginList.size() : index, nullptr);
    modified = true;
    return juce::Result::ok();
}
// D59.3a: the instrument rack sits where an instrument would, at the head of the chain.
juce::Result ProjectSession::addInstrumentRack(const juce::ValueTree& identity)
{
    auto* track = resolveTrack(identity);
    if (track == nullptr) return juce::Result::fail("Track no longer exists.");
    if (trackDisabled(track->state)) return juce::Result::fail(trackDisable::message); // D83
    if (!trackKind::isMidi(track->state))
        return juce::Result::fail(trackKind::isAudio(track->state) ? trackKind::instrumentRefusal
                                                                  : "Routing channels and the master host audio effects, not instruments.");
    if (instrumentSlot(track) != nullptr)
        return juce::Result::fail("The Plugin slot is taken: wrap its instrument in a rack, or remove it first.");
    if (pendingInstrument) return juce::Result::fail("An instrument is still loading.");
    stop();
    auto& history = edit->getUndoManager();
    beginTransaction("New instrument rack");
    auto type = createRackType(*edit, "Instrument Rack " + juce::String(edit->getRackList().size() + 1), newRackMacros);
    auto plugin = type != nullptr ? edit->getPluginCache().createNewPlugin(te::RackInstance::create(*type)) : nullptr;
    if (plugin == nullptr) { rollBackTransaction(); return juce::Result::fail("The rack could not be created."); }
    plugin->state.setProperty("composerInstrument", true, nullptr);
    track->pluginList.insertPlugin(plugin, 0, nullptr);
    if (midiRoute(*track).isNotEmpty()) routeToMainOutput(*track);
    modified = true;
    return juce::Result::ok();
}
// D59.5: a preset or template as a rack of the track, all in one undo step.
juce::Result ProjectSession::loadRackPreset(const juce::ValueTree& identity, const juce::ValueTree& preset, const juce::String& fill,
                                            bool replaceInstrument, juce::String* created, bool inOpenTransaction)
{
    auto* track = resolveTrack(identity);
    if (track == nullptr) return juce::Result::fail("Track no longer exists.");
    if (trackDisabled(track->state)) return juce::Result::fail(trackDisable::message); // D83
    const auto source = preset.getChildWithName(te::IDs::RACK);
    if (!preset.hasType(rackPresetType) || !source.isValid()) return juce::Result::fail("This file is not a rack preset.");
    const bool instrumentPreset = presetIsInstrument(preset);
    if (!instrumentPreset && linkedTrack::linkOf(*track)) return juce::Result::fail(linkedChannelMessage); // D151
    te::RackInstance* target = nullptr;
    if (fill.isNotEmpty())
    {
        for (auto* plugin : track->pluginList)
            if (auto* instance = dynamic_cast<te::RackInstance*>(plugin); instance != nullptr && instance->type->itemID.toString() == fill)
                target = instance;
        if (target == nullptr) return juce::Result::fail("The rack no longer exists.");
        if (!rackIsEmpty(fill)) return juce::Result::fail("Only an empty rack takes a preset; this one has nodes.");
        if (static_cast<bool>(target->state["composerInstrument"]) != instrumentPreset)
            return juce::Result::fail(instrumentPreset ? "An instrument preset fills an instrument rack, in the Plugin slot."
                                                       : "An effect preset fills an insert rack, not the Plugin slot.");
    }
    else if (instrumentPreset)
    {
        if (!trackKind::isMidi(track->state))
            return juce::Result::fail(trackKind::isAudio(track->state) ? trackKind::instrumentRefusal
                                                                      : "Routing channels and the master host audio effects, not instruments.");
        if (instrumentSlot(track) != nullptr && !replaceInstrument)
            return juce::Result::fail("The Plugin slot is taken by " + instrumentName(identity) + ".");
    }
    if (pendingInstrument && instrumentPreset) return juce::Result::fail("An instrument is still loading.");
    const auto removed = target != nullptr ? target->state
        : instrumentPreset && replaceInstrument && instrumentRackOf(*track) != nullptr ? instrumentRackOf(*track)->state : juce::ValueTree();
    if (articulation::count(track->state, edit->state, removed) + articulation::count(source, source) > 1)
        return juce::Result::fail(articulation::occupiedMessage);
    if (instrumentPreset) stop(); else stopTake();
    auto& history = edit->getUndoManager();
    if (!inOpenTransaction) history.beginNewTransaction("Load rack preset");
    auto type = edit->getRackList().addRackTypeFrom(remappedRackTree(*edit, source));
    auto plugin = type != nullptr ? edit->getPluginCache().createNewPlugin(te::RackInstance::create(*type)) : nullptr;
    if (plugin == nullptr) { history.undoCurrentTransactionOnly(); return juce::Result::fail("The preset could not be loaded."); }
    if (instrumentPreset) plugin->state.setProperty("composerInstrument", true, nullptr);
    std::vector<juce::String> places; // D151: the linked tracks move to the new rack as the output channels do
    if (instrumentPreset) for (auto* old : linkedTrack::instrumentsOf(*track)) places.push_back(old->itemID.toString());
    int index = -1;
    if (target != nullptr)
    {
        index = pluginListIndex(track->pluginList, *target);
        if (instrumentPreset && !moveOutputsToRack(*track, *target->type, *type)) { history.undoCurrentTransactionOnly(); return juce::Result::fail("The output channels could not move to the new rack."); }
        removeRack(*edit, *target);
    }
    else if (instrumentPreset)
    {
        if (auto* rack = instrumentRackOf(*track))
        {
            if (!moveOutputsToRack(*track, *rack->type, *type)) { history.undoCurrentTransactionOnly(); return juce::Result::fail("The output channels could not move to the new rack."); }
            removeRack(*edit, *rack);
        }
        else if (auto* old = instrumentSlot(track)) { old->windowState->closeWindowExplicitly(); old->deleteFromParent(); }
        index = 0;
    }
    else index = faderPluginIndex(*track);
    track->pluginList.insertPlugin(plugin, index < 0 ? track->pluginList.size() : index, nullptr);
    if (instrumentPreset) adoptLinks(*track, nullptr, places);
    if (instrumentPreset && target == nullptr && midiRoute(*track).isNotEmpty()) routeToMainOutput(*track);
    pruneSidechains();
    history.beginNewTransaction();
    if (created) *created = type->itemID.toString();
    modified = true;
    return juce::Result::ok();
}
juce::Result ProjectSession::wrapInstrumentInRack(const juce::ValueTree& identity)
{
    auto* track = resolveTrack(identity);
    if (track == nullptr) return juce::Result::fail("Track no longer exists.");
    te::Plugin::Ptr plugin = instrumentRackOf(*track) == nullptr ? instrumentSlot(track) : nullptr; // D151: or the link to another track's
    if (plugin == nullptr) return juce::Result::fail("Load an instrument in the Plugin slot first.");
    if (pendingInstrument) return juce::Result::fail("An instrument is still loading.");
    stop();
    auto& history = edit->getUndoManager();
    beginTransaction("Wrap instrument in rack");
    const int index = pluginListIndex(track->pluginList, *plugin);
    auto type = createRackType(*edit, (linkedTrack::isNode(*plugin) ? track->getName() : plugin->getName()) + " Rack", newRackMacros);
    if (type == nullptr) { rollBackTransaction(); return juce::Result::fail("The rack could not be created."); }
    // The same instance moves into the rack: its state, sound and window stay as they were.
    if (!addToInstrumentRack(*type, *plugin)) { rollBackTransaction(); return juce::Result::fail("This instrument cannot live in a rack."); }
    auto rack = edit->getPluginCache().createNewPlugin(te::RackInstance::create(*type));
    if (rack == nullptr) { rollBackTransaction(); return juce::Result::fail("The rack could not be created."); }
    rack->state.setProperty("composerInstrument", true, nullptr);
    track->pluginList.insertPlugin(rack, std::max(0, index), nullptr);
    endTransaction();
    modified = true;
    return juce::Result::ok();
}
juce::String ProjectSession::instrumentRack(const juce::ValueTree& identity) const
{
    auto* track = resolveTrack(identity);
    auto* rack = track != nullptr ? instrumentRackOf(*track) : nullptr;
    return rack != nullptr ? rack->type->itemID.toString() : juce::String();
}
juce::String ProjectSession::rackAtSlot(int slot, const juce::ValueTree& identity) const
{
    auto* track = resolveTrack(identity);
    if (track == nullptr) return {};
    const auto plugins = effectPlugins(*track);
    if (!juce::isPositiveAndBelow(slot, static_cast<int>(plugins.size()))) return {};
    auto* rack = dynamic_cast<te::RackInstance*>(plugins[static_cast<size_t>(slot)]);
    return rack != nullptr ? rack->type->itemID.toString() : juce::String();
}
juce::Result ProjectSession::showEffectEditor(int slot, const juce::ValueTree& identity)
{
    auto* track = resolveTrack(identity);
    if (track == nullptr) return juce::Result::fail("Track no longer exists.");
    auto plugins = effectPlugins(*track);
    if (slot < 0 || slot >= static_cast<int>(plugins.size())) return juce::Result::fail("Effect slot no longer exists.");
    auto* plugin = plugins[static_cast<size_t>(slot)];
    if (dynamic_cast<te::RackInstance*>(plugin) != nullptr) return juce::Result::fail("A rack is edited in the FX Racks tab.");
    if (trackDisabled(track->state)) return juce::Result::fail(trackDisable::message); // D83
    auto* external = dynamic_cast<te::ExternalPlugin*>(plugin);
    if (external != nullptr && external->isDisabled())
        return juce::Result::fail(quarantineMessage(external->getName(), quarantine->reason(external->getIdentifierString())));
    if (!builtinFx::isType(plugin->getPluginType()) && (external == nullptr || !external->getAudioPluginInstance()))
        return juce::Result::fail("Effect unavailable. Scan plugins and load it again.");
    plugin->showWindowExplicitly();
    return juce::Result::ok();
}
juce::Result ProjectSession::removeEffect(int slot, const juce::ValueTree& identity){
    auto* track = resolveTrack(identity);
    if (track == nullptr) return juce::Result::fail("Track no longer exists.");
    if (insertFrozen(identity, slot)) return juce::Result::fail(frozenMessage); // D81
    auto plugins = effectPlugins(*track);
    if (slot < 0 || slot >= static_cast<int>(plugins.size())) return juce::Result::fail("Effect slot no longer exists.");
    stopTake();
    edit->getUndoManager().beginNewTransaction("Remove audio effect");
    auto* plugin = plugins[static_cast<size_t>(slot)];
    plugin->windowState->closeWindowExplicitly();
    // The rack's definition goes with its one instance; undo restores both.
    if (auto* rack = dynamic_cast<te::RackInstance*>(plugin)) removeRack(*edit, *rack);
    else plugin->deleteFromParent();
    pruneSidechains();
    modified = true;
    return juce::Result::ok();
}
bool ProjectSession::effectBypassed(int slot, const juce::ValueTree& identity) const
{
    auto* track = resolveTrack(identity);
    if (track == nullptr) return false;
    auto plugins = effectPlugins(*track);
    if (slot < 0 || slot >= static_cast<int>(plugins.size())) return false;
    return !plugins[static_cast<size_t>(slot)]->isEnabled();
}
bool ProjectSession::instrumentBypassed(const juce::ValueTree& identity) const
{
    auto* track = resolveTrack(identity);
    auto* plugin = track != nullptr ? instrumentSlot(track) : nullptr;
    return plugin != nullptr && !plugin->isEnabled();
}
juce::Result ProjectSession::setInstrumentBypassed(const juce::ValueTree& identity, bool bypassed)
{
    auto* track = resolveTrack(identity);
    if (track == nullptr) return juce::Result::fail("Track no longer exists.");
    if (linkedTrack::linkOf(*track)) return juce::Result::fail("This track plays the instrument of another track: bypass it there."); // D151
    auto* plugin = instrumentSlot(track);
    if (plugin == nullptr) return juce::Result::fail("No instrument is loaded on this channel.");
    if (!plugin->canBeDisabled()) return juce::Result::fail("This instrument cannot be bypassed.");
    if (plugin->isEnabled() == !bypassed) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction(bypassed ? "Bypass instrument" : "Enable instrument");
    plugin->setEnabled(!bypassed);
    for (auto* channel : outputChannel::channelsOf(*track)) if (auto* instance = outputInstance(*channel)) instance->setEnabled(!bypassed); // D150
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}
juce::Result ProjectSession::setEffectBypassed(int slot, const juce::ValueTree& identity, bool bypassed)
{
    auto* track = resolveTrack(identity);
    if (track == nullptr) return juce::Result::fail("Track no longer exists.");
    if (insertFrozen(identity, slot)) return juce::Result::fail(frozenMessage); // D81
    auto plugins = effectPlugins(*track);
    if (slot < 0 || slot >= static_cast<int>(plugins.size())) return juce::Result::fail("Effect slot no longer exists.");
    auto* plugin = plugins[static_cast<size_t>(slot)];
    if (!plugin->canBeDisabled()) return juce::Result::fail("This insert cannot be bypassed.");
    if (plugin->isEnabled() == !bypassed) return juce::Result::ok();
    // Plugin::setEnabled writes an undoable state property, so one transaction covers the toggle.
    auto& history = edit->getUndoManager();
    history.beginNewTransaction(bypassed ? "Bypass audio effect" : "Enable audio effect");
    plugin->setEnabled(!bypassed);
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}
juce::Result ProjectSession::transferEffect(const juce::ValueTree& from, int slot, const juce::ValueTree& to, int beforeSlot, bool copy)
{
    auto* source = resolveTrack(from);
    auto* destination = resolveTrack(to);
    if (source == nullptr || destination == nullptr) return juce::Result::fail("Track no longer exists.");
    const auto sources = effectPlugins(*source);
    if (!juce::isPositiveAndBelow(slot, static_cast<int>(sources.size()))) return juce::Result::fail("Effect slot no longer exists.");
    const auto targets = effectPlugins(*destination);
    if (beforeSlot < -1 || beforeSlot > static_cast<int>(targets.size())) return juce::Result::fail("The insert slot no longer exists.");
    if (!copy && insertFrozen(from, slot)) return juce::Result::fail(frozenMessage); // D81
    if (beforeSlot >= 0 && insertFrozen(to, beforeSlot)) return juce::Result::fail(frozenMessage);
    if (trackDisabled(destination->state) || (!copy && trackDisabled(source->state))) return juce::Result::fail(trackDisable::message); // D83
    te::Plugin::Ptr plugin = sources[static_cast<size_t>(slot)];
    if (dynamic_cast<te::RackInstance*>(plugin.get()) != nullptr) return juce::Result::fail("A rack is moved in the FX Racks tab.");
    // The insert the plugin lands before; null lands last, before the fader.
    te::Plugin* anchor = juce::isPositiveAndBelow(beforeSlot, static_cast<int>(targets.size())) ? targets[static_cast<size_t>(beforeSlot)] : nullptr;
    if (!copy && source == destination && (anchor == plugin.get() || (anchor == nullptr && plugin.get() == sources.back())
                                           || (slot + 1 < static_cast<int>(sources.size()) && anchor == sources[static_cast<size_t>(slot + 1)])))
        return juce::Result::ok(); // dropped where it already is
    auto& history = edit->getUndoManager();
    history.beginNewTransaction(copy ? "Copy audio effect" : "Move audio effect");
    if (copy)
    {
        plugin->flushPluginStateToValueTree();
        auto state = plugin->state.createCopy();
        te::EditItemID::remapIDs(state, nullptr, *edit);
        plugin = edit->getPluginCache().createNewPlugin(state);
        if (plugin == nullptr) { history.undoCurrentTransactionOnly(); return juce::Result::fail("The effect could not be copied."); }
        plugin->initialiseFully();
    }
    else plugin->removeFromParent(); // the same instance moves: no reload, its window stays open
    const int index = anchor != nullptr ? pluginListIndex(destination->pluginList, *anchor) : faderPluginIndex(*destination);
    destination->pluginList.insertPlugin(plugin, index < 0 ? destination->pluginList.size() : index, nullptr);
    pruneSidechains(); // a sidechain from the plugin's new track to itself would close a loop
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}
juce::Result ProjectSession::moveEffect(int slot, const juce::ValueTree& identity, int delta)
{
    auto* track = resolveTrack(identity);
    if (track == nullptr) return juce::Result::fail("Track no longer exists.");
    if (insertFrozen(identity, slot) || insertFrozen(identity, slot + delta)) return juce::Result::fail(frozenMessage); // D81
    if (delta != -1 && delta != 1) return juce::Result::fail("Effects move one position at a time.");
    auto plugins = effectPlugins(*track);
    const int target = slot + delta;
    if (slot < 0 || slot >= static_cast<int>(plugins.size())) return juce::Result::fail("Effect slot no longer exists.");
    if (target < 0 || target >= static_cast<int>(plugins.size())) return juce::Result::fail("The insert is already at the end of the chain.");
    auto& state = track->pluginList.state;
    const int from = state.indexOf(plugins[static_cast<size_t>(slot)]->state);
    const int to = state.indexOf(plugins[static_cast<size_t>(target)]->state);
    if (from < 0 || to < 0) return juce::Result::fail("Effect slot no longer exists.");
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Reorder audio effect");
    state.moveChild(from, to, &history);
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}
double ProjectSession::inputTrimDb(const juce::ValueTree& identity) const
{
    auto* track = resolveTrack(identity);
    auto* trim = track != nullptr ? findInputTrim(*track) : nullptr;
    return trim != nullptr ? trim->getTrimDb() : 0.0;
}
bool ProjectSession::hasInputTrimStage(const juce::ValueTree& identity) const
{
    auto* track = resolveTrack(identity);
    return track != nullptr && findInputTrim(*track) != nullptr;
}
juce::Result ProjectSession::setInputTrimDb(const juce::ValueTree& identity, double db)
{
    auto* track = resolveTrack(identity);
    if (track == nullptr) return juce::Result::fail("Track no longer exists.");
    if (trackFrozen(identity)) return juce::Result::fail(frozenMessage); // D81: the trim is before every freeze point
    if (!std::isfinite(db) || db < trimMinimumDb || db > trimMaximumDb)
        return juce::Result::fail("Input trim must be between -24 and +24 dB.");
    auto* trim = findInputTrim(*track);
    if (trim != nullptr && std::abs(trim->getTrimDb() - db) < 0.0005) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    // Creating the stage and setting it belong to one gesture, so one undo removes both.
    if (!channelGesture) history.beginNewTransaction("Input trim");
    if (trim == nullptr)
    {
        const auto state = te::createValueTree(te::IDs::PLUGIN, te::IDs::type, inputTrim::xmlTypeName);
        auto plugin = edit->getPluginCache().createNewPlugin(state);
        if (plugin == nullptr) return juce::Result::fail("Input trim stage could not be created.");
        const int index = inputTrimIndex(*track);
        plugin->initialiseFully();
        track->pluginList.insertPlugin(plugin, index, nullptr);
        trim = findInputTrim(*track);
        if (trim == nullptr) return juce::Result::fail("Input trim stage could not be created.");
    }
    trim->setTrimDb(db);
    if (!channelGesture) history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}
double ProjectSession::trackWidth(const juce::ValueTree& identity) const
{
    auto* track = resolveTrack(identity);
    auto* stage = track != nullptr ? findWidthStage(*track) : nullptr;
    return stage != nullptr ? stage->getWidth() : 1.0;
}
bool ProjectSession::hasWidthStage(const juce::ValueTree& identity) const
{
    auto* track = resolveTrack(identity);
    return track != nullptr && findWidthStage(*track) != nullptr;
}
// D61: the width and mute stages are created on first use (a value, or a lane), in the caller's
// transaction. Shared with ProjectSessionAutomation.cpp.
stereoWidth::StereoWidthPlugin* ensureWidthStage(te::AudioTrack& track)
{
    if (auto* stage = findWidthStage(track)) return stage;
    const auto state = te::createValueTree(te::IDs::PLUGIN, te::IDs::type, stereoWidth::xmlTypeName);
    auto plugin = track.edit.getPluginCache().createNewPlugin(state);
    if (plugin == nullptr) return nullptr;
    const int index = widthStageIndex(track);
    plugin->initialiseFully();
    track.pluginList.insertPlugin(plugin, index, nullptr);
    return findWidthStage(track);
}
channelMute::ChannelMutePlugin* findMuteStage(te::AudioTrack& track)
{
    for (auto* plugin : track.pluginList)
        if (auto* stage = dynamic_cast<channelMute::ChannelMutePlugin*>(plugin)) return stage;
    return nullptr;
}
// Right after the fader: post-fader sends and the meter go silent with it.
channelMute::ChannelMutePlugin* ensureMuteStage(te::AudioTrack& track)
{
    if (auto* stage = findMuteStage(track)) return stage;
    const int fader = faderPluginIndex(track);
    if (fader < 0) return nullptr;
    const auto state = te::createValueTree(te::IDs::PLUGIN, te::IDs::type, channelMute::xmlTypeName);
    auto plugin = track.edit.getPluginCache().createNewPlugin(state);
    if (plugin == nullptr) return nullptr;
    plugin->initialiseFully();
    track.pluginList.insertPlugin(plugin, fader + 1, nullptr);
    return findMuteStage(track);
}
juce::Result ProjectSession::setTrackWidth(const juce::ValueTree& identity, double value)
{
    auto* track = resolveTrack(identity);
    if (track == nullptr) return juce::Result::fail("Track no longer exists.");
    if (!std::isfinite(value) || value < minimumWidth || value > maximumWidth)
        return juce::Result::fail("Stereo width must be between 0% (mono) and 200%.");
    auto* stage = findWidthStage(*track);
    if (stage != nullptr && std::abs(stage->getWidth() - value) < 0.001) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    if (!channelGesture) history.beginNewTransaction("Stereo width");
    if (stage == nullptr) stage = ensureWidthStage(*track);
    if (stage == nullptr) return juce::Result::fail("Stereo width stage could not be created.");
    ParameterAction::perform(history, stage->widthParameter, [&] { stage->widthParameter->setParameter(static_cast<float>(value), juce::sendNotification); });
    if (!channelGesture) history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}
std::vector<ProjectSession::SendInfo> ProjectSession::sends(const juce::ValueTree& identity) const
{
    std::vector<SendInfo> result;
    auto* track = resolveTrack(identity);
    if (track == nullptr) return result;
    const int fader = faderIndex(*track);
    for (auto* plugin : track->pluginList)
    {
        auto* send = dynamic_cast<te::AuxSendPlugin*>(plugin);
        // D58 sidechain feeds are routing plumbing, listed by the plugin's selector instead.
        if (send == nullptr || sidechain::tagged(send->state)) continue;
        SendInfo info;
        info.bus = send->getBusNumber();
        info.levelDb = static_cast<double>(send->getGainDb());
        info.enabled = send->isEnabled();
        const int index = pluginChildIndex(track->pluginList, *send);
        info.preFader = index >= 0 && fader >= 0 && index < fader;
        info.destination = "Unresolved aux bus " + juce::String(info.bus + 1);
        info.resolved = false;
        for (const auto& entry : fxBuses())
            if (entry.bus == info.bus)
            {
                info.destination = entry.name;
                info.resolved = true;
                break;
            }
        result.push_back(info);
    }
    return result;
}
juce::Result ProjectSession::setSend(const juce::ValueTree& identity, int bus, bool enabled, double levelDb, bool preFader)
{
    auto* track = resolveTrack(identity);
    if (track == nullptr) return juce::Result::fail("Track no longer exists.");
    if (!trackRole::acceptsSends(trackRole::read(track->state)))
        return juce::Result::fail("An FX return feeds from sends only; it cannot send into another bus.");
    if (linkedTrack::linkOf(*track)) return juce::Result::fail(linkedChannelMessage); // D151
    if (!std::isfinite(levelDb) || levelDb < -100.0 || levelDb > 24.0)
        return juce::Result::fail("Send level must be between -100 and +24 dB.");
    te::AudioTrack* destination = nullptr;
    for (const auto& entry : fxBuses())
        if (entry.bus == bus) destination = resolveTrack(entry.track);
    if (destination == nullptr) return juce::Result::fail("The destination of this send is unavailable.");
    auto* send = findAuxSend(*track, bus);
    if (send == nullptr && routingWouldCycle(*track, *destination))
        return juce::Result::fail("That send would create a feedback loop and was rejected.");
    // Creating a send or moving it across the fader restructures the chain, which ends a take; a level or enable
    // change on an existing send is only a parameter edit.
    bool structural = send == nullptr;
    if (send != nullptr)
    {
        const int fader = faderIndex(*track);
        const int index = pluginChildIndex(track->pluginList, *send);
        structural = fader >= 0 && index >= 0 && ((index < fader) != preFader);
    }
    if (structural) stopTake();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Edit aux send");
    if (send == nullptr)
    {
        if (!insertSend(*track, bus, preFader)) return juce::Result::fail("Unable to create the aux send.");
        send = findAuxSend(*track, bus);
    }
    send->setEnabled(enabled);
    send->setGainDb(static_cast<float>(levelDb));
    // Pre/post fader is placement in the serial chain: before or after the VolumeAndPan plugin.
    const int fader = faderIndex(*track);
    const int index = pluginChildIndex(track->pluginList, *send);
    if (fader >= 0 && index >= 0 && ((index < fader) != preFader))
    {
        const int target = preFader ? fader : fader + 1;
        track->pluginList.state.moveChild(index, target > index ? target - 1 : target, &history);
    }
    modified = true;
    return juce::Result::ok();
}
bool ProjectSession::insertSend(te::AudioTrack& track, int bus, bool preFader)
{
    auto plugin = edit->getPluginCache().createNewPlugin(createPluginState(te::AuxSendPlugin::xmlTypeName, bus));
    if (plugin == nullptr) return false;
    const int insertAt = faderPluginIndex(track);
    track.pluginList.insertPlugin(plugin, insertAt < 0 ? track.pluginList.size() : (preFader ? insertAt : insertAt + 1), nullptr);
    auto* send = findAuxSend(track, bus);
    if (send == nullptr) return false;
    send->setGainDb(0.0f);
    send->setEnabled(true);
    return true;
}
juce::Result ProjectSession::removeSend(const juce::ValueTree& identity, int bus)
{
    auto* track = resolveTrack(identity);
    if (track == nullptr) return juce::Result::fail("Track no longer exists.");
    auto* send = findAuxSend(*track, bus);
    if (send == nullptr) return juce::Result::ok();
    stopTake();
    edit->getUndoManager().beginNewTransaction("Remove aux send");
    send->deleteFromParent();
    modified = true;
    return juce::Result::ok();
}
namespace
{
juce::String sidechainId(const te::Plugin& plugin) { return plugin.itemID.toString(); }
juce::String trackInputTag(const te::Track& receiver) { return inputBus::prefix + receiver.itemID.toString(); }

bool feedsSidechain(const te::Plugin& send, const juce::String& id)
{
    return send.state[sidechain::property].toString() == id;
}

te::AuxSendPlugin* sidechainSend(te::AudioTrack& track, const juce::String& id)
{
    for (auto* plugin : track.pluginList)
        if (auto* send = dynamic_cast<te::AuxSendPlugin*>(plugin); send != nullptr && feedsSidechain(*send, id))
            return send;
    return nullptr;
}

// A plugin's sidechain input buses as flat input-channel ranges after its main bus. Tracktion's
// own plugins report only channel names, so anything past the stereo main bus is one input.
struct SidechainBus { juce::String name; int offset = 0, channels = 0; };
std::vector<SidechainBus> sidechainBuses(te::Plugin& plugin, int& mainChannels)
{
    std::vector<SidechainBus> result;
    mainChannels = 2;
    if (auto* external = dynamic_cast<te::ExternalPlugin*>(&plugin))
        if (auto* instance = external->getAudioPluginInstance())
        {
            mainChannels = instance->getBusCount(true) > 0 ? instance->getChannelCountOfBus(true, 0) : 0;
            int offset = mainChannels;
            for (int bus = 1; bus < instance->getBusCount(true); ++bus)
                if (const int channels = instance->getChannelCountOfBus(true, bus); channels > 0)
                {
                    result.push_back({ instance->getBus(true, bus)->getName(), offset, channels });
                    offset += channels;
                }
            return result;
        }
    if (const int inputs = plugin.getInputChannelNames().size(); inputs > 2)
        result.push_back({ "Sidechain", 2, inputs - 2 });
    return result;
}

// Wire sources 0-1 are the plugin's own channel, 2-3 the stereo sidechain sum (see
// createSidechainInputNodeForPlugin); a mono bus takes both halves of the pair.
void wireSidechain(te::Plugin& plugin, int input)
{
    int main = 2;
    const auto buses = sidechainBuses(plugin, main);
    while (plugin.getNumWires() > 0)
        if (auto* wire = plugin.getWire(0)) plugin.breakConnection(wire->sourceChannelIndex, wire->destChannelIndex);
    auto* history = plugin.getUndoManager();
    if (main > 0)
    {
        plugin.makeConnection(0, 0, history);
        plugin.makeConnection(1, main > 1 ? 1 : 0, history);
    }
    if (!juce::isPositiveAndBelow(input, static_cast<int>(buses.size()))) return;
    const auto& bus = buses[static_cast<size_t>(input)];
    plugin.makeConnection(2, bus.offset, history);
    plugin.makeConnection(3, bus.channels > 1 ? bus.offset + 1 : bus.offset, history);
}
}
te::Plugin* ProjectSession::findPlugin(const juce::ValueTree& pluginState) const
{
    if (edit == nullptr || !pluginState.isValid()) return nullptr;
    for (auto* track : channelTracks(*edit))
        for (auto* plugin : track->pluginList)
            if (plugin->state == pluginState) return plugin;
    return nullptr;
}
te::AudioTrack* ProjectSession::sidechainBus(const te::Plugin& plugin) const
{
    const auto id = sidechainId(plugin);
    for (auto* track : te::getAudioTracks(*edit))
        if (track->state[sidechain::property].toString() == id) return track;
    return nullptr;
}
void ProjectSession::pruneSidechains()
{
    juce::Array<te::Plugin*> owners;
    for (auto* track : channelTracks(*edit))
        for (auto* plugin : track->pluginList) owners.add(plugin);
    const auto ownerOf = [&](const juce::String& id) -> te::Plugin*
    {
        for (auto* plugin : owners) if (sidechainId(*plugin) == id) return plugin;
        return nullptr;
    };
    std::vector<te::AuxSendPlugin*> doomed;
    juce::Array<te::AudioTrack*> buses;
    for (auto* track : te::getAudioTracks(*edit))
        if (sidechain::tagged(track->state)) buses.add(track);
    for (auto* bus : buses)
    {
        const auto id = bus->state[sidechain::property].toString();
        std::vector<te::AuxSendPlugin*> feeds;
        for (auto* track : channelTracks(*edit))
            if (auto* send = sidechainSend(*track, id)) feeds.push_back(send);
        auto* owner = ownerOf(id);
        bool received = false;
        for (auto* track : channelTracks(*edit))
            received = received || (trackInputTag(*track) == id && trackKind::isAudio(track->state));
        if ((owner != nullptr || received) && !feeds.empty()) continue;
        doomed.insert(doomed.end(), feeds.begin(), feeds.end());
        if (owner != nullptr && owner->getSidechainSourceID() == bus->itemID) owner->setSidechainSourceID({});
        edit->deleteTrack(bus);
    }
    // Sends whose bus is already gone (a hand-edited or partly restored document).
    for (auto* track : channelTracks(*edit))
        for (auto* plugin : track->pluginList)
            if (auto* send = dynamic_cast<te::AuxSendPlugin*>(plugin); send != nullptr && sidechain::tagged(send->state))
            {
                bool hasBus = false;
                for (auto* bus : te::getAudioTracks(*edit))
                    hasBus = hasBus || (sidechain::tagged(bus->state) && feedsSidechain(*send, bus->state[sidechain::property].toString()));
                if (!hasBus && std::find(doomed.begin(), doomed.end(), send) == doomed.end()) doomed.push_back(send);
            }
    for (auto* send : doomed) send->deleteFromParent();
}
bool ProjectSession::canSidechain(const juce::ValueTree& pluginState) const
{
    auto* plugin = findPlugin(pluginState);
    // D59.4: a rack's sidechain reaches its In node's SC pin.
    return plugin != nullptr && (plugin->canSidechain() || dynamic_cast<te::RackInstance*>(plugin) != nullptr);
}
// Whether what a channel plays reaches another one: through outputs, FX sends, the plugins it sidechains, the output
// channels of its instrument (D150) and the instrument it is linked to (D151).
bool channelReaches(te::AudioTrack& from, te::AudioTrack& target)
{
    const auto tracks = channelTracks(from.edit);
    const auto feeds = [&](te::AudioTrack& source)
    {
        auto next = outputChannel::channelsOf(source);
        if (auto* destination = dynamic_cast<te::AudioTrack*>(source.getOutput().getDestinationTrack())) next.push_back(destination);
        if (auto* instrument = linkedTrack::trackOf(source.edit, linkedTrack::linkOf(source))) next.push_back(instrument);
        for (auto* item : source.pluginList)
            if (auto* send = dynamic_cast<te::AuxSendPlugin*>(item))
                for (auto* other : tracks)
                {
                    if (sidechain::tagged(send->state))
                    {
                        if (send->state[sidechain::property].toString() == trackInputTag(*other)) next.push_back(other);
                        for (auto* candidate : other->pluginList)
                            if (feedsSidechain(*send, sidechainId(*candidate))) next.push_back(other);
                    }
                    else if (auto* ret = findAuxReturn(*other); ret != nullptr && auxBusOf(*ret) == send->getBusNumber())
                        next.push_back(other);
                }
        return next;
    };
    std::vector<te::AudioTrack*> queue { &from };
    std::set<te::AudioTrack*> seen { &from };
    while (!queue.empty())
    {
        auto* current = queue.back();
        queue.pop_back();
        if (current == &target) return true;
        for (auto* next : feeds(*current))
            if (seen.insert(next).second) queue.push_back(next);
    }
    return false;
}
std::vector<ProjectSession::SidechainSource> ProjectSession::sidechainSources(const juce::ValueTree& pluginState) const
{
    std::vector<SidechainSource> result;
    auto* plugin = findPlugin(pluginState);
    if (plugin == nullptr) return result;
    auto* host = dynamic_cast<te::AudioTrack*>(plugin->getOwnerTrack());
    const auto id = sidechainId(*plugin);
    const auto tracks = channelTracks(*edit);
    for (auto* track : tracks)
    {
        if (trackRole::read(track->state) != TrackRole::hybrid) continue;
        SidechainSource source;
        source.track = track->state;
        source.name = track->getName();
        if (auto* send = sidechainSend(*track, id))
        {
            source.linked = true;
            source.enabled = send->isEnabled();
            const int fader = faderIndex(*track), index = pluginChildIndex(track->pluginList, *send);
            source.preFader = fader >= 0 && index >= 0 && index < fader;
        }
        // A source the plugin's channel already reaches would close an audio loop.
        source.available = host != nullptr && track != host && (source.linked || !channelReaches(*host, *track));
        if (!source.linked && linkedTrack::linkOf(*track)) continue; // D151: it has no sound to listen to
        result.push_back(source);
    }
    return result;
}
juce::Result ProjectSession::setSidechainSource(const juce::ValueTree& pluginState, const juce::ValueTree& sourceState,
                                                bool linked, bool preFader, bool enabled)
{
    auto* plugin = findPlugin(pluginState);
    if (plugin == nullptr || !canSidechain(pluginState)) return juce::Result::fail("This plugin has no sidechain input.");
    auto* source = resolveTrack(sourceState);
    if (source == nullptr || !sourceState.isValid()) return juce::Result::fail("Track no longer exists.");
    const auto sources = sidechainSources(pluginState);
    const auto entry = std::find_if(sources.begin(), sources.end(), [&](const auto& s) { return s.track == sourceState; });
    if (entry == sources.end()) return juce::Result::fail("Only MIDI and instrument channels can feed a sidechain.");
    if (!entry->available) return juce::Result::fail("That source would create a feedback loop and was rejected.");
    const auto id = sidechainId(*plugin);
    auto* send = sidechainSend(*source, id);
    auto& history = edit->getUndoManager();
    if (!linked)
    {
        if (send == nullptr) return juce::Result::ok();
        stop();
        history.beginNewTransaction("Remove sidechain source");
        send->deleteFromParent();
        pruneSidechains();
        modified = true;
        return juce::Result::ok();
    }
    if (send != nullptr && entry->preFader == preFader && entry->enabled == enabled) return juce::Result::ok();
    stop();
    history.beginNewTransaction(send == nullptr ? "Add sidechain source" : "Edit sidechain source");
    if (auto* rack = dynamic_cast<te::RackInstance*>(plugin); rack != nullptr && rack->type != nullptr) ensureSidechainInputs(*rack->type, true);
    auto* bus = sidechainBus(*plugin);
    if (bus == nullptr)
    {
        bus = insertSummingBus("Sidechain " + plugin->getName(), id);
        if (bus == nullptr) return juce::Result::fail("Unable to create the sidechain bus.");
        // Muted: the bus is only a sidechain source, which Tracktion taps before the track mute.
        bus->setMute(true);
        plugin->setSidechainSourceID(bus->itemID);
        wireSidechain(*plugin, 0);
    }
    if (auto result = placeSidechainSend(*source, *bus, id, preFader, enabled); result.failed()) return result;
    modified = true;
    return juce::Result::ok();
}
// The source's tagged aux send into a hidden summing bus, created when missing, on the chosen side of the fader.
juce::Result ProjectSession::placeSidechainSend(te::AudioTrack& source, te::AudioTrack& bus, const juce::String& id, bool preFader, bool enabled)
{
    auto* send = sidechainSend(source, id);
    if (send == nullptr)
    {
        auto* ret = findAuxReturn(bus);
        if (ret == nullptr) return juce::Result::fail("The summing bus is unavailable.");
        auto state = createPluginState(te::AuxSendPlugin::xmlTypeName, auxBusOf(*ret));
        state.setProperty(sidechain::property, id, nullptr);
        auto created = edit->getPluginCache().createNewPlugin(state);
        send = dynamic_cast<te::AuxSendPlugin*>(created.get());
        if (send == nullptr) return juce::Result::fail("Unable to create the send.");
        const int insertAt = faderPluginIndex(source);
        source.pluginList.insertPlugin(created, insertAt < 0 ? source.pluginList.size() : (preFader ? insertAt : insertAt + 1), nullptr);
        send->setGainDb(0.0f);
        // Naming its own channel makes Tracktion process the source while muted (a sidechain
        // source); the engine behaviour then lets only this send through the mute.
        send->setSidechainSourceID(source.itemID);
    }
    send->setEnabled(enabled);
    const int fader = faderIndex(source), index = pluginChildIndex(source.pluginList, *send);
    if (fader >= 0 && index >= 0 && ((index < fader) != preFader))
    {
        const int target = preFader ? fader : fader + 1;
        source.pluginList.state.moveChild(index, target > index ? target - 1 : target, &edit->getUndoManager());
    }
    return juce::Result::ok();
}
// A hidden summing bus: after the master, so no channel's output ordinal shifts.
te::AudioTrack* ProjectSession::insertSummingBus(const juce::String& name, const juce::String& tag)
{
    const int number = nextFreeAuxBus(*edit);
    auto ret = edit->getPluginCache().createNewPlugin(createPluginState(te::AuxReturnPlugin::xmlTypeName, number));
    if (ret == nullptr) return nullptr;
    juce::ValueTree state(te::IDs::TRACK);
    state.setProperty(te::IDs::name, name, nullptr);
    state.setProperty(sidechain::property, tag, nullptr);
    auto* bus = dynamic_cast<te::AudioTrack*>(edit->insertTrack(te::TrackInsertPoint::getEndOfTracks(*edit), state, nullptr).get());
    if (bus != nullptr) bus->pluginList.insertPlugin(ret, 0, nullptr);
    return bus;
}

// D127 part 2: a track's audio input made of other tracks. Their tagged sends feed a hidden bus ("input:<track>") with
// no output, which the track takes as a Tracktion track input device.
te::AudioTrack* ProjectSession::trackInputBus(const te::Track& receiver) const
{
    const auto tag = trackInputTag(receiver);
    for (auto* track : te::getAudioTracks(*edit))
        if (track->state[sidechain::property].toString() == tag) return track;
    return nullptr;
}

std::vector<ProjectSession::SidechainSource> ProjectSession::trackInputSources(const juce::ValueTree& target) const
{
    std::vector<SidechainSource> result;
    auto* receiver = resolveTrack(target);
    if (receiver == nullptr || !trackKind::isAudio(receiver->state)) return result;
    const auto tag = trackInputTag(*receiver);
    for (auto* track : channelTracks(*edit))
    {
        if (track == receiver || trackRole::read(track->state) == TrackRole::master) continue;
        SidechainSource source;
        source.track = track->state;
        source.name = track->getName();
        if (auto* send = sidechainSend(*track, tag))
        {
            source.linked = true;
            source.enabled = send->isEnabled();
            const int fader = faderIndex(*track), index = pluginChildIndex(track->pluginList, *send);
            source.preFader = fader >= 0 && index >= 0 && index < fader;
        }
        source.available = source.linked || !routingWouldCycle(*track, *receiver);
        result.push_back(source);
    }
    return result;
}

juce::Result ProjectSession::setTrackInputSource(const juce::ValueTree& target, const juce::ValueTree& sourceState,
                                                 bool linked, bool preFader, bool enabled)
{
    auto* receiver = resolveTrack(target);
    if (receiver == nullptr || !trackKind::isAudio(receiver->state)) return juce::Result::fail("Only audio tracks take an input.");
    if (isRecording()) return juce::Result::fail("Stop recording before changing audio input.");
    const auto sources = trackInputSources(target);
    const auto entry = std::find_if(sources.begin(), sources.end(), [&](const auto& s) { return s.track == sourceState; });
    if (entry == sources.end()) return juce::Result::fail("That track cannot feed an input.");
    if (!entry->available) return juce::Result::fail("That source would create a feedback loop and was rejected.");
    auto* source = resolveTrack(sourceState);
    const auto tag = trackInputTag(*receiver);
    auto* send = sidechainSend(*source, tag);
    if (!linked && send == nullptr) return juce::Result::ok();
    if (linked && send != nullptr && entry->preFader == preFader && entry->enabled == enabled) return juce::Result::ok();
    stop();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction(!linked ? "Remove input source" : send == nullptr ? "Add input source" : "Edit input source");
    if (!linked)
    {
        send->deleteFromParent();
        pruneSidechains();
    }
    else
    {
        auto* bus = trackInputBus(*receiver);
        if (bus == nullptr)
        {
            bus = insertSummingBus("Input " + receiver->getName(), tag);
            if (bus == nullptr) return juce::Result::fail("Unable to create the input bus.");
            bus->getOutput().setOutputToDeviceID("(none)");
            bus->state.setProperty(te::IDs::soloIsolate, true, &history);
            // Tracks replace the interface input; a new signal is never monitored without consent.
            receiver->state.setProperty("composerAudioInput", juce::String(), &history);
            receiver->state.setProperty("composerAudioInputName", juce::String(), &history);
            receiver->state.setProperty("composerAudioMonitor", false, &history);
        }
        if (auto result = placeSidechainSend(*source, *bus, tag, preFader, enabled); result.failed())
        {
            history.undoCurrentTransactionOnly();
            return result;
        }
    }
    updateAudioInputs();
    modified = true;
    return juce::Result::ok();
}

int ProjectSession::trackInputCount(const juce::ValueTree& target) const
{
    const auto sources = trackInputSources(target);
    return static_cast<int>(std::count_if(sources.begin(), sources.end(), [](const auto& s) { return s.linked; }));
}
// Removes every source of a track, inside the caller's transaction.
void ProjectSession::removeTrackInputSources(te::AudioTrack& receiver)
{
    const auto tag = trackInputTag(receiver);
    for (auto* track : channelTracks(*edit))
        if (auto* send = sidechainSend(*track, tag)) send->deleteFromParent();
    pruneSidechains();
}
juce::Result ProjectSession::clearTrackInputSources(const juce::ValueTree& target)
{
    auto* receiver = resolveTrack(target);
    if (receiver == nullptr) return juce::Result::fail("Track no longer exists.");
    if (isRecording()) return juce::Result::fail("Stop recording before changing audio input.");
    if (trackInputBus(*receiver) == nullptr) return juce::Result::ok();
    stop();
    edit->getUndoManager().beginNewTransaction("Clear track sources");
    removeTrackInputSources(*receiver);
    receiver->state.setProperty("composerAudioMonitor", false, &edit->getUndoManager());
    updateAudioInputs();
    modified = true;
    return juce::Result::ok();
}

// The graph side: each linked track hears its bus through the bus's track input device, when it monitors or records.
void ProjectSession::updateTrackInputs()
{
    bool changed = false;
    std::vector<std::pair<te::AudioTrack*, te::AudioTrack*>> links; // bus, receiver
    for (auto* receiver : channelTracks(*edit))
        if (trackKind::isAudio(receiver->state))
            if (auto* bus = trackInputBus(*receiver)) links.push_back({ bus, receiver });
    for (const auto& [bus, receiver] : links)
    {
        auto& device = bus->getWaveInputDevice();
        device.setEnabled(true);
        edit->getEditInputDevices().getInstanceStateForInputDevice(device);
    }
    if (links.empty()) return;
    edit->dispatchPendingUpdatesSynchronously();
    for (const auto& [bus, receiver] : links)
    {
        auto& device = bus->getWaveInputDevice();
        auto* context = edit->getCurrentPlaybackContext();
        auto* input = context != nullptr ? context->getInputFor(&device) : nullptr;
        if (input == nullptr) continue;
        const bool takes = std::find(recordingAudioTracks.begin(), recordingAudioTracks.end(), receiver->state) != recordingAudioTracks.end();
        if (!input->getTargets().contains(receiver->itemID)) changed |= static_cast<bool>(input->setTarget(receiver->itemID, false, nullptr));
        input->setRecordingEnabled(receiver->itemID, takes);
        device.setMonitorMode(static_cast<bool>(receiver->state["composerAudioMonitor"]) ? te::InputDevice::MonitorMode::on
                                                                                       : te::InputDevice::MonitorMode::off);
    }
    if (changed) edit->restartPlayback();
}

juce::Result ProjectSession::clearSidechain(const juce::ValueTree& pluginState)
{
    auto* plugin = findPlugin(pluginState);
    if (plugin == nullptr) return juce::Result::fail("The plugin no longer exists.");
    if (sidechainBus(*plugin) == nullptr) return juce::Result::ok();
    stop();
    edit->getUndoManager().beginNewTransaction("Clear sidechain");
    for (auto* track : channelTracks(*edit))
        if (auto* send = sidechainSend(*track, sidechainId(*plugin))) send->deleteFromParent();
    pruneSidechains();
    modified = true;
    return juce::Result::ok();
}
bool ProjectSession::hasSidechainSources(const juce::ValueTree& pluginState) const
{
    auto* plugin = findPlugin(pluginState);
    return plugin != nullptr && sidechainBus(*plugin) != nullptr;
}
bool ProjectSession::sidechainOn(const juce::ValueTree& pluginState) const
{
    auto* plugin = findPlugin(pluginState);
    auto* bus = plugin != nullptr ? sidechainBus(*plugin) : nullptr;
    return bus != nullptr && plugin->getSidechainSourceID() == bus->itemID;
}
juce::Result ProjectSession::setSidechainOn(const juce::ValueTree& pluginState, bool on)
{
    auto* plugin = findPlugin(pluginState);
    auto* bus = plugin != nullptr ? sidechainBus(*plugin) : nullptr;
    if (bus == nullptr) return juce::Result::fail("Add a sidechain source first.");
    if (sidechainOn(pluginState) == on) return juce::Result::ok();
    stop();
    edit->getUndoManager().beginNewTransaction(on ? "Sidechain on" : "Sidechain off");
    plugin->setSidechainSourceID(on ? bus->itemID : te::EditItemID());
    modified = true;
    return juce::Result::ok();
}
juce::StringArray ProjectSession::sidechainInputs(const juce::ValueTree& pluginState) const
{
    juce::StringArray names;
    int main = 2;
    if (auto* plugin = findPlugin(pluginState))
        for (const auto& bus : sidechainBuses(*plugin, main)) names.add(bus.name);
    return names;
}
int ProjectSession::sidechainInput(const juce::ValueTree& pluginState) const
{
    auto* plugin = findPlugin(pluginState);
    if (plugin == nullptr) return 0;
    int main = 2;
    const auto buses = sidechainBuses(*plugin, main);
    for (int i = 0; i < plugin->getNumWires(); ++i)
        if (auto* wire = plugin->getWire(i); wire != nullptr && wire->sourceChannelIndex == 2)
            for (size_t bus = 0; bus < buses.size(); ++bus)
                if (wire->destChannelIndex >= buses[bus].offset && wire->destChannelIndex < buses[bus].offset + buses[bus].channels)
                    return static_cast<int>(bus);
    return 0;
}
juce::Result ProjectSession::setSidechainInput(const juce::ValueTree& pluginState, int input)
{
    auto* plugin = findPlugin(pluginState);
    if (plugin == nullptr) return juce::Result::fail("The plugin no longer exists.");
    if (!juce::isPositiveAndBelow(input, sidechainInputs(pluginState).size()))
        return juce::Result::fail("The plugin has no such sidechain input.");
    if (input == sidechainInput(pluginState) && plugin->getNumWires() > 0) return juce::Result::ok();
    stop();
    edit->getUndoManager().beginNewTransaction("Sidechain input");
    wireSidechain(*plugin, input);
    modified = true;
    return juce::Result::ok();
}
juce::ValueTree ProjectSession::effectPluginState(int slot, const juce::ValueTree& identity) const
{
    auto* track = resolveTrack(identity);
    if (track == nullptr) return {};
    const auto plugins = effectPlugins(*track);
    return juce::isPositiveAndBelow(slot, static_cast<int>(plugins.size())) ? plugins[static_cast<size_t>(slot)]->state : juce::ValueTree();
}
juce::StringArray ProjectSession::effectSidechainSources(int slot, const juce::ValueTree& identity) const
{
    juce::StringArray names;
    const auto plugin = effectPluginState(slot, identity);
    if (!sidechainOn(plugin)) return names;
    for (const auto& source : sidechainSources(plugin))
        if (source.linked && source.enabled) names.add(source.name);
    return names;
}
std::vector<juce::ValueTree> ProjectSession::busDestinations(const juce::ValueTree& identity) const
{
    std::vector<juce::ValueTree> result;
    auto* source = resolveTrack(identity);
    if (source == nullptr) return result;
    for (auto* other : channelTracks(*edit))
        if (trackRole::read(other->state) == TrackRole::bus && !routingWouldCycle(*source, *other))
            result.push_back(other->state);
    return result;
}
juce::ValueTree ProjectSession::trackOutputDestination(const juce::ValueTree& identity) const
{
    auto* source = resolveTrack(identity);
    if (source == nullptr) return {};
    if (auto* destination = source->getOutput().getDestinationTrack()) return destination->state;
    return {};
}
juce::Result ProjectSession::setTrackOutput(const juce::ValueTree& identity, const juce::ValueTree& bus)
{
    auto* source = resolveTrack(identity);
    auto* destination = resolveTrack(bus);
    if (source == nullptr) return juce::Result::fail("Track no longer exists.");
    const auto destinationRole = destination != nullptr ? trackRole::read(destination->state) : TrackRole::hybrid;
    if (destination == nullptr
        || (destinationRole != TrackRole::bus && destinationRole != TrackRole::master))
        return juce::Result::fail("Choose an existing bus or the master as the output destination.");
    if (linkedTrack::linkOf(*source)) return juce::Result::fail(linkedChannelMessage); // D151
    if (routingWouldCycle(*source, *destination))
        return juce::Result::fail("That route would create a feedback loop and was rejected.");
    stop();
    edit->getUndoManager().beginNewTransaction("Route track to bus");
    routeOutputTo(*source, *destination);
    modified = true;
    return juce::Result::ok();
}
juce::Result ProjectSession::resetTrackOutput(const juce::ValueTree& identity)
{
    auto* source = resolveTrack(identity);
    if (source == nullptr) return juce::Result::fail("Track no longer exists.");
    stop();
    edit->getUndoManager().beginNewTransaction("Reset track output");
    // D29: the master is the default destination. Only the master itself, or a document without
    // one, falls back to the hardware output.
    routeToMainOutput(*source);
    modified = true;
    return juce::Result::ok();
}
bool ProjectSession::trackOutputUnresolved(const juce::ValueTree& identity) const
{
    auto* track = resolveTrack(identity);
    if (track == nullptr) return false;
    return track->getOutput().getOutputDeviceID().startsWith("track ")
        && track->getOutput().getDestinationTrack() == nullptr;
}
juce::StringArray ProjectSession::incomingRoutingSources(const juce::ValueTree& identity) const
{
    juce::StringArray sources;
    auto* target = resolveTrack(identity);
    if (target == nullptr) return sources;
    const auto targetRole = trackRole::read(target->state);
    if (targetRole == TrackRole::bus)
        for (auto* other : channelTracks(*edit))
            if (other != target && other->getOutput().getDestinationTrack() == target)
                sources.add(other->getName());
    if (targetRole == TrackRole::fx || targetRole == TrackRole::bus)
        if (auto* ret = findAuxReturn(*target))
            for (auto* other : channelTracks(*edit))
                if (other != target && findAuxSend(*other, auxBusOf(*ret)) != nullptr)
                    sources.addIfNotAlreadyThere(other->getName());
    return sources;
}
}
