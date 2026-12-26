#pragma once
#include "OutputChannels.h"
#include "RackMidiNodes.h"
#include "TrackDisable.h"
#include <map>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <vector>

// D151: a linked track is a MIDI track that plays the instrument of another track. Its Plugin slot holds a link node
// (rackNode::LinkNode), on the track or inside its own instrument rack after its MIDI nodes; the node's state names
// the instrument track, the instrument and the channel, so the link persists, takes part in undo and is remapped with
// the document's IDs. The playback graph carries what reaches the node to the instrument (Source/LinkedMidiNodes.h).
// Read by the session and by the build-local Tracktion TUs, after the engine header. Message thread.
namespace composer::linkedTrack
{
namespace te = tracktion;

struct Link { te::Plugin* node = nullptr; juce::String track, instrument; int channel = 1; explicit operator bool() const { return node != nullptr; } };

inline bool isNode(const te::Plugin& plugin) { return plugin.state[te::IDs::type].toString() == rackNode::linkType; }

// The plugins a track's Plugin slot holds: a plugin by itself, or the nodes of its instrument rack.
template <typename Visit> void eachInSlot(const te::AudioTrack& track, Visit&& visit)
{
    for (auto* plugin : track.pluginList)
    {
        if (auto* rack = dynamic_cast<te::RackInstance*>(plugin))
        {
            if (rack->type != nullptr && static_cast<bool>(rack->state["composerInstrument"]))
                for (auto* node : rack->type->getPlugins()) visit(*node);
        }
        else visit(*plugin);
    }
}

inline Link linkOf(const te::AudioTrack& track)
{
    Link link;
    if (!trackKind::isMidi(track.state)) return link;
    eachInSlot(track, [&](te::Plugin& plugin)
    {
        if (link || !isNode(plugin)) return;
        link = { &plugin, plugin.state[rackNode::linkTrackID].toString(), plugin.state[rackNode::linkInstrumentID].toString(),
                 juce::jlimit(1, 16, static_cast<int>(plugin.state.getProperty(rackNode::linkChannelID, 1))) };
    });
    return link;
}

// The instruments in a track's Plugin slot, in rack order.
inline std::vector<te::Plugin*> instrumentsOf(const te::AudioTrack& track)
{
    std::vector<te::Plugin*> result;
    eachInSlot(track, [&](te::Plugin& plugin) { if (plugin.isSynth()) result.push_back(&plugin); });
    return result;
}

// The instrument tracks and instruments a track can play: null when the link leads nowhere.
inline te::AudioTrack* trackOf(const te::Edit& edit, const Link& link) { return link ? outputChannel::trackWithID(edit, link.track) : nullptr; }
inline te::Plugin* instrumentOf(const te::Edit& edit, const Link& link)
{
    if (auto* track = trackOf(edit, link))
        for (auto* plugin : instrumentsOf(*track)) if (plugin->itemID.toString() == link.instrument) return plugin;
    return nullptr;
}

// The tracks linked to an instrument track, in track order.
inline std::vector<te::AudioTrack*> tracksOf(const te::AudioTrack& instrument)
{
    std::vector<te::AudioTrack*> result;
    const auto id = instrument.itemID.toString();
    for (auto* track : te::getAudioTracks(instrument.edit))
        if (track != &instrument)
            if (const auto link = linkOf(*track); link && link.track == id) result.push_back(track);
    return result;
}

// The ID a linked track's messages carry to the instrument: stable from one graph to the next, and never one of
// Tracktion's own, which count up from 1.
inline std::uint32_t sourceID(const te::Plugin& node) { return 0x80000000u | static_cast<std::uint32_t>(node.itemID.getRawID() & 0x7fffffffu); }

// Every instrument some enabled track is linked to, by its item ID, with the sources that play it. Built once per graph.
using Index = std::map<std::uint64_t, std::vector<std::uint32_t>>;
inline Index index(te::Edit& edit)
{
    Index result;
    for (auto* track : te::getAudioTracks(edit))
        if (const auto link = linkOf(*track); link && link.instrument.isNotEmpty() && !trackDisable::effective(edit.state, track->state))
            result[te::EditItemID::fromString(link.instrument).getRawID()].push_back(sourceID(*link.node));
    return result;
}

inline bool soloed(const te::Track& track) { return track.isSolo(true) || track.isSoloIsolate(true); }

// A bus folder is muted and soloed on its bus, where a linked track has no sound to stop: the folder acts on its notes.
template <typename Is> const te::AudioTrack* folderBus(const te::AudioTrack& track, Is&& is)
{
    auto id = track.state[trackFolder::trackProperty].toString();
    for (int depth = 0; id.isNotEmpty() && depth < 64; ++depth)
    {
        const auto folder = trackDisable::folderTree(track.edit.state, id);
        if (const auto* bus = outputChannel::trackWithID(track.edit, folder[trackFolder::bus].toString()); bus != nullptr && is(*bus)) return bus;
        id = folder[trackFolder::parent].toString();
    }
    return nullptr;
}
inline const te::AudioTrack* mutedBy(const te::AudioTrack& linked) { return folderBus(linked, [](const auto& bus) { return bus.isMuted(true); }); }
inline bool notesSoloed(const te::AudioTrack& linked) { return soloed(linked) || folderBus(linked, [](const auto& bus) { return soloed(bus); }) != nullptr; }

inline bool anySoloed(const te::AudioTrack& instrument)
{
    const auto id = instrument.itemID.toString();
    for (auto* track : te::getAudioTracks(instrument.edit))
        if (track != &instrument)
            if (const auto link = linkOf(*track); link && link.track == id && notesSoloed(*track)) return true;
    return false;
}

inline bool wholeSoloed(const te::AudioTrack& instrument)
{
    if (soloed(instrument)) return true;
    const auto channels = outputChannel::channelsOf(instrument);
    return std::any_of(channels.begin(), channels.end(), [](auto* channel) { return soloed(*channel); });
}

// Whether an instrument track plays its own parts and live notes: not while only tracks linked to it are soloed,
// although it is heard. The slot is read by the audio thread, and follows every change of mute and solo.
class OwnNotes
{
public:
    using Slot = std::shared_ptr<std::atomic<bool>>;
    static Slot slotFor(const te::AudioTrack& track)
    {
        const std::scoped_lock hold(mutex());
        auto& weak = slots()[&track];
        auto slot = weak.lock();
        if (slot == nullptr)
        {
            std::erase_if(slots(), [&](const auto& entry) { return entry.first != &track && entry.second.expired(); });
            slot = std::make_shared<std::atomic<bool>>(played(track, track.edit.areAnyTracksSolo()));
            slots()[&track] = slot;
        }
        return slot;
    }
    static void update(const te::AudioTrack& track, bool anySolo)
    {
        Slot slot;
        {
            const std::scoped_lock hold(mutex());
            if (const auto found = slots().find(&track); found != slots().end()) slot = found->second.lock();
        }
        if (slot != nullptr) slot->store(played(track, anySolo), std::memory_order_release);
    }
private:
    static bool played(const te::AudioTrack& track, bool anySolo) { return !anySolo || wholeSoloed(track) || !anySoloed(track); }
    static std::mutex& mutex() { static std::mutex m; return m; }
    static std::unordered_map<const void*, std::weak_ptr<std::atomic<bool>>>& slots()
    { static std::unordered_map<const void*, std::weak_ptr<std::atomic<bool>>> all; return all; }
};

// Mute and solo of the tracks around an instrument; nothing for a track Tracktion decides by itself.
inline std::optional<bool> audible(const te::AudioTrack& track, bool anySolo)
{
    if (auto* instrument = outputChannel::instrumentOf(track))
        return outputChannel::audible(track, *instrument, anySolo && !anySoloed(*instrument));
    if (const auto link = linkOf(track))
    {
        auto* instrument = trackOf(track.edit, link);
        if (instrument == nullptr || track.isMuted(true) || mutedBy(track) != nullptr) return false;
        if (instrument->isMuted(true))
        {
            // A render mutes the instrument track it does not print, and still plays its chosen channels.
            const auto channels = outputChannel::channelsOf(*instrument);
            if (std::none_of(channels.begin(), channels.end(), [](auto* c) { return static_cast<bool>(c->state[outputChannel::aloneID]) && !c->isMuted(true); }))
                return false;
        }
        return !anySolo || notesSoloed(track) || wholeSoloed(*instrument);
    }
    OwnNotes::update(track, anySolo);
    if (anySolo && anySoloed(track)) return !track.isMuted(true);
    return {};
}
}
