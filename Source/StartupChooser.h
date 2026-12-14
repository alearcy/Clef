#pragma once
#include "ProjectPackage.h"
#include "SessionRecovery.h"
#include "ComposerTheme.h"
#include "ProjectSession.h"
#include "ProjectTemplates.h"
#include <functional>
#include <vector>

namespace composer
{
// D110: what a template row stands for, and what the owner is asked to do with one.
struct TemplateRow
{
    enum class Kind { empty, category, templ } kind = Kind::empty;
    juce::String name, category;
    juce::File file;
    bool parts = false;
    int count = 0; // a category's templates
};
// move: the row's `category` already names the target.
enum class TemplateAction { create, edit, setDefault, clearDefault, rename, move, reveal, trash, newCategory, renameCategory, trashCategory };

// D98: the launch chooser over the workspace. Recent sessions on the left (the selected row carries Open and
// ×), the selected session's details and plugins on the right, the other ways in at the bottom right.
// It only reads the recent list and the files; every action goes back to its owner.
// D110: the same panel is the New… panel (Templates, default preselected, Escape cancels) and the Edit Template…
// panel (Templates only, primary Edit).
class StartupChooser final : public juce::Component, private juce::ListBoxModel
{
public:
    enum class Purpose { launch, newDocument, editTemplate };
    enum class Segment { recent, templates };
    struct Actions
    {
        std::function<void(const juce::File&)> open, remove;
        std::function<void()> newSession, openOther, audioSettings, openRecovery, discardRecovery, cancel;
        std::function<void(TemplateAction, const TemplateRow&)> templateAction;
    };
    StartupChooser(std::vector<ProjectSession::RecentDocument> entries, juce::File crashedDocument, Actions handlers)
        : crashed(std::move(crashedDocument)), actions(std::move(handlers))
    {
        setTitle("Choose a session");
        setInterceptsMouseClicks(true, true); // nothing underneath takes a click while it shows
        title.setText("Clef", juce::dontSendNotification);
        title.setFont(style::font(style::metrics::heading).boldened());
        listCaption.setText("Recent sessions", juce::dontSendNotification);
        listCaption.setFont(style::font(style::metrics::small));
        listCaption.setColour(juce::Label::textColourId, palette::secondary);
        for (auto* label : { &title, &listCaption }) addAndMakeVisible(*label);
        segmentControl.setTitle("Recent sessions or templates");
        segmentControl.onSelect = [this](int index) { showSegment(index == 0 ? Segment::recent : Segment::templates); };
        addChildComponent(segmentControl);
        list.setModel(this);
        list.setRowHeight(rowHeight);
        list.setColour(juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
        list.setOutlineThickness(0);
        list.setTitle("Recent sessions");
        addAndMakeVisible(list);
        for (auto* button : { &audioButton, &openOtherButton, &newButton })
        {
            button->setColour(juce::TextButton::buttonColourId, palette::field);
            addAndMakeVisible(*button);
        }
        audioButton.onClick = [this] { if (purpose_ != Purpose::launch) { if (actions.cancel) actions.cancel(); } else if (actions.audioSettings) actions.audioSettings(); };
        openOtherButton.onClick = [this] { if (actions.openOther) actions.openOther(); };
        newButton.onClick = [this] { activateNew(); };
        setRecents(std::move(entries));
    }
    StartupChooser(std::vector<recovery::Entry> entries, juce::File crashedDocument, Actions handlers)
        : StartupChooser(std::vector<ProjectSession::RecentDocument>{}, std::move(crashedDocument), std::move(handlers))
    {
        recoveryEntries = std::move(entries);
        setTitle("Session recovery");
        title.setText("Session recovery", juce::dontSendNotification);
        listCaption.setText("Recovery copies", juce::dontSendNotification);
        list.setTitle("Recovery copies");
        list.setExplicitFocusOrder(1);
        audioButton.setExplicitFocusOrder(2);
        newButton.setExplicitFocusOrder(3);
        openOtherButton.setExplicitFocusOrder(4);
        audioButton.onClick = [this] { if (actions.discardRecovery) actions.discardRecovery(); };
        openOtherButton.onClick = [this] { if (actions.openRecovery) actions.openRecovery(); };
        openOtherButton.setColour(juce::TextButton::buttonColourId, palette::content);
        std::vector<ProjectSession::RecentDocument> rows;
        for (const auto& entry : recoveryEntries)
            rows.push_back({ entry.checkpoint, entry.time });
        setRecents(std::move(rows));
    }
    bool isRecovery() const { return !recoveryEntries.empty(); }
    Purpose purpose() const { return purpose_; }
    juce::TextButton& primaryButton() { return newButton; } // New session, or Edit
    Segment segment() const { return segment_; }
    // D110: the Cmd-N and Edit Template panels show Templates and have no recent list, Audio settings or Open….
    void setPurpose(Purpose purpose)
    {
        purpose_ = purpose;
        const bool launch = purpose == Purpose::launch;
        setTitle(launch ? "Choose a session" : purpose == Purpose::newDocument ? "New session" : "Edit template");
        openOtherButton.setVisible(launch);
        segmentControl.setVisible(purpose == Purpose::newDocument || launch);
        listCaption.setVisible(!segmentControl.isVisible());
        listCaption.setText("Templates", juce::dontSendNotification);
        if (!launch) showSegment(Segment::templates);
        refreshButtons();
    }
    // The template rows in library order (Empty, then each category with its templates) and the default.
    void setTemplates(std::vector<TemplateRow> rows, juce::File defaultPackage)
    {
        const auto before = selectedTemplate();
        const auto keepFile = before != nullptr ? before->file : juce::File();
        const auto keepName = before != nullptr ? before->name : juce::String();
        const auto keepKind = before != nullptr ? before->kind : TemplateRow::Kind::empty;
        templateRows = std::move(rows);
        defaultFile = std::move(defaultPackage);
        if (segment_ != Segment::templates) return;
        list.updateContent();
        int row = -1;
        for (int i = 0; i < static_cast<int>(templateRows.size()); ++i)
        {
            const auto& candidate = templateRows[(size_t) i];
            if (before != nullptr && candidate.kind == keepKind && candidate.file == keepFile && candidate.name == keepName) row = i;
        }
        if (row < 0) row = defaultRow();
        list.selectRow(row);
        list.repaint();
    }
    const std::vector<TemplateRow>& templateList() const { return templateRows; }
    const juce::File& defaultTemplate() const { return defaultFile; }
    // The selected template or Empty or category row; null on the Recent segment or with no selection.
    const TemplateRow* selectedTemplate() const
    {
        if (segment_ != Segment::templates) return nullptr;
        const auto row = list.getSelectedRow();
        return juce::isPositiveAndBelow(row, static_cast<int>(templateRows.size())) ? &templateRows[(size_t) row] : nullptr;
    }
    // The primary button: New session on Recent (the owner uses the default), the selected template on Templates.
    void activateNew()
    {
        if (segment_ == Segment::recent) { if (actions.newSession) actions.newSession(); return; }
        activateTemplate();
    }
    void showSegment(Segment segment)
    {
        if (isRecovery()) return;
        segment_ = segment;
        segmentControl.setSelected(segment == Segment::recent ? 0 : 1);
        list.setTitle(segment == Segment::recent ? "Recent sessions" : "Templates");
        list.updateContent();
        list.deselectAllRows();
        if (segment == Segment::recent) setRecents(recents);
        else list.selectRow(defaultRow());
        refreshButtons();
        resized();
        repaint();
    }
    bool hasDiscardQuestion() const { return discardQuestion != nullptr; }
    void confirmDiscard(std::function<void()> confirmed)
    {
        if (discardQuestion) return;
        style::NoticeContent content;
        content.question = true;
        content.title = content.heading = "Discard recovery copy?";
        content.body = "This recovery copy and its unsaved changes will be removed.";
        content.secondary = "Cancel";
        content.primary = juce::String::fromUTF8("Discard ↩");
        juce::Component::SafePointer<StartupChooser> safe(this);
        const auto close = [safe]
        {
            juce::MessageManager::callAsync([safe]
            {
                if (!safe) return;
                safe->discardQuestion.reset();
                safe->focusInitial();
            });
        };
        discardQuestion = std::make_unique<style::NoticeBox>(std::move(content), nullptr,
            [action = std::move(confirmed)] { juce::MessageManager::callAsync(action); }, close);
        addAndMakeVisible(*discardQuestion);
        discardQuestion->setBounds(getLocalBounds());
        discardQuestion->toFront(isShowing());
    }
    void setRecoveryKeys(const juce::String& open, const juce::String& discard, const juce::String& proceed)
    {
        const auto label = [](juce::String text, const juce::String& key) { return key.isEmpty() ? text : text + "  " + key; };
        openOtherButton.setButtonText(label("Open recovery copy", open));
        audioButton.setButtonText(label(juce::String::fromUTF8("Discard recovery copy…"), discard));
        newButton.setButtonText(label("Continue", proceed));
        for (auto* button : { &openOtherButton, &audioButton, &newButton }) button->setTooltip(button->getButtonText());
        resized();
    }
    ~StartupChooser() override { list.setModel(nullptr); }

    // Captions carry the live bindings of the commands the buttons run.
    void setButtonKeys(const juce::String& audioKey, const juce::String& openKey, const juce::String& newKey)
    {
        keys[0] = audioKey; keys[1] = openKey; keys[2] = newKey;
        refreshButtons();
    }
    void refreshButtons()
    {
        if (isRecovery()) return;
        const auto caption = [](const juce::String& name, const juce::String& key) { return key.isEmpty() ? name : name + "  " + key; };
        const bool launch = purpose_ == Purpose::launch;
        audioButton.setButtonText(launch ? caption(juce::String::fromUTF8("Audio/MIDI settings…"), keys[0]) : juce::String("Cancel"));
        openOtherButton.setButtonText(caption(juce::String::fromUTF8("Open…"), keys[1]));
        newButton.setButtonText(purpose_ == Purpose::editTemplate ? juce::String::fromUTF8("Edit ↩") : caption("New session", keys[2]));
        const auto* selected = selectedTemplate();
        newButton.setEnabled(segment_ == Segment::recent || (selected != nullptr && selected->kind != TemplateRow::Kind::category
                                                              && (purpose_ != Purpose::editTemplate || selected->kind == TemplateRow::Kind::templ)));
        resized();
    }
    void setRecents(std::vector<ProjectSession::RecentDocument> updated)
    {
        if (segment_ == Segment::templates) { recents = std::move(updated); return; }
        const auto previous = selectedFile();
        recents = std::move(updated);
        list.updateContent();
        int row = -1;
        for (int i = 0; i < static_cast<int>(recents.size()); ++i)
            if (recents[(size_t) i].file == previous) row = i;
        // The last session is preselected unless it is the one that closed the app while loading.
        if (row < 0)
            for (int i = 0; i < static_cast<int>(recents.size()) && row < 0; ++i)
                if (recents[(size_t) i].file != crashed) row = i;
        if (row >= 0) list.selectRow(row); else { list.deselectAllRows(); selectedRowsChanged(-1); }
        list.repaint();
    }
    // The first focus: the list when there is something to open, else New session.
    void focusInitial()
    {
        if (segment_ == Segment::recent && recents.empty()) newButton.grabKeyboardFocus(); else list.grabKeyboardFocus();
    }
    juce::File selectedFile() const
    {
        if (segment_ == Segment::templates) { const auto* row = selectedTemplate(); return row != nullptr ? row->file : juce::File(); }
        const auto row = list.getSelectedRow();
        return juce::isPositiveAndBelow(row, static_cast<int>(recents.size())) ? recents[(size_t) row].file : juce::File();
    }
    bool canOpenSelected() const { return projectPackage::exists(selectedFile()); }
    void openSelected()
    {
        if (segment_ == Segment::templates) { activateTemplate(); return; }
        if (!canOpenSelected()) return;
        if (isRecovery()) { if (actions.openRecovery) actions.openRecovery(); }
        else if (actions.open) actions.open(selectedFile());
    }
    void removeSelected()
    {
        if (segment_ == Segment::templates || selectedFile() == juce::File()) return;
        if (isRecovery()) { if (actions.discardRecovery) actions.discardRecovery(); }
        else if (actions.remove) actions.remove(selectedFile());
    }

    void paint(juce::Graphics& g) override
    {
        // The damask canvas with the content in the startup panel (UI10 startup revision).
        style::paintStartupBackdrop(g, getLocalBounds());
        style::paintStartupPanel(g, content().expanded(style::startupPanelPadX, style::startupPanelPadY));
        const auto area = details();
        auto text = area;
        // Never squeezed: a long line wraps onto a second line when it has room, else ends in an ellipsis.
        const auto line = [&](int h, const juce::String& s, float size, juce::Colour colour, bool bold = false, int lines = 1)
        {
            g.setColour(colour);
            g.setFont(bold ? style::font(size).boldened() : style::font(size));
            g.drawFittedText(s, text.removeFromTop(h), juce::Justification::centredLeft, lines, 1.0f);
        };
        if (segment_ == Segment::templates) { paintTemplateDetails(g, text, line); return; }
        const auto file = selectedFile();
        if (file == juce::File())
        {
            line(18, recents.empty() ? "Start a new session, or open one from disk." : "Select a session.", style::metrics::small, palette::secondary);
            return;
        }
        const auto& recent = recents[(size_t) list.getSelectedRow()];
        if (isRecovery())
        {
            const auto& entry = recoveryEntries[(size_t) list.getSelectedRow()];
            line(26, entry.name(), style::metrics::heading, palette::text, true);
            if (entry.original != juce::File()) line(36, entry.original.getFullPathName(), style::metrics::small, palette::secondary, false, 2);
            line(18, "Checkpoint " + when(entry.time, true), style::metrics::small, palette::secondary);
            if (file == crashed) line(36, "The app closed while loading this copy.", 13.0f, palette::danger, false, 2);
            if (interruptedAudio) line(36, "Includes interrupted audio recording.", style::metrics::small, palette::secondary, false, 2);
            if (!missingInputs.isEmpty()) line(52, "Audio unavailable: " + missingInputs.joinIntoString(", "), 13.0f, palette::danger, false, 3);
            return;
        }
        line(26, file.getFileNameWithoutExtension(), style::metrics::heading, palette::text, true);
        line(36, file.getFullPathName(), style::metrics::small, palette::secondary, false, 2);
        line(18, "Opened " + when(recent.opened, true), style::metrics::small, palette::secondary);
        text.removeFromTop(10);
        if (!projectPackage::exists(file)) { line(36, "Not found: the file was moved or deleted. It can only be removed from the list.", 13.0f, palette::danger, false, 2); return; }
        if (file == crashed) { line(36, "The app closed while loading this session last time.", 13.0f, palette::danger, false, 2); text.removeFromTop(4); }
        line(18, plugins.empty() ? juce::String("No plugins to load")
                                 : juce::String(plugins.size()) + (plugins.size() == 1 ? " active plugin" : " active plugins"),
             style::metrics::small, palette::secondary);
        constexpr int shown = 12;
        for (int i = 0; i < std::min(static_cast<int>(plugins.size()), shown); ++i)
        {
            auto row = text.removeFromTop(26);
            const auto& entry = plugins[(size_t) i];
            g.setFont(style::font(12.0f));
            g.setColour(palette::secondary);
            const int placeWidth = juce::roundToInt(juce::TextLayout::getStringWidth(style::font(12.0f), entry.place)) + 4;
            g.drawText(entry.place, row.removeFromRight(std::min(placeWidth, row.getWidth() / 2)), juce::Justification::centredRight, true);
            g.setFont(style::font(style::metrics::heading));
            g.setColour(palette::text);
            g.drawText(entry.plugin, row, juce::Justification::centredLeft, true);
        }
        if (static_cast<int>(plugins.size()) > shown)
            line(26, juce::String::fromUTF8("… and ") + juce::String(static_cast<int>(plugins.size()) - shown) + " more", style::metrics::small, palette::secondary);
    }
    void resized() override
    {
        if (discardQuestion) discardQuestion->setBounds(getLocalBounds());
        auto area = content();
        title.setBounds(area.removeFromTop(28));
        area.removeFromTop(16);
        auto footer = area.removeFromBottom(24);
        area.removeFromBottom(16);
        auto left = area.removeFromLeft(listWidth);
        const auto captionArea = left.removeFromTop(22).withTrimmedLeft(8);
        listCaption.setBounds(captionArea);
        segmentControl.setBounds(captionArea.withWidth(std::min(captionArea.getWidth(), 220)));
        list.setBounds(left);
        for (auto* button : { isRecovery() ? &openOtherButton : &newButton,
                              isRecovery() ? &newButton : &openOtherButton, &audioButton })
        {
            if (!button->isVisible()) continue;
            const int width = juce::roundToInt(juce::TextLayout::getStringWidth(style::font(), button->getButtonText())) + 24;
            button->setBounds(footer.removeFromRight(width));
            footer.removeFromRight(8);
        }
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::escapeKey && purpose_ != Purpose::launch && !isRecovery() && actions.cancel) { actions.cancel(); return true; }
        return false;
    }
    // The selected template row's own action, as the Return key and a double-click run it.
    void activateTemplate()
    {
        const auto* row = selectedTemplate();
        if (row == nullptr || row->kind == TemplateRow::Kind::category || !actions.templateAction) return;
        actions.templateAction(purpose_ == Purpose::editTemplate ? TemplateAction::edit : TemplateAction::create, *row);
    }
    // The context menu of a template row: the owner runs what is chosen.
    void showTemplateMenu(int index)
    {
        if (!juce::isPositiveAndBelow(index, static_cast<int>(templateRows.size())) || !actions.templateAction) return;
        const auto row = templateRows[(size_t) index];
        list.selectRow(index);
        juce::PopupMenu menu;
        const bool isDefault = row.kind == TemplateRow::Kind::templ ? row.file == defaultFile : defaultFile == juce::File();
        if (row.kind != TemplateRow::Kind::category)
            menu.addItem(1, isDefault && row.kind == TemplateRow::Kind::templ ? "Clear Default" : "Set as Default", !(row.kind == TemplateRow::Kind::empty && isDefault));
        if (row.kind == TemplateRow::Kind::templ)
        {
            menu.addItem(2, juce::String::fromUTF8("Edit Template"));
            menu.addItem(3, juce::String::fromUTF8("Rename…"));
            juce::PopupMenu moves;
            for (int i = 0; i < static_cast<int>(templateRows.size()); ++i)
                if (templateRows[(size_t) i].kind == TemplateRow::Kind::category)
                    moves.addItem(100 + i, templateRows[(size_t) i].name, templateRows[(size_t) i].name != row.category);
            menu.addSubMenu("Move to", moves, moves.getNumItems() > 0);
            menu.addItem(4, "Reveal in Finder");
            menu.addItem(5, "Move to Trash");
        }
        if (row.kind == TemplateRow::Kind::category)
        {
            menu.addItem(6, juce::String::fromUTF8("Rename…"));
            menu.addItem(4, "Reveal in Finder");
            menu.addItem(7, juce::String::fromUTF8("Move to Trash…"));
        }
        menu.addItem(8, juce::String::fromUTF8("New category…"));
        juce::Component::SafePointer<StartupChooser> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withMousePosition(), [safe, row](int choice)
        {
            if (safe == nullptr || choice == 0 || !safe->actions.templateAction) return;
            const bool templ = row.kind == TemplateRow::Kind::templ;
            const auto run = [&](TemplateAction action) { safe->actions.templateAction(action, row); };
            if (choice == 1) run(templ && row.file == safe->defaultFile ? TemplateAction::clearDefault : TemplateAction::setDefault);
            else if (choice == 2) run(TemplateAction::edit);
            else if (choice == 3) run(TemplateAction::rename);
            else if (choice == 4) run(TemplateAction::reveal);
            else if (choice == 5) run(TemplateAction::trash);
            else if (choice == 6) run(TemplateAction::renameCategory);
            else if (choice == 7) run(TemplateAction::trashCategory);
            else if (choice >= 100)
            {
                auto moved = row;
                moved.category = safe->templateRows[(size_t) (choice - 100)].name;
                safe->actions.templateAction(TemplateAction::move, moved);
            }
            else run(TemplateAction::newCategory);
        });
    }

