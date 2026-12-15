#pragma once
// D127: Settings › Articulation Libraries. A list of the library files, their actions, and a form for the
// selected library. All editing goes through articulationmap::Form, which validates every field with D126.
// Mockup: UI/Mockups/D127/. Components: plain JUCE controls under the kit's look and feel, the kit's Dialog.
#include "ArticulationForm.h"
#include "Commands.h"
#include "ComposerTheme.h"
#include "SettingsPanel.h"
#include <memory>
#include <set>

namespace composer
{
// A row opener: a 16-pixel chevron (the kit's chevronRight / chevronDown) and the row's name. The chevron is the
// click target's visible hint, so it is drawn large enough to read as a control, not a dot.
class DisclosureButton final : public juce::Button
{
public:
    explicit DisclosureButton(const juce::String& name) : juce::Button(name)
    {
        setTitle(name);
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        setTooltip("Show or hide this articulation's settings");
    }
    void setOpen(bool shouldBeOpen) { open = shouldBeOpen; repaint(); }
    void paintButton(juce::Graphics& g, bool highlighted, bool) override
    {
        auto area = getLocalBounds().toFloat();
        const auto colour = !isEnabled() ? palette::disabled : highlighted ? palette::accent : palette::text;
        style::drawDisclosure(g, area.removeFromLeft(20.0f), open, colour);
        g.setColour(colour);
        g.setFont(style::font(style::metrics::body).boldened());
        g.drawText(getName(), area.withTrimmedLeft(4.0f), juce::Justification::centredLeft, true);
    }

private:
    bool open = false;
};

class ArticulationLibrariesPage final : public juce::Component, public SettingsLeaveGuard, private juce::ListBoxModel, private juce::Timer
{
public:
    struct Services
    {
        articulationmap::LibraryStore* store = nullptr;
        std::function<juce::String(int)> shortcut;   // the live binding of a command id
    };

