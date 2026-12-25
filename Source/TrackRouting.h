#pragma once
#include <juce_data_structures/juce_data_structures.h>

namespace composer
{
// Track roles are Tracktion track-state properties, so role changes persist with the
// document, participate in undo and never live in a parallel model.
namespace trackRole
{
inline constexpr const char* property = "composerTrackRole";
inline constexpr const char* hybridValue = "hybrid";
inline constexpr const char* fxValue = "fx";
inline constexpr const char* busValue = "bus";
// D29: the master is one channel role like the others, so its identity, plugin chain and
// undo history stay in the same Tracktion state as every other channel.
inline constexpr const char* masterValue = "master";
// D150: a further audio output of the instrument of another track (Source/OutputChannels.h).
inline constexpr const char* outputValue = "output";

enum class Role { hybrid, fx, bus, master, output };

inline Role read(const juce::ValueTree& trackState)
{
    const auto value = trackState[property].toString();
    if (value == fxValue) return Role::fx;
    if (value == busValue) return Role::bus;
    if (value == masterValue) return Role::master;
    if (value == outputValue) return Role::output;
    // Absent or unknown values keep every older project on the established hybrid track.
    return Role::hybrid;
}

inline juce::String toString(Role role)
{
    if (role == Role::fx) return fxValue;
    if (role == Role::bus) return busValue;
    if (role == Role::master) return masterValue;
    if (role == Role::output) return outputValue;
    return hybridValue;
}

// Short header label; distinct per role, so hybrid tracks never look like aux channels.
inline juce::String label(Role role)
{
    if (role == Role::fx) return "FX";
    if (role == Role::bus) return "BUS";
    if (role == Role::master) return "MASTER";
    if (role == Role::output) return "OUT";
    return {};
}

// Clip lanes belong to hybrid tracks only; MIDI and instruments to MIDI tracks only (trackKind::isMidi).
inline bool acceptsClips(Role role) { return role == Role::hybrid; }
// Tracks and instrument output channels show their track colour; FX returns, buses and the master their role's.
inline bool usesTrackColour(Role role) { return role == Role::hybrid || role == Role::output; }
// FX returns feed from sends only: a send from a return would close an audio loop.
// The master ends the signal path, so it never sends either.
inline bool acceptsSends(Role role) { return role != Role::fx && role != Role::master; }

// Pinned channels stay in an always-visible strip at the bottom of the arrangement instead of
// scrolling with the musical channels. Their order is fixed by role: bus, then FX, then master.
inline bool isPinned(Role role) { return role == Role::fx || role == Role::bus || role == Role::master; }

inline int pinnedRank(Role role)
{
    if (role == Role::bus) return 0;
    if (role == Role::fx) return 1;
    if (role == Role::master) return 2;
    return -1;
}
}

// D150: the instrument track an output channel belongs to, by its ID; an invalid tree for every other track.
namespace outputChannel
{
inline const juce::Identifier instrumentID { "composerOutputOf" };

inline juce::ValueTree instrumentState(const juce::ValueTree& edit, const juce::ValueTree& track)
{
    if (trackRole::read(track) != trackRole::Role::output) return {};
    const auto id = track[instrumentID].toString();
    for (auto child : edit) if (child.hasType("TRACK") && child["id"].toString() == id) return child;
    return {};
}
}

// D100: a hybrid-role track is a MIDI track (instrument slot, MIDI input, MIDI and audio parts) or an
// audio track (audio input, audio parts only). The kind is chosen at creation, saved in the track state
// and never converted; an older track without it is assigned one at open (ProjectSession::assignTrackKinds).
namespace trackKind
{
inline constexpr const char* property = "composerTrackKind";
inline constexpr const char* midiValue = "midi";
inline constexpr const char* audioValue = "audio";

enum class Kind { midi, audio };

inline Kind read(const juce::ValueTree& trackState)
{
    return trackState[property].toString() == audioValue ? Kind::audio : Kind::midi;
}
inline juce::String toString(Kind kind) { return kind == Kind::audio ? audioValue : midiValue; }
inline juce::String label(Kind kind) { return kind == Kind::audio ? "Audio" : "MIDI"; }
// An audio track: hybrid role, audio kind. FX, bus and master channels are neither kind.
inline bool isAudio(const juce::ValueTree& trackState)
{
    return trackRole::read(trackState) == trackRole::Role::hybrid && read(trackState) == Kind::audio;
}
// A MIDI track: hybrid role, MIDI kind. Only it takes an instrument, MIDI input, MIDI monitoring and MIDI parts.
inline bool isMidi(const juce::ValueTree& trackState)
{
    return trackRole::read(trackState) == trackRole::Role::hybrid && read(trackState) == Kind::midi;
}
// The reasons shown when an audio track refuses MIDI material.
inline constexpr const char* midiPartRefusal = "Audio tracks hold audio parts only.";
inline constexpr const char* instrumentRefusal = "Audio tracks take audio effects only.";
inline constexpr const char* midiInputRefusal = "Audio tracks take an audio input only.";
inline constexpr const char* audioInputRefusal = "MIDI tracks take a MIDI input only.";
}

// An aux send is pre-fader when it sits before the track's VolumeAndPan plugin in the
// serial chain and post-fader when it sits after it. Placement is the model, so the
// setting survives save/reopen with no extra state.
namespace outputTrack
{
// Tracktion saves a track-to-track output as "track N", where N is the channel's ordinal
// position. That ordinal shifts whenever a channel is inserted, moved or deleted, so the app
// records the destination channel's identity as well and re-resolves the route after structural
// changes. The property lives in the track state: it persists, undoes and needs no second model.
inline constexpr const char* property = "composerOutputTrack";
}
namespace sendPosition
{
enum class Type { preFader, postFader };
inline juce::String label(Type type) { return type == Type::preFader ? "Pre-fader" : "Post-fader"; }
}
// D127: a hidden summing bus that feeds a track's audio input carries the sidechain tag with this prefix and the
// receiving track's item ID.
namespace inputBus
{
inline constexpr const char* prefix = "input:";
}
// D58: Tracktion takes one sidechain source per plugin, so a plugin fed by several sources owns a
// hidden summing bus. The bus track and the sources' aux sends into it carry the plugin's item ID
// in this property; the tag is the whole link model, so it saves, undoes and reopens with the edit.
namespace sidechain
{
inline constexpr const char* property = "composerSidechainFor";
inline bool tagged(const juce::ValueTree& state)
{
    // Asked of every track on every track lookup: the identifier is pooled once, not on each call.
    static const juce::Identifier id(property);
    return state.hasProperty(id);
}
}
}
