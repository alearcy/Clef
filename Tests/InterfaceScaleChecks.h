#pragma once
// D145: no text below the kit's smallest size in the sources, and the interface scale: its values and limits, the saved
// preference, the commands and the Settings row in step, the main window's place on the screen, other windows, the
// plugin windows and the embedded ARA editor at their own size, and an untouched project.
#include "AudioEditingUIChecks.h"
#include "BuiltinFx.h"
#include "InterfaceScale.h"
#include "LoadTestChecks.h"
#include "SettingsPanel.h"

namespace composer
{
struct InterfaceScaleChecks
{
    using UI = AudioEditingUIChecks;

    // The literal sizes below `small` given to a font, one "line: text" each. Only a whole argument or a branch of a
    // conditional counts, so widths computed around a font call do not.
    static juce::StringArray smallSizes(const juce::String& source)
    {
        juce::StringArray found;
        const auto text = source.toStdString();
        for (const std::string call : { "font(", "Font(", "FontOptions(", "FontOptions{", "FontOptions {", "withPointHeight(" })
            for (size_t at = text.find(call); at != std::string::npos; at = text.find(call, at + 1))
            {
                std::string argument;
                int depth = 1;
                for (size_t i = at + call.size(); i < text.size() && depth > 0; ++i)
                {
                    const char c = text[i];
                    if (c == '(' || c == '{') ++depth;
                    else if (c == ')' || c == '}') --depth;
                    else if (depth == 1) argument += c;
                }
                for (const auto& piece : juce::StringArray::fromTokens(juce::String(argument), "?:,", {}))
                {
                    auto number = piece.trim();
                    if (number.endsWithChar('f')) number = number.dropLastCharacters(1);
                    if (number.isNotEmpty() && number.containsOnly("0123456789.") && number.getDoubleValue() < style::metrics::small)
                        found.add(juce::String(1 + std::count(text.begin(), text.begin() + static_cast<std::ptrdiff_t>(at), '\n')) + ": " + call + argument);
                }
            }
        return found;
    }
    static void sources()
    {
        require(smallSizes("g.setFont(style::font(9.5f));").size() == 1 && smallSizes("font(narrow ? 10.0f : 12.0f)").size() == 1
                && smallSizes("setFont(FontOptions(10));\nwidth(style::font(12.0f), name) + 4").size() == 1
                && smallSizes("font(style::metrics::small).boldened(); font(11.0f); font()").isEmpty(), "D145: the source check sees a small size and nothing else");
        const juce::File root(CLEF_SOURCE_ROOT);
        juce::StringArray problems;
        int files = 0, marks = 0;
        for (const auto* folder : { "Source", "UI/ComposerStyleKit/Source" })
            for (const auto& entry : juce::RangedDirectoryIterator(root.getChildFile(folder), true, "*.h;*.cpp;*.mm", juce::File::findFiles))
            {
                ++files;
                const auto text = entry.getFile().loadFileAsString();
                for (const auto& line : smallSizes(text)) problems.add(entry.getFile().getFileName() + ":" + line);
                for (int at = text.indexOf("font(metrics::glyphMark"); at >= 0; at = text.indexOf(at + 1, "font(metrics::glyphMark")) ++marks;
            }
        for (const auto& problem : problems) std::cout << "  too small: " << problem << '\n';
        require(files > 150 && problems.isEmpty(), "D145: no text below 11 in the sources");
        require(marks == 3, "D145: only the automatic monitoring A, the track badge and the freeze mark are glyph letters");
    }

    static void values(const juce::File& directory)
    {
        using namespace interfaceScale;
        require(percents == std::array<int, 4> { 100, 110, 125, 150 } && minimumWidth == 1040 && minimumHeight == 770, "D145: the values and the smallest window");
        const juce::Rectangle<float> small(0, 0, 1000, 600), laptop(0, 0, 1440, 875), exact(0, 0, 1560, 1155), wide(0, 0, 2560, 1415);
        require(fits(small, 100) && !fits(small, 110), "D145: 100 % is always available");
        require(fits(laptop, 110) && !fits(laptop, 125) && largestFitting(laptop, 150) == 110, "D145: a laptop display stops at 110 %");
        require(fits(exact, 150) && !fits(exact.withHeight(1154), 150) && !fits(exact.withWidth(1559), 150), "D145: the limit is the smallest window at that scale");
        require(largestFitting(wide, 150) == 150 && largestFitting(wide, 125) == 125, "D145: never larger than the saved value");
        require(interfaceScale::step(100, 1) == 110 && interfaceScale::step(125, 1) == 150 && interfaceScale::step(150, 1) == 0 && interfaceScale::step(110, -1) == 100 && interfaceScale::step(100, -1) == 0, "D145: one step at a time");

        juce::PropertiesFile::Options options;
        juce::PropertiesFile file(directory.getChildFile("Scale.settings"), options);
        require(load(file) == 100, "D145: a missing preference is 100 %");
        for (const auto* bad : { "90", "larger", "151", "-110", "" }) { file.setValue(settingKey, bad); require(load(file) == 100, "D145: an unknown preference is 100 %"); }
        require(save(file, 125).wasOk(), "D145: the preference is written");
        juce::PropertiesFile again(directory.getChildFile("Scale.settings"), options);
        require(load(again) == 125, "D145: the preference survives a relaunch");
        apply(largestFitting(small, load(again)), nullptr);
        require(current() == 100 && load(again) == 125, "D145: a value that does not fit at launch is kept in the settings");
    }

