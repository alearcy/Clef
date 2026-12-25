#include "MainComponent.h"
#include "ImportSessionView.h"
#include "ProjectPackage.h"

// D148: Import from Clef Session: the file chooser, the dialog and the status line.
namespace composer
{
namespace
{
const char* const choiceKey = "importSessionIncludes";
bool ImportChoice::* const choiceFields[] { &ImportChoice::parts, &ImportChoice::automation, &ImportChoice::mixer,
                                                  &ImportChoice::inserts, &ImportChoice::sends };
juce::String quoted(const juce::String& name)
{
    return juce::String::fromUTF8("\xe2\x80\x9c") + name + juce::String::fromUTF8("\xe2\x80\x9d");
}
}

void MainComponent::chooseImportSession()
{
    juce::Component::SafePointer<MainComponent> safe(this);
    chooser = std::make_unique<juce::FileChooser>("Import from Clef Session", session.file(), projectPackage::openWildcard, true, false, this);
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe](const juce::FileChooser& chosen)
        {
            if (const auto file = chosen.getResult(); safe && file != juce::File()) safe->showImportSession(file);
        });
}

void MainComponent::showImportSession(const juce::File& file)
{
    const auto name = quoted(file.getFileNameWithoutExtension());
    std::vector<ImportRow> rows;
    if (session.readImportSource(file, rows).failed())
    {
        messageBox = style::Dialog::showScopedAsync(style::Dialog::Options().withTitle("Could not import from " + name)
            .withMessage("This file is not a readable Clef project. Nothing was changed.").withAssociatedComponent(this)
            .withButton("OK", 1), [](int) {});
        return;
    }
    ImportChoice remembered;
    const auto stored = session.applicationSettings().getValue(choiceKey);
    for (int i = 0; i < juce::numElementsInArray(choiceFields); ++i)
        if (stored.length() > i) remembered.*choiceFields[i] = stored[i] != '0';
    auto view = std::make_shared<ImportSessionView>(std::move(rows), remembered);
    juce::Component::SafePointer<MainComponent> safe(this);
    messageBox = style::Dialog::showScopedAsync(style::Dialog::Options().withTitle("Import from " + name)
        .withMessage("Choose the tracks to bring into this project. " + name + " is not changed.")
        .withContent(view, view->preferredHeight()).withAssociatedComponent(this)
        .withButton("Import", 1).withButton("Cancel", 0),
        [safe, view, file](int result)
        {
            if (safe && result == 1) safe->importSession(file, view->choice());
        });
    view->updateButton();
}

void MainComponent::importSession(const juce::File& file, const ImportChoice& choice)
{
    juce::String stored;
    for (const auto field : choiceFields) stored << (choice.*field ? "1" : "0");
    session.applicationSettings().setValue(choiceKey, stored);
    const auto [index, folderID] = belowSelection();
    ImportOutcome outcome;
    const auto result = session.importFromSession(file, choice, index, folderID, &outcome);
    refresh();
    if (!showResult(result)) return;
    const auto count = static_cast<int>(outcome.created.size());
    juce::String text;
    text << "Imported " << count << (count == 1 ? " track" : " tracks") << " from " << quoted(file.getFileNameWithoutExtension()) << ".";
    auto missing = outcome.missing;
    missing.addArray(outcome.lostRoutes);
    if (!missing.isEmpty()) text << " Not found: " << missing.joinIntoString(", ");
    if (!outcome.lostRoutes.isEmpty()) text << juce::String::fromUTF8(" \xe2\x80\x94 sends dropped, output to Master.");
    else if (!missing.isEmpty()) text << ".";
    showStatus(text);
}
}