    // Shared with the checks: the row and details geometry.
    static constexpr int rowHeight = 44, listWidth = 440, contentWidth = 760;
    juce::ListBox list;

private:
    juce::Rectangle<int> content() const
    {
        const int height = 28 + 16 + 22 + ProjectSession::maximumRecentDocuments * rowHeight + 16 + 24;
        return getLocalBounds().withSizeKeepingCentre(std::min(contentWidth, getWidth() - 32 - 2 * style::startupPanelPadX),
                                                      std::min(height, getHeight() - 32 - 2 * style::startupPanelPadY));
    }
    juce::Rectangle<int> details() const
    {
        auto area = content().withTrimmedTop(28 + 16).withTrimmedBottom(24 + 16);
        return area.withTrimmedLeft(listWidth + 20);
    }
    // "Today 09:42", "Yesterday 18:05", "8 Nov"; the details line adds the time and, for another year, the year.
    static juce::String when(juce::Time time, bool full)
    {
        if (time.toMilliseconds() <= 0) return "unknown";
        const auto now = juce::Time::getCurrentTime();
        const auto dayOf = [](juce::Time t) { return t.getYear() * 400 + t.getDayOfYear(); };
        const auto clock = time.formatted("%H:%M");
        if (dayOf(time) == dayOf(now)) return (full ? "today " : "Today ") + clock;
        if (dayOf(time) == dayOf(now - juce::RelativeTime::days(1))) return (full ? "yesterday " : "Yesterday ") + clock;
        const auto date = juce::String(time.getDayOfMonth()) + " " + time.getMonthName(true)
                        + (time.getYear() != now.getYear() || full ? " " + juce::String(time.getYear()) : juce::String());
        return full ? date + " " + clock : date;
    }

