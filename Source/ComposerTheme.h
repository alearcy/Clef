#pragma once
#include <ComposerStyle.h>
#include "TrackRouting.h"

namespace composer
{
// Single authority for the dark composer look. The palette and the control rendering are owned
// by Composer::Style (UI/ComposerStyleKit); this header only names the roles the app uses so that
// no surface paints a literal colour of its own.
namespace palette
{
inline const juce::Colour& background = style::colours::background;
inline const juce::Colour& surface = style::colours::panel;
inline const juce::Colour& canvas = style::colours::canvas;
inline const juce::Colour& field = style::colours::field;
inline const juce::Colour& text = style::colours::text;
inline const juce::Colour& secondary = style::colours::secondary;
inline const juce::Colour& disabled = style::colours::disabled;
inline const juce::Colour& accent = style::colours::accent;
inline const juce::Colour& content = style::colours::peacock;
inline const juce::Colour& selection = style::colours::oxblood;
inline const juce::Colour& danger = style::colours::danger;
inline const juce::Colour& divider = style::colours::divider;
inline const juce::Colour& grid = style::colours::grid;
inline const juce::Colour& barLine = style::colours::barLine;
inline const juce::Colour& rollGrid = style::colours::rollGrid;
inline const juce::Colour& rollBarLine = style::colours::rollBarLine;
inline const juce::Colour& cap = style::colours::cap;
// The global band: tempo, marker and arrangement lanes.
inline const juce::Colour& globalHeader = style::colours::globalHeader;
inline const juce::Colour& globalLane = style::colours::globalLane;
// D59: rack pins and cables by kind; D59.4 modulation is a dashed capDark cable with a hollow pin.
inline const juce::Colour& midi = style::colours::midi;
inline const juce::Colour& sidechain = style::colours::sidechain;
inline const juce::Colour& modulation = style::colours::capDark;
}

// A routing channel's role accent: the arrangement badge, the mixer name box, fader cap and cables.
inline juce::Colour roleColour(trackRole::Role role)
{
    if (role == trackRole::Role::fx) return palette::selection;
    if (role == trackRole::Role::bus) return palette::content;
    if (role == trackRole::Role::master) return palette::accent;
    return palette::secondary;
}

// Readable black or white for a supplied fill; never hard-code white text on a track colour.
inline juce::Colour foregroundOn(juce::Colour fill) { return style::foregroundFor(fill); }

// The kit LookAndFeel already owns the shared colour ids. This restates the ids the app sets on
// independently hosted surfaces, so dialogs and menus added later cannot fall back to V4 defaults.
inline void applyComposerLookAndFeel(style::LookAndFeel& look)
{
    look.refreshColours();
}

// UI16: application-wide appearance preference, independent of projects.
inline constexpr const char* appearanceThemeSettingKey = "appearanceTheme";

inline style::Theme loadAppearanceTheme(juce::PropertiesFile& properties)
{
    return style::parseTheme(properties.getValue(appearanceThemeSettingKey, "dark"));
}

inline juce::Result saveAppearanceTheme(juce::PropertiesFile& properties, style::Theme theme)
{
    properties.setValue(appearanceThemeSettingKey, style::themeKey(theme));
    style::setTheme(theme);
    return properties.saveIfNeeded() ? juce::Result::ok()
                                     : juce::Result::fail("The appearance setting could not be saved.");
}
}
