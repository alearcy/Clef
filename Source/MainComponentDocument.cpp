#include "MainComponent.h"
#include "MusicXmlExportView.h"
#include "TrackDisable.h"
#include "ProjectPackage.h"
#include "ProjectTemplates.h"
#include "AudioImportViews.h"
#include "GridControls.h"
#include "AudioInputPermission.h"
#include "TrackCreationMenu.h"
#include "AudioSettingsPanel.h"
#include "SettingsPanel.h"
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
void MainComponent::confirmDiscard(std::function<void()> continuation)
{
    roll.cancelGesture();
    session.stop();
    if (showRecordingStopped())
    {
        if (!afterRecordingNotice)
            afterRecordingNotice = [this, continuation = std::move(continuation)] { confirmDiscard(continuation); };
        return;
    }
    session.synchronisePluginState();
    if (!session.isModified()) { continuation(); return; }
    if (awaitingDecision) return;
    awaitingDecision = true;
    juce::Component::SafePointer<MainComponent> safe(this);
    messageBox = style::Dialog::showScopedAsync(style::Dialog::Options().withTitle(juce::String::fromUTF8("Save changes to \xe2\x80\x9c")
                   + (session.file() == juce::File() ? juce::String("Untitled session") : session.file().getFileNameWithoutExtension())
                   + juce::String::fromUTF8("\xe2\x80\x9d?"))
        .withMessage(juce::String::fromUTF8("If you don\xe2\x80\x99t save, the changes since the last save are lost.")).withAssociatedComponent(this)
        .withButton("Save", 1).withButton(juce::String::fromUTF8("Don\xe2\x80\x99t save"), 2, true).withButton("Cancel", 0),
        [safe, continuation = std::move(continuation)](int result)
        {
            if (!safe) return;
            safe->awaitingDecision = false;
            if (result == 1)
                safe->saveDocument(false, [continuation](bool saved) { if (saved) continuation(); });
            else if (result == 2) continuation();
        });
}
void MainComponent::requestClose(std::function<void()> continuation)
{
    confirmDiscard([this, continuation = std::move(continuation)]
    {
        session.retireRecovery();
        continuation();
    });
}
void MainComponent::closeDocument()
{
    if (chooserView && chooserView->purpose() != StartupChooser::Purpose::launch) { dismissChooserPanel(); return; }
    juce::Component::SafePointer<MainComponent> safe(this);
    if (tabs && tabs->tabCount() > 1)
    {
        requestClose([safe] { if (safe) safe->tabs->closeTab(*safe); });
        return;
    }
    confirmDiscard([safe]
    {
        if (!safe || !safe->showResult(safe->session.newComposition(false))) return;
        safe->roll.resetProposedNoteLength();
        safe->clearTrackSearches();
        safe->refresh();
        safe->showStartupChooser({});
    });
}
void MainComponent::openDocument()
{
    juce::Component::SafePointer<MainComponent> safe(this);
    chooser = std::make_unique<juce::FileChooser>("Open composition", session.file(), projectPackage::openWildcard, true, false, this);
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe](const juce::FileChooser& chosen)
        {
            const auto file = chosen.getResult();
            if (!safe || file == juce::File()) return;
            if (safe->tabs) { safe->openProject(file); return; }
            safe->confirmDiscard([safe, file]
            {
                if (safe && safe->showResult(safe->session.open(file))) safe->documentOpened();
            });
        });
}
// D101: a search is view state of one document; a new or reopened document starts unfiltered.
void MainComponent::clearTrackSearches()
{
    arrangement.setTrackSearchText({});
    mixer.setSearchText({});
}
void MainComponent::documentOpened()
{
    madeForNewProject = false;
    if (chooserView) juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MainComponent>(this)] { if (safe) safe->chooserView.reset(); });
    // F03: the document reopens with its own editor panel and selection.
    editorOpen = session.documentEditorOpen();
    editorHeight = session.documentEditorHeight();
    racksHeight = session.documentRacksHeight();
    roll.resetProposedNoteLength();
    clearTrackSearches();
    refresh();
    arrangement.restoreFitView();
    // D29: a legacy document gains the master on open; the composer is told once.
    const auto notice = session.masterCreatedForDocument()
        ? "Master track added and channels routed into it. Save to keep it." : juce::String();
    auto status = juce::StringArray();
    if (notice.isNotEmpty()) status.add(notice);
    if (session.pluginWarnings().isNotEmpty()) status.add(session.pluginWarnings());
    showStatus(status.isEmpty() ? "Composition reopened." : status.joinIntoString("\n"), !status.isEmpty());
    showQuarantineNotice();
    if (!quarantineNotice) showMissingAudioNotice(); // D05: after the quarantine notice when both apply
    // An opened document starts in its editor, with no control selected.
    focusEditor();
}
namespace
{
// D97: the launch screen over the workspace while the last session loads: its name, path and the
// plugins it will instantiate. Painted once; Tracktion's load that follows blocks the message thread.
struct StartupLoadingView final : juce::Component, private juce::Timer
{
    StartupLoadingView(const juce::File& file, juce::String heading, std::vector<ProjectSession::PluginPlace> list)
        : session(file), verb(std::move(heading)), plugins(std::move(list))
    {
        setTitle(verb + " " + (file == juce::File() ? "Untitled session" : file.getFileNameWithoutExtension()));
        setInterceptsMouseClicks(true, true); // nothing underneath takes a click while it loads
        startTimerHz(60);
    }
    // Indeterminate sweep (approved board): a 30 % highlight crosses the track every 1.6 s, eased at both
    // ends. Only the bar repaints. While one plugin instantiates on the message thread it pauses.
    static constexpr double sweepSeconds = 1.6;
    double phase() const { return std::fmod((juce::Time::getMillisecondCounterHiRes() - started) / 1000.0, sweepSeconds) / sweepSeconds; }
    void timerCallback() override { if (!barArea.isEmpty()) repaint(barArea.getSmallestIntegerContainer()); }
    const double started = juce::Time::getMillisecondCounterHiRes();
    juce::Rectangle<float> barArea;
    void paint(juce::Graphics& g) override
    {
        constexpr int width = 440, shown = 12;
        const int rows = std::min(static_cast<int>(plugins.size()), shown) + (static_cast<int>(plugins.size()) > shown ? 1 : 0);
        const int height = 18 + 26 + 18 + 14 + 18 + 18 + rows * 26 + 14 + 18;
        auto area = getLocalBounds().withSizeKeepingCentre(width, height);
        // The same damask canvas and startup panel as the chooser (UI10 startup revision).
        style::paintStartupBackdrop(g, getLocalBounds());
        style::paintStartupPanel(g, area.expanded(style::startupPanelPadX, style::startupPanelPadY));
        const auto line = [&](int h, const juce::String& text, float size, juce::Colour colour, bool bold = false)
        {
            g.setColour(colour);
            g.setFont(bold ? style::font(size).boldened() : style::font(size));
            g.drawText(text, area.removeFromTop(h), juce::Justification::centredLeft, true);
        };
        line(18, verb, style::metrics::small, palette::secondary);
        line(26, (session == juce::File() ? juce::String("Untitled session") : session.getFileNameWithoutExtension()), style::metrics::heading, palette::text, true);
        line(18, session.getFullPathName(), style::metrics::small, palette::secondary);
        area.removeFromTop(6);
        auto bar = area.removeFromTop(4).toFloat();
        barArea = bar;
        style::paintSweepBar(g, bar, phase());
        area.removeFromTop(14);
        line(18, plugins.empty() ? juce::String("No plugins to load")
                                 : "Loading " + juce::String(plugins.size()) + (plugins.size() == 1 ? " active plugin" : " active plugins"),
             style::metrics::small, palette::secondary);
        for (int i = 0; i < std::min(static_cast<int>(plugins.size()), shown); ++i)
        {
            auto row = area.removeFromTop(26);
            const auto& entry = plugins[(size_t) i];
            g.setFont(style::font(12.0f));
            g.setColour(palette::secondary);
            const int placeWidth = juce::roundToInt(juce::TextLayout::getStringWidth(style::font(12.0f), entry.place)) + 4;
            g.drawText(entry.place, row.removeFromRight(std::min(placeWidth, width / 2)), juce::Justification::centredRight, true);
            g.setFont(style::font(style::metrics::heading));
            g.setColour(palette::text);
            g.drawText(entry.plugin, row.withTrimmedLeft(20), juce::Justification::centredLeft, true);
        }
        if (static_cast<int>(plugins.size()) > shown)
            line(26, juce::String::fromUTF8("    … and ") + juce::String(static_cast<int>(plugins.size()) - shown) + " more", style::metrics::small, palette::secondary);
        area.removeFromTop(14);
        line(18, "Large sample libraries can take a while.", style::metrics::small, palette::secondary);
    }
    juce::File session;
    juce::String verb;
    std::vector<ProjectSession::PluginPlace> plugins;
};
}
void MainComponent::startup()
{
    // Once per launch, before any tab opens a work copy.
    recovery::clearInterruptedWork(session.recoveryDirectory());
    const auto crashed = session.interruptedStartupDocument();
    if (crashed != juce::File()) session.markStartupLoad({});
    if (!showRecoveryChooser(crashed)) continueStartup(crashed);
}
void MainComponent::continueStartup(const juce::File& interrupted)
{
    using Mode = ProjectSession::StartupMode;
    chooserView.reset();
    menuModel->menuItemsChanged();
    // D111: Continue in a tab that only offered the other recovery copies closes it.
    if (tabs && madeForNewProject && tabs->tabCount() > 1) { tabs->closeTab(*this); return; }
    const auto crashed = interrupted.isAChildOf(session.recoveryDirectory()) ? juce::File() : interrupted;
    const auto mode = session.startupMode();
    const auto last = session.lastDocument();
    if (mode == Mode::reopenLast && crashed == juce::File() && tabs && tabs->reopenTabs()) return;
    if (mode == Mode::reopenLast && crashed == juce::File() && projectPackage::exists(last))
    {
        openWithLoadingScreen(last, false);
        return;
    }
    showResult(session.newComposition(false));
    roll.resetProposedNoteLength();
    refresh();
    if (mode == Mode::chooser)
    {
        showStartupChooser(crashed);
        if (crashed != juce::File())
            showStatus("The app closed while loading " + crashed.getFileNameWithoutExtension() + " last time; it is not preselected.", true);
        return;
    }
    if (crashed != juce::File()) showStatus("The last session was not reopened: the app closed while loading it last time.", true);
    else if (mode == Mode::reopenLast && last != juce::File())
        showStatus("The last session is no longer at " + last.getFullPathName() + ". A new session is open.", true);
}
bool MainComponent::showRecoveryChooser(const juce::File& crashed)
{
    auto entries = recovery::available(session.recoveryDirectory());
    if (tabs)
        std::erase_if(entries, [this](const auto& entry) { return tabs->holdsRecovery(entry.checkpoint.getParentDirectory()); });
    if (entries.empty()) return false;
    recoveryInterrupted = crashed;
    const auto later = [safe = juce::Component::SafePointer<MainComponent>(this)](int command)
    {
        juce::MessageManager::callAsync([safe, command] { if (safe) safe->commands.invoke(command); });
    };
    StartupChooser::Actions actions;
    actions.openRecovery = [later] { later(command::openRecoveryCopy); };
    actions.discardRecovery = [later] { later(command::discardRecoveryCopy); };
    actions.newSession = [later] { later(command::continueStartup); };
    chooserView = std::make_unique<StartupChooser>(std::move(entries), crashed, std::move(actions));
    updateCommandHints();
    addAndMakeVisible(*chooserView);
    chooserView->setBounds(getLocalBounds());
    chooserView->toFront(false);
    chooserView->focusInitial();
    menuModel->menuItemsChanged();
    return true;
}
void MainComponent::openRecoveryCopy()
{
    if (!chooserView || !chooserView->isRecovery() || !chooserView->canOpenSelected()) return;
    const auto checkpoint = chooserView->selectedFile();
    const auto work = session.recoveryDirectory().getChildFile("Work-" + juce::Uuid().toString());
    if (!recovery::stageOpen(checkpoint, work))
    {
        work.deleteRecursively();
        style::Dialog::notify(this, "Session recovery", "Could not prepare the recovery copy for opening.");
        return;
    }
    openWithLoadingScreen(work, true, checkpoint);
}
void MainComponent::discardRecoveryCopy()
{
    if (!chooserView || !chooserView->isRecovery() || chooserView->hasDiscardQuestion()) return;
    const auto selected = chooserView->selectedFile();
    if (selected == juce::File()) return;
    juce::Component::SafePointer<MainComponent> safe(this);
    chooserView->confirmDiscard([safe, selected]
    {
        if (!safe) return;
        if (!recovery::retire(selected.getParentDirectory()))
        {
            style::Dialog::notify(safe.getComponent(), "Session recovery", "Could not discard the recovery copy.");
            return;
        }
        const auto crashed = safe->recoveryInterrupted;
        if (!safe->showRecoveryChooser(crashed)) safe->continueStartup(crashed);
    });
}
void MainComponent::showStartupChooser(const juce::File& crashed)
{
    juce::Component::SafePointer<MainComponent> safe(this);
    // Actions run after the click or key that asked for them, so the chooser can close itself.
    const auto later = [safe](std::function<void(MainComponent&)> run)
    { juce::MessageManager::callAsync([safe, run] { if (safe) run(*safe); }); };
    StartupChooser::Actions actions;
    actions.open = [later](const juce::File& file) { later([file](MainComponent& main) { main.openRecent(file); }); };
    actions.remove = [later](const juce::File& file) { later([file](MainComponent& main) { main.removeRecent(file); }); };
    actions.newSession = [later] { later([](MainComponent& main) { main.newFromDefaultTemplate(); }); };
    actions.templateAction = [later](TemplateAction action, const TemplateRow& row)
    { later([action, row](MainComponent& main) { main.handleTemplateAction(action, row); }); };
    actions.openOther = [later] { later([](MainComponent& main) { main.openDocument(); }); };
    actions.audioSettings = [later] { later([](MainComponent& main) { main.commands.invoke(command::audioSettings); }); };
    chooserView = std::make_unique<StartupChooser>(session.recentDocuments(), crashed, std::move(actions));
    chooserView->setButtonKeys(commands.shortcut(command::audioSettings), commands.shortcut(command::openDocument),
                               commands.shortcut(command::newDocument));
    bool missingDefault = false;
    chooserView->setTemplates(templateRows(), session.defaultTemplate(&missingDefault));
    addAndMakeVisible(*chooserView);
    chooserView->setBounds(getLocalBounds());
    chooserView->toFront(false);
    chooserView->focusInitial();
}
void MainComponent::openWithLoadingScreen(const juce::File& file, bool fromChooser, const juce::File& recoveredFrom, const juce::File& templateOrigin)
{
    const bool recovering = recoveredFrom != juce::File();
    const bool fromTemplate = templateOrigin != juce::File(); // `file` is its work copy, opened untitled (D110)
    const auto heading = recovering ? juce::String("Opening recovery copy") : fromTemplate ? juce::String("Opening template")
        : fromChooser ? juce::String("Opening session") : juce::String("Opening last session");
    loadingView = std::make_unique<StartupLoadingView>(recovering ? recovery::originalFile(recoveredFrom) : fromTemplate ? templateOrigin : file,
                                                       heading, ProjectSession::activePlugins(fromTemplate ? templateOrigin : file));
    addAndMakeVisible(*loadingView);
    loadingView->setBounds(getLocalBounds());
    loadingView->toFront(false);
    // The screen holds keyboard focus while it shows: a closing chooser would otherwise hand its focus to
    // the first focusable control behind it (the transport's Back to start), drawn with a focus ring.
    loadingView->setWantsKeyboardFocus(true);
    loadingView->grabKeyboardFocus();
    chooserView.reset();
    menuModel->menuItemsChanged(); // the registry is suspended while the screen shows
    juce::Component::SafePointer<MainComponent> safe(this);
    // The Edit builds on Tracktion's loader thread, so the screen keeps painting its sweeping bar;
    // plugins still instantiate on the message thread one at a time, where the bar pauses.
    openingFile = recovering || fromTemplate ? juce::File() : file;
    // D111: while the remembered tabs reopen, the crash guard covers the whole reopen and is the host's.
    if (!loadFinished) session.markStartupLoad(recovering ? recoveredFrom : fromTemplate ? templateOrigin : file);
    loadHandle = session.openAsync(file, [safe, file, fromChooser, recoveredFrom, templateOrigin, fromTemplate](juce::Result result)
    {
        if (!safe) return;
        const auto reopened = std::exchange(safe->loadFinished, nullptr);
        if (!reopened) safe->session.markStartupLoad({});
        safe->openingFile = juce::File();
        safe->loadingView.reset();
        safe->menuModel->menuItemsChanged();
        // Release the finished loader later: this callback may run before openAsync has returned it.
        juce::MessageManager::callAsync([safe] { if (safe && safe->loadingView == nullptr) safe->loadHandle.reset(); });
        if (result.wasOk())
        {
            safe->documentOpened();
            if (reopened) reopened(true);
            if (recoveredFrom != juce::File())
            {
                safe->showStatus("Recovery copy opened. Use Save As to keep it." + safe->session.takeRecoveryNotice());
                // D111: the copies still waiting are offered in their own tab.
                if (safe->tabs) safe->tabs->showRemainingRecoveries();
            }
            else if (fromTemplate)
                safe->showStatus("New session from the template " + projectTemplate::identify(templateOrigin).second + ". Save asks where to keep it.");
            else if (safe->session.isTemplateDocument())
                safe->showStatus("Editing the template " + projectTemplate::identify(safe->session.file()).second + ". Save writes it back; Save As makes a project.");
            return;
        }
        if (fromTemplate) file.deleteRecursively(); // the work copy
        if (recoveredFrom != juce::File())
        {
            file.deleteRecursively();
            if (!safe->showRecoveryChooser(safe->recoveryInterrupted)) safe->continueStartup(safe->recoveryInterrupted);
            style::Dialog::notify(safe.getComponent(), "Session recovery", result.getErrorMessage());
            return;
        }
        if (reopened) { reopened(false); return; }
        // D111: a tab made for this document goes with its failure.
        if (safe->tabs && safe->madeForNewProject && safe->isBlank())
        {
            safe->tabs->closeTab(*safe, "The session could not be opened: " + result.getErrorMessage());
            return;
        }
        if (!fromChooser)
        {
            safe->showResult(safe->session.newComposition(false));
            safe->roll.resetProposedNoteLength();
            safe->clearTrackSearches();
        }
        safe->refresh();
        safe->showStatus((fromTemplate ? "The template could not be opened: " : fromChooser ? "The session could not be opened: " : "The last session could not be opened: ")
                         + result.getErrorMessage(), true);
        if (fromChooser && safe->session.file() == juce::File() && !safe->session.isModified()) safe->showStartupChooser({});
        else safe->focusEditor();
    }, recoveredFrom, fromTemplate);
}
void MainComponent::openRecent(const juce::File& file)
{
    if (!projectPackage::exists(file)) { showStatus("Not found: " + file.getFullPathName(), true); return; }
    if (tabs) { openProject(file); return; }
    // From the chooser the session behind is the empty launch one; from the menu it may hold work.
    if (chooserView) { openWithLoadingScreen(file, true); return; }
    juce::Component::SafePointer<MainComponent> safe(this);
    confirmDiscard([safe, file] { if (safe) safe->openWithLoadingScreen(file, true); });
}
void MainComponent::removeRecent(const juce::File& file)
{
    if (!showResult(session.removeRecentDocument(file))) return;
    if (chooserView) chooserView->setRecents(session.recentDocuments());
    menuModel->menuItemsChanged();
    showStatus("Removed " + file.getFileNameWithoutExtension() + " from the recent sessions; the file is kept.");
}
void MainComponent::clearRecentSessions()
{
    if (session.recentDocuments().empty()) return;
    juce::Component::SafePointer<MainComponent> safe(this);
    messageBox = style::Dialog::showScopedAsync(style::Dialog::Options().withTitle("Clear recent sessions?")
        .withMessage("The list of recent sessions is emptied. No file is deleted.").withAssociatedComponent(this)
        .withButton("Clear", 1).withButton("Cancel", 0),
        [safe](int result)
        {
            if (!safe || result != 1) return;
            safe->showResult(safe->session.clearRecentDocuments());
            if (safe->chooserView) safe->chooserView->setRecents({});
            safe->menuModel->menuItemsChanged();
        });
}
juce::PopupMenu MainComponent::recentMenu()
{
    juce::PopupMenu menu;
    juce::Component::SafePointer<MainComponent> safe(this);
    for (const auto& recent : session.recentDocuments())
    {
        juce::PopupMenu::Item item(recent.file.getFileNameWithoutExtension());
        item.itemID = -1; // JUCE: an action item needs no ID; recent files are data, not registry commands
        item.isEnabled = projectPackage::exists(recent.file);
        item.action = [safe, file = recent.file] { if (safe) safe->openRecent(file); };
        menu.addItem(std::move(item));
    }
    if (menu.getNumItems() == 0) menu.addSectionHeader("No recent sessions"); // a disabled row would need an ID; JUCE asserts on 0
    menu.addSeparator();
    if (commands.find(command::clearRecentSessions) != nullptr)
    {
        juce::PopupMenu::Item item("Clear Menu");
        item.itemID = command::clearRecentSessions;
        item.shortcutKeyDescription = commands.shortcut(command::clearRecentSessions);
        item.isEnabled = commands.enabled(command::clearRecentSessions);
        item.commandManager = &commands.manager;
        menu.addItem(std::move(item));
    }
    return menu;
}
void MainComponent::saveDocument(bool saveAs, std::function<void(bool)> completion)
{
    roll.cancelGesture();
    // F03: the editor panel and the selected part are saved with the document.
    session.setDocumentViewState(editorOpen, editorHeight);
    session.setDocumentRacksHeight(racksHeight);
    arrangement.forgetEndedFits();
    if (!saveAs && session.file() != juce::File())
    {
        const bool saved = showResult(session.save(session.file()));
        if (saved) { refresh(); showStatus("Composition saved."); }
        if (completion) completion(saved);
        return;
    }
    juce::Component::SafePointer<MainComponent> safe(this);
    const auto documents = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
    // A template saves as a project named after it, in Documents.
    const auto initial = projectPackage::saveAsPath(session.file() == juce::File() ? documents.getChildFile("Senza titolo")
        : session.isTemplateDocument() ? documents.getChildFile(session.file().getFileNameWithoutExtension()) : session.file());
    chooser = std::make_unique<juce::FileChooser>("Save composition", initial, projectPackage::saveWildcard, true, false, this);
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                        | juce::FileBrowserComponent::warnAboutOverwriting,
        [safe, completion](const juce::FileChooser& chosen)
        {
            const auto original = chosen.getResult();
            if (!safe || original == juce::File()) { if (completion) completion(false); return; }
            const auto file = projectPackage::saveAsPath(original);
            auto save = [safe, file, completion]
            {
                if (!safe) return;
                safe->session.setDocumentViewState(safe->editorOpen, safe->editorHeight);
                safe->session.setDocumentRacksHeight(safe->racksHeight);
                const bool saved = safe->showResult(safe->session.save(file));
                if (saved) { safe->refresh(); safe->showStatus("Composition saved."); }
                if (completion) completion(saved);
            };
            if (file != original && file.exists())
                safe->messageBox = style::Dialog::showScopedAsync(style::Dialog::Options().withTitle("Replace the document?")
                    .withMessage(file.getFileName() + " already exists.").withAssociatedComponent(safe.getComponent())
                    .withButton("Replace", 1).withButton("Cancel", 0),
                    [save, completion](int result)
                    { if (result != 0) save(); else if (completion) completion(false); });
            else save();
        });
}
// D85: File › Import DAWproject… opens the file as a new untitled project; Export DAWproject… writes the open
// one. Whatever did not carry as it was is shown in a report the composer can copy.
void MainComponent::dawProjectDocument(bool exporting)
{
    roll.cancelGesture();
    juce::Component::SafePointer<MainComponent> safe(this);
    const auto documents = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
    const auto initial = exporting ? documents.getChildFile((session.file() == juce::File() ? juce::String("Untitled")
                                                              : session.file().getFileNameWithoutExtension()) + dawproject::extension)
                                   : juce::File();
    chooser = std::make_unique<juce::FileChooser>(exporting ? "Export DAWproject" : "Import DAWproject as a new project", initial,
                                                  dawproject::wildcard, true, false, this);
    const auto flags = juce::FileBrowserComponent::canSelectFiles | (exporting
        ? juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting
        : juce::FileBrowserComponent::openMode);
    chooser->launchAsync(flags, [safe, exporting](const juce::FileChooser& chosen)
    {
        if (!safe) return;
        const auto original = chosen.getResult();
        if (original == juce::File()) return;
        const auto file = exporting && !original.hasFileExtension(dawproject::extension) ? original.withFileExtension(dawproject::extension) : original;
        const auto report = [safe](const juce::String& title, const dawproject::Report& found, const juce::String& done)
        {
            if (!safe) return;
            if (found.empty()) { safe->showStatus(done); return; }
            safe->showStatus(done + " " + juce::String(found.count(true)) + " not carried, " + juce::String(found.count(false)) + " converted.");
            const auto text = found.text();
            safe->messageBox = style::Dialog::showScopedAsync(style::Dialog::Options().withTitle(title).withMessage(text)
                .withAssociatedComponent(safe.getComponent()).withButton("Copy Report", 2).withButton("Close", 1),
                [text](int answer) { if (answer == 2) juce::SystemClipboard::copyTextToClipboard(text); });
        };
        auto perform = [safe, exporting, file, report]
        {
            if (!safe) return;
            dawproject::Report found;
            if (exporting)
            {
                if (!safe->showResult(safe->session.exportDawProject(file, found))) return;
                report("DAWproject export: " + file.getFileName(), found, "Exported " + file.getFileName() + ".");
                return;
            }
            if (!safe->showResult(safe->session.importDawProject(file, found))) return;
            safe->importedFrom = file.getFileName();
            safe->importedDocument = safe->session.documentNumber();
            safe->documentOpened();
            report("DAWproject import: " + file.getFileName(), found, "Imported " + file.getFileName() + " as a new project. Save asks where to keep it.");
        };
        if (!exporting && safe->tabs)
        {
            safe->inNewTab([file](MainComponent& target) { target.importInto(file, false); });
            return;
        }
        if (!exporting) safe->confirmDiscard(perform);
        else if (file != original && file.existsAsFile())
            safe->messageBox = style::Dialog::showScopedAsync(style::Dialog::Options().withTitle("Replace the DAWproject file?")
                .withMessage(file.getFileName() + " already exists.").withAssociatedComponent(safe.getComponent())
                .withButton("Replace", 1).withButton("Cancel", 0),
                [perform](int result) { if (result == 1) perform(); });
        else perform();
    });
}
void MainComponent::openScoreLayout()
{
    if (scoreLayoutWindow)
    {
        scoreLayoutWindow->view().reload();
        scoreLayoutWindow->toFront(true);
        return;
    }
    juce::Component::SafePointer<MainComponent> safe(this);
    const auto close = [safe]
    { juce::MessageManager::callAsync([safe] { if (safe) { safe->scoreLayoutWindow.reset(); safe->focusEditor(); } }); };
    // The window's own commands and Save work from it; editing keys stay with the project.
    const auto forward = [safe](const juce::KeyPress& key)
    {
        if (!safe) return false;
        const auto id = safe->commands.manager.getKeyMappings()->findCommandForKeyPress(key);
        const bool own = id == command::scoreExportPdf || id == command::scorePrint || id == command::scoreLayout || id == command::save;
        return own && safe->keyPressed(key);
    };
    scoreLayoutDocument = session.documentNumber();
    scoreLayoutWindow = std::make_unique<ScoreLayoutWindow>(session, tabName(), close, forward);
    scoreLayoutWindow->centreAroundComponent(this, scoreLayoutWindow->getWidth(), scoreLayoutWindow->getHeight());
    scoreLayoutWindow->setVisible(true);
    scoreLayoutWindow->toFront(true);
}
void MainComponent::openMusicXmlExport()
{
    const auto loop = session.scoreExportBars(true);
    auto view = std::make_shared<MusicXmlExportView>(session.scoreExportTracks(), session.selectedTrackIdentities(),
                                                     session.scoreExportBars(false), loop);
    const auto height = view->preferredHeight();
    juce::Component::SafePointer<MainComponent> safe(this);
    messageBox = style::Dialog::showScopedAsync(style::Dialog::Options().withTitle("Export MusicXML")
        .withMessage("Written with each track's score settings. The project is not changed.")
        .withContent(view, height).withAssociatedComponent(this)
        .withButton(juce::String::fromUTF8("Export\xe2\x80\xa6"), 1).withButton("Cancel", 0),
        [safe, view](int result)
        {
            if (result != 1) return;
            // The chooser opens once this dialog has gone.
            juce::MessageManager::callAsync([safe, choices = view->choices(), loopRange = view->loopRange()]
            { if (safe) safe->chooseMusicXmlFile(choices, loopRange); });
        });
}
void MainComponent::chooseMusicXmlFile(std::vector<ProjectSession::ScoreExportChoice> choices, bool loopRange)
{
    if (choices.empty()) { showStatus("Choose at least one track to export."); return; }
    chooser = std::make_unique<juce::FileChooser>("Export MusicXML",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("Score.musicxml"),
        "*.musicxml", true, false, this);
    juce::Component::SafePointer<MainComponent> safe(this);
    chooser->launchAsync(juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::saveMode
                             | juce::FileBrowserComponent::warnAboutOverwriting,
        [safe, choices, loopRange](const juce::FileChooser& chosen)
        {
            if (!safe) return;
            const auto original = chosen.getResult();
            if (original == juce::File()) return;
            const auto file = original.getFileExtension().isEmpty() ? original.withFileExtension("musicxml") : original;
            auto perform = [safe, choices, loopRange, file]
            {
                if (safe && safe->showResult(safe->session.exportMusicXml(file, choices, loopRange)))
                    safe->showStatus("MusicXML score exported.");
            };
            // The chooser warned about the name typed, not about the one with the extension added.
            if (file != original && file.existsAsFile())
                safe->messageBox = style::Dialog::showScopedAsync(style::Dialog::Options().withTitle("Replace the MusicXML file?")
                    .withMessage(file.getFileName() + " already exists.").withAssociatedComponent(safe.getComponent())
                    .withButton("Replace", 1).withButton("Cancel", 0),
                    [perform](int result) { if (result == 1) perform(); });
            else perform();
        });
}
void MainComponent::midiDocument(bool exporting)
{
    roll.cancelGesture();
    juce::Component::SafePointer<MainComponent> safe(this);
    auto initial = exporting ? juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("Arrangement.mid") : juce::File();
    chooser = std::make_unique<juce::FileChooser>(exporting ? "Export MIDI arrangement" : "Import MIDI as a new project", initial,
                                               "*.mid;*.midi", true, false, this);
    const auto flags = juce::FileBrowserComponent::canSelectFiles | (exporting
        ? juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting
        : juce::FileBrowserComponent::openMode);
    chooser->launchAsync(flags, [safe, exporting](const juce::FileChooser& chosen)
    {
        if (!safe) return;
        const auto original = chosen.getResult();
        if (original == juce::File()) return;
        const auto file = exporting && original.getFileExtension().isEmpty() ? original.withFileExtension("mid") : original;
        auto perform = [safe, exporting, file]
        {
            if (!safe) return;
            int overlaps = 0;
            const auto result = exporting ? safe->session.exportMidi(file) : safe->session.importMidi(file, &overlaps);
            if (safe->showResult(result))
            {
                if (!exporting) { safe->roll.resetProposedNoteLength(); safe->clearTrackSearches(); }
                safe->refresh();
                safe->showStatus(exporting ? juce::String("MIDI arrangement exported.")
                                           : "MIDI imported as a new project. Save it as a .clefproject document." + midiFile::overlapNotice(overlaps));
            }
        };
        if (!exporting && safe->tabs)
        {
            safe->inNewTab([file](MainComponent& target) { target.importInto(file, true); });
            return;
        }
        if (!exporting) safe->confirmDiscard(perform);
        else if (file != original && file.existsAsFile())
            safe->messageBox = style::Dialog::showScopedAsync(style::Dialog::Options().withTitle("Replace the MIDI file?")
                .withMessage(file.getFileName() + " already exists.").withAssociatedComponent(safe.getComponent())
                .withButton("Replace", 1).withButton("Cancel", 0),
                [perform](int result) { if (result == 1) perform(); });
        else perform();
    });
}
}
