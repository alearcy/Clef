// MainComponent: D111, one project tab among several.
#include "MainComponentHelpers.h"
#include "ProjectTemplates.h"

namespace composer
{
void MainComponent::setActive(bool active)
{
    if (!active)
    {
        // Nothing that acts on the project may outlive its turn in front.
        juce::PopupMenu::dismissAllActiveMenus();
        roll.cancelGesture();
        cancelFunctionPreview();
        stopStepInput({});
        dismissCommandPalette();
        settingsWindow.reset();
        markerListWindow.reset();
        addTracksWindow.reset();
        renderWindow.reset();
        bounceWindow.reset();
        scoreLayoutWindow.reset();
        if (hasKeyboardFocus(true)) juce::Component::unfocusAllComponents();
        session.deactivate();
        setVisible(false);
        return;
    }
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    session.activate();
    setVisible(true);
    commands.reload();
    updateCommandHints();
    installMacMenu();
    bindMcp();
    refresh();
    updateTransport();
    if (chooserView) chooserView->focusInitial();
    else if (!loadingView) focusEditor();
}

bool MainComponent::canLeave() const
{
    return !session.isRecording() && !session.hasRecordingNotice() && !recordingStoppedNotice
        && !loadingView && !rendering && !araRendering && !glueRendering
        && !awaitingDecision && !assistantQuestion;
}

bool MainComponent::isBlank() const
{
    return !loadingView && session.isUntouchedUntitled();
}

juce::String MainComponent::tabName() const
{
    const auto file = documentFile();
    if (file == juce::File())
        return importedFrom.isNotEmpty() && importedDocument == session.documentNumber()
            ? juce::String::fromUTF8("Untitled \xc2\xb7 from ") + importedFrom : juce::String("Untitled");
    if (session.isTemplateDocument()) return "Template: " + projectTemplate::identify(file).second;
    return file.getFileNameWithoutExtension();
}

bool MainComponent::hasUnsavedChanges()
{
    session.synchronisePluginState();
    return session.isModified();
}

void MainComponent::inNewTab(std::function<void(MainComponent&)> action)
{
    if (tabs == nullptr)
    {
        juce::Component::SafePointer<MainComponent> safe(this);
        confirmDiscard([safe, action = std::move(action)] { if (safe) action(*safe); });
        return;
    }
    if (!tabs->canSwitch()) { showStatus("Another project cannot be opened now.", true); return; }
    action(tabs->tabForNewProject());
}

void MainComponent::newTab()
{
    if (tabs == nullptr || !tabs->canSwitch()) return;
    // A tab already showing the chooser over nothing is the new tab.
    if (chooserView && chooserView->purpose() == StartupChooser::Purpose::launch && isBlank())
    {
        chooserView->showSegment(StartupChooser::Segment::recent);
        chooserView->focusInitial();
        return;
    }
    tabs->addTab().showStartupChooser({});
}

void MainComponent::openProject(const juce::File& file)
{
    if (tabs && tabs->bringForward(file)) return;
    inNewTab([file](MainComponent& target) { target.openWithLoadingScreen(file, true); });
}

void MainComponent::importInto(const juce::File& file, bool midi)
{
    dawproject::Report found;
    int overlaps = 0;
    const auto result = midi ? session.importMidi(file, &overlaps) : session.importDawProject(file, found);
    if (result.failed())
    {
        if (tabs && madeForNewProject && isBlank()) tabs->closeTab(*this, result.getErrorMessage());
        else showStatus(result.getErrorMessage(), true);
        return;
    }
    chooserView.reset();
    madeForNewProject = false;
    importedFrom = file.getFileName();
    importedDocument = session.documentNumber();
    if (midi)
    {
        roll.resetProposedNoteLength();
        clearTrackSearches();
        refresh();
        showStatus("MIDI imported as a new project. Save it as a .clefproject document." + midiFile::overlapNotice(overlaps));
        return;
    }
    documentOpened();
    const auto done = "Imported " + file.getFileName() + " as a new project. Save asks where to keep it.";
    if (found.empty()) { showStatus(done); return; }
    showStatus(done + " " + juce::String(found.count(true)) + " not carried, " + juce::String(found.count(false)) + " converted.");
    const auto text = found.text();
    messageBox = style::Dialog::showScopedAsync(style::Dialog::Options().withTitle("DAWproject import: " + file.getFileName())
        .withMessage(text).withAssociatedComponent(this).withButton("Copy Report", 2).withButton("Close", 1),
        [text](int answer) { if (answer == 2) juce::SystemClipboard::copyTextToClipboard(text); });
}

void MainComponent::reopen(const juce::File& file, std::function<void(bool)> done)
{
    chooserView.reset();
    loadFinished = std::move(done);
    openWithLoadingScreen(file, false);
}

void MainComponent::addTabCommands(std::vector<Commands::Entry>& entries)
{
    const auto add = [&entries](int id, juce::String name, juce::String description, juce::KeyPress key,
                                std::function<void()> run, std::function<bool()> enabled)
    { entries.push_back({ id, std::move(name), "File", std::move(description), { key }, std::move(run), std::move(enabled) }); };
    const auto several = [this] { return tabs && tabs->tabCount() > 1 && tabs->canSwitch(); };
    entries.push_back({ command::newProjectTab, "New project tab", "File", "Open a tab with the recent sessions and templates", {},
        [this] { newTab(); }, [this] { return tabs && tabs->canSwitch(); } });
    const auto control = juce::ModifierKeys::ctrlModifier, shift = juce::ModifierKeys::shiftModifier;
    add(command::nextProjectTab, "Next project tab", "Bring the next open project to the front",
        { juce::KeyPress::tabKey, control, 0 }, [this] { tabs->stepTab(1); }, several);
    add(command::previousProjectTab, "Previous project tab", "Bring the previous open project to the front",
        { juce::KeyPress::tabKey, control | shift, 0 }, [this] { tabs->stepTab(-1); }, several);
    for (int i = 0; i < 9; ++i)
        add(command::goToProjectTab1 + i, "Go to project tab " + juce::String(i + 1), "Bring this open project to the front",
            { '1' + i, juce::ModifierKeys::commandModifier, 0 }, [this, i] { tabs->selectTab(i); },
            [this, i] { return tabs && i < tabs->tabCount() && tabs->canSwitch(); });
}
}