    // The default template's row, else Empty (the first row).
    int defaultRow() const
    {
        for (int i = 0; i < static_cast<int>(templateRows.size()); ++i)
            if (templateRows[(size_t) i].kind == TemplateRow::Kind::templ && templateRows[(size_t) i].file == defaultFile) return i;
        return 0;
    }
    template <typename Line>
    void paintTemplateDetails(juce::Graphics& g, juce::Rectangle<int>& text, Line& line)
    {
        const auto* row = selectedTemplate();
        if (row == nullptr) { line(18, "Select a template.", style::metrics::small, palette::secondary); return; }
        if (row->kind == TemplateRow::Kind::empty)
        {
            line(26, "Empty", style::metrics::heading, palette::text, true);
            line(18, "A session with no tracks.", style::metrics::small, palette::secondary);
            if (defaultFile == juce::File()) line(18, "Default", style::metrics::small, palette::secondary);
            return;
        }
        if (row->kind == TemplateRow::Kind::category)
        {
            line(26, row->name, style::metrics::heading, palette::text, true);
            line(18, juce::String(row->count) + (row->count == 1 ? " template" : " templates"), style::metrics::small, palette::secondary);
            return;
        }
        line(26, row->name, style::metrics::heading, palette::text, true);
        line(18, row->category, style::metrics::small, palette::secondary);
        line(18, row->parts ? "Includes parts" : "Structure only", style::metrics::small, palette::secondary);
        if (row->file == defaultFile) line(18, "Default template", style::metrics::small, palette::secondary);
        text.removeFromTop(10);
        line(18, plugins.empty() ? juce::String("No plugins to load")
                                 : juce::String(plugins.size()) + (plugins.size() == 1 ? " active plugin" : " active plugins"),
             style::metrics::small, palette::secondary);
        constexpr int shown = 12;
        for (int i = 0; i < std::min(static_cast<int>(plugins.size()), shown); ++i)
        {
            auto entry = text.removeFromTop(26);
            const auto& plugin = plugins[(size_t) i];
            g.setFont(style::font(12.0f));
            g.setColour(palette::secondary);
            const int placeWidth = juce::roundToInt(juce::TextLayout::getStringWidth(style::font(12.0f), plugin.place)) + 4;
            g.drawText(plugin.place, entry.removeFromRight(std::min(placeWidth, entry.getWidth() / 2)), juce::Justification::centredRight, true);
            g.setFont(style::font(style::metrics::heading));
            g.setColour(palette::text);
            g.drawText(plugin.plugin, entry, juce::Justification::centredLeft, true);
        }
        if (static_cast<int>(plugins.size()) > shown)
            line(26, juce::String::fromUTF8("… and ") + juce::String(static_cast<int>(plugins.size()) - shown) + " more", style::metrics::small, palette::secondary);
    }

