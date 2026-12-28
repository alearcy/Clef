#pragma once
#include <juce_data_structures/juce_data_structures.h>
#include "TrackFolders.h"
#include "TrackRouting.h"

// D83: a disabled track leaves the playback and render graphs and its hosted plugins are unloaded. The state is
// a property on the track, or on a folder definition (it then covers every member, nested folders and the
// folder's bus). Read by the session and by the build-local Tracktion playback TU (ComposerEditNodeBuilder.cpp),
// so it depends on ValueTrees only. Message thread.
namespace composer::trackDisable
{
inline const juce::Identifier property { "composerDisabled" };
// On a hosted plugin's state: the disable unloaded it, so enabling loads it again (and nothing else).
inline const juce::Identifier unloaded { "composerDisableUnloaded" };
inline constexpr const char* message = "Track is disabled. Enable to open plugins.";

inline bool own(const juce::ValueTree& stateOfTrackOrFolder) { return static_cast<bool>(stateOfTrackOrFolder.getProperty(property, false)); }

inline juce::ValueTree folderTree(const juce::ValueTree& edit, const juce::String& id)
{
    if (id.isEmpty()) return {};
    for (auto child : edit.getChildWithName(trackFolder::list))
        if (child.hasType(trackFolder::folder) && child[trackFolder::id].toString() == id) return child;
    return {};
}

// The innermost folder of the chain starting at `id` that is disabled, or an empty string. Bounded: a malformed
// file can never loop.
inline juce::String disablingFolder(const juce::ValueTree& edit, juce::String id)
{
    for (int depth = 0; id.isNotEmpty() && depth < 64; ++depth)
    {
        const auto definition = folderTree(edit, id);
        if (!definition.isValid()) break;
        if (own(definition)) return id;
        id = definition[trackFolder::parent].toString();
    }
    return {};
}

// The folder whose bus this channel is, or an empty string.
inline juce::String folderOfBus(const juce::ValueTree& edit, const juce::ValueTree& track)
{
    const auto trackID = track["id"].toString();
    if (trackID.isEmpty()) return {};
    for (auto child : edit.getChildWithName(trackFolder::list))
        if (child.hasType(trackFolder::folder) && child[trackFolder::bus].toString() == trackID) return child[trackFolder::id].toString();
    return {};
}

// The folder that disables this track (its own folder chain, or the chain of the folder it is the bus of).
inline juce::String byFolder(const juce::ValueTree& edit, const juce::ValueTree& track)
{
    if (const auto bus = folderOfBus(edit, track); bus.isNotEmpty())
        if (const auto found = disablingFolder(edit, bus); found.isNotEmpty()) return found;
    return disablingFolder(edit, track[trackFolder::trackProperty].toString());
}

inline bool effective(const juce::ValueTree& edit, const juce::ValueTree& track)
{
    if (own(track) || byFolder(edit, track).isNotEmpty()) return true;
    // D150: an instrument's output channels are disabled with it.
    const auto instrument = outputChannel::instrumentState(edit, track);
    return instrument.isValid() && (own(instrument) || byFolder(edit, instrument).isNotEmpty());
}
}