    explicit ArticulationLibrariesPage(Services s) : services(std::move(s))
    {
        setTitle("Articulation Libraries");
        list.setModel(this);
        list.setRowHeight(40);
        list.setTitle("Articulation libraries");
        list.setColour(juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
        addAndMakeVisible(list);
        for (auto* button : { &importButton, &newButton, &duplicateButton, &deleteButton, &folderButton, &saveButton, &revertButton })
            addAndMakeVisible(*button);
        importButton.setColour(juce::TextButton::buttonColourId, palette::content);
        saveButton.setColour(juce::TextButton::buttonColourId, palette::content);
        const auto tip = [this](juce::TextButton& b, const juce::String& text, int id) { b.setTooltip(withShortcut(text, services.shortcut ? services.shortcut(id) : juce::String(), "  (")); };
        tip(importButton, "Add a library from a JSON file", command::importArticulationLibrary);
        tip(newButton, "Start a library from a template with the six articulations", command::newArticulationLibrary);
        tip(duplicateButton, "Copy the selected library", command::duplicateArticulationLibrary);
        tip(deleteButton, "Move the selected library to the Trash", command::deleteArticulationLibrary);
        tip(folderButton, "Show the libraries folder in Finder", command::showArticulationLibrariesFolder);
        tip(saveButton, "Write the edits to the library file", command::saveArticulationLibrary);
        tip(revertButton, "Discard the edits since the last save", command::revertArticulationLibrary);
        importButton.onClick = [this] { importLibrary(); };
        newButton.onClick = [this] { createNew(); };
        duplicateButton.onClick = [this] { duplicateSelected(); };
        deleteButton.onClick = [this] { deleteSelected(); };
        folderButton.onClick = [this] { showFolder(); };
        saveButton.onClick = [this] { save(); };
        revertButton.onClick = [this] { revert(); };
        intro.setFont(style::font(style::metrics::small));
        intro.setColour(juce::Label::textColourId, palette::secondary);
        intro.setText("Sample-library maps, stored in " + services.store->directory().getFullPathName() + ". An Articulation Split loads one from this list.",
                      juce::dontSendNotification);
        intro.setMinimumHorizontalScale(1.0f);
        addAndMakeVisible(intro);
        status.setFont(style::font(style::metrics::small));
        status.setMinimumHorizontalScale(1.0f);
        addAndMakeVisible(status);
        viewport.setScrollBarsShown(true, true); // the form is wider than a narrow window
        addAndMakeVisible(viewport);
        select(services.store->entries().empty() ? -1 : 0);
        startTimer(2000);
    }
    ~ArticulationLibrariesPage() override { stopTimer(); }

    // ---- state for command availability and the settings window's leave check
    bool dirty() const { return form && form->dirty(); }
    bool canSave() const { return form && form->dirty() && form->canSave(); }
    bool hasSelection() const { return selectedEntry() != nullptr; }
    bool selectionIsValid() const { return form != nullptr; }

    // ---- actions (each is a registry command)
    void importLibrary()
    {
        askBeforeLeaving([this]
        {
            chooser = std::make_unique<juce::FileChooser>("Import articulation library", juce::File(), "*.json", true, false, this);
            juce::Component::SafePointer<ArticulationLibrariesPage> safe(this);
            chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safe](const juce::FileChooser& picked)
            {
                if (safe == nullptr) return;
                const auto file = picked.getResult();
                if (file != juce::File()) safe->finishImport(file);
            });
        });
    }
    void createNew()
    {
        askBeforeLeaving([this]
        {
            juce::Component::SafePointer<ArticulationLibrariesPage> safe(this);
            dialog = style::Dialog::showScopedAsync(style::Dialog::Options().withTitle("New articulation library")
                .withMessage("A template with the six articulations on consecutive keyswitches from C0. Nothing is measured yet.")
                .withTextField("name", "Name", "My Library").withButton("Cancel", 0).withButton("Create", 1),
                [safe](const style::Dialog::Answer& answer)
                {
                    if (safe == nullptr || answer.result != 1) return;
                    const auto name = answer.text("name").trim();
                    if (name.isEmpty()) return;
                    safe->report(safe->services.store->createNew(name), "The library was not created");
                });
        });
    }
    void duplicateSelected()
    {
        const auto* entry = selectedEntry();
        if (entry == nullptr || !entry->result.ok()) return;
        const auto file = entry->file;
        askBeforeLeaving([this, file] { report(services.store->duplicate(file), "The library was not duplicated"); });
    }
    void deleteSelected()
    {
        const auto* entry = selectedEntry();
        if (entry == nullptr) return;
        const auto file = entry->file;
        const auto name = entry->result.ok() ? entry->result.map->library : file.getFileName();
        juce::Component::SafePointer<ArticulationLibrariesPage> safe(this);
        dialog = style::Dialog::showScopedAsync(style::Dialog::Options().withTitle("Delete \"" + name + "\"?")
            .withMessage("The file is moved to the Trash. Projects that already use this library keep their own copy.")
            .withButton("Cancel", 0).withButton("Delete", 1, true),
            [safe, file](const style::Dialog::Answer& answer)
            {
                if (safe == nullptr || answer.result != 1) return;
                const auto outcome = safe->services.store->remove(file);
                safe->form.reset();
                safe->afterChange(outcome.ok ? juce::File() : file);
                if (!outcome.ok) style::Dialog::notify(safe.getComponent(), "The library was not deleted", outcome.errors.joinIntoString("\n"));
            });
    }
    void showFolder()
    {
        const auto& folder = services.store->directory();
        folder.createDirectory();
        folder.revealToUser();
    }
    void save()
    {
        const auto* entry = selectedEntry();
        if (entry == nullptr || !form || !form->canSave()) return;
        const auto file = entry->file;
        const auto outcome = services.store->save(file, form->current());
        if (!outcome.ok)
        {
            style::Dialog::notify(this, "The library was not saved", outcome.errors.joinIntoString("\n") + "\nThe file on disk was not changed.");
            return;
        }
        form->markSaved();
        listBoxChanged();
        updateFooter();
    }
    void revert()
    {
        if (!form) return;
        form->revert();
        rebuild();
    }