    struct Row final : juce::Component
    {
        explicit Row(StartupChooser& o) : owner(o)
        {
            open.setColour(juce::TextButton::buttonColourId, palette::content);
            open.setTitle("Open session");
            open.onClick = [this] { owner.list.selectRow(row); owner.openSelected(); };
            remove.onClick = [this] { owner.list.selectRow(row); owner.removeSelected(); };
            remove.setTooltip("Remove from list (the file is kept)");
            for (auto* button : std::initializer_list<juce::Component*> { &open, &remove }) { button->setWantsKeyboardFocus(false); addChildComponent(*button); }
        }
        void update(int index, bool selected)
        {
            row = index;
            isSelected = selected;
            const bool valid = juce::isPositiveAndBelow(row, static_cast<int>(owner.recents.size()));
            exists = valid && projectPackage::exists(owner.recents[(size_t) row].file);
            open.setVisible(!owner.isRecovery() && valid && selected && exists);
            remove.setVisible(!owner.isRecovery() && valid && (selected || !exists));
            setTitle(valid ? owner.rowName(row) : juce::String());
            repaint();
        }
        void paint(juce::Graphics& g) override
        {
            if (!juce::isPositiveAndBelow(row, static_cast<int>(owner.recents.size()))) return;
            const auto& recent = owner.recents[(size_t) row];
            auto area = getLocalBounds().reduced(0, 1);
            if (isSelected)
            {
                // `field`, not `surface`: the list now sits on the startup panel, which is `surface`.
                g.setColour(palette::field);
                g.fillRoundedRectangle(area.toFloat(), 2.0f);
                g.setColour(palette::accent.withAlpha(0.8f));
                g.drawRoundedRectangle(area.toFloat().reduced(0.75f), 2.0f, 1.5f);
            }
            auto text = area.reduced(8, 2).withTrimmedRight(18 + 6 + (open.isVisible() ? open.getWidth() + 6 : 0));
            if (!isSelected || owner.isRecovery())
            {
                const auto date = when(recent.opened, false);
                g.setFont(style::font(12.0f));
                g.setColour(palette::secondary);
                const int width = juce::roundToInt(juce::TextLayout::getStringWidth(style::font(12.0f), date)) + 6;
                g.drawText(date, text.removeFromRight(width), juce::Justification::centredRight, false);
            }
            const auto name = owner.rowName(row) + (exists ? juce::String() : " (Not found)");
            g.setFont(style::font(style::metrics::heading));
            g.setColour(exists ? palette::text : palette::disabled);
            g.drawText(name, text.removeFromTop(text.getHeight() / 2 + 1), juce::Justification::bottomLeft, true);
            g.setFont(style::font(12.0f));
            g.setColour(palette::secondary);
            g.drawText(owner.rowPath(row), text, juce::Justification::topLeft, true);
        }
        void resized() override
        {
            auto area = getLocalBounds().reduced(8, 0);
            remove.setBounds(area.removeFromRight(18).withSizeKeepingCentre(18, 18));
            area.removeFromRight(6);
            open.setBounds(area.removeFromRight(68).withSizeKeepingCentre(68, 22));
        }
        void mouseDown(const juce::MouseEvent& e) override { owner.list.selectRowsBasedOnModifierKeys(row, e.mods, false); }
        void mouseDoubleClick(const juce::MouseEvent&) override { owner.list.selectRow(row); owner.openSelected(); }
        StartupChooser& owner;
        int row = -1;
        bool isSelected = false, exists = false;
        juce::TextButton open { juce::String::fromUTF8("Open ↩") };
        style::ToolButton remove { style::Icon::close, "Remove from list" };
    };