    static void run(const juce::File& directory, const juce::File& renders)
    {
        directory.createDirectory();
        sources();
        values(directory);

        style::LookAndFeel look;
        juce::LookAndFeel::setDefaultLookAndFeel(&look);
        struct Reset
        {
            ~Reset() { juce::Desktop::getInstance().setGlobalScaleFactor(1.0f); juce::LookAndFeel::setDefaultLookAndFeel(nullptr); }
        } reset;
        auto host = std::make_shared<EngineHost>(directory.getChildFile("Settings"));
        LoadTestChecks::injectInstrument(*host->engine);
        auto& io = host->engine->getDeviceManager().getHostedAudioDeviceInterface(); // silent
        tracktion::HostedAudioDeviceInterface::Parameters params;
        params.inputChannels = 0; params.outputChannels = 2; params.sampleRate = 48000; params.blockSize = 480;
        io.initialise(params);
        io.prepareToPlay(params.sampleRate, params.blockSize);
        MainComponent main(host, directory.getChildFile("Window"), nullptr);
        auto& s = main.session;
        require(s.newComposition().wasOk(), "D145 UI: a composition");

        // ---- Offscreen renders of the same window at 100 and 150 % ----
        if (renders != juce::File())
        {
            renders.createDirectory();
            for (const int percent : { 100, 150 })
            {
                main.setSize(1920 * 100 / percent, 1200 * 100 / percent);
                main.refresh();
                UI::write(main.createComponentSnapshot(main.getLocalBounds(), true, percent / 100.0f), renders.getChildFile("interface-scale-" + juce::String(percent) + ".png"));
            }
            main.setSize(1040, 740);
            main.refresh();
            UI::write(main.createComponentSnapshot(main.getLocalBounds()), renders.getChildFile("interface-scale-minimum.png"));
        }

        const auto area = interfaceScale::usableArea(nullptr);
        if (area.getWidth() < 1300 || area.getHeight() < 980) { std::cout << "SKIP: the window checks need a display that holds 125 %\n"; return; }

        struct Window final : juce::DocumentWindow
        {
            explicit Window(juce::Component& content) : DocumentWindow("Clef", palette::background, allButtons)
            {
                setUsingNativeTitleBar(true);
                setContentNonOwned(&content, false);
                setResizable(true, true);
                setResizeLimits(interfaceScale::minimumWidth, interfaceScale::minimumHeight, 4096, 2160);
            }
        } window(main);
        const auto top = area.toNearestInt().getPosition() + juce::Point<int>(20, 40);
        window.setBounds(top.x, top.y, 1300, 980);
        window.setVisible(true);
        UI::pump(50);
        main.refresh();
        require(s.save(directory.getChildFile("Scale.composer")).wasOk() && !s.isModified(), "D145 UI: a clean project");
        const auto onScreen = [](const juce::Component& c) { return c.getScreenBounds().toFloat() * juce::Desktop::getInstance().getGlobalScaleFactor(); };
        const auto near = [](juce::Rectangle<float> a, juce::Rectangle<float> b)
        {
            return std::abs(a.getX() - b.getX()) <= 2 && std::abs(a.getY() - b.getY()) <= 2 && std::abs(a.getWidth() - b.getWidth()) <= 2 && std::abs(a.getHeight() - b.getHeight()) <= 2;
        };
        const auto place = onScreen(window);
        auto& settings = s.applicationSettings();

        // ---- Commands and Settings in step; the main window stays where it is and shows less ----
        for (int id = command::interfaceScale100; id <= command::interfaceScaleDown; ++id)
            require(main.commands.find(id) != nullptr && main.commands.find(id)->category == "View" && main.commands.shortcut(id).isEmpty(), "D145 UI: registered in View, no default keystroke");
        const auto found = main.commands.search("Interface scale");
        require(std::find(found.begin(), found.end(), command::interfaceScale125) != found.end() && std::find(found.begin(), found.end(), command::interfaceScaleUp) != found.end(), "D145 UI: Commands search finds them");
        require(!main.commands.enabled(command::interfaceScaleDown) && main.commands.enabled(command::interfaceScaleUp), "D145 UI: nothing below 100 %");
        const juce::KeyPress key('u', juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier | juce::ModifierKeys::shiftModifier, 0);
        main.commands.manager.getKeyMappings()->addKeyPress(command::interfaceScaleUp, key);
        require(main.commands.dispatch(key) && interfaceScale::current() == 110, "D145 UI: an assigned keystroke takes the next value");

        main.showSettings(MainComponent::settingsAppearance);
        UI::pump(50);
        auto* panel = main.settingsWindow ? dynamic_cast<SettingsPanel*>(main.settingsWindow->getContentComponent()) : nullptr;
        require(panel != nullptr && panel->page() != nullptr, "D145 UI: the Appearance page");
        style::SegmentedControl* row = nullptr;
        const std::function<void(juce::Component&)> look4 = [&](juce::Component& c)
        {
            if (auto* control = dynamic_cast<style::SegmentedControl*>(&c); control != nullptr && c.getTitle() == "Interface scale") row = control;
            for (auto* child : c.getChildren()) look4(*child);
        };
        look4(*panel);
        require(row != nullptr && row->size() == 4 && row->getSelected() == 1, "D145 UI: the row shows the value in use");
        require(main.commands.invoke(command::interfaceScale100) && row->getSelected() == 0, "D145 UI: 100 % is the reset, and the row follows the commands");
        const juce::Point<int> settingsSize(main.settingsWindow->getWidth(), main.settingsWindow->getHeight());
        row->onSelect(2);
        require(interfaceScale::current() == 125 && row->getSelected() == 2 && interfaceScale::load(settings) == 125, "D145 UI: a choice in Settings applies at once and is saved");
        require(near(onScreen(window), place) && std::abs(window.getWidth() - 1040) <= 1 && main.getWidth() == window.getWidth(), "D145 UI: the main window keeps its place and shows less");
        const auto* display = interfaceScale::displayOf(main.settingsWindow.get());
        require(display != nullptr && display->userBounds.expanded(1).contains(main.settingsWindow->getBounds().toFloat()), "D145 UI: Settings stays inside its display");
        require(main.settingsWindow->getWidth() == settingsSize.x && main.settingsWindow->getHeight() <= settingsSize.y
                && (main.settingsWindow->getHeight() == settingsSize.y || main.settingsWindow->getHeight() * 1.25f > area.getHeight() - 60), "D145 UI: Settings grows with the scale");
        if (renders != juce::File()) UI::write(panel->createComponentSnapshot(panel->getLocalBounds()), renders.getChildFile("settings-appearance.png"));
        const bool largest = interfaceScale::fits(area, 150);
        require(row->segment(3).isEnabled() == largest && main.commands.enabled(command::interfaceScale150) == largest
                && main.commands.enabled(command::interfaceScaleUp) == largest, "D145 UI: a value that does not fit is unavailable in both places");
        main.settingsWindow.reset();
        if (largest)
        {
            // 1300 × 980 holds less than the smallest window at 150 %: it grows to it, give or
            // take the rounding of a unit to whole screen points.
            require(main.commands.invoke(command::interfaceScaleUp) && interfaceScale::current() == 150 && !main.commands.enabled(command::interfaceScaleUp), "D145 UI: nothing above 150 %");
            require(window.getWidth() >= interfaceScale::minimumWidth - 1 && window.getHeight() >= std::min(interfaceScale::minimumHeight, static_cast<int>(area.getHeight() / 1.5f) - 30) - 1
                    && interfaceScale::displayOf(&window)->userBounds.expanded(1).contains(window.getBounds().toFloat()), "D145 UI: the window never goes below its smallest size");
        }
        require(!s.isModified(), "D145 UI: the project is untouched");

        // ---- Plugins at their own size, Clef's effects at the interface's ----
        require(main.commands.invoke(command::interfaceScale125), "D145 UI: 125 %");
        juce::PluginDescription instrument;
        LoadTestInstrument().fillInPluginDescription(instrument);
        require(s.loadInstrument(instrument).wasOk() && LoadTestChecks::waitForPlugins(s, 60000) && s.loadEffect(builtinFx::descriptions().getReference(0), s.trackIdentity(0)).wasOk(), "D145 UI: a hosted instrument and a Clef effect");
        tracktion::Plugin* hosted = nullptr;
        tracktion::Plugin* own = nullptr;
        for (auto* plugin : tracktion::getAudioTracks(*host->engine->getActiveEdits().getEdits()[0])[0]->pluginList)
            if (dynamic_cast<tracktion::ExternalPlugin*>(plugin) != nullptr) hosted = plugin;
            else if (plugin->getName() == builtinFx::descriptions().getReference(0).name) own = plugin;
        require(hosted != nullptr && own != nullptr, "D145 UI: both plugins are there");
        const auto windowOf = [](tracktion::Plugin& plugin) { plugin.showWindowExplicitly(); return dynamic_cast<juce::DocumentWindow*>(plugin.windowState->pluginWindow.get()); };
        auto* foreign = windowOf(*hosted);
        auto* clefs = windowOf(*own);
        UI::pump(50);
        require(foreign != nullptr && clefs != nullptr, "D145 UI: both windows open");
        require(juce::approximatelyEqual(foreign->getDesktopScaleFactor(), 1.0f) && juce::approximatelyEqual(clefs->getDesktopScaleFactor(), 1.25f), "D145 UI: only Clef's effect takes the scale");
        const auto nativeSize = [](juce::DocumentWindow& w) { const auto b = w.getPeer()->getBounds(); return juce::Point<int>(b.getWidth(), b.getHeight()); };
        const auto foreignSize = nativeSize(*foreign), ownSize = nativeSize(*clefs);
        require(foreignSize == juce::Point<int>(foreign->getWidth(), foreign->getHeight()) && std::abs(ownSize.x - clefs->getWidth() * 1.25f) <= 2, "D145 UI: the sizes on the screen say the same");
        const auto centre = foreign->getPeer()->getBounds().getCentre();
        require(std::abs(centre.x - area.getCentreX()) <= 40 && std::abs(centre.y - area.getCentreY()) <= 40, "D145 UI: a plugin window opens in the middle of the display");
        foreign->setBoundsConstrained(foreign->getBounds().withX(static_cast<int>(area.getRight()) - foreign->getWidth()));
        require(foreign->getPeer()->getBounds().getRight() >= static_cast<int>(area.getRight()) - 2, "D145 UI: a plugin window reaches the right edge of the screen");
        auto* editor = [&]() -> juce::Component*
        {
            juce::Component* result = nullptr;
            const std::function<void(juce::Component&)> visit = [&](juce::Component& c)
            { if (dynamic_cast<juce::AudioProcessorEditor*>(&c) != nullptr) result = &c; for (auto* child : c.getChildren()) visit(*child); };
            visit(*foreign);
            return result;
        }();
        require(editor != nullptr, "D145 UI: the plugin's editor");
        const juce::Point<int> editorSize(editor->getWidth(), editor->getHeight());
        require(main.commands.invoke(command::interfaceScale100), "D145 UI: back to 100 %");
        UI::pump(50);
        require(editor->getWidth() == editorSize.x && editor->getHeight() == editorSize.y && foreign->getWidth() == foreignSize.x, "D145 UI: the plugin's editor never changes size");
        require(std::abs(nativeSize(*clefs).x - ownSize.x / 1.25f) <= 2, "D145 UI: Clef's effect follows the scale while open");

        // ---- An ARA editor inside the panel: the holder undoes the scale ----
        auto* instance = dynamic_cast<tracktion::ExternalPlugin*>(hosted)->getAudioPluginInstance();
        {
            using Embedded = AraEditorPanel::Embedded;
            auto& ara = main.araPanel;
            juce::Component parent;
            parent.setSize(800, 400);
            window.setContentNonOwned(&parent, false);
            parent.addAndMakeVisible(ara);
            ara.setBounds(0, 0, 800, 400);
            auto* generic = new juce::GenericAudioProcessorEditor(*instance);
            generic->setSize(500, 300);
            auto holder = std::make_unique<Embedded>(ara, generic);
            ara.addAndMakeVisible(*holder);
            ara.embedded = holder.get();
            ara.resized();
            const auto screenSize = [&] { const auto b = generic->localAreaToGlobal(generic->getLocalBounds().toFloat()) * juce::Desktop::getInstance().getGlobalScaleFactor(); return juce::Point<int>(b.toNearestInt().getWidth(), b.toNearestInt().getHeight()); };
            const auto before = screenSize();
            interfaceScale::apply(125, &window);
            const auto after = screenSize();
            require(before == juce::Point<int>(800, ara.getHeight() - holder->getY() * 4 / 5) && std::abs(after.x - generic->getWidth()) <= 1 && std::abs(after.y - generic->getHeight()) <= 1, "D145 UI: the embedded editor's units stay screen points");
            const auto covered = ara.getLocalArea(holder.get(), holder->getLocalBounds().toFloat());
            require(std::abs(covered.getX()) <= 1 && std::abs(covered.getWidth() - ara.getWidth()) <= 1 && std::abs(covered.getBottom() - ara.getHeight()) <= 1, "D145 UI: the holder still fills the panel");
            holder.reset();
            window.clearContentComponent();
            interfaceScale::apply(100, nullptr);
        }
        hosted->windowState->closeWindowExplicitly();
        own->windowState->closeWindowExplicitly();
        std::cout << "D145 interface scale PASS\n";
    }
};
}
