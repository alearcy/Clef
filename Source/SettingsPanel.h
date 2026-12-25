#pragma once
#include "ComposerTheme.h"
#include <functional>
#include <list>
#include <memory>
#include <vector>

namespace composer
{
// D96: a page of labelled rows (a 160-pixel label, then its control), with an optional caption line under each.
class SettingsRows final : public juce::Component
{
public:
    juce::Component& add(const juce::String& label, std::unique_ptr<juce::Component> control, const juce::String& caption = {},
                         int height = style::metrics::controlHeight)
    {
        auto& row = rows.emplace_back();
        row.height = height;
        row.label.setText(label, juce::dontSendNotification);
        row.label.setColour(juce::Label::textColourId, palette::secondary);
        row.caption.setText(caption, juce::dontSendNotification);
        row.caption.setColour(juce::Label::textColourId, palette::secondary);
        row.caption.setFont(style::font(style::metrics::small));
        row.caption.setBorderSize({});
        row.caption.setMinimumHorizontalScale(1.0f);
        row.control = std::move(control);
        addAndMakeVisible(row.label);
        addAndMakeVisible(*row.control);
        if (caption.isNotEmpty()) addAndMakeVisible(row.caption);
        resized();
        return *row.control;
    }
    // D80: a caption that reports a live state (the LAME encoder in use) changes after its control commits.
    void setCaption(int index, const juce::String& text)
    {
        if (!juce::isPositiveAndBelow(index, static_cast<int>(rows.size()))) return;
        auto& row = *std::next(rows.begin(), index);
        row.caption.setText(text, juce::dontSendNotification);
        if (text.isNotEmpty()) addAndMakeVisible(row.caption);
        resized();
    }
    void resized() override
    {
        int y = 0;
        for (auto& row : rows)
        {
            const int width = std::max(0, getWidth() - 168);
            row.label.setBounds(0, y, 160, style::metrics::controlHeight);
            row.control->setBounds(168, y, std::min(400, width), row.height);
            y += row.height;
            if (row.caption.getText().isNotEmpty())
            {
                const int lines = juce::GlyphArrangement::getStringWidthInt(row.caption.getFont(), row.caption.getText()) > width ? 2 : 1;
                row.caption.setBounds(168, y + 4, width, lines * 16);
                y += 4 + lines * 16;
            }
            y += style::metrics::sectionGap;
        }
    }

private:
    struct Row { juce::Label label, caption; std::unique_ptr<juce::Component> control; int height = style::metrics::controlHeight; };
    std::list<Row> rows; // stable addresses: the labels are child components
};

// D127: a page with edits that must not be lost silently. The panel asks before leaving it or closing.
struct SettingsLeaveGuard
{
    virtual ~SettingsLeaveGuard() = default;
    virtual bool hasUnsavedEdits() const = 0;
    virtual void askBeforeLeaving(std::function<void()> proceed) = 0;
};

// D96: the one Settings window. Categories on the left under a search field; the selected category's page
// on the right. Typing narrows the categories (with a match count) and lists the matching settings, each a
// link to its page. The pages are the app's existing settings surfaces, created on demand.
class SettingsPanel final : public juce::Component, private juce::ListBoxModel, private juce::KeyListener
{
public:
    struct Setting { juce::String name, caption, keywords; };
    struct Category
    {
        juce::String name;
        std::vector<Setting> settings;
        std::function<std::unique_ptr<juce::Component>()> create;
    };

