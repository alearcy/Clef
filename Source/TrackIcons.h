#pragma once
#include <ComposerStyleTrackIcons.h>
#include <juce_data_structures/juce_data_structures.h>

// D149: the icon a MIDI track, an audio track or a folder carries, and where Clef shows it.
namespace composer::trackIcons
{
// On the track's and the folder's own state, so it saves, undoes and travels with them. The value is a kit identifier
// ("violin.ensemble"); one this version does not know is kept and shows the kind glyph.
inline const juce::Identifier property { "composerIcon" };
inline juce::String read(const juce::ValueTree& state) { return state[property].toString(); }

// Settings › Appearance › Track icons: an application setting, all on by default.
enum Place { headers = 1, folders = 2, mixer = 4, channelStrip = 8 };
inline constexpr const char* settingKey = "trackIconPlaces";
inline constexpr int everywhere = headers | folders | mixer | channelStrip;
inline bool shown(const juce::PropertiesFile& properties, Place place) { return (properties.getIntValue(settingKey, everywhere) & place) != 0; }
inline juce::Result show(juce::PropertiesFile& properties, Place place, bool on)
{
    const int places = properties.getIntValue(settingKey, everywhere);
    properties.setValue(settingKey, on ? places | place : places & ~place);
    return properties.saveIfNeeded() ? juce::Result::ok() : juce::Result::fail("The track icon setting could not be saved.");
}
}
