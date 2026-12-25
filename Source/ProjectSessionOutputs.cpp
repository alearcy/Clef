#include "ProjectSessionHelpers.h"
#include "ProjectSessionRackHelpers.h"
#include "OutputChannels.h"
#include "OutputLayout.h"

// D150: instrument output channels. An output channel is a track of role `output` holding a second instance of its
// instrument's rack, which reads the channel's own pair of rack outputs (always two: a mono output feeds both, so it
// plays centred). The first two rack outputs stay the instrument track's own. Every change here is one undo step;
// Tracktion's rack connections, tracks and instances are the only model.
// Message thread only.
namespace composer
{
std::vector<ProjectSession::RackPin> outputPins(te::Plugin&); // ProjectSessionRacks.cpp
te::RackInstance* outputInstance(te::AudioTrack& channel)
{
    for (auto* plugin : channel.pluginList)
        if (auto* rack = dynamic_cast<te::RackInstance*>(plugin); rack != nullptr && static_cast<bool>(rack->state[outputChannel::instanceID])) return rack;
    return nullptr;
}

namespace
{
// Tracktion's racks have at most 64 audio outputs, two of them the instrument track's own.
constexpr int maximumChannels = 31;

std::vector<te::Plugin*> instrumentsIn(te::RackType& rack)
{
    std::vector<te::Plugin*> result;
    for (auto* plugin : rack.getPlugins()) if (plugin->isSynth()) result.push_back(plugin);
    return result;
}

int indexOf(const te::AudioTrack& channel) { return static_cast<int>(channel.state[outputChannel::indexID]); }

// Whether what the instrument declares can be told: a frozen or disabled one is unloaded on purpose, and one that is
// loading has not said yet.
bool declaresNow(te::Plugin& plugin)
{
    auto* external = dynamic_cast<te::ExternalPlugin*>(&plugin);
    return external == nullptr || (external->isProcessingEnabled() && !external->isInitialisingAsync());
}

bool hasOutput(te::Plugin& plugin, int index)
{
    auto* external = dynamic_cast<te::ExternalPlugin*>(&plugin);
    if (external != nullptr && external->getAudioPluginInstance() == nullptr) return false;
    return juce::isPositiveAndBelow(index, static_cast<int>(outputPins(plugin).size()));
}

struct Cable { int sourcePin; te::EditItemID dest; int destPin; };
std::vector<Cable> cablesFrom(te::RackType& rack, te::EditItemID node, const ProjectSession::RackPin& pin)
{
    std::vector<Cable> result;
    for (const auto* connection : rack.getConnections())
        if (connection->sourceID.get() == node && connection->sourcePin.get() >= pin.first && connection->sourcePin.get() < pin.first + pin.count)
            result.push_back({ connection->sourcePin.get(), connection->destID.get(), connection->destPin.get() });
    return result;
}

bool toMainOutput(const Cable& cable) { return !cable.dest.isValid() && (cable.destPin == 1 || cable.destPin == 2); }

// The output leaves the main Rack Out input, so it is never heard twice, and feeds the channel's own.
void cableOutput(te::RackType& rack, te::Plugin& node, const ProjectSession::RackPin& pin, int first)
{
    for (const auto& cable : cablesFrom(rack, node.itemID, pin))
        if (toMainOutput(cable)) rack.removeConnection(node.itemID, cable.sourcePin, {}, cable.destPin);
    for (int side = 0; side < 2; ++side) rack.addConnection(node.itemID, pin.first + std::min(side, pin.count - 1), {}, first + side);
    if (auto* external = dynamic_cast<te::ExternalPlugin*>(&node))
        if (auto* processor = external->getAudioPluginInstance())
            for (const auto* connection : rack.getConnections())
                if (connection->sourceID.get() == node.itemID && !connection->destID.get().isValid() && juce::isPositiveAndBelow(connection->destPin.get() - first, 2))
                {
                    auto state = connection->state;
                    state.setProperty(outputLayout::cableWidths, outputLayout::written(outputLayout::widths(*processor)), nullptr);
                }
}

bool cabled(te::RackType& rack, int first)
{
    for (const auto* connection : rack.getConnections())
        if (!connection->destID.get().isValid() && (connection->destPin.get() == first || connection->destPin.get() == first + 1)) return true;
    return false;
}

// Two more rack outputs; -1 when the rack has no room.
int addRackOutputs(te::RackType& rack, const juce::String& name)
{
    const int first = rack.addOutput(-1, name + " (left)");
    if (first < 0) return -1;
    if (rack.addOutput(-1, name + " (right)") < 0) { rack.removeOutput(first); return -1; }
    return first;
}
}

ProjectSession::InstrumentOutputs ProjectSession::instrumentOutputs(const juce::ValueTree& identity) const
{
    InstrumentOutputs result;
    auto* track = channelOf(identity);
    if (auto* owner = track != nullptr ? outputChannel::instrumentOf(*track) : nullptr) track = owner;
    if (track == nullptr) { result.refusal = "Track no longer exists."; return result; }
    result.track = track->state;
    auto* rack = instrumentRackOf(*track);
    std::vector<te::Plugin*> nodes;
    if (rack != nullptr && rack->type != nullptr) nodes = instrumentsIn(*rack->type);
    else if (auto* single = instrument(track)) nodes.push_back(single);
    const auto channels = outputChannel::channelsOf(*track);
    int offered = 0;
    for (size_t n = 0; n < nodes.size(); ++n)
    {
        auto& node = *nodes[n];
        InstrumentOutputGroup group;
        group.node = node.itemID.toString();
        group.name = node.getName();
        const auto pins = outputPins(node);
        for (size_t i = 0; i < pins.size(); ++i)
        {
            InstrumentOutput output;
            output.index = static_cast<int>(i);
            output.name = pins[i].name;
            output.channels = pins[i].count;
            output.locked = n == 0 && i == 0;
            for (auto* channel : channels)
                if (channel->state[outputChannel::nodeID].toString() == group.node && indexOf(*channel) == output.index) output.channel = channel->state;
            output.on = output.locked || output.channel.isValid();
            if (!output.on && rack != nullptr)
                for (const auto& cable : cablesFrom(*rack->type, node.itemID, pins[i]))
                    if (cable.dest.isValid())
                        if (auto* other = rack->type->getPluginForID(cable.dest)) output.unavailable = "Cabled to " + other->getName() + " in the rack";
            if (!output.on && outputLayout::unassigned(output.name)) continue;
            if (!output.locked) ++offered;
            group.outputs.push_back(output);
        }
        // Channels whose output is gone stay in the list, so they can be removed here.
        for (auto* channel : channels)
            if (channel->state[outputChannel::nodeID].toString() == group.node && indexOf(*channel) >= static_cast<int>(pins.size()))
            {
                InstrumentOutput output;
                output.index = indexOf(*channel);
                output.name = "No output " + juce::String(output.index + 1);
                output.on = output.missing = true;
                output.channel = channel->state;
                group.outputs.push_back(output);
                ++offered;
            }
        result.groups.push_back(std::move(group));
    }
    if (nodes.empty()) result.refusal = "Load an instrument first.";
    else if (trackDisabled(track->state)) result.refusal = trackDisable::message;
    else if (trackFrozen(track->state)) result.refusal = frozenMessage;
    else if (isRecording()) result.refusal = "Stop recording before changing the outputs.";
    else if (pendingInstrument) result.refusal = "An instrument is still loading.";
    else if (offered == 0) result.refusal = nodes.front()->getName() + " has a single output.";
    return result;
}

// The instrument may have changed its outputs since they were last read, from its own window.
void ProjectSession::readInstrumentOutputs(const juce::ValueTree& identity)
{
    auto* track = channelOf(identity);
    if (auto* owner = track != nullptr ? outputChannel::instrumentOf(*track) : nullptr) track = owner;
    if (track == nullptr) return;
    auto* rack = instrumentRackOf(*track);
    std::vector<te::Plugin*> nodes { instrument(track) };
    if (rack != nullptr && rack->type != nullptr) nodes = instrumentsIn(*rack->type);
    bool changed = false;
    for (auto* node : nodes)
        if (auto* external = dynamic_cast<te::ExternalPlugin*>(node)) changed = readOutputsAgain(*external) || changed;
    if (changed) reconcileOutputs();
}

std::vector<juce::ValueTree> ProjectSession::outputChannels(const juce::ValueTree& identity) const
{
    std::vector<juce::ValueTree> result;
    if (auto* track = channelOf(identity))
        for (auto* channel : outputChannel::channelsOf(*track)) result.push_back(channel->state);
    return result;
}

juce::ValueTree ProjectSession::outputInstrument(const juce::ValueTree& identity) const
{
    auto* track = channelOf(identity);
    auto* instrumentTrack = track != nullptr ? outputChannel::instrumentOf(*track) : nullptr;
    return instrumentTrack != nullptr ? instrumentTrack->state : juce::ValueTree();
}

juce::String ProjectSession::missingOutput(const juce::ValueTree& identity) const
{
    auto* track = channelOf(identity);
    if (track == nullptr || !outputChannel::is(track->state)) return {};
    const auto missing = "No output " + juce::String(indexOf(*track) + 1);
    auto* owner = outputChannel::instrumentOf(*track);
    auto* instance = outputInstance(*track);
    if (owner == nullptr || instance == nullptr || instance->type == nullptr) return missing;
    auto* node = findNode(*instance->type, track->state[outputChannel::nodeID].toString());
    if (node == nullptr) return missing;
    return !declaresNow(*node) || hasOutput(*node, indexOf(*track)) ? juce::String() : missing;
}

juce::String ProjectSession::outputSource(const juce::ValueTree& identity) const
{
    if (const auto missing = missingOutput(identity); missing.isNotEmpty()) return missing;
    auto* track = channelOf(identity);
    auto* instance = track != nullptr ? outputInstance(*track) : nullptr;
    auto* node = instance != nullptr && instance->type != nullptr ? findNode(*instance->type, track->state[outputChannel::nodeID].toString()) : nullptr;
    if (node == nullptr) return {};
    const auto pins = outputPins(*node);
    const int index = indexOf(*track);
    // An unloaded instrument (frozen, disabled, loading) does not declare its outputs: the number says which.
    return juce::isPositiveAndBelow(index, static_cast<int>(pins.size())) ? pins[static_cast<size_t>(index)].name : "Output " + juce::String(index + 1);
}

te::AudioTrack* ProjectSession::addOutputChannel(te::AudioTrack& track, te::RackType& rack, te::Plugin& node, int index)
{
    const auto pin = outputPins(node)[static_cast<size_t>(index)];
    const int first = addRackOutputs(rack, pin.name);
    if (first < 0) return nullptr;
    cableOutput(rack, node, pin, first);
    auto* channel = insertChannel(pin.name, TrackRole::output);
    if (channel == nullptr) return nullptr;
    auto& history = edit->getUndoManager();
    channel->state.setProperty(outputChannel::nodeID, node.itemID.toString(), &history);
    channel->state.setProperty(outputChannel::indexID, index, &history);
    if (!placeOutputInstance(*channel, rack, first, isInstrumentEnabled(track))) return nullptr;
    // The route the instrument has outside its folder's bus; joining the folder (reconcileOutputs) adds the bus.
    if (auto* destination = track.getOutput().getDestinationTrack(); destination != nullptr && destination->state != masterTrackIdentity())
    {
        auto* audio = dynamic_cast<te::AudioTrack*>(destination);
        if (audio != nullptr) { channel->getOutput().setOutputToTrack(audio); channel->getOutput().updateOutput(); rememberOutputTrack(*channel, audio); }
    }
    if (const auto folderID = track.state[trackFolder::trackProperty].toString(); folderID.isNotEmpty())
    {
        channel->state.setProperty(trackFolder::trackProperty, folderID, &history);
        applyFolderRouting(*channel, folderID, {});
    }
    // Last: from here on the channel belongs to the instrument, for mute, solo and order.
    channel->state.setProperty(outputChannel::instrumentID, track.itemID.toString(), &history);
    return channel;
}

bool ProjectSession::isInstrumentEnabled(te::AudioTrack& track) const
{
    auto* slot = instrumentSlot(&track);
    return slot == nullptr || slot->isEnabled();
}

bool ProjectSession::placeOutputInstance(te::AudioTrack& channel, te::RackType& rack, int first, bool enabled)
{
    // The whole state is built first, so undo and redo handle the instance as one insertion.
    auto state = te::RackInstance::create(rack);
    state.setProperty(outputChannel::instanceID, true, nullptr);
    state.setProperty(te::IDs::enabled, enabled, nullptr);
    for (int side = 0; side < 2; ++side)
        state.appendChild(te::createValueTree(te::IDs::CHANNELMAP, te::IDs::index, side, te::IDs::inputTo, -1, te::IDs::outputFrom, first + side,
                                              te::IDs::inputGain, 0.0f, te::IDs::outputGain, 0.0f), nullptr);
    auto plugin = edit->getPluginCache().createNewPlugin(state);
    if (plugin == nullptr) return false;
    channel.pluginList.insertPlugin(plugin, 0, nullptr);
    return true;
}

// The channel's rack outputs go, and the ones after them move down with the instances that read them.
void ProjectSession::detachOutput(te::AudioTrack& channel)
{
    te::Plugin::Ptr plugin = outputInstance(channel);
    auto* instance = dynamic_cast<te::RackInstance*>(plugin.get());
    if (instance == nullptr) return;
    const te::RackType::Ptr rack = edit->getRackList().getRackTypeForID(te::EditItemID::fromProperty(instance->state, te::IDs::rackType));
    const int first = instance->getOutputMapping(0);
    instance->deleteFromParent();
    if (rack == nullptr || first < 3 || first + 1 >= rack->getOutputNames().size()) return;
    std::vector<Cable> doomed;
    std::vector<te::EditItemID> sources;
    for (const auto* connection : rack->getConnections())
        if (const int pin = connection->destPin.get(); !connection->destID.get().isValid() && (pin == first || pin == first + 1))
        {
            sources.push_back(connection->sourceID.get());
            doomed.push_back({ connection->sourcePin.get(), {}, pin });
        }
    for (size_t i = 0; i < doomed.size(); ++i) rack->removeConnection(sources[i], doomed[i].sourcePin, {}, doomed[i].destPin);
    rack->removeOutput(first + 1);
    rack->removeOutput(first);
    for (auto* track : te::getAudioTracks(*edit))
        if (auto* other = outputInstance(*track); other != nullptr && te::EditItemID::fromProperty(other->state, te::IDs::rackType) == rack->itemID)
            for (int side = 0; side < 2; ++side)
                if (const int pin = other->getOutputMapping(side); pin > first) other->setOutputMapping(side, pin - 2);
}

juce::Result ProjectSession::setInstrumentOutputs(const juce::ValueTree& identity, const std::vector<OutputChoice>& wanted)
{
    const auto now = instrumentOutputs(identity);
    if (now.refusal.isNotEmpty()) return juce::Result::fail(now.refusal);
    std::vector<OutputChoice> added;
    std::vector<juce::ValueTree> removed;
    size_t kept = 0;
    for (const auto& group : now.groups)
        for (const auto& output : group.outputs)
        {
            if (output.locked) continue;
            const OutputChoice choice { group.node, output.index };
            const bool want = std::find(wanted.begin(), wanted.end(), choice) != wanted.end();
            if (want && !output.on && output.unavailable.isNotEmpty()) return juce::Result::fail(output.name + ": " + output.unavailable + ".");
            if (want) ++kept;
            if (want && !output.on) added.push_back(choice);
            if (!want && output.on) removed.push_back(output.channel);
        }
    if (added.empty() && removed.empty()) return juce::Result::ok();
    if (kept > static_cast<size_t>(maximumChannels))
        return juce::Result::fail("An instrument can have up to " + juce::String(maximumChannels) + " output channels.");
    auto result = juce::Result::ok();
    stop();
    runUndoStep("Instrument outputs", [&]
    {
        if (!removed.empty()) result = deleteTracksInTransaction(removed, true);
        auto* track = channelOf(now.track);
        if (result.wasOk() && !added.empty() && instrumentRackOf(*track) == nullptr) result = wrapInstrumentInRack(now.track);
        auto* rack = result.wasOk() ? instrumentRackOf(*track) : nullptr;
        for (const auto& choice : added)
        {
            if (result.failed()) break;
            auto* node = rack != nullptr ? findNode(*rack->type, choice.node) : nullptr;
            if (node == nullptr || addOutputChannel(*track, *rack->type, *node, choice.index) == nullptr)
                result = juce::Result::fail("The output channel could not be created.");
        }
        if (result.wasOk()) reconcileRouting(); // puts the channels in output order, under their instrument
        return result.wasOk();
    });
    edit->updateMuteSoloStatuses();
    edit->restartPlayback();
    if (result.wasOk()) modified = true;
    return result;
}

juce::Result ProjectSession::removeOutputChannels(const std::vector<juce::ValueTree>& identities)
{
    std::vector<juce::ValueTree> channels;
    for (const auto& identity : identities)
        if (auto* track = channelOf(identity); track != nullptr && outputChannel::is(track->state)) channels.push_back(track->state);
    if (channels.empty()) return juce::Result::fail("Select an output channel.");
    edit->getUndoManager().beginNewTransaction(channels.size() == 1 ? "Remove output channel" : "Remove output channels");
    return deleteTracksInTransaction(channels, true);
}

// The tracks a gesture moves: an output channel goes where its instrument goes, never by itself.
juce::Result ProjectSession::withoutOutputs(const std::vector<juce::ValueTree>& identities, std::vector<juce::ValueTree>& movable) const
{
    for (const auto& identity : identities)
    {
        const auto owner = outputInstrument(identity);
        if (role(identity) != TrackRole::output) movable.push_back(identity);
        else if (std::find(identities.begin(), identities.end(), owner) == identities.end())
            return juce::Result::fail(outputStaysMessage);
    }
    return juce::Result::ok();
}

// Every output channel sits right after its instrument, in output order, and in the same folder. Called wherever
// tracks were added, moved or restored; it writes nothing when they already are.
void ProjectSession::gatherOutputs()
{
    const auto all = te::getAudioTracks(*edit);
    if (std::none_of(all.begin(), all.end(), [](auto* track) { return outputChannel::is(track->state); })) return;
    auto& history = edit->getUndoManager();
    for (auto* track : all)
    {
        auto channels = outputChannel::channelsOf(*track);
        if (channels.empty()) continue;
        std::map<juce::String, int> order;
        if (auto* rack = instrumentRackOf(*track); rack != nullptr && rack->type != nullptr)
            for (auto* node : instrumentsIn(*rack->type)) order.emplace(node->itemID.toString(), static_cast<int>(order.size()));
        const auto rank = [&](te::AudioTrack* channel)
        {
            const auto found = order.find(channel->state[outputChannel::nodeID].toString());
            return std::pair(found != order.end() ? found->second : static_cast<int>(order.size()), indexOf(*channel));
        };
        std::stable_sort(channels.begin(), channels.end(), [&](auto* a, auto* b) { return rank(a) < rank(b); });
        const auto folderID = track->state[trackFolder::trackProperty].toString();
        auto* previous = track;
        for (auto* channel : channels)
        {
            if (const auto old = channel->state[trackFolder::trackProperty].toString(); old != folderID)
            {
                if (folderID.isEmpty()) channel->state.removeProperty(trackFolder::trackProperty, &history);
                else channel->state.setProperty(trackFolder::trackProperty, folderID, &history);
                applyFolderRouting(*channel, folderID, old);
            }
            const auto tracks = te::getAudioTracks(*edit);
            if (tracks.indexOf(channel) != tracks.indexOf(previous) + 1) edit->moveTrack(channel, te::TrackInsertPoint(nullptr, previous));
            previous = channel;
        }
    }
}

// A channel whose output was gone plays again when the output returns: its cable may have been dropped meanwhile.
void ProjectSession::reconcileOutputs()
{
    if (edit == nullptr) return;
    for (auto* channel : channelTracks(*edit))
    {
        if (!outputChannel::is(channel->state)) continue;
        auto* instance = outputInstance(*channel);
        if (instance != nullptr && instance->type != nullptr)
            if (auto* external = dynamic_cast<te::ExternalPlugin*>(findNode(*instance->type, channel->state[outputChannel::nodeID].toString())))
                if (auto* processor = external->getAudioPluginInstance())
                    if (const auto now = outputLayout::widths(*processor); !now.empty()) followOutputs(*external, now, now); // cables undo brought back
        const bool lost = static_cast<bool>(channel->state[outputChannel::lostID]);
        if (missingOutput(channel->state).isNotEmpty()) { if (!lost) channel->state.setProperty(outputChannel::lostID, true, nullptr); continue; }
        if (!lost || instance == nullptr || instance->type == nullptr) continue;
        auto* node = findNode(*instance->type, channel->state[outputChannel::nodeID].toString());
        if (node == nullptr || !declaresNow(*node)) continue;
        channel->state.removeProperty(outputChannel::lostID, nullptr);
        if (const int first = instance->getOutputMapping(0); !cabled(*instance->type, first))
            cableOutput(*instance->type, *node, outputPins(*node)[static_cast<size_t>(indexOf(*channel))], first);
    }
}

// An instrument joined the rack: channels whose instrument has left it take the output with the same number.
void ProjectSession::adoptOutputs(te::AudioTrack& track, te::RackType& rack, te::Plugin& node)
{
    juce::String left;
    auto& history = edit->getUndoManager();
    const auto pins = outputPins(node);
    for (auto* channel : outputChannel::channelsOf(track))
    {
        const auto old = channel->state[outputChannel::nodeID].toString();
        if (findNode(rack, old) != nullptr || (left.isNotEmpty() && old != left)) continue;
        left = old;
        channel->state.setProperty(outputChannel::nodeID, node.itemID.toString(), &history);
        auto* instance = outputInstance(*channel);
        const int index = indexOf(*channel);
        if (instance != nullptr && juce::isPositiveAndBelow(index, static_cast<int>(pins.size())) && !cabled(rack, instance->getOutputMapping(0)))
            cableOutput(rack, node, pins[static_cast<size_t>(index)], instance->getOutputMapping(0));
    }
}

// The new instrument takes the old one's place in a rack: its cables, by output number, and its channels.
bool ProjectSession::replaceRackInstrument(te::AudioTrack& track, te::RackType& rack, te::Plugin& old, te::Plugin& replacement)
{
    const auto was = outputPins(old);
    struct Held { int output, side; te::EditItemID dest; int destPin; };
    std::vector<Held> outgoing;
    std::vector<std::pair<te::EditItemID, std::pair<int, int>>> incoming;
    for (const auto* connection : rack.getConnections())
    {
        if (connection->destID.get() == old.itemID) incoming.push_back({ connection->sourceID.get(), { connection->sourcePin.get(), connection->destPin.get() } });
        if (connection->sourceID.get() != old.itemID) continue;
        for (size_t i = 0; i < was.size(); ++i)
            if (const int side = connection->sourcePin.get() - was[i].first; juce::isPositiveAndBelow(side, was[i].count))
                // A mono output feeds both sides of a stereo input: the input's side says which one this is.
                outgoing.push_back({ static_cast<int>(i), was[i].count == 1 ? (connection->destPin.get() - 1) % 2 : side, connection->destID.get(), connection->destPin.get() });
    }
    const auto at = rack.getPluginPosition(rack.getPlugins().indexOf(&old));
    if (old.windowState != nullptr) old.windowState->closeWindowExplicitly();
    const te::Plugin::Ptr keep(&old); // until its cables are moved
    old.deleteFromParent();
    if (!rack.addPlugin(&replacement, at, false)) return false;
    for (const auto& [source, pins] : incoming)
        if (rack.isConnectionLegal(source, pins.first, replacement.itemID, pins.second)) rack.addConnection(source, pins.first, replacement.itemID, pins.second);
    const auto pins = outputPins(replacement);
    for (const auto& cable : outgoing)
        if (cable.output < static_cast<int>(pins.size()))
        {
            const auto& pin = pins[static_cast<size_t>(cable.output)];
            rack.addConnection(replacement.itemID, pin.first + std::min(cable.side, pin.count - 1), cable.dest, cable.destPin);
        }
    adoptOutputs(track, rack, replacement);
    return true;
}

// The rack leaves the Plugin slot with the output channels it feeds, in the caller's undo step.
juce::Result ProjectSession::removeInstrumentRack(te::RackInstance& rack)
{
    std::vector<juce::ValueTree> channels;
    if (auto* owner = dynamic_cast<te::AudioTrack*>(rack.getOwnerTrack()))
        for (auto* channel : outputChannel::channelsOf(*owner)) channels.push_back(channel->state);
    const auto result = channels.empty() ? juce::Result::ok() : deleteTracksInTransaction(channels, true);
    removeRack(*edit, rack);
    return result;
}

// Another rack takes the Plugin slot (a rack preset): each channel moves to it, on the instrument with the same
// place in the rack and the output with the same number.
bool ProjectSession::moveOutputsToRack(te::AudioTrack& track, te::RackType& from, te::RackType& to)
{
    std::vector<juce::String> places;
    for (auto* node : instrumentsIn(from)) places.push_back(node->itemID.toString());
    const auto nodes = instrumentsIn(to);
    for (auto* channel : outputChannel::channelsOf(track))
    {
        te::Plugin::Ptr old = outputInstance(*channel);
        const bool enabled = old == nullptr || old->isEnabled();
        const int first = addRackOutputs(to, channel->getName());
        if (first < 0) return false;
        if (old != nullptr) old->deleteFromParent();
        if (!placeOutputInstance(*channel, to, first, enabled)) return false;
        const auto place = static_cast<size_t>(std::find(places.begin(), places.end(), channel->state[outputChannel::nodeID].toString()) - places.begin());
        auto* node = place < nodes.size() ? nodes[place] : place == places.size() && !nodes.empty() ? nodes.front() : nullptr;
        if (node == nullptr) continue;
        channel->state.setProperty(outputChannel::nodeID, node->itemID.toString(), &edit->getUndoManager());
        const auto pins = outputPins(*node);
        if (const int index = indexOf(*channel); index < static_cast<int>(pins.size())) cableOutput(to, *node, pins[static_cast<size_t>(index)], first);
    }
    return true;
}

bool ProjectSession::outputsCollapsed(const juce::ValueTree& instrumentTrack, bool inMixer) const
{
    return outputsCollapsedState[inMixer ? 1 : 0].count(instrumentTrack[te::IDs::id].toString()) > 0;
}

bool ProjectSession::outputsOpen(const juce::ValueTree& instrumentTrack) const
{
    return !outputsCollapsed(instrumentTrack, false) || !outputsCollapsed(instrumentTrack, true);
}

void ProjectSession::setOutputsCollapsed(const juce::ValueTree& instrumentTrack, bool inMixer, bool collapsed)
{
    // View state only: never dirties the document and never enters undo history.
    auto& state = outputsCollapsedState[inMixer ? 1 : 0];
    if (collapsed) state.insert(instrumentTrack[te::IDs::id].toString());
    else state.erase(instrumentTrack[te::IDs::id].toString());
}
}
