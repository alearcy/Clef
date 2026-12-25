#include "TrackIcons.h"
#include "MainComponent.h"
#include "AboutView.h"
#include "TrackDisable.h"
#include "ProjectPackage.h"
#include "AudioImportViews.h"
#include "GridControls.h"
#include "AudioInputPermission.h"
#include "TrackCreationMenu.h"
#include "AudioSettingsPanel.h"
#include "SettingsPanel.h"
#include "ArticulationLibrariesPage.h"
#include "TranscriptionViews.h"
#include "MarkerList.h"
#include "MenuAnchor.h"
#include "PluginPicker.h"
#include "SidechainHeader.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <iterator>
#include <optional>
#include "MainComponentHelpers.h"

namespace composer
{
juce::PopupMenu MainComponent::settingsMenu(bool header) const
{
    // System-level surfaces stay behind one glyph; every entry is a registry command.
    const auto add = [this](juce::PopupMenu& menu, int id)
    {
        const auto* entry = commands.find(id);
        if (entry == nullptr) return; // A menu row never invents an action.
        juce::PopupMenu::Item item(entry->name);
        item.itemID = id;
        item.shortcutKeyDescription = commands.shortcut(id);
        menu.addItem(std::move(item));
    };
    juce::PopupMenu menu;
    if (header) menu.addSectionHeader("Settings");
    add(menu, command::settings); // D96: every application setting lives in one window
    return menu;
}
juce::PopupMenu::Options MainComponent::menuOptions(juce::Component* clicked, std::initializer_list<juce::String> kinds)
{
    if (clicked != nullptr) return menuAnchor::options(clicked);
    if (auto* requested = menuAnchor::requested().getComponent(); requested != nullptr && menuAnchor::onScreen(*requested))
        return menuAnchor::options(requested);
    const auto shown = mixer.stripFor(session.selectedTrackIdentity());
    for (const auto& kind : kinds)
        for (auto* root : { static_cast<juce::Component*>(&strip), shown })
            if (root != nullptr)
                if (auto* control = menuAnchor::find(*root, kind)) return menuAnchor::options(control);
    return menuAnchor::options(nullptr);
}
void MainComponent::bindToRegistry(juce::PopupMenu& menu)
{
    for (juce::PopupMenu::MenuItemIterator it(menu, true); it.next();)
        if (auto& item = it.getItem(); item.itemID != 0 && commands.find(item.itemID) != nullptr)
            item.commandManager = &commands.manager;
}
juce::PopupMenu MainComponent::appMenu()
{
    juce::PopupMenu menu;
    if (const auto* entry = commands.find(command::checkForUpdates))
        menu.addItem(entry->id, entry->name);
    menu.addSeparator();
    const auto settings = settingsMenu(false); // the iterator only references the menu
    for (juce::PopupMenu::MenuItemIterator it(settings); it.next();)
        menu.addItem(it.getItem());
    bindToRegistry(menu);
    return menu;
}
void MainComponent::installMacMenu()
{
   #if JUCE_MAC
    // Only an application owns the macOS menu bar; test hosts build the window without one (JUCE asserts).
    if (!juce::JUCEApplicationBase::isStandaloneApp()) return;
    // JUCE places these above Services, Hide and Quit.
    const auto extras = appMenu();
    juce::MenuBarModel::setMacMainMenu(menuModel.get(), &extras);
    menuModel->menuItemsChanged();
   #endif
}
void MainComponent::showAboutDialog(bool licenses)
{
    auto view = std::make_shared<AboutView>(licenses ? AboutView::Page::licenses : AboutView::Page::about);
    messageBox = style::Dialog::showScopedAsync(style::Dialog::Options().withTitle(licenses ? "Licenses" : "Clef")
        .withMessage(licenses ? "Clef and the software it is built from." : "A DAW for composers.")
        .withContent(view, licenses ? AboutView::licensesHeight : AboutView::aboutHeight).withAssociatedComponent(this)
        .withButton("Close", 1), [view](int) {});
}
void MainComponent::initialiseReleaseUpdates()
{
    updateService = tabs != nullptr ? tabs->releaseUpdates() : nullptr;
    if (!updateService) updateService = std::make_shared<releaseUpdate::ReleaseUpdateService>();
    addChildComponent(updateBadge);
    updateBadge.onOpen = [this]
    {
        if (const auto update = updateService ? updateService->visibleUpdate() : std::nullopt)
            juce::URL(update->url).launchInDefaultBrowser();
    };
    updateBadge.onDismiss = [this]
    {
        if (updateService) updateService->dismiss();
    };
    updateListenerId = updateService->addListener([safe = juce::Component::SafePointer<MainComponent>(this)]
    {
        if (safe != nullptr) safe->syncReleaseUpdateBadge();
    });
    syncReleaseUpdateBadge();
}
void MainComponent::shutdownReleaseUpdates()
{
    if (updateService && updateListenerId != 0)
    {
        updateService->removeListener(updateListenerId);
        updateListenerId = 0;
    }
}
void MainComponent::syncReleaseUpdateBadge()
{
    if (const auto update = updateService ? updateService->visibleUpdate() : std::nullopt)
    {
        updateBadge.setReleaseTag(update->tag);
        const bool changed = !updateBadge.isVisible();
        updateBadge.setVisible(true);
        if (changed) resized();
        else updateBadge.repaint();
    }
    else
    {
        const bool changed = updateBadge.isVisible();
        updateBadge.setVisible(false);
        if (changed) resized();
    }
}
void MainComponent::checkForUpdates()
{
    if (!updateService) return;
    showStatus("Checking for updates...");
    updateService->checkAsync(true, [safe = juce::Component::SafePointer<MainComponent>(this)](const releaseUpdate::CheckOutcome& outcome)
    {
        if (safe == nullptr) return;
        if (outcome.status == releaseUpdate::CheckStatus::updateAvailable && outcome.release.has_value())
        {
            const auto url = outcome.release->url;
            safe->showStatus("Clef " + outcome.release->tag + " is available");
            safe->messageBox = style::Dialog::showScopedAsync(
                style::Dialog::Options()
                    .withTitle("Update available")
                    .withMessage("Clef " + outcome.release->tag + " is available (you have v" + outcome.currentVersion + ").")
                    .withAssociatedComponent(safe.getComponent())
                    .withButton("Open Releases", 1)
                    .withButton("Close", 0),
                [url](int result)
                {
                    if (result == 1) juce::URL(url).launchInDefaultBrowser();
                });
        }
        else if (outcome.status == releaseUpdate::CheckStatus::upToDate)
        {
            safe->showStatus("Clef is up to date");
            safe->messageBox = style::Dialog::showScopedAsync(
                style::Dialog::Options()
                    .withTitle("Clef is up to date")
                    .withMessage("You are running Clef v" + outcome.currentVersion + ", the latest release.")
                    .withAssociatedComponent(safe.getComponent())
                    .withButton("Close", 1),
                [](int) {});
        }
        else
        {
            const auto reason = outcome.error.isNotEmpty() ? outcome.error : "Could not check GitHub for updates.";
            safe->showStatus("Update check failed", true);
            safe->messageBox = style::Dialog::showScopedAsync(
                style::Dialog::Options()
                    .withTitle("Could not check for updates")
                    .withMessage(reason)
                    .withAssociatedComponent(safe.getComponent())
                    .withButton("Open Releases", 1)
                    .withButton("Close", 0),
                [](int result)
                {
                    if (result == 1) juce::URL(releaseUpdate::releasesPageUrl).launchInDefaultBrowser();
                });
        }
    });
}
void MainComponent::zoomWindow()
{
    auto* window = getTopLevelComponent();
    auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect(window->getScreenBounds());
    if (display == nullptr) return;
    const auto area = display->userArea;
    if (window->getBounds() == area && !unzoomedBounds.isEmpty()) window->setBounds(unzoomedBounds);
    else { unzoomedBounds = window->getBounds(); window->setBounds(area); }
}
void MainComponent::showAudioSettings() { showSettings(settingsAudio); }
void MainComponent::rescanAllPlugins()
{
    showSettings(settingsPlugins);
    if (triggerRescanAllPlugins) triggerRescanAllPlugins();
}
void MainComponent::startStartupPluginScan()
{
    if (startupPluginScanner) return;
    auto targets = session.startupPluginScanTargets();
    if (targets.empty()) return;
    struct ScannerThread final : juce::Thread
    {
        ScannerThread(juce::KnownPluginList& known, juce::File pedal,
                      std::vector<std::pair<juce::AudioPluginFormat*, juce::FileSearchPath>> scanTargets,
                      juce::Component::SafePointer<MainComponent> owner)
            : juce::Thread("Startup Plugin Scan"), knownList(known), deadMansPedal(std::move(pedal)),
              targets(std::move(scanTargets)), main(owner)
        {}
        void run() override
        {
            for (const auto& [format, searchPath] : targets)
            {
                if (threadShouldExit()) return;
                juce::PluginDirectoryScanner scanner(knownList, *format, searchPath, true, deadMansPedal, false);
                juce::String pluginName;
                while (!threadShouldExit() && scanner.scanNextFile(true, pluginName)) {}
            }
            if (!threadShouldExit())
            {
                auto owner = main;
                juce::MessageManager::callAsync([owner]
                {
                    if (owner) owner->browser.rescan();
                });
            }
        }
        juce::KnownPluginList& knownList;
        juce::File deadMansPedal;
        std::vector<std::pair<juce::AudioPluginFormat*, juce::FileSearchPath>> targets;
        juce::Component::SafePointer<MainComponent> main;
    };
    startupPluginScanner = std::make_unique<ScannerThread>(session.knownPluginList(), session.pluginScanDeadMansPedal(),
        std::move(targets), juce::Component::SafePointer<MainComponent>(this));
    startupPluginScanner->startThread(juce::Thread::Priority::low);
}
void MainComponent::stopStartupPluginScan()
{
    if (!startupPluginScanner) return;
    startupPluginScanner->signalThreadShouldExit();
    startupPluginScanner->stopThread(3000);
    startupPluginScanner.reset();
}
void MainComponent::applyAppearanceTheme(style::Theme theme)
{
    if (!showResult(saveAppearanceTheme(session.applicationSettings(), theme))) return;
    showStatus("Appearance: " + style::themeName(theme));
    commands.manager.commandStatusChanged();
}
bool MainComponent::interfaceScaleFits(int percent) const
{
    return interfaceScale::fits(interfaceScale::usableArea(getTopLevelComponent()), percent);
}
void MainComponent::applyInterfaceScale(int percent)
{
    if (!interfaceScaleFits(percent) || !showResult(interfaceScale::save(session.applicationSettings(), percent))) return;
    interfaceScale::apply(percent, getTopLevelComponent());
    showStatus("Interface scale: " + interfaceScale::name(percent));
    commands.manager.commandStatusChanged();
}
std::unique_ptr<AudioSettingsPanel> MainComponent::makeAudioSettingsPanel()
{
    auto panel = std::make_unique<AudioSettingsPanel>(session.createAudioSettings());
    panel->setMetronomeLevel(session.metronomeVolumeDb());
    panel->setMetronomeResetValue(ProjectSession::metronomeDefaultDb);
    juce::Component::SafePointer<MainComponent> safe(this);
    // D30: the click level is an application setting, applied to the open document without
    // dirtying a clean one and never entering the undo history.
    panel->onMetronomeLevel = [safe](double db)
    {
        if (safe) safe->showResult(safe->session.setMetronomeVolumeDb(db));
    };
    panel->onLatencyMode = [safe](bool automatic)
    {
        if (safe) safe->commands.invoke(automatic ? command::lowLatencyAutomatic : command::lowLatencyManual);
    };
    panel->onLatencyToggle = [safe] { if (safe) safe->commands.invoke(command::lowLatencyToggle); };
    panel->onLatencyBuffer = [safe](int samples)
    {
        if (safe) { safe->showResult(safe->session.setLowLatencyBufferSize(samples)); safe->refreshAudioSettingsHints(); }
    };
    panel->setLatencyState(session.lowLatencyAutomatic(), session.lowLatencyEnabled(), session.isRecording(),
        session.availableBufferSizes(), session.lowLatencyBufferSize(), session.lowLatencyStatus());
    panel->onSelectAll = [safe](bool inputs)
    {
        if (safe) safe->commands.invoke(inputs ? command::selectAllAudioInputs : command::selectAllAudioOutputs);
    };
    panel->onCommandKey = [safe](const juce::KeyPress& key)
    {
        if (!safe) return false;
        const auto id = safe->commands.manager.getKeyMappings()->findCommandForKeyPress(key);
        return (id == command::selectAllAudioInputs || id == command::selectAllAudioOutputs
            || id == command::lowLatencyToggle || id == command::lowLatencyManual
            || id == command::lowLatencyAutomatic || id == command::lowLatencyBuffer)
            && safe->dispatchCommandKey(key, safe->commandContext());
    };
    panel->setHints(commands.shortcut(command::selectAllAudioInputs), commands.shortcut(command::selectAllAudioOutputs));
    panel->setLatencyHints(commands.shortcut(command::lowLatencyManual), commands.shortcut(command::lowLatencyAutomatic),
        commands.shortcut(command::lowLatencyToggle), commands.shortcut(command::lowLatencyBuffer));
    // D137: the table edits the corrections; its buttons run their commands.
    panel->latencyTable.onEdit = [safe](int buffer, std::optional<int> samples)
    { return safe ? safe->editRecordingLatency(buffer, samples) : juce::Result::ok(); };
    panel->latencyTable.onCalibrate = [safe] { if (safe) safe->commands.invoke(command::calibrateRecordingLatency); };
    panel->latencyTable.onReset = [safe] { if (safe) safe->commands.invoke(command::resetRecordingLatency); };
    recordingLatencyShown.clear();
    juce::MessageManager::callAsync([safe] { if (safe) safe->refreshRecordingLatency(); }); // once the panel is in its window
    return panel;
}
AudioSettingsPanel* MainComponent::audioSettingsPanel() const
{
    if (settingsWindow == nullptr) return nullptr;
    if (auto* settings = dynamic_cast<SettingsPanel*>(settingsWindow->getContentComponent()))
        return dynamic_cast<AudioSettingsPanel*>(settings->page());
    return nullptr;
}
ArticulationLibrariesPage* MainComponent::articulationLibrariesPage() const
{
    if (settingsWindow == nullptr) return nullptr;
    if (auto* settings = dynamic_cast<SettingsPanel*>(settingsWindow->getContentComponent()))
        return dynamic_cast<ArticulationLibrariesPage*>(settings->page());
    return nullptr;
}
std::unique_ptr<juce::Component> MainComponent::makeArticulationLibrariesPage()
{
    juce::Component::SafePointer<MainComponent> safe(this);
    ArticulationLibrariesPage::Services services;
    services.store = &articulationLibraryStore;
    services.shortcut = [safe](int id) { return safe ? safe->commands.shortcut(id) : juce::String(); };
    articulationLibraryStore.refresh();
    return std::make_unique<ArticulationLibrariesPage>(std::move(services));
}
void MainComponent::showSettings(int category)
{
    if (category < 0) category = lastSettingsCategory;
    if (settingsWindow)
    {
        if (auto* settings = dynamic_cast<SettingsPanel*>(settingsWindow->getContentComponent()))
            if (settings->category() != category) settings->showCategory(category);
        settingsWindow->toFront(true);
        return;
    }
    roll.cancelGesture();
    juce::Component::SafePointer<MainComponent> safe(this);
    using Setting = SettingsPanel::Setting;
    std::vector<SettingsPanel::Category> categories;
    categories.push_back({ "Audio", {
        Setting { "Output device", "Audio interface for playback", "device interface coreaudio asio driver" },
        Setting { "Input device", "Audio interface for recording", "device interface microphone" },
        Setting { "Sample rate", "Hz", "rate khz" },
        Setting { "Buffer size", "samples and ms", "buffer latency block" },
        Setting { "Input and output channels", "Enable channels, Select all", "channels inputs outputs" },
        Setting { "Audio input groups", "Mono or stereo inputs", "groups mono stereo pair" },
        Setting { "Metronome click level", "dB", "click metronome level volume" },
        Setting { "Low latency", "Manual or while recording", "latency low monitoring recording" },
        Setting { "Low-latency buffer", "samples", "latency buffer" },
        Setting { "Recording latency", "Corrections per buffer size, Calibrate", "latency recording calibrate calibration loopback offset" } },
        [safe]() -> std::unique_ptr<juce::Component> { return safe ? safe->makeAudioSettingsPanel() : nullptr; } });
    categories.push_back({ "MIDI", {
        Setting { "Chase MIDI state on locate", "Controllers, pitch bend and pressure before the play position", "chase controllers locate" },
        Setting { "Tap tempo MIDI trigger", "Learn or clear the note or CC that taps", "tap tempo learn trigger" },
        Setting { "Automatic MIDI monitoring", "Manual, on arm, on selection, on arm or selection", "monitor monitoring auto automatic arm selection speaker" } },
        [safe]() -> std::unique_ptr<juce::Component>
        {
            if (!safe) return nullptr;
            auto rows = std::make_unique<SettingsRows>();
            auto chase = std::make_unique<juce::ToggleButton>("On");
            chase->setTitle("Chase MIDI state on locate");
            chase->setToggleState(safe->session.midiChaseEnabled(), juce::dontSendNotification);
            auto* toggle = chase.get();
            chase->onClick = [safe, toggle] { if (safe) safe->commands.invoke(command::chaseMidiState); if (safe) toggle->setToggleState(safe->session.midiChaseEnabled(), juce::dontSendNotification); };
            rows->add("Chase MIDI state", std::move(chase), "Restore controllers, pitch bend and pressure from the parts before the play position");
            auto trigger = std::make_unique<juce::TextButton>(safe->session.tapTrigger() ? safe->session.tapTrigger()->describe() : juce::String("Learn..."));
            trigger->setTooltip(withShortcut("Learn the MIDI note or CC that taps the tempo", safe->commands.shortcut(command::tapTempoLearn), "  ("));
            trigger->onClick = [safe] { if (safe) safe->commands.invoke(command::tapTempoLearn); };
            rows->add("Tap tempo trigger", std::move(trigger), "The next note or CC from a MIDI input becomes the trigger; Escape cancels");
            auto clear = std::make_unique<juce::TextButton>("Clear trigger");
            clear->setEnabled(safe->session.tapTrigger().has_value());
            clear->onClick = [safe] { if (safe) safe->commands.invoke(command::tapTempoClear); };
            rows->add("", std::move(clear));
            // D67: up to four exclusive choices are a segmented control (UI library).
            auto automatic = std::make_unique<style::SegmentedControl>(juce::StringArray { "Manual", "Arm", "Selection", "Arm or selection" });
            auto* modes = automatic.get();
            modes->setTitle("Automatic MIDI monitoring");
            modes->setSelected(static_cast<int>(safe->session.autoMonitoring()));
            modes->onSelect = [safe](int i)
            {
                if (safe) safe->session.setAutoMonitoring(static_cast<ProjectSession::AutoMonitoring>(juce::jlimit(0, 3, i)));
                if (safe) safe->refresh();
            };
            rows->add("Automatic MIDI monitoring", std::move(automatic),
                      "Tracks set to Auto monitor when this holds. Audio input monitoring is never automatic.");
            return rows;
        } });
    categories.push_back({ "Plugins", {
        Setting { "Preferred format", "AU or VST3 for plugins installed in both", "preferred format au vst3 audio unit plugin picker" },
        Setting { "Quarantined plugins", "Retry or release", "quarantine quarantined crash failed broken sandbox retry release" },
        Setting { "Scanned plugins", "VST3 and Audio Unit", "plugins scan rescan discover vst3 au audio unit" },
        Setting { "Declared latency", "Shown per plugin", "latency plugin" } },
        [safe]() -> std::unique_ptr<juce::Component>
        {
            if (!safe) return nullptr;
            // UI10.7 + Plugins search / Rescan AU & VST3: preferred format, quarantine, search + prominent Rescan/Options bar, filtered list.
            struct FilteredPluginTableModel final : juce::TableListBoxModel
            {
                juce::KnownPluginList& known;
                juce::PluginListComponent& ownerList;
                juce::String query;
                juce::Array<juce::PluginDescription> rows;
                int sortColumn = 1;
                bool sortForward = true;

                FilteredPluginTableModel(juce::KnownPluginList& k, juce::PluginListComponent& o) : known(k), ownerList(o) { rebuild(); }
                void setQuery(const juce::String& q)
                {
                    const auto trimmed = q.trim().toLowerCase();
                    if (query == trimmed) return;
                    query = trimmed;
                    rebuild();
                }
                void rebuild()
                {
                    rows.clear();
                    for (const auto& desc : known.getTypes())
                    {
                        if (query.isEmpty()
                            || desc.name.toLowerCase().contains(query)
                            || desc.manufacturerName.toLowerCase().contains(query)
                            || desc.pluginFormatName.toLowerCase().contains(query)
                            || desc.category.toLowerCase().contains(query))
                            rows.add(desc);
                    }
                    std::stable_sort(rows.begin(), rows.end(), [this](const juce::PluginDescription& a, const juce::PluginDescription& b)
                    {
                        const auto field = [this](const juce::PluginDescription& d) -> const juce::String&
                        {
                            switch (sortColumn)
                            {
                                case 2: return d.pluginFormatName;
                                case 3: return d.category;
                                case 4: return d.manufacturerName;
                                case 5: return d.descriptiveName;
                                default: return d.name;
                            }
                        };
                        const int cmp = field(a).compareNatural(field(b));
                        return sortForward ? cmp < 0 : cmp > 0;
                    });
                    ownerList.getTableListBox().updateContent();
                    ownerList.getTableListBox().repaint();
                }
                int getNumRows() override { return rows.size(); }
                void paintRowBackground(juce::Graphics& g, int rowNumber, int, int, bool rowIsSelected) override
                {
                    if (rowIsSelected)
                        g.fillAll(palette::surface.interpolatedWith(style::colours::peacock, style::isLightTheme() ? 0.22f : 0.45f));
                    else if (rowNumber % 2 != 0)
                        g.fillAll(palette::surface.withAlpha(0.35f));
                }
                void paintCell(juce::Graphics& g, int rowNumber, int columnId, int width, int height, bool) override
                {
                    if (!juce::isPositiveAndBelow(rowNumber, rows.size())) return;
                    const auto& d = rows.getReference(rowNumber);
                    juce::String text;
                    switch (columnId)
                    {
                        case 1: text = d.name; break;
                        case 2: text = d.pluginFormatName; break;
                        case 3: text = d.category; break;
                        case 4: text = d.manufacturerName; break;
                        case 5: text = d.descriptiveName.isNotEmpty() ? d.descriptiveName : d.version; break;
                        default: break;
                    }
                    g.setColour(columnId == 1 ? palette::text : palette::secondary);
                    g.setFont(columnId == 1 ? style::font().boldened() : style::font(style::metrics::small));
                    g.drawText(text, 6, 0, std::max(0, width - 12), height, juce::Justification::centredLeft, true);
                }
                void sortOrderChanged(int newSortColumnId, bool isForwards) override
                {
                    sortColumn = newSortColumnId;
                    sortForward = isForwards;
                    rebuild();
                }
                void cellClicked(int rowNumber, int, const juce::MouseEvent& e) override
                {
                    if (!e.mods.isPopupMenu() || !juce::isPositiveAndBelow(rowNumber, rows.size())) return;
                    const auto& chosen = rows.getReference(rowNumber);
                    const auto all = known.getTypes();
                    int fullIndex = -1;
                    for (int i = 0; i < all.size(); ++i)
                        if (all.getReference(i).createIdentifierString() == chosen.createIdentifierString()) { fullIndex = i; break; }
                    if (fullIndex < 0) return;
                    auto menu = ownerList.createMenuForRow(fullIndex);
                    menu.setLookAndFeel(&ownerList.getLookAndFeel());
                    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&ownerList).withMousePosition());
                }
            };

            struct PluginsPage final : juce::Component, public juce::ChangeListener, private juce::Timer
            {
                SettingsRows rows;
                std::unique_ptr<QuarantineList> quarantine; // D88
                style::SearchField search;
                juce::TextButton rescanAllButton { "Rescan AU & VST3" };
                juce::TextButton optionsButton { juce::String::fromUTF8("Options \xe2\x96\xbe") };
                std::unique_ptr<juce::PluginListComponent> list;
                FilteredPluginTableModel* tableModel = nullptr;
                juce::AudioPluginFormatManager* formatManager = nullptr;
                juce::KnownPluginList* knownList = nullptr;
                std::vector<juce::AudioPluginFormat*> pendingFormats;
                std::function<void()> onScanFinished;

                ~PluginsPage() override
                {
                    stopTimer();
                    if (knownList != nullptr) knownList->removeChangeListener(this);
                }
                void changeListenerCallback(juce::ChangeBroadcaster*) override
                {
                    if (tableModel != nullptr) tableModel->rebuild();
                }
                void startRescanAll()
                {
                    if (list == nullptr || formatManager == nullptr) return;
                    pendingFormats.clear();
                    for (auto* format : formatManager->getFormats())
                    {
                        const auto name = format->getName();
                        if (name == "AudioUnit" || name == "VST3") pendingFormats.push_back(format);
                    }
                    if (pendingFormats.empty()) return;
                    if (!list->isScanning())
                    {
                        auto* first = pendingFormats.front();
                        pendingFormats.erase(pendingFormats.begin());
                        list->scanFor(*first);
                    }
                    startTimer(200);
                }
                void timerCallback() override
                {
                    if (list == nullptr) { stopTimer(); return; }
                    if (list->isScanning()) return;
                    if (!pendingFormats.empty())
                    {
                        auto* next = pendingFormats.front();
                        pendingFormats.erase(pendingFormats.begin());
                        list->scanFor(*next);
                        return;
                    }
                    stopTimer();
                    if (tableModel != nullptr) tableModel->rebuild();
                    if (onScanFinished) onScanFinished();
                }
                void resized() override
                {
                    auto area = getLocalBounds();
                    rows.setBounds(area.removeFromTop(52));
                    area.removeFromTop(8);
                    if (quarantine) { quarantine->setBounds(area.removeFromTop(quarantine->preferredHeight())); area.removeFromTop(12); }
                    auto bar = area.removeFromTop(style::metrics::controlHeight + 2);
                    optionsButton.setBounds(bar.removeFromRight(92));
                    bar.removeFromRight(6);
                    rescanAllButton.setBounds(bar.removeFromRight(138));
                    bar.removeFromRight(8);
                    search.setBounds(bar);
                    area.removeFromTop(8);
                    if (list) list->setBounds(area);
                }
            };
            auto page = std::make_unique<PluginsPage>();
            auto format = std::make_unique<style::SegmentedControl>(juce::StringArray { "AU", "VST3" });
            auto* raw = format.get();
            raw->setTitle("Preferred plugin format");
            raw->setSelected(safe->session.preferredPluginFormat() == "VST3" ? 1 : 0);
            raw->onSelect = [safe, raw](int i)
            {
                if (!safe) return;
                safe->session.setPreferredPluginFormat(i == 1 ? "VST3" : "AudioUnit");
                raw->setSelected(i);
                safe->browser.rescan();
            };
            page->rows.add("Preferred format", std::move(format), "A plugin installed in both formats loads this one; its row's menu loads the other");
            page->addAndMakeVisible(page->rows);
            // D88: the quarantine list; its selection is what Retry and Release act on.
            QuarantineList::Actions actions;
            actions.read = [safe] { return safe ? safe->session.quarantinedPlugins() : std::vector<ProjectSession::QuarantinedPlugin>(); };
            actions.select = [safe](const juce::String& plugin) { if (safe) safe->focusPlugin(plugin, true); };
            actions.retry = [safe] { if (safe) safe->commands.invoke(command::pluginRetryQuarantined); };
            actions.release = [safe] { if (safe) safe->commands.invoke(command::pluginReleaseQuarantined); };
            actions.shortcut = [safe](bool retry)
            { return safe ? safe->commands.shortcut(retry ? command::pluginRetryQuarantined : command::pluginReleaseQuarantined) : juce::String(); };
            page->quarantine = std::make_unique<QuarantineList>(std::move(actions));
            page->addAndMakeVisible(*page->quarantine);
            safe->quarantineList = page->quarantine.get();

            page->formatManager = &safe->session.pluginFormatManager();
            page->knownList = &safe->session.knownPluginList();
            page->onScanFinished = [safe] { if (safe) safe->browser.rescan(); };

            page->search.setTitle("Search scanned plugins");
            page->search.setTextToShowWhenEmpty("Search plugins by name, maker or format", palette::disabled);
            page->addAndMakeVisible(page->search);

            page->rescanAllButton.setTitle("Rescan AU and VST3 plugins");
            page->rescanAllButton.setTooltip(withShortcut("Scan both Audio Unit and VST3 plugin folders", safe->commands.shortcut(command::rescanAllPlugins), "  ("));
            page->rescanAllButton.setColour(juce::TextButton::buttonColourId, style::colours::peacock);
            page->rescanAllButton.setColour(juce::TextButton::textColourOffId, style::foregroundFor(style::colours::peacock));
            page->addAndMakeVisible(page->rescanAllButton);

            page->optionsButton.setTitle("Plugin scan options");
            page->optionsButton.setTooltip("Scan individual formats, edit search paths, or remove missing plugins");
            page->optionsButton.setColour(juce::TextButton::buttonColourId, palette::field);
            page->optionsButton.setColour(juce::TextButton::textColourOffId, palette::text);
            page->addAndMakeVisible(page->optionsButton);

            // Stop any in-flight startup scan before PluginListComponent inspects PluginScanDeadMansPedal,
            // so a plugin currently being scanned is not mistaken for a crash and blacklisted.
            safe->stopStartupPluginScan();
            page->list = safe->session.createPluginSettings();
            if (page->list)
            {
                page->list->setLookAndFeel(&safe->look);
                page->list->getOptionsButton().setVisible(false);
                auto model = std::make_unique<FilteredPluginTableModel>(*page->knownList, *page->list);
                page->tableModel = model.get();
                page->list->setTableModel(model.release());
                page->knownList->addChangeListener(page.get());
                auto* pagePtr = page.get();
                page->search.onTextChange = [pagePtr]
                {
                    if (pagePtr->tableModel != nullptr) pagePtr->tableModel->setQuery(pagePtr->search.getText());
                };
                page->rescanAllButton.onClick = [pagePtr] { pagePtr->startRescanAll(); };
                page->optionsButton.onClick = [pagePtr, safe]
                {
                    if (!safe || pagePtr->list == nullptr) return;
                    juce::PopupMenu menu;
                    menu.setLookAndFeel(&safe->look);
                    menu.addItem(10001, juce::String::fromUTF8("Rescan AU & VST3…"));
                    menu.addSeparator();
                    auto builtIn = pagePtr->list->createOptionsMenu();
                    for (juce::PopupMenu::MenuItemIterator it(builtIn); it.next();)
                        menu.addItem(it.getItem());
                    juce::Component::SafePointer<PluginsPage> safePage(pagePtr);
                    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&pagePtr->optionsButton),
                        [safePage](int id)
                        {
                            if (!safePage) return;
                            if (id == 10001) safePage->startRescanAll();
                        });
                };
                page->addAndMakeVisible(*page->list);
                juce::Component::SafePointer<PluginsPage> safePage(page.get());
                safe->triggerRescanAllPlugins = [safePage] { if (safePage) safePage->startRescanAll(); };
            }
            return page;
        } });
    categories.push_back({ "Editing", {
        Setting { "Legato overlap", "ticks, 960 per quarter", "legato overlap ticks" },
        Setting { "Chord gestures", "Control or Command builds a chord from a note; with Option it strums",
                  "keyboard gestures chord build strum modifier control command" },
        Setting { "Anti-click fades", "5 ms on every audio part edge that has no fade", "anti click fade audio edge declick" },
        Setting { "Part zones", "With Select, the upper half of a part selects a range", "part zones range selection upper half select" },
        Setting { "Comp crossfade", "ms at every audio comp cut, saved with the project", "comp crossfade takes cut audio playlist" } },
        [safe]() -> std::unique_ptr<juce::Component>
        {
            if (!safe) return nullptr;
            auto rows = std::make_unique<SettingsRows>();
            auto field = std::make_unique<juce::TextEditor>();
            field->setTitle("Legato overlap (ticks)");
            field->setInputRestrictions(3, "0123456789");
            field->setText(juce::String(safe->session.legatoOverlapTicks()), juce::dontSendNotification);
            auto* raw = field.get();
            const auto commit = [safe, raw]
            {
                if (!safe) return;
                if (const auto text = raw->getText().trim(); text.isNotEmpty())
                    safe->showResult(safe->session.setLegatoOverlapTicks(text.getIntValue()));
                raw->setText(juce::String(safe->session.legatoOverlapTicks()), juce::dontSendNotification);
                safe->functionsDrawer.setLegatoOverlap(safe->session.legatoOverlapTicks());
            };
            field->onReturnKey = commit;
            field->onFocusLost = commit;
            rows->add("Legato overlap (tick)", std::move(field), "0-960 ticks, 960 per quarter; the same value as the Legato section of the MIDI functions drawer");
            // D06.3 (Keyboard › Gestures in the spec): the modifier of the build and strum gestures.
            auto modifier = std::make_unique<juce::ComboBox>();
            modifier->setTitle("Chord gestures modifier");
            modifier->addItem(juce::String::fromUTF8("⌃ Control"), 1);
            modifier->addItem(juce::String::fromUTF8("⌘ Command"), 2);
            modifier->setSelectedId(safe->session.chordGesturesUseCommand() ? 2 : 1, juce::dontSendNotification);
            auto* box = modifier.get();
            modifier->onChange = [safe, box] { if (safe) safe->session.setChordGesturesUseCommand(box->getSelectedId() == 2); };
            rows->add("Chord gestures", std::move(modifier),
                      juce::String::fromUTF8("Drag up from a note to stack thirds (⇧ by semitone); with ⌥ drag on a chord to strum it"));
            // D70: the checkbox runs the Anti-click Fades command, so it can be bound to a key.
            auto antiClick = std::make_unique<juce::ToggleButton>("On");
            antiClick->setTitle("Anti-click fades on audio parts");
            antiClick->setToggleState(safe->session.antiClickFades(), juce::dontSendNotification);
            antiClick->setTooltip(withShortcut("Anti-click fades", safe->commands.shortcut(command::antiClickFades), "  ("));
            auto* toggle = antiClick.get();
            antiClick->onClick = [safe, toggle] { if (safe) { safe->commands.invoke(command::antiClickFades); toggle->setToggleState(safe->session.antiClickFades(), juce::dontSendNotification); } };
            rows->add("Anti-click fades", std::move(antiClick),
                      "Adds a 5 ms fade to every audio part edge that has no fade. Not drawn; playback and render follow it at once.");
            // D112: off by default.
            auto zones = std::make_unique<juce::ToggleButton>("Upper half selects a range");
            zones->setTitle("Part zones");
            zones->setToggleState(safe->session.partZones(), juce::dontSendNotification);
            auto* zonesToggle = zones.get();
            zones->onClick = [safe, zonesToggle] { if (safe) safe->session.setPartZones(zonesToggle->getToggleState()); };
            rows->add("Part zones", std::move(zones),
                      "With Select, drag the upper half of a part for a range, the lower half to move it. Off by default.");
            // D76 board F: the project's comp crossfade, a value slider; cuts given their own length keep it.
            auto compFade = std::make_unique<juce::Slider>();
            compFade->setRange(0, audioTakes::maximumFade * 1000.0, 1);
            style::makeValueSlider(*compFade, audioTakes::defaultFade * 1000.0, false);
            compFade->setTitle("Comp crossfade (ms)");
            compFade->textFromValueFunction = [](double v) { return juce::String(juce::roundToInt(v)) + " ms"; };
            compFade->setValue(safe->session.compCrossfadeDefault() * 1000.0, juce::dontSendNotification);
            auto* slider = compFade.get();
            const auto commitFade = [safe, slider]
            {
                if (!safe) return;
                safe->showResult(safe->session.setCompCrossfadeDefault(slider->getValue() / 1000.0));
                slider->setValue(safe->session.compCrossfadeDefault() * 1000.0, juce::dontSendNotification);
                safe->refresh();
            };
            compFade->onValueChange = [slider, commitFade] { if (!slider->isMouseButtonDown()) commitFade(); };
            compFade->onDragEnd = commitFade;
            rows->add("Comp crossfade", std::move(compFade),
                      juce::String::fromUTF8("0–200 ms · 0 = hard cut · saved with the project. The crossfade at every cut of an audio comp; cuts you dragged keep their own length."));
            return rows;
        } });
    categories.push_back({ "Automation", {
        Setting { "Touch glide", "ms back to the curve", "touch glide latch automation" } },
        [safe]() -> std::unique_ptr<juce::Component>
        {
            if (!safe) return nullptr;
            auto rows = std::make_unique<SettingsRows>();
            auto field = std::make_unique<juce::TextEditor>();
            field->setTitle("Touch glide (ms)");
            field->setInputRestrictions(5, "0123456789");
            field->setText(juce::String(safe->session.automationGlideMs()), juce::dontSendNotification);
            auto* raw = field.get();
            const auto commit = [safe, raw]
            {
                if (!safe) return;
                if (const auto text = raw->getText().trim(); text.isNotEmpty())
                    safe->showResult(safe->session.setAutomationGlideMs(text.getIntValue()));
                raw->setText(juce::String(safe->session.automationGlideMs()), juce::dontSendNotification);
            };
            field->onReturnKey = commit;
            field->onFocusLost = commit;
            rows->add("Touch glide (ms)", std::move(field), "How long a released control takes to return to its curve, and Latch at stop. 0 ms jumps back");
            return rows;
        } });
    categories.push_back({ "Keyboard shortcuts", {
        Setting { "Keyboard shortcuts", "Assign, remove and reset keys", "keys keyboard shortcuts bindings hotkeys" } },
        [safe]() -> std::unique_ptr<juce::Component>
        {
            if (!safe) return nullptr;
            struct ThemedKeyMappingEditor final : juce::KeyMappingEditorComponent
            {
                using juce::KeyMappingEditorComponent::KeyMappingEditorComponent;
                void lookAndFeelChanged() override
                {
                    setColours(palette::surface, palette::text);
                    juce::KeyMappingEditorComponent::lookAndFeelChanged();
                }
            };
            auto editor = std::make_unique<ThemedKeyMappingEditor>(*safe->commands.manager.getKeyMappings(), true);
            editor->setColours(palette::surface, palette::text);
            return editor;
        } });
    categories.push_back({ "Startup", {
        Setting { "On launch", "Show the session chooser, reopen the last session or start empty",
                  "startup launch reopen last session open recent chooser empty" } },
        [safe]() -> std::unique_ptr<juce::Component>
        {
            if (!safe) return nullptr;
            auto rows = std::make_unique<SettingsRows>();
            auto choice = std::make_unique<StartupModeChoice>(safe->session.startupMode(),
                [safe](ProjectSession::StartupMode mode) { if (safe) safe->showResult(safe->session.setStartupMode(mode)); });
            const auto last = safe->session.lastDocument();
            rows->add("On launch", std::move(choice),
                      last == juce::File() ? juce::String("No session opened or saved yet") : "Last: " + last.getFullPathName());
            return rows;
        } });
    categories.push_back({ "Appearance", {
        Setting { "Theme", "Composer Dark, Composer Light or Composer Grey", "theme appearance dark light grey gray colour color" },
        Setting { "Interface scale", "Size of text, controls and tracks in every Clef window", "interface scale size zoom text larger bigger font display hidpi" },
        Setting { "Track icons", "Where the icons of tracks and folders are shown", "track icons icon instrument headers folders mixer channel strip" } },
        [safe]() -> std::unique_ptr<juce::Component>
        {
            if (!safe) return nullptr;
            struct AppearancePage final : juce::Component, interfaceScale::Dependent
            {
                explicit AppearancePage(juce::Component::SafePointer<MainComponent> o) : owner(o)
                {
                    auto control = std::make_unique<style::SegmentedControl>(juce::StringArray {
                        style::themeName(style::Theme::dark), style::themeName(style::Theme::light), style::themeName(style::Theme::grey) });
                    themes = control.get();
                    themes->setTitle("Theme");
                    themes->setSelected(static_cast<int>(style::currentTheme()));
                    const auto tip = [owner = owner](style::Theme theme, int id)
                    {
                        return owner ? withShortcut(style::themeName(theme), owner->commands.shortcut(id), "  (") : style::themeName(theme);
                    };
                    themes->segment(0).setTooltip(tip(style::Theme::dark, command::themeComposerDark));
                    themes->segment(1).setTooltip(tip(style::Theme::light, command::themeComposerLight));
                    themes->segment(2).setTooltip(tip(style::Theme::grey, command::themeComposerGrey));
                    themes->onSelect = [owner = owner](int index)
                    {
                        if (!owner) return;
                        const int id = index == 1 ? command::themeComposerLight
                                     : index == 2 ? command::themeComposerGrey : command::themeComposerDark;
                        owner->commands.invoke(id);
                    };
                    rows.add("Theme", std::move(control),
                             "Applies across open Clef windows immediately and is saved for this computer without affecting projects.");
                    juce::StringArray names;
                    for (const int percent : interfaceScale::percents) names.add(interfaceScale::name(percent));
                    auto sizes = std::make_unique<style::SegmentedControl>(names);
                    scale = sizes.get();
                    scale->setTitle("Interface scale");
                    scale->onSelect = [owner = owner](int index) { if (owner) owner->commands.invoke(command::interfaceScale100 + index); };
                    rows.add("Interface scale", std::move(sizes), "Enlarges text, controls and tracks in every Clef window. Plugin windows keep their own size.");
                    // D149: applied at once, without touching the project.
                    struct Places final : juce::Component
                    {
                        void resized() override
                        {
                            auto area = getLocalBounds();
                            for (auto& box : boxes) box->setBounds(area.removeFromTop(style::metrics::controlHeight));
                        }
                        std::vector<std::unique_ptr<juce::ToggleButton>> boxes;
                    };
                    auto places = std::make_unique<Places>();
                    if (owner)
                        for (const auto& [text, place] : { std::pair("Track headers", trackIcons::headers), std::pair("Folders", trackIcons::folders),
                                                           std::pair("Mixer", trackIcons::mixer), std::pair("Channel strip", trackIcons::channelStrip) })
                        {
                            auto& box = *places->boxes.emplace_back(std::make_unique<juce::ToggleButton>(text));
                            box.setTitle(juce::String("Track icons: ") + text);
                            box.setToggleState(trackIcons::shown(owner->session.applicationSettings(), place), juce::dontSendNotification);
                            box.onClick = [owner = owner, live = &box, place = place]
                            {
                                if (!owner || !owner->showResult(trackIcons::show(owner->session.applicationSettings(), place, live->getToggleState()))) return;
                                owner->refresh();
                                owner->arrangement.repaint();
                            };
                            places->addAndMakeVisible(box);
                        }
                    const int placesHeight = static_cast<int>(places->boxes.size()) * style::metrics::controlHeight;
                    rows.add("Track icons", std::move(places), "Where a chosen icon is shown. Without it, headers show the MIDI, audio or folder glyph.", placesHeight);
                    interfaceScaleChanged();
                    addAndMakeVisible(rows);
                    style::addThemeListener(this, [this](style::Theme next)
                    {
                        if (themes != nullptr) themes->setSelected(static_cast<int>(next));
                    });
                }
                ~AppearancePage() override { style::removeThemeListener(this); }
                void resized() override { rows.setBounds(getLocalBounds()); }
                void interfaceScaleChanged() override
                {
                    if (!owner) return;
                    juce::StringArray tooLarge;
                    for (int i = 0; i < scale->size(); ++i)
                    {
                        const int percent = interfaceScale::percents[static_cast<size_t>(i)];
                        const bool available = owner->interfaceScaleFits(percent);
                        if (!available) tooLarge.add(interfaceScale::name(percent));
                        auto& segment = scale->segment(i);
                        segment.setEnabled(available);
                        segment.setTooltip(available ? withShortcut(interfaceScale::name(percent), owner->commands.shortcut(command::interfaceScale100 + i), "  (")
                                                     : interfaceScale::name(percent) + " needs a larger display.");
                        if (percent == interfaceScale::current()) scale->setSelected(i);
                    }
                    juce::String caption = "Enlarges text, controls and tracks in every Clef window. Plugin windows keep their own size.";
                    if (!tooLarge.isEmpty())
                        caption << " " << tooLarge.joinIntoString(", ") << (tooLarge.size() == 1 ? " needs" : " need") << " a larger display.";
                    rows.setCaption(1, caption);
                }
                juce::Component::SafePointer<MainComponent> owner;
                SettingsRows rows;
                style::SegmentedControl* themes = nullptr;
                style::SegmentedControl* scale = nullptr;
            };
            return std::make_unique<AppearancePage>(safe);
        } });
    categories.push_back({ "General", {
        Setting { "Follow playhead", "Arrangement and piano roll scroll with the playhead", "follow playhead scroll sync arrangement piano roll" },
        Setting { "Scrolling", "Page, or continuous under a still playhead", "scrolling continuous page playhead centre center follow" },
        Setting { "Open plugin window on load", "A loaded plugin shows its window at once", "plugin window open load editor" },
        Setting { "Autosave", "Minutes between crash-recovery snapshots", "autosave auto save recovery backup snapshot interval minutes crash" } },
        [safe]() -> std::unique_ptr<juce::Component>
        {
            if (!safe) return nullptr;
            auto rows = std::make_unique<SettingsRows>();
            const auto toggle = [safe, &rows](const juce::String& label, int id, std::function<bool()> state, const juce::String& caption)
            {
                auto button = std::make_unique<juce::ToggleButton>("On");
                button->setTitle(label);
                button->setToggleState(state(), juce::dontSendNotification);
                auto* raw = button.get();
                button->onClick = [safe, raw, id, state] { if (!safe) return; safe->commands.invoke(id); raw->setToggleState(state(), juce::dontSendNotification); };
                rows->add(label, std::move(button), caption);
            };
            // D143: how the views follow, while Follow playhead is on.
            auto scrolling = std::make_unique<style::SegmentedControl>(juce::StringArray { "Page", "Continuous" });
            scrolling->setTitle("Scrolling");
            scrolling->setSelected(safe->session.continuousScrolling() ? 1 : 0);
            scrolling->setEnabled(safe->session.followPlayhead());
            scrolling->segment(1).setTooltip(withShortcut("Continuous", safe->commands.shortcut(command::toggleContinuousScrolling), "  ("));
            scrolling->onSelect = [safe, control = scrolling.get()](int index)
            {
                if (!safe) return;
                if ((index == 1) != safe->session.continuousScrolling()) safe->commands.invoke(command::toggleContinuousScrolling);
                control->setSelected(safe->session.continuousScrolling() ? 1 : 0);
            };
            toggle("Follow playhead", command::toggleFollowPlayhead, [safe, control = juce::Component::SafePointer<juce::Component>(scrolling.get())]
                   {
                       const bool on = safe && safe->session.followPlayhead();
                       if (control != nullptr) control->setEnabled(on);
                       return on;
                   },
                   "During playback, recording and after a locate, the arrangement and the piano roll scroll to keep the playhead in view");
            rows->add("Scrolling", std::move(scrolling),
                      "Page jumps when the playhead leaves the view; Continuous keeps it at the centre and scrolls the music");
            toggle("Open plugin on load", command::toggleOpenPluginOnLoad, [safe] { return safe && safe->session.openPluginOnLoad(); },
                   "A loaded instrument or effect opens its window at once; off, a double-click on its slot opens it");
            auto every = std::make_unique<juce::Slider>();
            every->setRange(ProjectSession::minimumRecoveryMinutes, ProjectSession::maximumRecoveryMinutes, 1);
            style::makeValueSlider(*every, ProjectSession::defaultRecoveryMinutes, false);
            every->setTitle("Autosave every (min)");
            every->textFromValueFunction = [](double v) { return juce::String(juce::roundToInt(v)) + " min"; };
            every->setValue(safe->session.recoveryIntervalMinutes(), juce::dontSendNotification);
            auto* slider = every.get();
            const auto commitEvery = [safe, slider] { if (safe) safe->session.setRecoveryIntervalMinutes(juce::roundToInt(slider->getValue())); };
            every->onValueChange = [slider, commitEvery] { if (!slider->isMouseButtonDown()) commitEvery(); };
            every->onDragEnd = commitEvery;
            rows->add("Autosave every", std::move(every),
                      juce::String::fromUTF8("1\xe2\x80\x93" "30 min \xc2\xb7 saved for this computer. A crash-recovery snapshot of a modified project; stopping a recording still saves one at once."));
            return rows;
        } });
    // D80: the LAME encoder MP3 renders use.
    categories.push_back({ "Render", {
        Setting { "MP3 encoder", "The LAME executable MP3 renders use", "mp3 lame encoder render export bounce" },
        Setting { "Freeze tail", "Seconds a frozen track's file runs past its last part", "freeze tail reverb release frozen track" } },
        [safe]() -> std::unique_ptr<juce::Component>
        {
            if (!safe) return nullptr;
            auto rows = std::make_unique<SettingsRows>();
            auto field = std::make_unique<juce::TextEditor>();
            field->setTitle("MP3 encoder (LAME) path");
            field->setTextToShowWhenEmpty("/opt/homebrew/bin/lame", palette::disabled);
            field->setText(safe->session.lamePath(), juce::dontSendNotification);
            auto* raw = field.get();
            const auto found = [safe] {
                const auto lame = renderExport::lameExecutable(safe->session.lamePath());
                return lame.existsAsFile() ? "In use: " + lame.getFullPathName() : juce::String("No LAME encoder found: MP3 is unavailable.");
            };
            auto* rowsRaw = rows.get();
            const auto commit = [safe, raw, found, rowsRaw]
            {
                if (!safe) return;
                safe->session.setLamePath(raw->getText());
                rowsRaw->setCaption(0, "Empty looks in /opt/homebrew/bin, /usr/local/bin and /usr/bin. " + found());
            };
            field->onReturnKey = commit;
            field->onFocusLost = commit;
            rows->add("MP3 encoder (LAME)", std::move(field), "Empty looks in /opt/homebrew/bin, /usr/local/bin and /usr/bin. " + found());
            // D81: the tail of every freeze, a value slider.
            auto tail = std::make_unique<juce::Slider>();
            tail->setRange(0, 30, 0.1);
            style::makeValueSlider(*tail, 2.0, false);
            tail->setTitle("Freeze tail (s)");
            tail->textFromValueFunction = [](double v) { return juce::String(v, 1) + " s"; };
            tail->setValue(safe->session.freezeTailSeconds(), juce::dontSendNotification);
            auto* slider = tail.get();
            const auto commitTail = [safe, slider] { if (safe) safe->session.setFreezeTailSeconds(slider->getValue()); };
            tail->onValueChange = [slider, commitTail] { if (!slider->isMouseButtonDown()) commitTail(); };
            tail->onDragEnd = commitTail;
            rows->add("Freeze tail", std::move(tail),
                      juce::String::fromUTF8("0\xe2\x80\x93" "30 s \xc2\xb7 saved for this computer. A frozen track's file runs this long past its last part, for reverbs and releases; it applies to the next freeze."));
            return rows;
        } });
    categories.push_back({ "Assistant", {
        Setting { "Chat", "The Assistant drawer calls the model", "assistant ai chat claude openai" },
        Setting { "Provider", "Anthropic or an OpenAI-compatible server", "provider anthropic openai ollama endpoint model" },
        Setting { "API key", "Kept in the system credential store", "api key keychain token secret" },
        Setting { "MCP server", "External clients drive Clef", "mcp server claude code desktop client token" } },
        [safe]() -> std::unique_ptr<juce::Component> { return safe ? safe->makeAssistantSettings() : nullptr; } });
    categories.push_back({ "Articulation Libraries", {
        Setting { "Libraries", "Import, edit and manage sample-library articulation maps", "articulation library libraries map keyswitch sample cinematic spitfire import json" },
        Setting { "Keyswitch defaults", "Lead time, velocity and length of keyswitches", "keyswitch lead time velocity length" },
        Setting { "Classifier hints", "Thresholds that classify notes into articulations", "classifier thresholds staccato spiccato legato marcato sustain" },
        Setting { "Gain compensation", "Level offset per articulation", "gain compensation offset db level" } },
        [safe]() -> std::unique_ptr<juce::Component> { return safe ? safe->makeArticulationLibrariesPage() : nullptr; } });
    categories.push_back({ "Transcription", {
        Setting { "Engine", "The built-in audio-to-MIDI engine, its licences, and old models to remove", "transcription audio midi model dettato licence muscriptor remove" } },
        [safe]() -> std::unique_ptr<juce::Component> { return safe ? safe->makeTranscriptionSettings() : nullptr; } });
    auto panel = std::make_unique<SettingsPanel>(std::move(categories), category);
    panel->onCategoryShown = [safe](int shown)
    {
        if (!safe) return;
        safe->lastSettingsCategory = shown;
        if (shown == settingsAudio) safe->showStatus("Playback stopped | Audio changes apply immediately and are saved for this computer");
        if (shown == settingsKeys) safe->showStatus("Edit shortcuts with + / remove; conflicts require reassignment. Changes are saved for this computer.");
    };
    panel->onClose = [safe] { if (safe && safe->settingsWindow) safe->settingsWindow->exitModalState(0); };
    panel->setSize(900, 700);
    juce::DialogWindow::LaunchOptions options;
    options.dialogTitle = "Settings";
    options.dialogBackgroundColour = palette::background;
    options.componentToCentreAround = this;
    options.associatedComponent = this;
    options.useNativeTitleBar = true;
    options.resizable = true;
    options.content.setOwned(panel.release());
    options.content->setLookAndFeel(&look);
    settingsWindow.reset(options.create());
    settingsWindow->setResizeLimits(880, 680, 1400, 1100);
    // Modal like the old Audio settings: a device change never races an edit in the main window.
    settingsWindow->enterModalState(true, juce::ModalCallbackFunction::create([safe](int)
    {
        if (safe) juce::MessageManager::callAsync([safe] { if (safe) { safe->settingsWindow.reset(); safe->updateTransport(); } });
    }), false);
    // The window is key only after the OS shows it; the search field takes the keys then.
    juce::MessageManager::callAsync([safe]
    {
        if (safe && safe->settingsWindow)
            if (auto* settings = dynamic_cast<SettingsPanel*>(safe->settingsWindow->getContentComponent())) settings->focusSearch();
    });
    updateTransport();
}
}