    juce::String rowName(int row) const
    {
        return isRecovery() ? recoveryEntries[(size_t) row].name() : recents[(size_t) row].file.getFileNameWithoutExtension();
    }
    juce::String rowPath(int row) const
    {
        const auto file = isRecovery() ? recoveryEntries[(size_t) row].original : recents[(size_t) row].file;
        return file == juce::File() ? juce::String() : file.getFullPathName();
    }

    int getNumRows() override { return static_cast<int>(segment_ == Segment::templates ? templateRows.size() : recents.size()); }
    void paintListBoxItem(int index, juce::Graphics& g, int width, int height, bool selected) override
    {
        if (segment_ != Segment::templates || !juce::isPositiveAndBelow(index, static_cast<int>(templateRows.size()))) return;
        const auto& row = templateRows[(size_t) index];
        auto area = juce::Rectangle<int>(0, 0, width, height).reduced(0, 1);
        if (row.kind == TemplateRow::Kind::category)
        {
            g.setColour(palette::secondary);
            g.setFont(style::font(style::metrics::small).boldened());
            g.drawText(row.name.toUpperCase(), area.reduced(8, 0).withTrimmedTop(height / 3), juce::Justification::centredLeft, true);
            if (selected) { g.setColour(palette::accent.withAlpha(0.8f)); g.drawRoundedRectangle(area.toFloat().reduced(0.75f), 2.0f, 1.5f); }
            return;
        }
        if (selected)
        {
            g.setColour(palette::field);
            g.fillRoundedRectangle(area.toFloat(), 2.0f);
            g.setColour(palette::accent.withAlpha(0.8f));
            g.drawRoundedRectangle(area.toFloat().reduced(0.75f), 2.0f, 1.5f);
        }
        auto text = area.reduced(row.kind == TemplateRow::Kind::empty ? 8 : 16, 2);
        const bool isDefault = row.kind == TemplateRow::Kind::empty ? defaultFile == juce::File() : row.file == defaultFile;
        if (isDefault)
        {
            g.setFont(style::font(12.0f));
            g.setColour(palette::secondary);
            g.drawText("Default", text.removeFromRight(56), juce::Justification::centredRight, false);
        }
        g.setFont(style::font(style::metrics::heading));
        g.setColour(palette::text);
        g.drawText(row.kind == TemplateRow::Kind::empty ? juce::String("Empty") : row.name, text.removeFromTop(text.getHeight() / 2 + 1), juce::Justification::bottomLeft, true);
        g.setFont(style::font(12.0f));
        g.setColour(palette::secondary);
        g.drawText(row.kind == TemplateRow::Kind::empty ? juce::String("No tracks") : row.parts ? juce::String("Includes parts") : juce::String("Structure only"),
                   text, juce::Justification::topLeft, true);
    }
    void listBoxItemClicked(int row, const juce::MouseEvent& e) override
    {
        if (segment_ == Segment::templates && e.mods.isPopupMenu()) showTemplateMenu(row);
    }
    void listBoxItemDoubleClicked(int row, const juce::MouseEvent&) override
    {
        if (segment_ != Segment::templates) return;
        list.selectRow(row);
        activateTemplate();
    }
    juce::Component* refreshComponentForRow(int row, bool selected, juce::Component* existing) override
    {
        if (segment_ == Segment::templates) { delete existing; return nullptr; }
        auto* component = dynamic_cast<Row*>(existing);
        if (component == nullptr) { delete existing; component = new Row(*this); }
        component->update(row, selected);
        return component;
    }
    void selectedRowsChanged(int) override
    {
        if (segment_ == Segment::templates)
        {
            const auto* row = selectedTemplate();
            plugins = row != nullptr && row->kind == TemplateRow::Kind::templ && projectPackage::exists(row->file)
                ? ProjectSession::activePlugins(row->file) : std::vector<ProjectSession::PluginPlace> {};
            refreshButtons();
            repaint();
            return;
        }
        const auto file = selectedFile();
        if (isRecovery())
        {
            interruptedAudio = false;
            missingInputs.clear();
            for (const auto& item : juce::RangedDirectoryIterator(file, false, "Capture-*.xml", juce::File::findFiles))
            {
                interruptedAudio = true;
                if (const auto input = juce::XmlDocument::parse(item.getFile()))
                {
                    const auto path = input->getStringAttribute("source");
                    if (!juce::File::isAbsolutePath(path) || !juce::File(path).existsAsFile())
                        missingInputs.add(input->getStringAttribute("name", "Unknown input"));
                }
                else missingInputs.add("Unknown input");
            }
            openOtherButton.setEnabled(canOpenSelected());
            audioButton.setEnabled(file != juce::File());
            repaint();
            return;
        }
        plugins = projectPackage::exists(file) ? ProjectSession::activePlugins(file) : std::vector<ProjectSession::PluginPlace> {};
        repaint();
    }
    void returnKeyPressed(int) override { if (segment_ == Segment::templates) activateTemplate(); else openSelected(); }
    void deleteKeyPressed(int) override { removeSelected(); }
    void backgroundClicked(const juce::MouseEvent&) override {}
    void paintOverChildren(juce::Graphics& g) override
    {
        if (segment_ == Segment::templates || !recents.empty()) return;
        g.setColour(palette::secondary);
        g.setFont(style::font(style::metrics::heading));
        g.drawText("No recent sessions", list.getBounds().removeFromTop(rowHeight).withTrimmedLeft(8), juce::Justification::centredLeft, false);
    }