    // The Settings window asks before it leaves this page or closes: `proceed` runs at once when nothing is unsaved.
    bool hasUnsavedEdits() const override { return dirty(); }
    void askBeforeLeaving(std::function<void()> proceed) override
    {
        if (!dirty()) { proceed(); return; }
        const auto* entry = selectedEntry();
        const auto name = entry != nullptr && entry->result.ok() ? entry->result.map->library : juce::String("this library");
        juce::Component::SafePointer<ArticulationLibrariesPage> safe(this);
        dialog = style::Dialog::showScopedAsync(style::Dialog::Options().withTitle("Save changes to \"" + name + "\"?")
            .withMessage("Your edits will be lost if you discard them.")
            .withButton("Cancel", 0).withButton("Save", 1).withButton("Discard", 2),
            [safe, proceed](const style::Dialog::Answer& answer)
            {
                if (safe == nullptr || answer.result == 0) return;
                if (answer.result == 1)
                {
                    safe->save();
                    if (safe->dirty()) return; // the save failed: stay
                }
                else if (safe->form) safe->form->revert();
                proceed();
            });
    }

    void resized() override
    {
        auto area = getLocalBounds();
        intro.setBounds(area.removeFromTop(32));
        auto footer = area.removeFromBottom(36);
        saveButton.setBounds(footer.removeFromLeft(70).withSizeKeepingCentre(70, style::metrics::controlHeight));
        footer.removeFromLeft(8);
        revertButton.setBounds(footer.removeFromLeft(70).withSizeKeepingCentre(70, style::metrics::controlHeight));
        footer.removeFromLeft(12);
        status.setBounds(footer);
        auto left = area.removeFromLeft(240);
        area.removeFromLeft(16);
        auto buttons = left.removeFromBottom(60);
        list.setBounds(left);
        const int widths[] = { 78, 50, 78, 62, 90 };
        juce::TextButton* order[] = { &importButton, &newButton, &duplicateButton, &deleteButton, &folderButton };
        int x = 0, y = buttons.getY() + 8;
        for (int i = 0; i < 5; ++i)
        {
            if (x + widths[i] > buttons.getWidth()) { x = 0; y += 28; }
            order[i]->setBounds(buttons.getX() + x, y, widths[i], style::metrics::controlHeight);
            x += widths[i] + 6;
        }
        viewport.setBounds(area);
        layoutContent();
    }

    void paint(juce::Graphics&) override {}

private:
    using Map = articulationmap::Map;
    using Articulation = articulationmap::Articulation;

    Services services;
    juce::ListBox list;
    juce::TextButton importButton { "Import..." }, newButton { "New" }, duplicateButton { "Duplicate" }, deleteButton { "Delete" },
        folderButton { "Show Folder" }, saveButton { "Save" }, revertButton { "Revert" };
    juce::Label intro, status;
    juce::Viewport viewport;
    std::unique_ptr<juce::Component> content;
    std::unique_ptr<articulationmap::Form> form;
    std::unique_ptr<juce::FileChooser> chooser;
    style::ScopedDialog dialog;
    int selected = -1;
    juce::File selectedFile;
    std::set<int> expanded;

    const articulationmap::ScanEntry* selectedEntry() const
    {
        const auto& entries = services.store->entries();
        return juce::isPositiveAndBelow(selected, static_cast<int>(entries.size())) ? &entries[static_cast<size_t>(selected)] : nullptr;
    }

