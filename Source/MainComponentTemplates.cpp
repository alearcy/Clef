#include "MainComponent.h"
#include "ProjectTemplates.h"
#include "PresetLibrary.h"
#include "MainComponentHelpers.h"

namespace composer
{
// D110: project templates (the New… panel, File › New from Template, Save as Template, Edit Template) and the
// track preset menu of the creation menus. The library and the documents are the session's; this is the app's
// side: panels, questions, status lines.

std::vector<TemplateRow> MainComponent::templateRows() const
{
    std::vector<TemplateRow> rows(1);
    rows[0].kind = TemplateRow::Kind::empty;
    rows[0].name = "Empty";
    const auto root = session.templateLibraryRoot();
    for (const auto& category : presetLibrary::categories(root))
    {
        const auto entries = projectTemplate::templates(root, category);
        TemplateRow heading;
        heading.kind = TemplateRow::Kind::category;
        heading.name = category;
        heading.count = static_cast<int>(entries.size());
        heading.file = root.getChildFile(presetLibrary::legal(category));
        rows.push_back(heading);
        for (const auto& entry : entries)
        {
            TemplateRow row;
            row.kind = TemplateRow::Kind::templ;
            row.name = entry.name;
            row.category = entry.category;
            row.file = entry.file;
            row.parts = entry.parts;
            rows.push_back(row);
        }
    }
    return rows;
}

void MainComponent::refreshTemplateChooser()
{
    bool missing = false;
    auto standing = session.defaultTemplate(&missing);
    if (missing)
    {
        // A deleted or moved default falls back to Empty.
        session.setDefaultTemplate({});
        standing = juce::File();
        showStatus("The default template is no longer in the library. New sessions start empty.", true);
    }
    if (chooserView) chooserView->setTemplates(templateRows(), standing);
    menuModel->menuItemsChanged();
}

void MainComponent::showTemplateChooser(StartupChooser::Purpose purpose)
{
    juce::Component::SafePointer<MainComponent> safe(this);
    const auto later = [safe](std::function<void(MainComponent&)> run)
    { juce::MessageManager::callAsync([safe, run] { if (safe) run(*safe); }); };
    StartupChooser::Actions actions;
    actions.cancel = [later] { later([](MainComponent& main) { main.dismissChooserPanel(); }); };
    actions.templateAction = [later](TemplateAction action, const TemplateRow& row)
    { later([action, row](MainComponent& main) { main.handleTemplateAction(action, row); }); };
    chooserView = std::make_unique<StartupChooser>(std::vector<ProjectSession::RecentDocument> {}, juce::File(), std::move(actions));
    chooserView->setPurpose(purpose);
    chooserView->setButtonKeys(commands.shortcut(command::audioSettings), commands.shortcut(command::openDocument),
                               commands.shortcut(command::newDocument));
    bool missing = false;
    chooserView->setTemplates(templateRows(), session.defaultTemplate(&missing));
    addAndMakeVisible(*chooserView);
    chooserView->setBounds(getLocalBounds());
    chooserView->toFront(true);
    chooserView->focusInitial();
    menuModel->menuItemsChanged();
}

void MainComponent::dismissChooserPanel()
{
    chooserView.reset();
    // D111: dismissing the panel of a tab opened for it closes that tab again.
    if (tabs && madeForNewProject && isBlank() && tabs->tabCount() > 1) { tabs->closeTab(*this); return; }
    menuModel->menuItemsChanged();
    focusEditor();
}

// File › New… (Cmd-N): the discard question as before, then the panel on Templates with the default selected.
void MainComponent::newDocument()
{
    if (chooserView && !chooserView->isRecovery()) { chooserView->activateNew(); return; }
    inNewTab([](MainComponent& target) { target.showTemplateChooser(StartupChooser::Purpose::newDocument); });
}

void MainComponent::createFromTemplate(const juce::File& package)
{
    if (package == juce::File())
    {
        // Behind the launch chooser the session is already the empty one.
        const bool launch = chooserView && chooserView->purpose() == StartupChooser::Purpose::launch;
        if (!launch && !showResult(session.newComposition(false))) return;
        chooserView.reset();
        madeForNewProject = false;
        roll.resetProposedNoteLength();
        clearTrackSearches();
        refresh();
        showStatus("New empty session.");
        menuModel->menuItemsChanged();
        focusEditor();
        return;
    }
    juce::File work;
    if (!showResult(session.stageTemplate(package, work))) return;
    openWithLoadingScreen(work, true, {}, package);
}

void MainComponent::newFromDefaultTemplate()
{
    inNewTab([](MainComponent& target)
    {
        bool missing = false;
        const auto standing = target.session.defaultTemplate(&missing);
        if (missing) target.refreshTemplateChooser(); // clears the setting and says so
        target.createFromTemplate(standing);
    });
}

void MainComponent::editTemplate()
{
    const auto rows = templateRows();
    if (std::none_of(rows.begin(), rows.end(), [](const TemplateRow& row) { return row.kind == TemplateRow::Kind::templ; }))
    {
        showStatus("There are no templates yet. Save a project as a template first.", true);
        return;
    }
    showTemplateChooser(StartupChooser::Purpose::editTemplate);
}

void MainComponent::editTemplateFile(const juce::File& package)
{
    if (!projectPackage::exists(package)) { showStatus("The template is no longer in the library.", true); refreshTemplateChooser(); return; }
    if (tabs && tabs->bringForward(package)) return;
    inNewTab([package](MainComponent& target) { target.openWithLoadingScreen(package, true); });
}

void MainComponent::setDefaultTemplate(const juce::File& package)
{
    if (!showResult(session.setDefaultTemplate(package))) return;
    refreshTemplateChooser();
    showStatus(package == juce::File() ? "New sessions start empty." : "Default template: " + projectTemplate::identify(package).second + ".");
}

juce::PopupMenu MainComponent::newFromTemplateMenu()
{
    juce::PopupMenu menu;
    juce::Component::SafePointer<MainComponent> safe(this);
    const bool available = !(commands.suspended && commands.suspended());
    bool missing = false;
    const auto standing = session.defaultTemplate(&missing);
    const auto add = [&](juce::PopupMenu& target, const juce::String& label, const juce::File& package, bool ticked)
    {
        juce::PopupMenu::Item item(label);
        item.itemID = -1; // JUCE: an action item needs no ID; templates are data, not registry commands
        item.isEnabled = available;
        item.isTicked = ticked;
        item.action = [safe, package] { if (safe) safe->inNewTab([package](MainComponent& target) { target.createFromTemplate(package); }); };
        target.addItem(std::move(item));
    };
    add(menu, "Empty", {}, standing == juce::File());
    const auto root = session.templateLibraryRoot();
    for (const auto& category : presetLibrary::categories(root))
    {
        juce::PopupMenu sub;
        for (const auto& entry : projectTemplate::templates(root, category)) add(sub, entry.name, entry.file, entry.file == standing);
        if (sub.getNumItems() > 0) menu.addSubMenu(category, sub, available);
    }
    return menu;
}

// ---- Save as Template -----------------------------------------------------------------------------------

void MainComponent::saveAsTemplate()
{
    const auto categories = presetLibrary::categories(session.templateLibraryRoot());
    auto choices = categories;
    choices.add(juce::String::fromUTF8("New category…"));
    const auto name = session.isTemplateDocument() ? projectTemplate::identify(session.file()).second
                    : session.file() == juce::File() ? juce::String("Untitled") : session.file().getFileNameWithoutExtension();
    juce::Component::SafePointer<MainComponent> safe(this);
    templateDialog = style::Dialog::showScopedAsync(style::Dialog::Options().withTitle("Save as template")
        .withMessage("Keeps the tracks, instruments, racks, routing, tempo and meter maps, markers and settings. "
                     "Parts, takes, chords and automation points only with Include parts.")
        .withAssociatedComponent(this).withTextField("name", "Name", name).withChoice("category", "Category", choices, 0)
        .withChoice("parts", "Include parts", { "Off (structure only)", "On (with parts)" }, 0)
        .withButton("Save", 1).withButton("Cancel", 0),
        [safe, categories](const style::Dialog::Answer& answer)
        {
            if (!safe || answer.result != 1) return;
            const auto chosen = answer.text("name");
            const bool parts = answer.index("parts") == 1;
            const int index = answer.index("category");
            if (juce::isPositiveAndBelow(index, categories.size())) { safe->writeTemplate(categories[index], chosen, parts); return; }
            safe->templateDialog = style::Dialog::showScopedAsync(style::Dialog::Options().withTitle("New category")
                .withMessage("Name the category: a folder of the template library.").withAssociatedComponent(safe.getComponent())
                .withTextField("category", "Category", {}).withButton("Save", 1).withButton("Cancel", 0),
                [safe, chosen, parts](const style::Dialog::Answer& named)
                {
                    if (safe && named.result == 1) safe->writeTemplate(named.text("category"), chosen, parts);
                });
        });
}

void MainComponent::writeTemplate(const juce::String& category, const juce::String& name, bool includeParts)
{
    juce::Component::SafePointer<MainComponent> safe(this);
    const auto save = [safe, category, includeParts](const juce::String& as, ProjectSession::TemplateClash clash)
    {
        if (!safe) return;
        safe->session.setDocumentViewState(safe->editorOpen, safe->editorHeight);
        safe->session.setDocumentRacksHeight(safe->racksHeight);
        juce::File written;
        if (!safe->showResult(safe->session.saveAsTemplate(category, as, includeParts, clash, &written))) return;
        safe->showStatus("Saved the template " + projectTemplate::identify(written).second + " in " + category.trim() + ".");
        safe->refreshTemplateChooser();
    };
    const auto root = session.templateLibraryRoot();
    if (!projectTemplate::fileFor(root, category, name).exists() || presetLibrary::legal(name).isEmpty())
    {
        save(name, ProjectSession::TemplateClash::fail);
        return;
    }
    const auto other = projectTemplate::freeName(root, category, name);
    templateDialog = style::Dialog::showScopedAsync(style::Dialog::Options()
        .withTitle(juce::String::fromUTF8("“") + name.trim() + juce::String::fromUTF8("” already exists in ") + category.trim())
        .withMessage(juce::String::fromUTF8("Keep both saves “") + other + juce::String::fromUTF8("”. Overwrite moves the old template to the Trash."))
        .withAssociatedComponent(this).withButton("Cancel", 0).withButton("Overwrite", 1).withButton("Keep both", 2),
        [safe, save, name](int answer)
        {
            if (!safe || answer == 0) return;
            save(name, answer == 1 ? ProjectSession::TemplateClash::overwrite : ProjectSession::TemplateClash::keepBoth);
        });
}

// ---- Managing the library from the chooser ------------------------------------------------------------

void MainComponent::handleTemplateAction(TemplateAction action, const TemplateRow& row)
{
    juce::Component::SafePointer<MainComponent> safe(this);
    const auto root = session.templateLibraryRoot();
    const bool wasDefault = row.kind == TemplateRow::Kind::templ && row.file == session.defaultTemplate();
    const auto prompt = [this, safe](const juce::String& title, const juce::String& message, const juce::String& label, const juce::String& initial,
                                     std::function<void(const juce::String&)> done)
    {
        templateDialog = style::Dialog::showScopedAsync(style::Dialog::Options().withTitle(title).withMessage(message)
            .withAssociatedComponent(this).withTextField("text", label, initial).withButton("Save", 1).withButton("Cancel", 0),
            [safe, done = std::move(done)](const style::Dialog::Answer& answer) { if (safe && answer.result == 1) done(answer.text("text")); });
    };
    // A rename or move keeps a default template the default.
    const auto kept = [safe, wasDefault](const juce::File& moved)
    {
        if (safe && wasDefault && moved != juce::File()) safe->session.setDefaultTemplate(moved);
    };
    switch (action)
    {
        case TemplateAction::create:
            createFromTemplate(row.kind == TemplateRow::Kind::templ ? row.file : juce::File());
            return;
        case TemplateAction::edit:
            editTemplateFile(row.file);
            return;
        case TemplateAction::setDefault:
            setDefaultTemplate(row.kind == TemplateRow::Kind::templ ? row.file : juce::File());
            return;
        case TemplateAction::clearDefault:
            setDefaultTemplate({});
            return;
        case TemplateAction::reveal:
            row.file.revealToUser();
            return;
        case TemplateAction::rename:
            prompt("Rename template", "Name the template.", "Name", row.name, [safe, row, root, kept](const juce::String& name)
            {
                if (!safe || !safe->showResult(projectTemplate::rename(row.file, root, name))) return;
                kept(projectTemplate::fileFor(root, row.category, name));
                safe->refreshTemplateChooser();
            });
            return;
        case TemplateAction::move:
        {
            const auto target = projectTemplate::fileFor(root, row.category, row.name);
            if (!showResult(projectTemplate::move(row.file, root, row.category))) return;
            kept(target);
            refreshTemplateChooser();
            return;
        }
        case TemplateAction::trash:
            if (!showResult(presetLibrary::trash(row.file))) return;
            refreshTemplateChooser(); // a trashed default falls back to Empty and says so
            return;
        case TemplateAction::newCategory:
            prompt("New category", "Name the category: a folder of the template library.", "Category", {}, [safe, root](const juce::String& name)
            {
                if (safe && safe->showResult(presetLibrary::newCategory(root, name))) safe->refreshTemplateChooser();
            });
            return;
        case TemplateAction::renameCategory:
            prompt("Rename category", "Name the category.", "Category", row.name, [safe, row, root](const juce::String& name)
            {
                if (safe && safe->showResult(presetLibrary::renameCategory(root, row.name, name))) safe->refreshTemplateChooser();
            });
            return;
        case TemplateAction::trashCategory:
        {
            const auto trash = [safe, row]
            {
                if (safe && safe->showResult(presetLibrary::trash(row.file))) safe->refreshTemplateChooser();
            };
            if (row.count == 0) { trash(); return; }
            templateDialog = style::Dialog::showScopedAsync(style::Dialog::Options().withTitle("Move " + row.name + " to the Trash?")
                .withMessage("Its " + juce::String(row.count) + (row.count == 1 ? " template goes" : " templates go") + " to the Trash with it.")
                .withAssociatedComponent(this).withButton("Cancel", 0).withButton("Move to Trash", 1),
                [trash](int answer) { if (answer == 1) trash(); });
            return;
        }
    }
}

// ---- Track presets in the creation menus -----------------------------------------------------------------

juce::PopupMenu MainComponent::trackPresetMenu(std::function<void(const juce::ValueTree&, const juce::String&)> chosen)
{
    juce::PopupMenu menu;
    juce::Component::SafePointer<MainComponent> safe(this);
    const auto root = session.trackLibraryRoot();
    for (const auto& category : presetLibrary::categories(root))
    {
        juce::PopupMenu sub;
        for (const auto& preset : presetLibrary::presets(root, category, presetLibrary::trackExtension))
        {
            juce::PopupMenu::Item item(preset.name);
            item.itemID = -1; // an action item: presets are data, not registry commands
            item.action = [safe, chosen, file = preset.file, name = preset.name]
            {
                if (!safe) return;
                const auto tree = presetLibrary::load(file);
                if (!tree.hasType(ProjectSession::trackPresetType)) { safe->showStatus(name + " could not be read as a track preset.", true); return; }
                if (chosen) { chosen(tree, name); return; } // D154: a new player
                const auto [index, folder] = safe->belowSelection();
                safe->insertTrackPreset(tree, index, folder);
            };
            sub.addItem(std::move(item));
        }
        if (sub.getNumItems() > 0) menu.addSubMenu(category, sub);
    }
    if (menu.getNumItems() == 0) menu.addItem(juce::PopupMenu::Item("No track presets").setID(-1).setEnabled(false));
    return menu;
}
}
