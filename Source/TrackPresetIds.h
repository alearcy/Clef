#pragma once
#include <juce_data_structures/juce_data_structures.h>

// D94 track preset layout, shared by the preset files and D148's import. The "composerPreset..." names are
// written on a preset's channels and sends in place of channel IDs that only mean something in the document
// they came from; loading removes them again.
namespace composer::trackPresetIds
{
inline const juce::Identifier presetKindID { "kind" }, presetCountID { "count" }, presetVersion { "version" },
    presetRacksID { "RACKS" }, presetFoldersID { "FOLDERS" },
    outputNameID { "composerPresetOutputName" }, outputRoleID { "composerPresetOutputRole" },
    sendTrackID { "composerPresetSendTrack" }, sendNameID { "composerPresetSendName" }, sendRoleID { "composerPresetSendRole" };
}
