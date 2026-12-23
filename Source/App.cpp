#include "ProjectTabs.h"
#include "ProjectPackage.h"
#include "InterfaceScale.h"
#include "PluginScanGuard.h"
#include <algorithm>

namespace composer
{
namespace
{
// F03: the display that holds the pointer is the one the composer is looking at; a missing
// pointer match falls back to the primary display. userBounds keeps the menu bar and the Dock.
juce::Rectangle<int> launchArea()
{
    auto& displays = juce::Desktop::getInstance().getDisplays();
    auto* display = displays.getDisplayForPoint(juce::Desktop::getInstance().getMousePosition().toFloat());
    if (display == nullptr) display = displays.getPrimaryDisplay();
    return display != nullptr ? display->userBounds.toNearestInt() : juce::Rectangle<int>(0, 0, 1240, 864);
}
juce::Rectangle<float> launchDisplayArea() { return launchArea().toFloat() * juce::Desktop::getInstance().getGlobalScaleFactor(); }
}
class ClefApplication : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "Clef"; }
    const juce::String getApplicationVersion() override { return CLEF_VERSION; }
    bool moreThanOneInstanceAllowed() override { return getCommandLineParameters().startsWith("--PluginScan:"); }
    void initialise(const juce::String& commandLine) override
    {
        if (pluginScan::startChildProcessPluginScan(commandLine)) return;
        try { window = std::make_unique<Window>(); }
        catch (const std::exception& error)
        {
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Startup failed",
                error.what(), "Close", nullptr, juce::ModalCallbackFunction::create([](int) { juce::JUCEApplication::quit(); }));
        }
    }
    void shutdown() override { window.reset(); }
    void systemRequestedQuit() override { if (window) window->requestClose(); else quit(); }
    void anotherInstanceStarted(const juce::String& commandLine) override
    {
        if (!window) return;
        window->toFront(true);
        // D05: Finder hands over the documents it opens (a package is one document) as quoted paths.
        for (const auto& path : juce::StringArray::fromTokens(commandLine, true))
            if (const auto unquoted = path.unquoted(); juce::File::isAbsolutePath(unquoted))
            {
                const juce::File file(unquoted);
                if (projectPackage::hasProjectExtension(file))
                {
                    window->editor->openFromFinder(file);
                    break;
                }
            }
    }

private:
    struct Window : juce::DocumentWindow
    {
        Window() : DocumentWindow("Clef", palette::background, allButtons)
        {
            setUsingNativeTitleBar(true);
            // Retain the existing preferences, recent documents and recovery copies across the rename.
            juce::PropertiesFile::Options options;
            options.applicationName = "ComposerDAW";
            options.filenameSuffix = "settings";
            options.folderName = "ComposerDAW";
            options.osxLibrarySubFolder = "Application Support";
            auto* content = new ProjectTabs(options.getDefaultFile().getParentDirectory());
            setBackgroundColour(palette::background);
            editor = content;
            setContentOwned(content, true);
            content->onTitleChanged = [this](const auto& title) { setName(title); };
            setResizable(true, true);
            // D145: before the window has its bounds, which are in scaled units.
            interfaceScale::apply(interfaceScale::largestFitting(launchDisplayArea(),
                interfaceScale::load(content->front().projectSession().applicationSettings())), this);
            // The project opens at the usable size of the screen without entering a fullscreen
            // space: the native title bar stays and the composer can resize freely afterwards.
            const auto area = launchArea();
            setResizeLimits(interfaceScale::minimumWidth, interfaceScale::minimumHeight, std::max(4096, area.getWidth()), std::max(2160, area.getHeight()));
            setBounds(area);
            setVisible(true);
            content->front().refresh();
            content->front().focusEditor();
            content->startup(); // D97
            content->front().startStartupPluginScan();
            content->startStartupUpdateCheck(); // D138
        }
        void closeButtonPressed() override { requestClose(); }
        void requestClose() { editor->requestQuit([] { juce::JUCEApplication::quit(); }); }
        ProjectTabs* editor = nullptr;
    };
    std::unique_ptr<Window> window;
};
}
START_JUCE_APPLICATION(composer::ClefApplication)
