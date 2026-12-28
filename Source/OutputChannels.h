#pragma once
#include <juce_data_structures/juce_data_structures.h>
#include "TrackRouting.h"
#include <vector>

// D150: an output channel is an audio track of role `output` holding a second instance of its instrument's rack,
// which reads its own pair of rack outputs. The links are track properties, so they persist, take part in undo
// and are remapped with the document's IDs. Read by the session and by the build-local Tracktion TUs (audibility
// in tracktion_AudioTrack.cpp, the mute state of the track graph), which include it after the engine header.
// Message thread.
namespace composer::outputChannel
{
// instrumentID, the instrument track, is in TrackRouting.h.
inline const juce::Identifier nodeID { "composerOutputNode" };       // the instrument's node in the rack
inline const juce::Identifier indexID { "composerOutputIndex" };     // which of the instrument's outputs, from 0
inline const juce::Identifier lostID { "composerOutputLost" };       // the instrument has not declared it since
// Only while a render plays this channel by itself: it is heard although its instrument track is muted.
inline const juce::Identifier aloneID { "composerOutputAlone" };
// On the rack instance of an output channel.
inline const juce::Identifier instanceID { "composerOutputInstance" };

inline bool is(const juce::ValueTree& track) { return trackRole::read(track) == trackRole::Role::output; }

inline tracktion::AudioTrack* trackWithID(const tracktion::Edit& edit, const juce::String& id)
{
    if (id.isNotEmpty())
        for (auto* track : tracktion::getAudioTracks(edit))
            if (track->itemID.toString() == id) return track;
    return nullptr;
}

// The instrument track of an output channel; null for every other track.
inline tracktion::AudioTrack* instrumentOf(const tracktion::AudioTrack& track)
{
    return is(track.state) ? trackWithID(track.edit, track.state[instrumentID].toString()) : nullptr;
}

// The output channels of an instrument track, in track order.
inline std::vector<tracktion::AudioTrack*> channelsOf(const tracktion::AudioTrack& instrument)
{
    std::vector<tracktion::AudioTrack*> result;
    if (is(instrument.state)) return result;
    const auto id = instrument.itemID.toString();
    for (auto* track : tracktion::getAudioTracks(instrument.edit))
        if (is(track->state) && track->state[instrumentID].toString() == id) result.push_back(track);
    return result;
}

// Mute and solo on the instrument track act on the whole instrument; each output channel also has its own.
inline bool audible(const tracktion::AudioTrack& channel, const tracktion::AudioTrack& instrument, bool anySolo)
{
    if (channel.isMuted(true)) return false;
    if (instrument.isMuted(false) && !static_cast<bool>(channel.state[aloneID])) return false;
    return !anySolo || channel.isSolo(true) || channel.isSoloIsolate(true) || instrument.isSolo(false) || instrument.isSoloIsolate(false);
}
}