    std::unique_ptr<style::NoticeBox> discardQuestion;
    std::vector<recovery::Entry> recoveryEntries;
    juce::StringArray missingInputs;
    bool interruptedAudio = false;
    std::vector<ProjectSession::RecentDocument> recents;
    std::vector<TemplateRow> templateRows;
    juce::File defaultFile;
    Purpose purpose_ = Purpose::launch;
    Segment segment_ = Segment::recent;
    juce::String keys[3];
    std::vector<ProjectSession::PluginPlace> plugins;
    juce::File crashed;
    Actions actions;
    juce::Label title, listCaption;
    style::SegmentedControl segmentControl { { "Recent", "Templates" } };
    juce::TextButton audioButton { juce::String::fromUTF8("Audio/MIDI settings…") }, openOtherButton { juce::String::fromUTF8("Open…") },
        newButton { "New session" };
};

// D98: Settings › Startup, one row of three segments.
class StartupModeChoice final : public juce::Component
{
public:
    using Mode = ProjectSession::StartupMode;
    StartupModeChoice(Mode current, std::function<void(Mode)> changed) : onChange(std::move(changed))
    {
        setTitle("Startup");
        segments.onSelect = [this](int i) { select(modes[i]); if (onChange) onChange(modes[i]); };
        addAndMakeVisible(segments);
        select(current);
    }
    void select(Mode mode)
    {
        for (int i = 0; i < 3; ++i) if (modes[i] == mode) segments.setSelected(i);
    }
    void resized() override { segments.setBounds(getLocalBounds()); }
    style::SegmentedControl segments { { "Show chooser", "Reopen last", "Start empty" } };

private:
    static constexpr Mode modes[3] { Mode::chooser, Mode::reopenLast, Mode::empty };
    std::function<void(Mode)> onChange;
};
}
