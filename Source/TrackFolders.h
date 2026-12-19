#pragma once
#include <juce_data_structures/juce_data_structures.h>

namespace composer::trackFolder
{
// Folder definitions live in the Tracktion edit state, so names, colours, membership and
// bus conversion all persist and undo with the document. Collapse is view state and never
// touches the edit.
inline const juce::Identifier list { "composerFolders" }, folder { "FOLDER" };
inline const juce::Identifier id { "id" }, name { "name" }, colour { "colour" },
                               bus { "bus" }, parent { "parent" }, beforeTrack { "beforeTrack" };
// Saved child outputs for bus conversion, keyed by the Tracktion track id.
inline const juce::Identifier routes { "ORIGINALROUTES" }, route { "TRACKROUTE" },
                               routeTrack { "track" }, routeOutput { "output" };
// A saved route that pointed at a channel is stored as this prefix plus the channel's id, because
// Tracktion's own "track N" device name is a position that shifts when channels are inserted.
inline constexpr const char* savedTrackPrefix = "trackid:";
// D50: root folder (attribute) or root channel (track property) pinned to the top block.
inline const juce::Identifier pinnedTop { "pinnedTop" }, trackPinnedTop { "composerPinnedTop" };
// D54: hidden channel (track property) and the view presets (edit child).
inline const juce::Identifier trackHidden { "composerHidden" }, presets { "composerViewPresets" }, preset { "VIEWPRESET" },
                               slot { "slot" }, hidden { "hidden" }, collapsed { "collapsed" };
// Membership property written on each track state.
inline constexpr const char* trackProperty = "composerFolderId";
}
