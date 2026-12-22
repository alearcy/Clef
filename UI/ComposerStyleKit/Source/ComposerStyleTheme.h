#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>

namespace composer::style
{
enum class Theme { dark, light, grey };

struct Palette
{
    juce::Colour background, panel, canvas, field, text, secondary, disabled, accent, peacock, oxblood, danger, solo,
        divider, grid, barLine, cap, capLight, capDark, globalHeader, globalLane, automationHeader, automationLane,
        scoreStaff, scoreBar, scoreSelected, automationOutside, sidechain, midi, outOfScale, create;
    juce::Colour controlEdge, rollGrid, rollBarLine, selectedPart, selectedPartMuted, barShade;
};

const Palette& paletteFor(Theme);
const Palette& activePalette();
Theme currentTheme();
bool isLightTheme();
juce::String themeKey(Theme);
juce::String themeName(Theme);
Theme parseTheme(const juce::String& key);

void setTheme(Theme);
void refreshComponentTheme(juce::Component&, Theme previous, Theme next);
void addThemeListener(void* owner, std::function<void(Theme)> callback);
void removeThemeListener(void* owner);

// Holds a live pointer when bound to an activePalette() role (colours::* / palette::*),
// or a fixed colour value otherwise, so controls follow theme changes without recopying.
struct DynamicColour
{
    const juce::Colour* slot = nullptr;
    juce::Colour fixed;
    DynamicColour() = default;
    DynamicColour(const juce::Colour& c)
    {
        const auto* base = reinterpret_cast<const char*>(&activePalette());
        const auto* ptr = reinterpret_cast<const char*>(&c);
        if (ptr >= base && ptr < base + sizeof(Palette)) slot = &c;
        else fixed = c;
    }
    juce::Colour resolve() const { return slot != nullptr ? *slot : fixed; }
    operator juce::Colour() const { return resolve(); }
    bool operator==(juce::Colour other) const { return resolve() == other; }
    bool operator!=(juce::Colour other) const { return resolve() != other; }
};
}
