#include "ProjectSessionHelpers.h"
#include "ProjectSessionRackHelpers.h"

// D151: linked MIDI tracks. A linked track's Plugin slot holds a link node (LinkedTracks.h) that names the instrument
// track, the instrument and the channel; the playback graph carries what reaches it to that instrument. Every change
// here is one undo step. Message thread only.
namespace composer
{
namespace
{
constexpr const char* recordingMessage = "Stop recording before linking tracks.";

bool holdsAudio(te::AudioTrack& track)
{
    const auto& clips = track.getClips();
    return std::any_of(clips.begin(), clips.end(), [](auto* clip) { return dynamic_cast<te::AudioClipBase*>(clip) != nullptr; });
}

// The channels an instrument is already played on: by the other linked tracks, and by the parts of its own track.
void readChannels(ProjectSession::LinkTarget& target, te::AudioTrack& track, const te::AudioTrack* except)
{
    const auto take = [&](int channel, const juce::String& name)
    { if (auto& holder = target.channels[static_cast<size_t>(juce::jlimit(1, 16, channel) - 1)]; holder.isEmpty()) holder = name; };
    for (auto* linked : linkedTrack::tracksOf(track))
        if (const auto link = linkedTrack::linkOf(*linked); linked != except && link.instrument == target.node)
        {
            target.playedBy.add(linked->getName());
            take(link.channel, linked->getName());
        }
    for (auto* clip : track.getClips())
        if (auto* midi = dynamic_cast<te::MidiClip*>(clip)) take(midi->getMidiChannel().getChannelNumber(), track.getName());
    target.free = static_cast<int>(std::count_if(target.channels.begin(), target.channels.end(), [](const auto& name) { return name.isEmpty(); }));
    target.firstFree = 0;
    for (int n = 16; n > 0; --n) if (target.channels[static_cast<size_t>(n - 1)].isEmpty()) target.firstFree = n;
}
}

std::optional<ProjectSession::TrackLink> ProjectSession::trackLink(const juce::ValueTree& identity) const
{
    auto* track = channelOf(identity);
    const auto link = track != nullptr ? linkedTrack::linkOf(*track) : linkedTrack::Link();
    if (!link) return std::nullopt;
    TrackLink result;
    result.channel = link.channel;
    result.node = link.instrument;
    const auto choose = juce::String(" Choose another instrument.");
    auto* owner = linkedTrack::trackOf(*edit, link);
    if (owner == nullptr)
    {
        result.trackName = link.node->state[rackNode::linkNameID].toString();
        result.problem = (result.trackName.isEmpty() ? juce::String("The instrument") : result.trackName) + " no longer exists." + choose;
        return result;
    }
    result.track = owner->state;
    result.trackName = owner->getName();
    auto* instrument = linkedTrack::instrumentOf(*edit, link);
    if (instrument == nullptr) { result.problem = result.trackName + " has no instrument." + choose; return result; }
    result.instrumentName = instrument->getName();
    auto* external = dynamic_cast<te::ExternalPlugin*>(instrument);
    // A frozen or disabled instrument is unloaded on purpose.
    if (instrument->isMissing() && (external == nullptr || external->isProcessingEnabled())) result.problem = result.instrumentName + " is missing on " + result.trackName + "." + choose;
    else if (external != nullptr && external->isDisabled()) result.problem = quarantineMessage(result.instrumentName, quarantine->reason(external->getIdentifierString()));
    result.waiting = linkedTrack::anySoloed(*owner) && !linkedTrack::notesSoloed(*track) && !linkedTrack::wholeSoloed(*owner);
    if (trackDisabled(owner->state)) result.silence = result.trackName + " disabled";
    else if (owner->isMuted(true)) result.silence = result.trackName + " muted";
    else if (const auto* bus = linkedTrack::mutedBy(*track)) result.silence = bus->getName() + " muted";
    return result;
}

bool ProjectSession::isLinkedTrack(const juce::ValueTree& identity) const
{
    auto* track = channelOf(identity);
    return track != nullptr && linkedTrack::linkOf(*track);
}

std::vector<ProjectSession::LinkTarget> ProjectSession::linkTargets(const juce::ValueTree& identity) const
{
    std::vector<LinkTarget> result;
    auto* player = channelOf(identity);
    for (auto* track : channelTracks(*edit))
    {
        if (track == player || !trackKind::isMidi(track->state) || linkedTrack::linkOf(*track)) continue;
        for (auto* instrument : linkedTrack::instrumentsOf(*track))
        {
            LinkTarget target;
            target.track = track->state;
            target.node = instrument->itemID.toString();
            target.trackName = track->getName();
            target.instrumentName = instrument->getName();
            readChannels(target, *track, player);
            if (trackFrozen(track->state)) target.refusal = target.trackName + " is frozen. Unfreeze it first.";
            else if (player != nullptr && channelReaches(*track, *player))
                target.refusal = target.trackName + " feeds a sidechain on " + player->getName() + ": it would play itself.";
            result.push_back(std::move(target));
        }
    }
    return result;
}

juce::String ProjectSession::linkRefusal(const juce::ValueTree& identity) const
{
    auto* track = channelOf(identity);
    if (track == nullptr) return "Track no longer exists.";
    if (!trackKind::isMidi(track->state)) return "Only MIDI tracks play another track's instrument.";
    if (isRecording()) return recordingMessage;
    if (pendingInstrument) return "An instrument is still loading.";
    if (trackDisabled(identity)) return trackDisable::message;
    if (trackFrozen(identity)) return frozenMessage;
    if (holdsAudio(*track) || (audioImportPlan && audioImportPlan->track == identity)) return track->getName() + " has audio parts. " + linkedAudioMessage;
    return {};
}

juce::String ProjectSession::addLinkedRefusal(const juce::ValueTree& identity) const
{
    const auto owner = outputInstrument(identity);
    auto* track = channelOf(owner.isValid() ? owner : identity);
    if (track == nullptr) return "Track no longer exists.";
    if (linkedTrack::linkOf(*track)) return "This track plays the instrument of another track. Add linked tracks from there.";
    const auto instruments = linkedTrack::instrumentsOf(*track);
    if (!trackKind::isMidi(track->state) || instruments.empty()) return "Load an instrument first.";
    if (isRecording()) return recordingMessage;
    if (pendingInstrument) return "An instrument is still loading.";
    if (trackDisabled(track->state)) return trackDisable::message;
    if (trackFrozen(track->state)) return frozenMessage;
    for (auto* instrument : instruments)
    {
        LinkTarget target;
        target.node = instrument->itemID.toString();
        readChannels(target, *track, nullptr);
        if (target.free > 0) return {};
    }
    return "All 16 channels of " + track->getName() + " are taken.";
}

std::vector<juce::ValueTree> ProjectSession::linkedTracks(const juce::ValueTree& identity) const
{
    std::vector<juce::ValueTree> result;
    if (auto* track = channelOf(identity))
        for (auto* linked : linkedTrack::tracksOf(*track)) result.push_back(linked->state);
    return result;
}

// What fed the node in its rack, for whatever takes its place.
std::vector<std::pair<te::EditItemID, int>> ProjectSession::removeLinkNode(te::AudioTrack& track)
{
    std::vector<std::pair<te::EditItemID, int>> fed;
    const te::Plugin::Ptr node = linkedTrack::linkOf(track).node;
    if (node == nullptr) return fed;
    auto* rack = instrumentRackOf(track);
    if (rack == nullptr || rack->type == nullptr) { node->deleteFromParent(); return fed; }
    for (const auto* connection : rack->type->getConnections())
        if (connection->destID.get() == node->itemID) fed.push_back({ connection->sourceID.get(), connection->sourcePin.get() });
    deleteNode(*rack->type, *node);
    return fed;
}

juce::Result ProjectSession::placeLink(te::AudioTrack& track, te::AudioTrack& owner, const juce::String& instrument, int channel)
{
    auto& history = edit->getUndoManager();
    if (const auto link = linkedTrack::linkOf(track))
    {
        link.node->state.setProperty(rackNode::linkTrackID, owner.itemID.toString(), &history);
        link.node->state.setProperty(rackNode::linkInstrumentID, instrument, &history);
        link.node->state.setProperty(rackNode::linkChannelID, channel, &history);
        link.node->state.removeProperty(rackNode::linkNameID, &history);
        return juce::Result::ok();
    }
    const te::Plugin::Ptr node = edit->getPluginCache().createNewPlugin(te::createValueTree(te::IDs::PLUGIN, te::IDs::type, rackNode::linkType,
        rackNode::linkTrackID, owner.itemID.toString(), rackNode::linkInstrumentID, instrument, rackNode::linkChannelID, channel));
    if (node == nullptr) return juce::Result::fail("The track could not be linked.");
    // Its own instruments go, with their output channels (D150); the MIDI nodes of its rack stay.
    std::vector<juce::ValueTree> channels;
    for (auto* output : outputChannel::channelsOf(track)) channels.push_back(output->state);
    if (!channels.empty())
        if (const auto removed = deleteTracksInTransaction(channels, true); removed.failed()) return removed;
    std::vector<te::Plugin::Ptr> instruments;
    for (auto* plugin : linkedTrack::instrumentsOf(track)) instruments.push_back(plugin);
    for (auto& plugin : instruments) if (plugin->windowState != nullptr) plugin->windowState->closeWindowExplicitly();
    auto* rack = instrumentRackOf(track);
    if (rack != nullptr && rack->type->getPlugins().size() <= static_cast<int>(instruments.size())) { removeRack(*edit, *rack); rack = nullptr; }
    if (rack == nullptr)
    {
        for (auto& plugin : instruments) if (plugin->getOwnerTrack() == &track) plugin->deleteFromParent();
        track.pluginList.insertPlugin(node, 0, nullptr);
    }
    else
    {
        auto& type = *rack->type;
        std::vector<std::pair<te::EditItemID, int>> fed;
        juce::Point<float> at { -1.0f, -1.0f };
        for (auto& plugin : instruments)
        {
            if (at.x < 0) at = type.getPluginPosition(type.getPlugins().indexOf(plugin.get()));
            for (const auto* connection : type.getConnections())
                if (connection->destID.get() == plugin->itemID && connection->destPin.get() == 0)
                    if (const std::pair source { connection->sourceID.get(), connection->sourcePin.get() }; std::find(fed.begin(), fed.end(), source) == fed.end())
                        fed.push_back(source);
        }
        for (auto& plugin : instruments) deleteNode(type, *plugin);
        if (!addToInstrumentRack(type, *node, at)) return juce::Result::fail("The track could not be linked.");
        if (!fed.empty())
        {
            std::vector<std::pair<te::EditItemID, int>> given;
            for (const auto* connection : type.getConnections())
                if (connection->destID.get() == node->itemID) given.push_back({ connection->sourceID.get(), connection->sourcePin.get() });
            for (const auto& [source, pin] : given) type.removeConnection(source, pin, node->itemID, 0);
            for (const auto& [source, pin] : fed) type.addConnection(source, pin, node->itemID, 0);
        }
    }
    if (midiRoute(track).isNotEmpty()) routeToMainOutput(track);
    pruneSidechains();
    return juce::Result::ok();
}

juce::Result ProjectSession::linkTrack(const juce::ValueTree& identity, const juce::ValueTree& instrumentTrack, const juce::String& node, int channel)
{
    if (const auto refusal = linkRefusal(identity); refusal.isNotEmpty()) return juce::Result::fail(refusal);
    if (channel < 1 || channel > 16) return juce::Result::fail("Choose a MIDI channel from 1 to 16.");
    const auto targets = linkTargets(identity);
    const auto target = std::find_if(targets.begin(), targets.end(), [&](const auto& t) { return t.track == instrumentTrack && t.node == node; });
    if (target == targets.end()) return juce::Result::fail("That instrument no longer exists.");
    if (target->refusal.isNotEmpty()) return juce::Result::fail(target->refusal);
    auto* track = channelOf(identity);
    if (const auto link = linkedTrack::linkOf(*track); link && link.track == instrumentTrack[te::IDs::id].toString() && link.instrument == node && link.channel == channel)
        return juce::Result::ok();
    stop();
    auto result = juce::Result::ok();
    runUndoStep("Play another track's instrument", [&] { result = placeLink(*track, *channelOf(instrumentTrack), node, channel); return result.wasOk(); });
    edit->updateMuteSoloStatuses();
    edit->restartPlayback();
    if (result.wasOk()) modified = true;
    return result;
}

juce::Result ProjectSession::setLinkedChannel(const juce::ValueTree& identity, int channel)
{
    auto* track = channelOf(identity);
    const auto link = track != nullptr ? linkedTrack::linkOf(*track) : linkedTrack::Link();
    if (!link) return juce::Result::fail("This track does not play another track's instrument.");
    if (const auto refusal = linkRefusal(identity); refusal.isNotEmpty()) return juce::Result::fail(refusal);
    if (channel < 1 || channel > 16) return juce::Result::fail("Choose a MIDI channel from 1 to 16.");
    if (channel == link.channel) return juce::Result::ok();
    // Playback goes on: the notes held on the old channel are released there.
    runUndoStep("Linked MIDI channel", [&] { link.node->state.setProperty(rackNode::linkChannelID, channel, &edit->getUndoManager()); return true; });
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::unlinkInstrument(const juce::ValueTree& identity)
{
    auto* track = channelOf(identity);
    if (track == nullptr || !linkedTrack::linkOf(*track)) return juce::Result::fail("This track does not play another track's instrument.");
    if (const auto refusal = linkRefusal(identity); refusal.isNotEmpty()) return juce::Result::fail(refusal);
    stop();
    runUndoStep("Unlink instrument", [&]
    {
        removeLinkNode(*track);
        // A rack that only held the link goes with it; one with MIDI nodes stays.
        if (auto* rack = instrumentRackOf(*track); rack != nullptr && rackIsEmpty(rack->type->itemID.toString())) removeRack(*edit, *rack);
        pruneSidechains();
        return true;
    });
    edit->updateMuteSoloStatuses();
    edit->restartPlayback();
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::addLinkedTracks(const juce::ValueTree& identity, const juce::String& node, int count, std::vector<juce::ValueTree>* created)
{
    if (const auto refusal = addLinkedRefusal(identity); refusal.isNotEmpty()) return juce::Result::fail(refusal);
    const auto instrumentOfChannel = outputInstrument(identity);
    auto* owner = channelOf(instrumentOfChannel.isValid() ? instrumentOfChannel : identity);
    LinkTarget target;
    target.node = node;
    const auto instruments = linkedTrack::instrumentsOf(*owner);
    if (std::none_of(instruments.begin(), instruments.end(), [&](auto* plugin) { return plugin->itemID.toString() == node; }))
        return juce::Result::fail("That instrument no longer exists.");
    readChannels(target, *owner, nullptr);
    if (count < 1 || count > target.free)
        return juce::Result::fail(target.free == 1 ? juce::String("Only 1 channel is free.") : "Only " + juce::String(target.free) + " channels are free.");
    stop();
    auto result = juce::Result::ok();
    std::vector<juce::ValueTree> made;
    runUndoStep(count == 1 ? "Add linked MIDI track" : "Add linked MIDI tracks", [&]
    {
        const auto folderID = owner->state[trackFolder::trackProperty].toString();
        for (int channel = 1; channel <= 16 && static_cast<int>(made.size()) < count; ++channel)
        {
            if (target.channels[static_cast<size_t>(channel - 1)].isNotEmpty()) continue;
            // Below the instrument, its output rows and the linked tracks that already follow them.
            const auto all = channelTracks(*edit);
            int at = all.indexOf(owner) + 1;
            while (at < all.size() && (outputChannel::instrumentOf(*all[at]) == owner || linkedTrack::linkOf(*all[at]).track == owner->itemID.toString())) ++at;
            auto* track = insertChannel(owner->getName() + " Ch " + juce::String(channel), TrackRole::hybrid, owner->getColour());
            if (track == nullptr) { result = juce::Result::fail("Unable to create the track."); return false; }
            placeNewChannel(*track, at, folderID);
            if (result = placeLink(*track, *owner, node, channel); result.failed()) return false;
            made.push_back(track->state);
        }
        setActiveTrack(made.front());
        return true;
    });
    edit->updateMuteSoloStatuses();
    edit->restartPlayback();
    if (result.failed()) return result;
    modified = true;
    if (created != nullptr) *created = made;
    return result;
}

// Links whose instrument has left the track follow the one that joined, else the one in the same place.
void ProjectSession::adoptLinks(te::AudioTrack& track, te::Plugin* joined, const std::vector<juce::String>& placesBefore)
{
    const auto instruments = linkedTrack::instrumentsOf(track);
    if (joined == nullptr && instruments.empty()) return;
    for (auto* linked : linkedTrack::tracksOf(track))
    {
        const auto link = linkedTrack::linkOf(*linked);
        if (std::any_of(instruments.begin(), instruments.end(), [&](auto* plugin) { return plugin->itemID.toString() == link.instrument; })) continue;
        const auto place = static_cast<size_t>(std::find(placesBefore.begin(), placesBefore.end(), link.instrument) - placesBefore.begin());
        const auto* heir = joined != nullptr ? joined : instruments[place < instruments.size() ? place : 0];
        link.node->state.setProperty(rackNode::linkInstrumentID, heir->itemID.toString(), &edit->getUndoManager());
    }
}
}