    SettingsPanel(std::vector<Category> all, int initial) : categories(std::move(all))
    {
        setTitle("Settings");
        search.setTitle("Search settings");
        search.setTextToShowWhenEmpty("Search settings", palette::disabled);
        search.onTextChange = [this] { filter(); };
        search.onReturnKey = [this] { openRow(list.getSelectedRow()); };
        search.addKeyListener(this);
        addAndMakeVisible(search);
        list.setModel(this);
        list.setRowHeight(style::metrics::toolTarget);
        list.setTitle("Settings categories");
        list.setColour(juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
        addAndMakeVisible(list);
        heading.setFont(style::font(style::metrics::heading).boldened());
        addAndMakeVisible(heading);
        results.setTitle("Search results");
        addChildComponent(results);
        filter();
        showCategory(initial);
        setSize(820, 600);
    }

    std::function<void(int)> onCategoryShown;
    std::function<void()> onClose;
    // Closes the window, after asking when the shown page has unsaved edits.
    void requestClose()
    {
        if (auto* guard = dynamic_cast<SettingsLeaveGuard*>(current.get()); guard != nullptr && guard->hasUnsavedEdits())
        {
            juce::Component::SafePointer<SettingsPanel> safe(this);
            guard->askBeforeLeaving([safe] { if (safe != nullptr && safe->onClose) safe->onClose(); });
            return;
        }
        if (onClose) onClose();
    }

    void showCategory(int index)
    {
        if (!juce::isPositiveAndBelow(index, static_cast<int>(categories.size()))) index = 0;
        if (auto* guard = dynamic_cast<SettingsLeaveGuard*>(current.get()); guard != nullptr && index != shownCategory && guard->hasUnsavedEdits())
        {
            list.selectRow(visibleIndex(shownCategory), true); // stay until the composer answers
            juce::Component::SafePointer<SettingsPanel> safe(this);
            guard->askBeforeLeaving([safe, index] { if (safe != nullptr) safe->showCategory(index); });
            return;
        }
        if (search.getText().isNotEmpty()) { search.clear(); filter(); }
        shownCategory = index;
        current.reset();
        if (categories[(size_t) index].create) current = categories[(size_t) index].create();
        if (current) addAndMakeVisible(*current);
        results.setVisible(false);
        heading.setText(categories[(size_t) index].name, juce::dontSendNotification);
        list.selectRow(visibleIndex(index), true);
        resized();
        if (onCategoryShown) onCategoryShown(index);
    }
    int category() const { return shownCategory; }
    juce::Component* page() const { return current.get(); }
    void setSearch(const juce::String& text) { search.setText(text, false); filter(); }
    juce::StringArray visibleCategories() const
    {
        juce::StringArray names;
        for (const auto index : visible) names.add(categories[(size_t) index].name);
        return names;
    }
    // "Category/Setting" for every match of the current query.
    juce::StringArray matches() const
    {
        juce::StringArray found;
        for (const auto& hit : hits) found.add(categories[(size_t) hit.first].name + "/" + categories[(size_t) hit.first].settings[(size_t) hit.second].name);
        return found;
    }
    // Opens the category of the n-th match, as a click on its row does.
    void openMatch(int n) { if (juce::isPositiveAndBelow(n, static_cast<int>(hits.size()))) showCategory(hits[(size_t) n].first); }

    void visibilityChanged() override { if (isShowing()) search.grabKeyboardFocus(); }
    void focusSearch() { search.grabKeyboardFocus(); }
    void paint(juce::Graphics& g) override
    {
        g.fillAll(palette::background);
        g.setColour(palette::surface);
        g.fillRect(getLocalBounds().removeFromLeft(sidebarWidth));
    }
    void resized() override
    {
        auto area = getLocalBounds();
        auto side = area.removeFromLeft(sidebarWidth).reduced(8, 12);
        search.setBounds(side.removeFromTop(24));
        side.removeFromTop(style::metrics::sectionGap);
        list.setBounds(side);
        area.reduce(20, 16);
        heading.setBounds(area.removeFromTop(24));
        area.removeFromTop(12);
        if (current) current->setBounds(area);
        results.setBounds(area);
        results.layout();
    }
    ~SettingsPanel() override { search.removeKeyListener(this); }
    // ↑/↓ from the search field move through the categories; without a query they open the page too.
    // Escape with a query clears it; without one it closes the window.
    bool keyPressed(const juce::KeyPress& key, juce::Component*) override
    {
        if (key == juce::KeyPress::escapeKey)
        {
            if (search.getText().isEmpty()) { requestClose(); return true; }
            search.clear();
            filter();
            search.grabKeyboardFocus(); // a page shown again may take the focus
            return true;
        }
        return keyPressed(key);
    }
    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::downKey || key == juce::KeyPress::upKey)
        {
            const int step = key == juce::KeyPress::downKey ? 1 : -1;
            list.selectRow(juce::jlimit(0, std::max(0, static_cast<int>(visible.size()) - 1), list.getSelectedRow() + step));
            if (search.getText().isEmpty()) openRow(list.getSelectedRow());
            return true;
        }
        return false;
    }

