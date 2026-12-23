#pragma once
#include <ComposerStyleTabs.h>
#include <array>
#include <cmath>
#include <utility>
#include <vector>

// D145: how large Clef draws itself. JUCE's global scale factor enlarges every window and converts the mouse, menus and
// displays; a window that holds a third-party plugin opts out (PluginWindow). Message thread only.
namespace composer::interfaceScale
{
inline constexpr const char* settingKey = "interfaceScale";
inline constexpr std::array<int, 4> percents { 100, 110, 125, 150 };
// The main window's smallest content, in Clef's own units.
inline constexpr int minimumWidth = 1040, minimumHeight = 740 + style::ProjectTabRow::height;

inline juce::String name(int percent) { return juce::String(percent) + " %"; }

inline int current() { return juce::roundToInt(juce::Desktop::getInstance().getGlobalScaleFactor() * 100.0f); }

inline int load(juce::PropertiesFile& properties)
{
    const int saved = properties.getIntValue(settingKey, percents.front());
    return std::find(percents.begin(), percents.end(), saved) != percents.end() ? saved : percents.front();
}

// `usable` is the display's area without the menu bar and the Dock, in screen points at 100 %.
inline bool fits(juce::Rectangle<float> usable, int percent)
{
    const float factor = static_cast<float>(percent) / 100.0f;
    return percent == percents.front()
        || (usable.getWidth() >= minimumWidth * factor && usable.getHeight() >= minimumHeight * factor);
}
inline int largestFitting(juce::Rectangle<float> usable, int wanted)
{
    int best = percents.front();
    for (const int percent : percents) if (percent <= wanted && fits(usable, percent)) best = percent;
    return best;
}
// The next value up or down from `from`, or 0 at the end of the list.
inline int step(int from, int direction)
{
    if (direction > 0) { for (const int percent : percents) if (percent > from) return percent; }
    else for (auto it = percents.rbegin(); it != percents.rend(); ++it) if (*it < from) return *it;
    return 0;
}

inline const juce::Displays::Display* displayOf(const juce::Component* window)
{
    auto& displays = juce::Desktop::getInstance().getDisplays();
    if (window != nullptr && window->isOnDesktop())
        if (auto* display = displays.getDisplayForRect(window->getScreenBounds())) return display;
    return displays.getPrimaryDisplay();
}
inline juce::Rectangle<float> usableArea(const juce::Component* window)
{
    const auto* display = displayOf(window);
    return display != nullptr ? display->userBounds * juce::Desktop::getInstance().getGlobalScaleFactor() : juce::Rectangle<float>();
}

// A component whose layout depends on the scale itself, because it holds something that does not follow it.
struct Dependent
{
    virtual ~Dependent() = default;
    virtual void interfaceScaleChanged() = 0;
};

// Keeps `bounds` (a window's content) inside its display, title bar included.
inline juce::Rectangle<int> insideDisplay(const juce::Component& window, juce::Rectangle<int> bounds)
{
    const auto* display = displayOf(&window);
    if (display == nullptr) return bounds;
    juce::BorderSize<int> frame;
    if (auto* peer = window.getPeer()) if (const auto size = peer->getFrameSizeIfPresent()) frame = *size;
    return frame.subtractedFrom(frame.addedTo(bounds).constrainedWithin(display->userBounds.toNearestInt()));
}

// The main window keeps its place and size on the screen; the other windows that follow the scale keep their size in
// Clef's units, so they grow, and stay inside their display.
inline void apply(int percent, juce::Component* mainWindow)
{
    auto& desktop = juce::Desktop::getInstance();
    if (percent == current()) return;
    const float before = desktop.getGlobalScaleFactor();
    std::vector<std::pair<juce::Component::SafePointer<juce::Component>, juce::Point<int>>> sizes;
    for (int i = 0; i < desktop.getNumComponents(); ++i)
        if (auto* window = desktop.getComponent(i); window != mainWindow && juce::approximatelyEqual(window->getDesktopScaleFactor(), before))
            sizes.emplace_back(window, juce::Point<int>(window->getWidth(), window->getHeight()));

    desktop.setGlobalScaleFactor(static_cast<float>(percent) / 100.0f);

    for (auto& [window, size] : sizes)
        if (window != nullptr) window->setBounds(insideDisplay(*window, window->getBounds().withSize(size.x, size.y)));
    // A window near its smallest size grows to the new smallest size rather than showing a cut layout.
    if (mainWindow != nullptr && mainWindow->isOnDesktop()
        && (mainWindow->getWidth() < minimumWidth || mainWindow->getHeight() < minimumHeight))
        mainWindow->setBounds(insideDisplay(*mainWindow, mainWindow->getBounds().withSize(
            std::max(minimumWidth, mainWindow->getWidth()), std::max(minimumHeight, mainWindow->getHeight()))));

    const std::function<void(juce::Component&)> tell = [&tell](juce::Component& component)
    {
        if (auto* dependent = dynamic_cast<Dependent*>(&component)) dependent->interfaceScaleChanged();
        for (int i = 0; i < component.getNumChildComponents(); ++i) tell(*component.getChildComponent(i));
    };
    for (int i = desktop.getNumComponents(); --i >= 0;)
        if (auto* window = desktop.getComponent(i)) tell(*window);
}

inline juce::Result save(juce::PropertiesFile& properties, int percent)
{
    properties.setValue(settingKey, percent);
    return properties.saveIfNeeded() ? juce::Result::ok() : juce::Result::fail("The interface scale could not be saved.");
}
}
