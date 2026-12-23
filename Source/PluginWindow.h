#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace composer
{
// F03: a plugin editor window. It stays in front of the project window, so a click on the DAW makes
// the project primary without hiding the plugin; the level follows the application's activation,
// so the plugin never floats over another app. Keys the plugin leaves unhandled go to the project,
// so Space, Shift+Space, Home and the composer's shortcuts still reach the transport.
class PluginWindow : public juce::DocumentWindow, private juce::Timer
{
public:
    // D145: a third-party editor keeps its own size, so its window stays at 100 % whatever the interface scale.
    enum class Size { followsInterfaceScale, ownSize };
    PluginWindow(const juce::String& title, juce::Colour background, std::function<bool(const juce::KeyPress&)> forwardKey, Size size)
        : DocumentWindow(title, background, closeButton), ownSize(size == Size::ownSize), forward(std::move(forwardKey))
    {
        if (ownSize) setConstrainer(&limits);
        setUsingNativeTitleBar(true);
        setAlwaysOnTop(true);
        startTimerHz(4);
    }
    bool keyPressed(const juce::KeyPress& key) override
    {
        if (forward && forward(key)) return true;
        return juce::DocumentWindow::keyPressed(key);
    }
    ~PluginWindow() override { setConstrainer(nullptr); }
    float getDesktopScaleFactor() const override { return ownSize ? 1.0f : juce::DocumentWindow::getDesktopScaleFactor(); }

protected:
    // JUCE's default constrainer also keeps the window on screen, with limits in the interface's scaled units: they would
    // hold a window at 100 % in the left part of the screen. macOS keeps the title bar reachable.
    void limitSize(int minimumWidth, int minimumHeight, int maximumWidth, int maximumHeight)
    {
        limits.setSizeLimits(minimumWidth, minimumHeight, maximumWidth, maximumHeight);
        setConstrainer(&limits);
    }
    // centreWithSize would centre an own-size window in scaled units.
    void centreOnDisplay(int width, int height)
    {
        const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
        if (display == nullptr) { setSize(width, height); return; }
        const auto area = getLocalArea(nullptr, display->userBounds).toNearestInt() + getPosition();
        setBounds(area.withSizeKeepingCentre(width, height));
    }

private:
    void timerCallback() override
    {
        const bool foreground = juce::Process::isForegroundProcess();
        if (foreground == appInFront) return;
        appInFront = foreground;
        setAlwaysOnTop(foreground);
    }
    const bool ownSize;
    juce::ComponentBoundsConstrainer limits;
    std::function<bool(const juce::KeyPress&)> forward;
    bool appInFront = true;
};
}
