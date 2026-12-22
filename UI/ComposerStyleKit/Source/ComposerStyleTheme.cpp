#include "ComposerStyleTheme.h"
#include <algorithm>
#include <array>
#include <optional>
#include <utility>
#include <vector>

namespace composer::style
{
namespace
{
Palette withDerived(Palette p)
{
    p.controlEdge = p.barLine;
    p.rollGrid = p.grid.withAlpha(0.45f);
    p.rollBarLine = p.barLine.withAlpha(0.60f);
    // A light canvas takes a deeper tone, so the content of a selected part still stands off it.
    p.selectedPart = juce::Colour(p.canvas.getPerceivedBrightness() > 0.5f ? 0xffb9e4ee : 0xffbcdde4);
    p.selectedPartMuted = p.selectedPart.interpolatedWith(p.canvas, 0.6f);
    // Laid over the canvas on every other bar of the arrangement grid.
    p.barShade = p.canvas.getPerceivedBrightness() > 0.5f ? juce::Colour(0x0a202829) : juce::Colours::black.withAlpha(0.20f);
    return p;
}

const Palette& darkPalette()
{
    static const Palette p = withDerived({
    juce::Colour(0xff101a1c), // background
    juce::Colour(0xff172326), // panel
    juce::Colour(0xff111c1f), // canvas
    juce::Colour(0xff1f2f32), // field
    juce::Colour(0xffe3e8e5), // text
    juce::Colour(0xffa4b5ae), // secondary
    juce::Colour(0xff74847d), // disabled
    juce::Colour(0xff78b5aa), // accent
    juce::Colour(0xff336a64), // peacock
    juce::Colour(0xff882820), // oxblood
    juce::Colour(0xffc7847c), // danger
    juce::Colour(0xffd8b23c), // solo
    juce::Colour(0xff2b3b3d), // divider
    juce::Colour(0xff243236), // grid
    juce::Colour(0xff3a4d50), // barLine
    juce::Colour(0xffccd3d1), // cap
    juce::Colour(0xffedf1ef), // capLight
    juce::Colour(0xff8c9994), // capDark
    juce::Colour(0xff203034), // globalHeader
    juce::Colour(0xff203034), // globalLane
    juce::Colour(0xff070d0f), // automationHeader
    juce::Colour(0xff0c1416), // automationLane
    juce::Colour(0xff6e8380), // scoreStaff
    juce::Colour(0xff8fa39e), // scoreBar
    juce::Colour(0xffd9a066), // scoreSelected
    juce::Colour(0xff070d0f), // automationOutside
    juce::Colour(0xffa98bd0), // sidechain
    juce::Colour(0xffc08a4e), // midi
    juce::Colour(0xffc75a50), // outOfScale
    juce::Colour(0xffe0913a), // create
    {}, {}, {}
    });
    return p;
}

const Palette& lightPalette()
{
    static const Palette p = withDerived({
    juce::Colour(0xffe4e6e6), // background
    juce::Colour(0xfff1f2f2), // panel
    juce::Colour(0xffeaebeb), // canvas
    juce::Colour(0xffd5dada), // field
    juce::Colour(0xff202829), // text
    juce::Colour(0xff3d494b), // secondary
    juce::Colour(0xff667173), // disabled
    juce::Colour(0xff286c64), // accent
    juce::Colour(0xff286c64), // peacock
    juce::Colour(0xffa33329), // oxblood
    juce::Colour(0xff9b2c24), // danger
    juce::Colour(0xffd4a82a), // solo
    juce::Colour(0xffc1c7c7), // divider
    juce::Colour(0xffd3d7d7), // grid
    juce::Colour(0xffa8b0b0), // barLine
    juce::Colour(0xffd8dede), // cap
    juce::Colour(0xfff5f7f7), // capLight
    juce::Colour(0xff8b9595), // capDark
    juce::Colour(0xffd2dbda), // globalHeader
    juce::Colour(0xffd2dbda), // globalLane
    juce::Colour(0xffd6dada), // automationHeader
    juce::Colour(0xffdfe3e3), // automationLane
    juce::Colour(0xff6a7677), // scoreStaff
    juce::Colour(0xff505c5d), // scoreBar
    juce::Colour(0xffb56a24), // scoreSelected
    juce::Colour(0xffd6dada), // automationOutside
    juce::Colour(0xff6d4fa6), // sidechain
    juce::Colour(0xff9a6424), // midi
    juce::Colour(0xffc04b41), // outOfScale
    juce::Colour(0xffb86b1a), // create
    {}, {}, {}
    });
    return p;
}

const Palette& greyPalette()
{
    static const Palette p = withDerived({
    juce::Colour(0xff181a1b), // background
    juce::Colour(0xff242627), // panel
    juce::Colour(0xff1c1e1f), // canvas
    juce::Colour(0xff303334), // field
    juce::Colour(0xffe5e7e7), // text
    juce::Colour(0xffb6baba), // secondary
    juce::Colour(0xff848888), // disabled
    juce::Colour(0xff78b5aa), // accent
    juce::Colour(0xff336a64), // peacock
    juce::Colour(0xff8e2e26), // oxblood
    juce::Colour(0xffd48e86), // danger
    juce::Colour(0xffd8b23c), // solo
    juce::Colour(0xff3e4244), // divider
    juce::Colour(0xff2d3032), // grid
    juce::Colour(0xff4f5456), // barLine
    juce::Colour(0xffced1d1), // cap
    juce::Colour(0xffeef0f0), // capLight
    juce::Colour(0xff8e9393), // capDark
    juce::Colour(0xff2b2e30), // globalHeader
    juce::Colour(0xff2b2e30), // globalLane
    juce::Colour(0xff111314), // automationHeader
    juce::Colour(0xff17191a), // automationLane
    juce::Colour(0xff7b8080), // scoreStaff
    juce::Colour(0xff9ba0a0), // scoreBar
    juce::Colour(0xffd9a066), // scoreSelected
    juce::Colour(0xff111314), // automationOutside
    juce::Colour(0xffae92d4), // sidechain
    juce::Colour(0xffc49154), // midi
    juce::Colour(0xffc75a50), // outOfScale
    juce::Colour(0xffe0913a), // create
    {}, {}, {}
    });
    return p;
}

struct ThemeState
{
    Theme current = Theme::dark;
    Palette live = darkPalette();
    std::vector<std::pair<void*, std::function<void(Theme)>>> listeners;
};

ThemeState& state()
{
    static ThemeState instance;
    return instance;
}

std::optional<juce::Colour> remapColour(juce::Colour c, const Palette& oldP, const Palette& newP)
{
    if (c.isTransparent()) return {};
    const auto opaque = c.withAlpha(1.0f);
    const auto alpha = c.getFloatAlpha();
    const std::array<std::pair<juce::Colour, juce::Colour>, 30> map {{
        { oldP.background, newP.background }, { oldP.panel, newP.panel }, { oldP.canvas, newP.canvas },
        { oldP.field, newP.field }, { oldP.text, newP.text }, { oldP.secondary, newP.secondary },
        { oldP.disabled, newP.disabled }, { oldP.accent, newP.accent }, { oldP.peacock, newP.peacock },
        { oldP.oxblood, newP.oxblood }, { oldP.danger, newP.danger }, { oldP.solo, newP.solo },
        { oldP.divider, newP.divider }, { oldP.grid, newP.grid }, { oldP.barLine, newP.barLine },
        { oldP.cap, newP.cap }, { oldP.capLight, newP.capLight }, { oldP.capDark, newP.capDark },
        { oldP.globalHeader, newP.globalHeader }, { oldP.globalLane, newP.globalLane },
        { oldP.automationHeader, newP.automationHeader }, { oldP.automationLane, newP.automationLane },
        { oldP.scoreStaff, newP.scoreStaff }, { oldP.scoreBar, newP.scoreBar }, { oldP.scoreSelected, newP.scoreSelected },
        { oldP.automationOutside, newP.automationOutside }, { oldP.sidechain, newP.sidechain },
        { oldP.midi, newP.midi }, { oldP.outOfScale, newP.outOfScale }, { oldP.create, newP.create }
    }};
    for (const auto& [from, to] : map)
        if (opaque == from.withAlpha(1.0f)) return to.withAlpha(alpha);
    return {};
}

void remapComponentTree(juce::Component& component, const Palette& oldP, const Palette& newP)
{
    static constexpr int colourIds[] {
        juce::ResizableWindow::backgroundColourId,
        juce::Label::backgroundColourId, juce::Label::textColourId, juce::Label::outlineColourId,
        juce::TextButton::buttonColourId, juce::TextButton::buttonOnColourId,
        juce::TextButton::textColourOffId, juce::TextButton::textColourOnId,
        juce::ToggleButton::textColourId, juce::ToggleButton::tickColourId, juce::ToggleButton::tickDisabledColourId,
        juce::ComboBox::backgroundColourId, juce::ComboBox::textColourId, juce::ComboBox::arrowColourId, juce::ComboBox::outlineColourId,
        juce::TextEditor::backgroundColourId, juce::TextEditor::textColourId, juce::TextEditor::outlineColourId,
        juce::TextEditor::focusedOutlineColourId, juce::TextEditor::highlightColourId, juce::TextEditor::highlightedTextColourId,
        juce::Slider::thumbColourId, juce::Slider::rotarySliderFillColourId,
        juce::Slider::textBoxTextColourId, juce::Slider::textBoxBackgroundColourId,
        juce::ListBox::backgroundColourId, juce::ListBox::textColourId, juce::ListBox::outlineColourId,
        juce::TooltipWindow::backgroundColourId, juce::TooltipWindow::textColourId,
        juce::TableHeaderComponent::backgroundColourId, juce::TableHeaderComponent::textColourId
    };
    for (const int id : colourIds)
        if (component.isColourSpecified(id))
            if (const auto mapped = remapColour(component.findColour(id), oldP, newP))
                component.setColour(id, *mapped);

    if (auto* editor = dynamic_cast<juce::TextEditor*>(&component))
    {
        editor->applyColourToAllText(editor->findColour(juce::TextEditor::textColourId), true);
        if (const auto empty = editor->getTextToShowWhenEmpty(); empty.isNotEmpty())
            editor->setTextToShowWhenEmpty(empty, newP.disabled);
    }

    for (auto* child : component.getChildren())
        if (child != nullptr) remapComponentTree(*child, oldP, newP);
}
}

const Palette& paletteFor(Theme theme)
{
    switch (theme)
    {
        case Theme::light: return lightPalette();
        case Theme::grey:  return greyPalette();
        case Theme::dark:
        default:           return darkPalette();
    }
}

const Palette& activePalette() { return state().live; }
Theme currentTheme() { return state().current; }
bool isLightTheme() { return state().current == Theme::light; }

juce::String themeKey(Theme theme)
{
    switch (theme)
    {
        case Theme::light: return "light";
        case Theme::grey:  return "grey";
        case Theme::dark:
        default:           return "dark";
    }
}

juce::String themeName(Theme theme)
{
    switch (theme)
    {
        case Theme::light: return "Composer Light";
        case Theme::grey:  return "Composer Grey";
        case Theme::dark:
        default:           return "Composer Dark";
    }
}

Theme parseTheme(const juce::String& key)
{
    const auto trimmed = key.trim().toLowerCase();
    if (trimmed == "light" || trimmed == "composer light") return Theme::light;
    if (trimmed == "grey" || trimmed == "gray" || trimmed == "composer grey" || trimmed == "composer gray") return Theme::grey;
    return Theme::dark;
}

void refreshComponentTheme(juce::Component& root, Theme previous, Theme next)
{
    if (previous != next) remapComponentTree(root, paletteFor(previous), paletteFor(next));
    root.sendLookAndFeelChange();
    root.repaint();
}

void setTheme(Theme theme)
{
    auto& s = state();
    if (s.current == theme) return;
    const auto oldPalette = s.live;
    s.current = theme;
    s.live = paletteFor(theme);

    const auto snapshot = s.listeners;
    for (const auto& [owner, callback] : snapshot)
        if (callback) callback(theme);

    if (juce::MessageManager::getInstanceWithoutCreating() != nullptr)
    {
        auto& desktop = juce::Desktop::getInstance();
        for (int i = 0; i < desktop.getNumComponents(); ++i)
        {
            if (auto* top = desktop.getComponent(i))
            {
                remapComponentTree(*top, oldPalette, s.live);
                top->sendLookAndFeelChange();
                top->repaint();
            }
        }
    }
}

void addThemeListener(void* owner, std::function<void(Theme)> callback)
{
    if (owner == nullptr || !callback) return;
    auto& list = state().listeners;
    for (auto& entry : list)
        if (entry.first == owner) { entry.second = std::move(callback); return; }
    list.emplace_back(owner, std::move(callback));
}

void removeThemeListener(void* owner)
{
    auto& list = state().listeners;
    list.erase(std::remove_if(list.begin(), list.end(), [owner](const auto& entry) { return entry.first == owner; }), list.end());
}
}