    static constexpr int sidebarWidth = 180;

private:
    // The matches, grouped under their category name; each row opens its page.
    struct Results final : juce::Component
    {
        void set(const SettingsPanel& owner)
        {
            rows.clear();
            removeAllChildren();
            int last = -1;
            for (size_t i = 0; i < owner.hits.size(); ++i)
            {
                const auto [category, setting] = owner.hits[i];
                if (category != last)
                {
                    auto& heading = rows.emplace_back(std::make_unique<juce::Label>());
                    auto* label = static_cast<juce::Label*>(heading.get());
                    label->setText(owner.categories[(size_t) category].name, juce::dontSendNotification);
                    label->setColour(juce::Label::textColourId, palette::secondary);
                    label->setFont(style::font(11.0f));
                    addAndMakeVisible(*label);
                    last = category;
                }
                const auto& entry = owner.categories[(size_t) category].settings[(size_t) setting];
                auto button = std::make_unique<juce::TextButton>(entry.name + (entry.caption.isNotEmpty() ? juce::String::fromUTF8("  ·  ") + entry.caption : juce::String()));
                button->setTooltip("Open " + owner.categories[(size_t) category].name);
                button->setConnectedEdges(0);
                const auto open = owner.openRowFor;
                button->onClick = [open, category] { if (open) open(category); };
                addAndMakeVisible(*button);
                rows.push_back(std::move(button));
            }
            layout();
        }
        void layout()
        {
            int y = 0;
            for (auto& row : rows)
            {
                const bool heading = dynamic_cast<juce::Label*>(row.get()) != nullptr;
                if (heading && y > 0) y += 10;
                row->setBounds(0, y, getWidth(), heading ? 18 : 24);
                y += heading ? 20 : 28;
            }
        }
        std::vector<std::unique_ptr<juce::Component>> rows;
    };

    int getNumRows() override { return static_cast<int>(visible.size()); }
    void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected) override
    {
        if (!juce::isPositiveAndBelow(row, static_cast<int>(visible.size()))) return;
        const auto index = visible[(size_t) row];
        const auto bounds = juce::Rectangle<int>(0, 0, width, height).toFloat();
        if (selected)
        {
            g.setColour(palette::field);
            g.fillRoundedRectangle(bounds.reduced(0.5f), style::metrics::controlRadius);
            g.setColour(palette::accent.withAlpha(0.8f));
            g.drawRoundedRectangle(bounds.reduced(0.75f), style::metrics::controlRadius, 1.5f);
        }
        g.setFont(selected ? style::font().boldened() : style::font());
        g.setColour(palette::text);
        g.drawText(categories[(size_t) index].name, 8, 0, width - 40, height, juce::Justification::centredLeft, true);
        if (search.getText().isNotEmpty())
        {
            int count = 0;
            for (const auto& hit : hits) count += hit.first == index;
            g.setFont(style::font(style::metrics::small));
            g.setColour(palette::secondary);
            g.drawText(juce::String(count), width - 32, 0, 24, height, juce::Justification::centredRight, false);
        }
    }
    void listBoxItemClicked(int row, const juce::MouseEvent&) override { openRow(row); }
    void returnKeyPressed(int row) override { openRow(row); }
    void openRow(int row)
    {
        if (juce::isPositiveAndBelow(row, static_cast<int>(visible.size()))) showCategory(visible[(size_t) row]);
    }
    int visibleIndex(int category) const
    {
        for (size_t i = 0; i < visible.size(); ++i) if (visible[i] == category) return static_cast<int>(i);
        return -1;
    }
    void filter()
    {
        const auto query = search.getText().trim();
        hits.clear();
        visible.clear();
        for (int c = 0; c < static_cast<int>(categories.size()); ++c)
        {
            const auto& entry = categories[(size_t) c];
            bool any = query.isEmpty();
            for (int s = 0; s < static_cast<int>(entry.settings.size()) && query.isNotEmpty(); ++s)
            {
                const auto& setting = entry.settings[(size_t) s];
                if (setting.name.containsIgnoreCase(query) || setting.caption.containsIgnoreCase(query) || setting.keywords.containsIgnoreCase(query))
                    { hits.emplace_back(c, s); any = true; }
            }
            if (any) visible.push_back(c);
        }
        list.updateContent();
        list.repaint();
        if (query.isEmpty())
        {
            results.setVisible(false);
            if (current) current->setVisible(true);
            if (juce::isPositiveAndBelow(shownCategory, static_cast<int>(categories.size())))
                heading.setText(categories[(size_t) shownCategory].name, juce::dontSendNotification);
            list.selectRow(visibleIndex(shownCategory), true);
            return;
        }
        heading.setText(hits.empty() ? juce::String::fromUTF8("No setting matches “") + query + juce::String::fromUTF8("”")
                                     : juce::String::fromUTF8("Results for “") + query + juce::String::fromUTF8("”"), juce::dontSendNotification);
        if (current) current->setVisible(false);
        openRowFor = [this](int category) { showCategory(category); };
        results.set(*this);
        results.setVisible(true);
        list.selectRow(visible.empty() ? -1 : 0, true);
    }

    std::vector<Category> categories;
    std::vector<int> visible;
    std::vector<std::pair<int, int>> hits;
    std::function<void(int)> openRowFor;
    int shownCategory = -1;
    juce::TextEditor search;
    juce::ListBox list;
    juce::Label heading;
    Results results;
    std::unique_ptr<juce::Component> current;
};
}