    // ---- list
    int getNumRows() override { return static_cast<int>(services.store->entries().size()); }
    void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool isSelected) override
    {
        const auto& entries = services.store->entries();
        if (!juce::isPositiveAndBelow(row, static_cast<int>(entries.size()))) return;
        const auto& entry = entries[static_cast<size_t>(row)];
        if (isSelected)
        {
            g.setColour(palette::field);
            g.fillRect(0, 0, width, height);
            g.setColour(palette::accent);
            g.fillRect(0, 0, 2, height);
        }
        const bool ok = entry.result.ok();
        const auto title = ok ? entry.result.map->library : entry.file.getFileName();
        g.setFont(isSelected ? style::font(style::metrics::body).boldened() : style::font(style::metrics::body));
        g.setColour(ok ? palette::text : palette::disabled);
        g.drawText(title, 10, 4, width - 70, 18, juce::Justification::centredLeft, true);
        g.setFont(style::font(style::metrics::small));
        g.setColour(ok ? palette::secondary : palette::danger);
        if (ok)
        {
            int count = 0;
            for (int i = 0; i < articulationmap::articulationCount; ++i) count += entry.result.map->find(static_cast<Articulation>(i)) != nullptr ? 1 : 0;
            g.drawText(juce::String(count), width - 56, 4, 46, 18, juce::Justification::centredRight, false);
            g.drawText(entry.result.map->vendor, 10, 22, width - 20, 14, juce::Justification::centredLeft, true);
        }
        else
        {
            g.drawText("Invalid", width - 66, 4, 56, 18, juce::Justification::centredRight, false);
            g.drawText(entry.result.errors.isEmpty() ? juce::String() : entry.result.errors[0], 10, 22, width - 20, 14, juce::Justification::centredLeft, true);
        }
    }
    void selectedRowsChanged(int row) override
    {
        if (row == selected || (row < 0 && selected < 0)) return;
        const int previous = selected;
        const int target = row;
        if (dirty())
        {
            list.selectRow(previous, false, true); // stay until the answer
            askBeforeLeaving([this, target] { select(target); });
            return;
        }
        select(target);
    }
    void listBoxChanged() { list.updateContent(); list.repaint(); }

    void select(int row)
    {
        selected = row;
        const auto* entry = selectedEntry();
        selectedFile = entry != nullptr ? entry->file : juce::File();
        form.reset();
        expanded.clear();
        if (entry != nullptr && entry->result.ok())
        {
            form = std::make_unique<articulationmap::Form>(*entry->result.map);
            for (int i = 0; i < articulationmap::articulationCount; ++i)
                if (form->current().find(static_cast<Articulation>(i)) != nullptr) { expanded.insert(i); break; } // the first one open, to show what an articulation holds
        }
        list.updateContent();
        list.selectRow(row, false, true);
        list.repaint();
        rebuild();
    }

    // After the folder changed: relist, keep or move the selection.
    void afterChange(const juce::File& select_)
    {
        services.store->refresh();
        int row = -1;
        const auto& entries = services.store->entries();
        const auto wanted = select_ != juce::File() ? select_ : selectedFile;
        for (int i = 0; i < static_cast<int>(entries.size()); ++i) if (entries[static_cast<size_t>(i)].file == wanted) row = i;
        if (row < 0 && !entries.empty()) row = 0;
        select(row);
    }

    void report(const articulationmap::LibraryStore::Outcome& outcome, const juce::String& failureTitle)
    {
        if (!outcome.ok)
        {
            style::Dialog::notify(this, failureTitle, outcome.errors.joinIntoString("\n"));
            return;
        }
        afterChange(outcome.file);
        if (!outcome.warnings.isEmpty())
            style::Dialog::notify(this, "Imported with warnings", outcome.warnings.joinIntoString("\n"));
    }

    void finishImport(const juce::File& file)
    {
        const auto outcome = services.store->importFile(file);
        if (!outcome.ok)
        {
            style::Dialog::notify(this, "The articulation map was not loaded",
                                  "\"" + file.getFileName() + "\":\n\n" + outcome.errors.joinIntoString("\n"));
            return;
        }
        report(outcome, "");
    }

    void timerCallback() override
    {
        if (!dirty() && services.store->changedOnDisk()) afterChange({}); // a library with unsaved edits is never replaced
    }

    // ---- form
    void updateFooter()
    {
        const bool changed = dirty();
        saveButton.setEnabled(canSave());
        revertButton.setEnabled(changed);
        duplicateButton.setEnabled(selectionIsValid());
        deleteButton.setEnabled(hasSelection());
        const bool invalid = form && !form->canSave();
        status.setColour(juce::Label::textColourId, invalid ? palette::danger : palette::secondary);
        status.setText(invalid ? "A value is invalid and cannot be saved." : changed ? "Unsaved changes" : juce::String(), juce::dontSendNotification);
    }

    static std::unique_ptr<juce::Label> makeLabel(const juce::String& text, bool bold = false, bool small = false, bool danger = false)
    {
        auto label = std::make_unique<juce::Label>();
        label->setText(text, juce::dontSendNotification);
        const auto font = style::font(small ? style::metrics::small : style::metrics::body);
        label->setFont(bold ? font.boldened() : font);
        label->setColour(juce::Label::textColourId, danger ? palette::danger : small ? palette::secondary : bold ? palette::text : palette::secondary);
        label->setMinimumHorizontalScale(1.0f);
        label->setBorderSize({});
        return label;
    }

    void rebuild()
    {
        const int scroll = viewport.getViewPositionY();
        viewport.setViewedComponent(nullptr, false);
        content.reset();
        owned.clear();
        content = std::make_unique<juce::Component>();
        if (const auto* entry = selectedEntry(); entry == nullptr)
            buildMessage("No library selected. Import one, or start a new one.");
        else if (!form)
            buildMessage("This file is not a valid library and cannot be edited:\n\n" + entry->result.errors.joinIntoString("\n"));
        else
            buildForm();
        viewport.setViewedComponent(content.get(), false);
        layoutContent();
        viewport.setViewPosition(0, scroll);
        updateFooter();
    }

    void layoutContent()
    {
        if (content != nullptr) content->setSize(std::max(720, viewport.getMaximumVisibleWidth()), content->getHeight());
    }

    void buildMessage(const juce::String& text)
    {
        auto label = makeLabel(text, false, true);
        label->setColour(juce::Label::textColourId, palette::secondary);
        label->setBounds(0, 0, 560, 160);
        label->setJustificationType(juce::Justification::topLeft);
        content->addAndMakeVisible(*label);
        content->setSize(580, 170);
        owned.push_back(std::move(label));
    }

    std::vector<std::unique_ptr<juce::Component>> owned; // the form's controls; cleared with the content
    int y = 0;

    template <typename T> T& add(std::unique_ptr<T> component, juce::Rectangle<int> bounds)
    {
        auto& ref = *component;
        ref.setBounds(bounds);
        content->addAndMakeVisible(ref);
        owned.push_back(std::move(component));
        return ref;
    }

    void heading(const juce::String& text)
    {
        y += 8;
        add(makeLabel(text, true), { 0, y, 400, 18 });
        y += 26;
    }
    void rowLabel(const juce::String& text) { add(makeLabel(text), { 0, y, 150, style::metrics::controlHeight }); }

    // A text field for a form path; committed on Return or focus loss, with its reason beside it when refused.
    void field(const juce::String& path, int x, int width, bool numeric = false)
    {
        auto editor = std::make_unique<juce::TextEditor>();
        editor->setText(form->text(path), false);
        editor->setTitle(path);
        editor->setIndents(6, 4);
        editor->setColour(juce::TextEditor::backgroundColourId, palette::field);
        editor->setColour(juce::TextEditor::textColourId, palette::text);
        editor->setColour(juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
        editor->setColour(juce::TextEditor::focusedOutlineColourId, palette::accent);
        if (numeric) editor->setInputRestrictions(12, "0123456789.-");
        auto error = makeLabel(form->errorFor(path), false, true, true);
        auto& errorRef = add(std::move(error), { x + width + 8, y, 260, style::metrics::controlHeight });
        auto& editorRef = add(std::move(editor), { x, y, width, style::metrics::controlHeight });
        if (form->errorFor(path).isNotEmpty()) editorRef.setColour(juce::TextEditor::outlineColourId, palette::danger);
        juce::Component::SafePointer<ArticulationLibrariesPage> safe(this);
        juce::Component::SafePointer<juce::TextEditor> editorPtr(&editorRef);
        juce::Component::SafePointer<juce::Label> errorPtr(&errorRef);
        const auto commit = [safe, editorPtr, errorPtr, path]
        {
            if (safe == nullptr || editorPtr == nullptr || errorPtr == nullptr || !safe->form) return;
            const auto reason = safe->form->set(path, editorPtr->getText());
            errorPtr->setText(reason, juce::dontSendNotification);
            editorPtr->setColour(juce::TextEditor::outlineColourId, reason.isEmpty() ? juce::Colours::transparentBlack : palette::danger);
            if (reason.isEmpty()) editorPtr->setText(safe->form->text(path), false);
            editorPtr->repaint();
            safe->updateFooter();
            safe->listBoxChanged();
        };
        editorRef.onReturnKey = commit;
        editorRef.onFocusLost = commit;
    }

    // A menu button for a form path: the current value and a down arrow; choosing one applies and rebuilds.
    void choice(const juce::String& path, int x, int width, const std::vector<std::pair<juce::String, juce::String>>& items)
    {
        const auto current = form->text(path);
        juce::String shown = current;
        for (const auto& item : items) if (item.second == current) shown = item.first;
        auto button = std::make_unique<juce::TextButton>(shown + juce::String::fromUTF8(" \xe2\x96\xbe"));
        button->setTitle(path);
        juce::Component::SafePointer<ArticulationLibrariesPage> safe(this);
        auto& ref = add(std::move(button), { x, y, width, style::metrics::controlHeight });
        juce::Component::SafePointer<juce::TextButton> buttonPtr(&ref);
        ref.onClick = [safe, buttonPtr, path, items]
        {
            if (safe == nullptr || buttonPtr == nullptr) return;
            juce::PopupMenu menu;
            menu.setLookAndFeel(&buttonPtr->getLookAndFeel());
            for (size_t i = 0; i < items.size(); ++i) menu.addItem(static_cast<int>(i) + 1, items[i].first);
            menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(buttonPtr.getComponent()), [safe, path, items](int chosen)
            {
                if (safe == nullptr || chosen <= 0 || !safe->form) return;
                const auto reason = safe->form->set(path, items[static_cast<size_t>(chosen - 1)].second);
                if (reason.isNotEmpty()) style::Dialog::notify(safe.getComponent(), "That change was not applied", reason);
                juce::MessageManager::callAsync([safe] { if (safe != nullptr) { safe->rebuild(); } });
            });
        };
    }

    void check(const juce::String& path, int x, const juce::String& text, bool rebuildAfter = false)
    {
        auto box = std::make_unique<juce::ToggleButton>(text);
        box->setTitle(path);
        box->setToggleState(form->text(path) == "true", juce::dontSendNotification);
        juce::Component::SafePointer<ArticulationLibrariesPage> safe(this);
        auto& ref = add(std::move(box), { x, y, 380, style::metrics::controlHeight });
        juce::Component::SafePointer<juce::ToggleButton> boxPtr(&ref);
        ref.onClick = [safe, boxPtr, path, rebuildAfter]
        {
            if (safe == nullptr || boxPtr == nullptr || !safe->form) return;
            const auto reason = safe->form->set(path, boxPtr->getToggleState() ? "true" : "false");
            if (reason.isNotEmpty())
            {
                style::Dialog::notify(safe.getComponent(), "That change was not applied", reason);
                boxPtr->setToggleState(!boxPtr->getToggleState(), juce::dontSendNotification);
            }
            if (rebuildAfter) juce::MessageManager::callAsync([safe] { if (safe != nullptr) safe->rebuild(); });
            else { safe->updateFooter(); safe->listBoxChanged(); }
        };
    }

    void text(const juce::String& text_, int x, int width, bool small = true)
    { add(makeLabel(text_, false, small), { x, y, width, style::metrics::controlHeight }); }

    void nextRow(int height = style::metrics::controlHeight + 10) { y += height; }

    static juce::String ms(double v) { return juce::String(juce::roundToInt(v)) + " ms"; }

    // "Keyswitch C0 + CC64 = 0": how the articulation is switched on, in words.
    static juce::String switchSummary(const articulationmap::ArticulationDef& def)
    {
        using T = articulationmap::Trigger;
        const auto describe = [](const T& t, bool withVelocity)
        {
            if (t.type == T::Type::keyswitch) return "Keyswitch " + articulationmap::noteNameOf(t.note) + (withVelocity && t.velocity ? juce::String::fromUTF8(" \xc2\xb7 velocity ") + juce::String(*t.velocity) : juce::String());
            if (t.type == T::Type::cc) return "CC" + juce::String(t.cc) + " = " + juce::String(t.value);
            if (t.type == T::Type::programChange) return "Program " + juce::String(t.program);
            return "Channel " + juce::String(t.channel);
        };
        auto text = describe(def.trigger, !def.requires_);
        if (def.requires_) text << " + " << describe(*def.requires_, false);
        return text;
    }

    // How early the notes are sent: one value, a range for velocity zones, or "Not measured".
    static juce::String earlySummary(const articulationmap::ArticulationDef& def)
    {
        if (def.delay.mode == articulationmap::Delay::Mode::fixed) return def.delay.ms ? ms(-*def.delay.ms) : juce::String("Not measured");
        std::optional<double> low, high;
        for (const auto& zone : def.delay.zones)
            if (zone.ms) { low = low ? std::min(*low, -*zone.ms) : -*zone.ms; high = high ? std::max(*high, -*zone.ms) : -*zone.ms; }
        if (!low) return "Not measured";
        return juce::String(juce::roundToInt(*low)) + juce::String::fromUTF8("\xe2\x80\x93") + ms(*high) + ", by velocity";
    }

    juce::String levelSummary(articulationmap::Articulation a) const
    {
        const auto& gain = form->current().gain;
        if (gain.reference == a) return "Reference";
        const auto& offset = gain.offsetsDb[static_cast<size_t>(a)];
        return offset ? juce::String(*offset, 1) + " dB" : juce::String("Not measured");
    }

    void buildForm()
    {
        using namespace articulationmap;
        owned.clear();
        y = 0;
        heading("Library");
        rowLabel("Name"); field("library", 158, 300); nextRow();
        rowLabel("Vendor"); field("vendor", 158, 300); nextRow();
        rowLabel("Applies to"); field("appliesTo", 158, 400); nextRow();
        heading("Articulations");
        text("Open an articulation with its arrow to edit how it is switched on and how early its notes start.", 0, 700);
        nextRow(26);
        text("NAME", 26, 110); text("SWITCH", 144, 190); text("PLAYS EARLY", 340, 120); text("LEVEL", 466, 90);
        text("DYNAMICS", 562, 100);
        nextRow(22);
        for (int i = 0; i < articulationCount; ++i) buildArticulation(i);
        y += 6;
        text("Levels are measured by Clef from the loaded instrument and applied on a CC7 lane, comparing articulations at the same dynamics. "
             "Start the measure from the Articulation Split node.", 0, 760);
        nextRow(30);
        text("Dynamics: what makes the articulation louder in the instrument. Write Dynamics turns the Dynamics lane into it.", 0, 760);
        nextRow(30);
        content->setSize(std::max(720, viewport.getMaximumVisibleWidth()), y + 20);
    }

    void buildArticulation(int index)
    {
        using namespace articulationmap;
        const auto articulation = static_cast<Articulation>(index);
        const juce::String name = nameOf(articulation);
        const auto display = name.substring(0, 1).toUpperCase() + name.substring(1);
        const auto prefix = "art." + name + ".";
        const auto* def = form->current().find(articulation);

        auto header = std::make_unique<juce::ToggleButton>();
        header->setTitle(prefix + "enabled");
        header->setToggleState(def != nullptr, juce::dontSendNotification);
        juce::Component::SafePointer<ArticulationLibrariesPage> safe(this);
        auto& box = add(std::move(header), { 0, y, 22, style::metrics::controlHeight });
        juce::Component::SafePointer<juce::ToggleButton> boxPtr(&box);
        box.onClick = [safe, boxPtr, prefix]
        {
            if (safe == nullptr || boxPtr == nullptr || !safe->form) return;
            const auto reason = safe->form->set(prefix + "enabled", boxPtr->getToggleState() ? "true" : "false");
            if (reason.isNotEmpty()) style::Dialog::notify(safe.getComponent(), "That change was not applied", reason);
            juce::MessageManager::callAsync([safe] { if (safe != nullptr) safe->rebuild(); });
        };
        const bool open = def != nullptr && expanded.count(index) > 0;
        auto toggle = std::make_unique<DisclosureButton>(display);
        toggle->setOpen(open);
        toggle->setEnabled(def != nullptr);
        auto& toggleRef = add(std::move(toggle), { 26, y, 112, style::metrics::controlHeight });
        toggleRef.onClick = [safe, index]
        {
            if (safe == nullptr) return;
            if (!safe->expanded.erase(index)) safe->expanded.insert(index);
            juce::MessageManager::callAsync([safe] { if (safe != nullptr) safe->rebuild(); });
        };
        if (def != nullptr)
        {
            text(switchSummary(*def), 144, 190);
            text(earlySummary(*def), 340, 120);
            text(levelSummary(articulation), 466, 90);
            choice(prefix + "dynamics", 562, 100, { { "Velocity", "velocity" }, { "CC1", "cc1" }, { "CC11", "cc11" } });
        }
        else text("Left out: Clef never uses it", 144, 400);
        nextRow(style::metrics::controlHeight + (open ? 12 : 8));
        if (!open) return;

        const std::vector<std::pair<juce::String, juce::String>> triggers {
            { "Keyswitch", "keyswitch" }, { "CC", "cc" }, { "Program change", "program_change" }, { "Channel", "channel" } };
        rowLabel("Switch with"); choice(prefix + "trigger.type", 158, 130, triggers);
        const auto type = form->text(prefix + "trigger.type");
        if (type == "keyswitch")
        {
            field(prefix + "trigger.note", 296, 60);
            text("velocity", 364, 56); field(prefix + "trigger.velocity", 424, 50, true);
        }
        else if (type == "cc") { text("CC", 296, 24); field(prefix + "trigger.cc", 324, 50, true); text("value", 382, 40); field(prefix + "trigger.value", 426, 50, true); }
        else if (type == "program_change") { text("program", 296, 52); field(prefix + "trigger.program", 352, 50, true); }
        else { text("channel", 296, 52); field(prefix + "trigger.channel", 352, 50, true); }
        nextRow();

        rowLabel("Also send");
        choice(prefix + "requires.type", 158, 130, { { "Nothing", "none" }, { "CC", "cc" }, { "Program change", "program_change" } });
        const auto extra = form->text(prefix + "requires.type");
        if (extra == "cc") { text("CC", 296, 24); field(prefix + "requires.cc", 324, 50, true); text("value", 382, 40); field(prefix + "requires.value", 426, 50, true); }
        else if (extra == "program_change") { text("program", 296, 52); field(prefix + "requires.program", 352, 50, true); }
        nextRow();

        rowLabel("Plays early");
        choice(prefix + "delay.mode", 158, 150, { { "Fixed", "fixed" }, { "Velocity zones", "velocity_zones" } });
        if (form->text(prefix + "delay.mode") == "fixed") { field(prefix + "delay.early", 316, 70, true); text("ms; empty = Clef will measure it", 394, 300); }
        nextRow(style::metrics::controlHeight + 4);
        text("The sample takes this long to be heard. Clef sends the note that much sooner, at any tempo.", 158, 560);
        nextRow(24);
        if (form->text(prefix + "delay.mode") == "velocity_zones")
        {
            text("VELOCITY", 158, 120); text("SPEED", 274, 80); text("EARLY, MS", 354, 90);
            nextRow(20);
            const int zones = static_cast<int>(def->delay.zones.size());
            for (int z = 0; z < zones; ++z)
            {
                const auto zp = prefix + "zone." + juce::String(z) + ".";
                field(zp + "low", 158, 46, true); text("-", 208, 10, false); field(zp + "high", 220, 46, true);
                field(zp + "speed", 274, 70); field(zp + "early", 354, 70, true);
                nextRow(style::metrics::controlHeight + 6);
            }
            addButton("Add zone", 158, 90, [safe, prefix] { zoneAction(safe, prefix + "zone.add"); });
            addButton("Remove zone", 256, 100, [safe, prefix] { zoneAction(safe, prefix + "zone.remove"); });
            nextRow();
        }
        rowLabel(""); check(prefix + "delay.skipFirst", 158, "First note of a phrase is not sent early"); nextRow();
        if (articulation == Articulation::legato || def->velocityIsLegatoSpeed)
        { rowLabel(""); check(prefix + "velocityRole", 158, "Velocity sets the legato transition speed"); nextRow(); }
        nextRow(6);
    }

    static void zoneAction(juce::Component::SafePointer<ArticulationLibrariesPage> safe, const juce::String& path)
    {
        if (safe == nullptr || !safe->form) return;
        const auto reason = safe->form->set(path, {});
        if (reason.isNotEmpty()) style::Dialog::notify(safe.getComponent(), "That change was not applied", reason);
        juce::MessageManager::callAsync([safe] { if (safe != nullptr) safe->rebuild(); });
    }

    void addButton(const juce::String& label, int x, int width, std::function<void()> onClick)
    {
        auto button = std::make_unique<juce::TextButton>(label);
        auto& ref = add(std::move(button), { x, y, width, style::metrics::controlHeight });
        ref.onClick = std::move(onClick);
    }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ArticulationLibrariesPage)
};
}
