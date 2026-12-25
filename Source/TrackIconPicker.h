#pragma once
#include "ComposerTheme.h"
#include <ComposerStyleTrackIcons.h>
#include <functional>
#include <memory>
#include <vector>

namespace composer
{
// D149: the callout that chooses a track's icon. A click (or Return on the cell the arrows reached) applies and closes;
// Escape or a click outside changes nothing.
class TrackIconPicker final : public juce::Component, private juce::ListBoxModel, private juce::KeyListener
{
public:
    static constexpr int columns = 8, cellHeight = 40, cellGap = 2, captionHeight = 18, familyRow = 28;

    // `current` is the icon the targets share, or empty.
    TrackIconPicker(const juce::String& name, const juce::String& current)
    {
        setTitle("Choose Track Icon");
        heading.setText("Icon for " + name, juce::dontSendNotification);
        heading.setFont(style::font(style::metrics::heading).boldened());
        heading.setBorderSize({});
        addAndMakeVisible(heading);
        fromName.setTooltip("Choose the icon each track's name asks for");
        fromName.onClick = [this] { finish(onFromName); };
        noIcon.setTooltip("Remove the icon: the MIDI, audio or folder glyph comes back");
        noIcon.onClick = [this] { finish([choose = onChoose] { if (choose) choose({}); }); };
        for (auto* button : { &fromName, &noIcon }) { button->setWantsKeyboardFocus(false); addAndMakeVisible(button); }
        search.setTitle("Search icons");
        search.setTextToShowWhenEmpty("Search icons", palette::disabled);
        search.onTextChange = [this] { steered = false; filter(); };
        search.onEscape = [this] { finish({}); };
        search.addKeyListener(this);
        addAndMakeVisible(search);
        names = style::trackIcon::families();
        names.insert(0, "All");
        families.setTitle("Icon families");
        families.setModel(this);
        families.setRowHeight(familyRow);
        families.setWantsKeyboardFocus(false);
        families.setColour(juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
        addAndMakeVisible(families);
        for (const auto& icon : style::trackIcon::all())
        {
            auto& cell = *cells.emplace_back(std::make_unique<Cell>(*this, icon));
            cell.chosen = icon.id == current;
            cell.onClick = [this, id = icon.id] { choose(id); };
            grid.addChildComponent(cell);
        }
        view.setViewedComponent(&grid, false);
        view.setScrollBarsShown(true, false);
        view.setScrollBarThickness(10);
        view.setWantsKeyboardFocus(false);
        addAndMakeVisible(view);
        hint.setColour(juce::Label::textColourId, palette::secondary);
        hint.setFont(style::font(style::metrics::body));
        hint.setBorderSize({});
        addAndMakeVisible(hint);
        families.selectRow(0);
        setSize(528, 576);
        filter();
        for (size_t i = 0; i < visible.size(); ++i) if (visible[i]->chosen) point(static_cast<int>(i));
    }
    ~TrackIconPicker() override { search.removeKeyListener(this); }

    std::function<void(const juce::String& id)> onChoose; // empty: no icon
    std::function<void()> onFromName;

    void setSearch(const juce::String& text) { search.setSearchText(text); steered = false; filter(); }
    void selectFamily(int row) { families.selectRow(row); }
    juce::StringArray shownIcons() const
    {
        juce::StringArray ids;
        for (const auto* cell : visible) ids.add(cell->icon.id);
        return ids;
    }
    bool handleKey(const juce::KeyPress& key)
    {
        const int count = static_cast<int>(visible.size());
        if (key == juce::KeyPress::returnKey)
        {
            if (juce::isPositiveAndBelow(pointed, count)) choose(visible[static_cast<size_t>(pointed)]->icon.id);
            return true;
        }
        // Left and Right belong to the search text until Up or Down has entered the grid.
        const bool sideways = key == juce::KeyPress::leftKey || key == juce::KeyPress::rightKey;
        const bool vertical = key == juce::KeyPress::upKey || key == juce::KeyPress::downKey;
        if (count == 0 || !(vertical || (sideways && (steered || search.isEmpty())))) return false;
        const bool wasSteered = std::exchange(steered, true);
        if (pointed < 0 || (!wasSteered && search.getText().isNotEmpty() && key == juce::KeyPress::downKey)) { point(std::max(0, pointed)); return true; }
        if (sideways) { point(juce::jlimit(0, count - 1, pointed + (key == juce::KeyPress::rightKey ? 1 : -1))); return true; }
        // The nearest cell of the row above or below, across the family captions.
        const auto from = visible[static_cast<size_t>(pointed)]->getBounds().getCentre();
        const bool down = key == juce::KeyPress::downKey;
        int best = -1, bestY = 0, bestX = 0;
        for (int i = 0; i < count; ++i)
        {
            const auto to = visible[static_cast<size_t>(i)]->getBounds().getCentre();
            const int dy = down ? to.y - from.y : from.y - to.y, dx = std::abs(to.x - from.x);
            if (dy > 0 && (best < 0 || dy < bestY || (dy == bestY && dx < bestX))) { best = i; bestY = dy; bestX = dx; }
        }
        if (best >= 0) point(best);
        return true;
    }
    juce::String pointedIcon() const { return juce::isPositiveAndBelow(pointed, static_cast<int>(visible.size())) ? visible[static_cast<size_t>(pointed)]->icon.id : juce::String(); }

    void resized() override
    {
        auto area = getLocalBounds().reduced(14);
        auto top = area.removeFromTop(style::metrics::controlHeight);
        noIcon.setBounds(top.removeFromRight(72));
        top.removeFromRight(6);
        fromName.setBounds(top.removeFromRight(92));
        top.removeFromRight(10);
        heading.setBounds(top);
        area.removeFromTop(10);
        search.setBounds(area.removeFromTop(style::metrics::controlHeight));
        area.removeFromTop(10);
        hint.setBounds(area.removeFromBottom(18));
        area.removeFromBottom(10);
        families.setBounds(area.removeFromLeft(148));
        area.removeFromLeft(12);
        view.setBounds(area);
        layoutGrid();
    }
    void visibilityChanged() override { if (isShowing()) search.grabKeyboardFocus(); }
    void parentHierarchyChanged() override { if (isShowing()) search.grabKeyboardFocus(); }

private:
    struct Cell final : juce::Button
    {
        Cell(TrackIconPicker& p, const style::trackIcon::Item& i) : juce::Button(i.name), owner(p), icon(i)
        {
            setTitle(i.name);
            setWantsKeyboardFocus(false);
            setMouseClickGrabsKeyboardFocus(false);
        }
        void paintButton(juce::Graphics& g, bool over, bool) override
        {
            const auto area = getLocalBounds().toFloat();
            if (chosen || over)
            {
                g.setColour(chosen ? palette::content : palette::field);
                g.fillRoundedRectangle(area, style::metrics::controlRadius);
            }
            if (marked)
            {
                g.setColour(palette::accent);
                g.drawRoundedRectangle(area.reduced(0.75f), style::metrics::controlRadius, 1.5f);
            }
            style::drawTrackIcon(g, icon.id, area.withSizeKeepingCentre(26.0f, 26.0f), chosen ? foregroundOn(palette::content) : palette::text);
        }
        void mouseEnter(const juce::MouseEvent& e) override { juce::Button::mouseEnter(e); owner.hovered(this); }
        void mouseExit(const juce::MouseEvent& e) override { juce::Button::mouseExit(e); owner.hovered(nullptr); }
        TrackIconPicker& owner;
        const style::trackIcon::Item& icon;
        bool chosen = false, marked = false;
    };
    struct Grid final : juce::Component
    {
        void paint(juce::Graphics& g) override
        {
            g.setColour(palette::secondary);
            g.setFont(style::font(style::metrics::small));
            for (const auto& [text, y] : captions) g.drawText(text, 4, y, getWidth() - 4, captionHeight - 4, juce::Justification::centredLeft, false);
        }
        std::vector<std::pair<juce::String, int>> captions;
    };

    // The callout may delete this picker once dismissed, so nothing of it is used after.
    void finish(std::function<void()> then)
    {
        if (auto* box = findParentComponentOfClass<juce::CallOutBox>()) box->dismiss();
        if (then) then();
    }
    void choose(const juce::String& id) { finish([choose = onChoose, id] { if (choose) choose(id); }); }

    void filter()
    {
        const auto query = search.getText().trim();
        const int row = families.getSelectedRow();
        visible.clear();
        for (auto& cell : cells)
        {
            const bool shown = query.isNotEmpty() ? style::trackIcon::matches(cell->icon, query) : row <= 0 || cell->icon.family == names[row];
            cell->setVisible(shown);
            cell->marked = false;
            if (shown) visible.push_back(cell.get());
        }
        pointed = query.isNotEmpty() && !visible.empty() ? 0 : -1;
        if (pointed == 0) visible.front()->marked = true;
        families.repaint();
        layoutGrid();
        view.setViewPosition(0, 0);
        hovered(nullptr);
        repaint();
    }
    void layoutGrid()
    {
        if (view.getWidth() <= 0) return;
        const int width = view.getWidth() - view.getScrollBarThickness() - 4, step = (width + cellGap) / columns;
        int y = 0, column = 0;
        juce::String family;
        grid.captions.clear();
        for (auto* cell : visible)
        {
            if (cell->icon.family != family)
            {
                if (family.isNotEmpty()) y += cellHeight + 10;
                family = cell->icon.family;
                grid.captions.emplace_back(family, y);
                y += captionHeight;
                column = 0;
            }
            else if (column == columns) { column = 0; y += cellHeight + cellGap; }
            cell->setBounds(column++ * step, y, step - cellGap, cellHeight);
        }
        if (visible.empty()) grid.captions.emplace_back("No icon matches this search.", 4);
        grid.setSize(width, y + (visible.empty() ? captionHeight + 8 : cellHeight));
        grid.repaint();
    }
    // Marks the cell the arrows are on and brings it into view, with its family's caption when it is in the first row.
    void point(int index)
    {
        for (auto* cell : visible) if (std::exchange(cell->marked, false)) cell->repaint();
        pointed = index;
        auto* cell = visible[static_cast<size_t>(index)];
        cell->marked = true;
        cell->repaint();
        const int top = cell->getY() - captionHeight, bottom = cell->getBottom(), at = view.getViewPositionY();
        if (top < at) view.setViewPosition(0, std::max(0, top));
        else if (bottom > at + view.getHeight()) view.setViewPosition(0, bottom - view.getHeight());
        hovered(nullptr);
    }
    void hovered(const Cell* cell)
    {
        if (cell == nullptr && juce::isPositiveAndBelow(pointed, static_cast<int>(visible.size()))) cell = visible[static_cast<size_t>(pointed)];
        hint.setText(cell != nullptr ? cell->icon.name : juce::String(static_cast<int>(visible.size())) + (visible.size() == 1 ? " icon" : " icons"), juce::dontSendNotification);
    }
    bool keyPressed(const juce::KeyPress& key, juce::Component*) override { return handleKey(key); }

    int getNumRows() override { return names.size(); }
    juce::String getNameForRow(int row) override { return names[row]; }
    void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected) override
    {
        const bool active = selected && search.isEmpty();
        if (active)
        {
            g.setColour(palette::field);
            g.fillRoundedRectangle(juce::Rectangle<int>(width, height).withTrimmedBottom(1).toFloat(), style::metrics::controlRadius);
        }
        g.setColour(palette::text);
        g.setFont(active ? style::font(style::metrics::body).boldened() : style::font(style::metrics::body));
        g.drawText(names[row], 8, 0, width - 8, height - 1, juce::Justification::centredLeft, true);
    }
    void selectedRowsChanged(int) override { if (search.getText().isNotEmpty()) search.setSearchText({}); steered = false; filter(); }
    void listBoxItemClicked(int, const juce::MouseEvent&) override { if (search.getText().isNotEmpty()) { search.setSearchText({}); filter(); } }

    juce::Label heading, hint;
    juce::TextButton fromName { "From Name" }, noIcon { "No Icon" };
    style::SearchField search;
    juce::StringArray names;
    juce::ListBox families;
    Grid grid;
    std::vector<std::unique_ptr<Cell>> cells;
    std::vector<Cell*> visible;
    juce::Viewport view; // after the grid and its cells: it lets go of them first
    int pointed = -1;
    bool steered = false; // the arrows have entered the grid
};
}
