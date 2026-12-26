#pragma once
#include "ComposerTheme.h"
#include "ProjectSession.h"

namespace composer
{
// The menu row that opens the list below. A menu row has no tooltip, so an unavailable one says why itself.
inline juce::String instrumentOutputsLabel(const juce::String& refusal)
{
    return juce::String::fromUTF8("Instrument Outputs\xe2\x80\xa6") + (refusal.isEmpty() ? juce::String() : " (" + refusal.trimCharactersAtEnd(".") + ")");
}
inline juce::String outputCountText(int count) { return juce::String(count) + (count == 1 ? " output" : " outputs"); }

// D150: why Bounce in Place does nothing on an instrument with output channels, and the command that does it.
class OutputsBounceView final : public juce::Component
{
public:
    OutputsBounceView(const juce::String& track, int outputs)
        : OutputsBounceView(track + " has " + outputCountText(outputs), "Bounce would print only the main output. Render stems to keep every output.", 248) {}
    // D151: the same for a linked track, whose sound is not its own.
    static std::unique_ptr<OutputsBounceView> forLinked(const juce::String& track, const juce::String& instrument)
    {
        return std::unique_ptr<OutputsBounceView>(new OutputsBounceView(track + " plays the instrument of " + instrument,
            "Its sound comes out of " + instrument + ". To print " + track + " alone, mute the other tracks that play " + instrument + ", then render its stems.", 300));
    }
    juce::String getText() const { return title + ". " + text; }

private:
    OutputsBounceView(const juce::String& heading, const juce::String& body, int width) : title(heading), text(body)
    {
        juce::AttributedString lines;
        lines.append(text, style::font());
        juce::TextLayout layout;
        layout.createLayout(lines, static_cast<float>(width - 28));
        textHeight = std::max(36, juce::roundToInt(std::ceil(layout.getHeight())) + 2);
        setTitle(title + ". " + text);
        render.setButtonText("Render...");
        render.setColour(juce::TextButton::buttonColourId, palette::content);
        render.onClick = [this]
        {
            if (auto* box = findParentComponentOfClass<juce::CallOutBox>()) box->dismiss();
            if (onRender) juce::MessageManager::callAsync(onRender);
        };
        addAndMakeVisible(render);
        setSize(width, 14 + 18 + 6 + textHeight + 10 + style::metrics::controlHeight + 12);
    }

public:
    void resized() override { render.setBounds(getLocalBounds().reduced(14, 12).removeFromBottom(style::metrics::controlHeight).removeFromRight(80)); }
    void paint(juce::Graphics& g) override
    {
        auto area = getLocalBounds().reduced(14);
        auto top = area.removeFromTop(18);
        style::drawIcon(g, style::Icon::warning, top.removeFromLeft(16).toFloat().withSizeKeepingCentre(16, 16), palette::danger);
        g.setColour(palette::text);
        g.setFont(style::font(style::metrics::heading).boldened());
        g.drawText(title, top.withTrimmedLeft(8), juce::Justification::centredLeft, true);
        area.removeFromTop(6);
        g.setColour(palette::secondary);
        g.setFont(style::font());
        g.drawFittedText(text, area.removeFromTop(textHeight), juce::Justification::topLeft, 6, 1.0f);
    }
    std::function<void()> onRender;

private:
    juce::String title, text;
    int textHeight = 36;
    juce::TextButton render;
};

// D150: the call-out that chooses which outputs of an instrument have a channel. Ticks change nothing until it closes,
// by Escape, Return or a click outside; then `onClose` gets the chosen outputs once, if they changed.
class InstrumentOutputsView final : public juce::Component, public juce::SettableTooltipClient, private juce::KeyListener
{
public:
    using Choice = ProjectSession::OutputChoice;
    static constexpr int width = 380, rowHeight = 28, rowGap = 2, captionHeight = 22, listHeight = 262;

    explicit InstrumentOutputsView(const ProjectSession& session, ProjectSession::InstrumentOutputs outputs) : list(std::move(outputs))
    {
        setTitle("Instrument Outputs");
        for (size_t i = 0; i < list.groups.size(); ++i) names.add(list.groups[i].name);
        subject = juce::String::fromUTF8("\xc2\xb7 ") + names.joinIntoString(", ") + " on " + session.trackName(list.track);
        search.setTitle("Find output");
        search.setTextToShowWhenEmpty("Find output", palette::disabled);
        search.onTextChange = [this] { filter(); };
        search.onEscape = [this] { dismiss(); };
        search.addKeyListener(this);
        addAndMakeVisible(search);
        for (const auto& group : list.groups)
            for (const auto& output : group.outputs)
            {
                auto& row = *rows.emplace_back(std::make_unique<Row>());
                row.choice = { group.node, output.index };
                row.group = group.name;
                row.locked = output.locked;
                row.unavailable = output.unavailable.isNotEmpty();
                row.name = output.missing ? session.trackName(output.channel) : output.locked ? output.name + " (this track)" : output.name;
                row.caption = output.missing ? output.name : row.unavailable ? juce::String("Used in the rack") : output.channels == 1 ? "Mono" : "Stereo";
                row.warned = output.missing || row.unavailable;
                row.setButtonText(row.name + ", " + row.caption);
                row.setTooltip(output.locked ? "The main output is always the instrument track"
                             : row.unavailable ? output.name + " is c" + output.unavailable.substring(1) + ". Remove that cable to give it a channel."
                             : output.missing ? "This instrument has no output " + juce::String(output.index + 1) + ". The channel is silent."
                                              : juce::String());
                row.setToggleState(output.on, juce::dontSendNotification);
                row.setEnabled(!output.locked && !row.unavailable);
                row.onClick = [this, r = &row] { r->setToggleState(!r->getToggleState(), juce::dontSendNotification); repaint(); };
                grid.addChildComponent(row);
            }
        before = chosen();
        view.setViewedComponent(&grid, false);
        view.setScrollBarsShown(true, false);
        view.setScrollBarThickness(10);
        view.setWantsKeyboardFocus(false);
        addAndMakeVisible(view);
        setSize(width, 0);
        filter();
        setSize(width, 14 + 18 + 10 + style::metrics::controlHeight + 10 + std::min(listHeight, grid.getHeight()) + 10 + 1 + 10 + 16 + 14);
    }
    ~InstrumentOutputsView() override
    {
        search.removeKeyListener(this);
        if (onClose && chosen() != before) juce::MessageManager::callAsync([close = std::move(onClose), now = chosen()] { close(now); });
    }

    std::function<void(const std::vector<Choice>&)> onClose;

    std::vector<Choice> chosen() const
    {
        std::vector<Choice> result;
        for (const auto& row : rows) if (!row->locked && row->getToggleState()) result.push_back(row->choice);
        return result;
    }
    void setSearch(const juce::String& text) { search.setSearchText(text); filter(); }
    juce::StringArray shownOutputs() const
    {
        juce::StringArray result;
        for (const auto* row : visible) result.add(row->name);
        return result;
    }
    juce::Button* rowFor(const juce::String& name) const
    {
        for (const auto& row : rows) if (row->name == name) return row.get();
        return nullptr;
    }
    juce::String hint() const
    {
        int offered = 0;
        for (const auto& row : rows) if (!row->locked) ++offered;
        const auto on = static_cast<int>(chosen().size());
        return juce::String(on) + " of " + juce::String(offered) + (offered == 1 ? " extra output has" : " extra outputs have")
             + " a channel. An output without a channel is silent.";
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(14);
        area.removeFromTop(18 + 10);
        search.setBounds(area.removeFromTop(style::metrics::controlHeight));
        area.removeFromTop(10);
        area.removeFromBottom(16 + 10 + 1 + 10);
        view.setBounds(area);
        layoutGrid();
    }
    void paint(juce::Graphics& g) override
    {
        auto area = getLocalBounds().reduced(14);
        auto top = area.removeFromTop(18);
        const auto bold = style::font(style::metrics::heading).boldened();
        g.setColour(palette::text);
        g.setFont(bold);
        g.drawText("Instrument Outputs", top, juce::Justification::centredLeft, false);
        top.removeFromLeft(juce::GlyphArrangement::getStringWidthInt(bold, "Instrument Outputs") + 6);
        g.setColour(palette::secondary);
        g.setFont(style::font(style::metrics::small));
        g.drawText(subject, top, juce::Justification::centredLeft, true);
        auto foot = area.removeFromBottom(16);
        g.drawText(hint(), foot, juce::Justification::centredLeft, true);
        g.setColour(palette::divider);
        g.fillRect(area.removeFromBottom(11).withHeight(1));
    }
    void parentHierarchyChanged() override { if (isShowing()) search.grabKeyboardFocus(); }
    bool handleKey(const juce::KeyPress& key)
    {
        const int count = static_cast<int>(visible.size());
        if (key == juce::KeyPress::upKey || key == juce::KeyPress::downKey)
        {
            if (count > 0) point(juce::jlimit(0, count - 1, pointed < 0 ? 0 : pointed + (key == juce::KeyPress::downKey ? 1 : -1)));
            return true;
        }
        // Return ticks the row the arrows are on; without one it closes, as the search field's Escape does.
        if (key != juce::KeyPress::returnKey) return false;
        if (!juce::isPositiveAndBelow(pointed, count)) dismiss();
        else if (auto* row = visible[static_cast<size_t>(pointed)]; row->isEnabled()) row->onClick();
        return true;
    }

private:
    struct Row final : juce::Button
    {
        Row() : juce::Button(juce::String()) { setWantsKeyboardFocus(false); setMouseClickGrabsKeyboardFocus(false); }
        void paintButton(juce::Graphics& g, bool over, bool) override
        {
            auto area = getLocalBounds();
            if (over && isEnabled())
            {
                g.setColour(palette::field);
                g.fillRoundedRectangle(area.toFloat(), style::metrics::controlRadius);
            }
            if (marked)
            {
                g.setColour(palette::accent);
                g.drawRoundedRectangle(area.toFloat().reduced(0.75f), style::metrics::controlRadius, 1.5f);
            }
            area = area.reduced(8, 0);
            style::paintCheckbox(g, area.removeFromLeft(16).toFloat().withSizeKeepingCentre(16, 16), getToggleState(), isEnabled(), over && isEnabled() ? 1.0f : 0.0f);
            area.removeFromLeft(10);
            g.setFont(style::font(style::metrics::small));
            const int side = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), caption) + 2;
            g.setColour(warned ? palette::danger : palette::secondary);
            g.drawText(caption, area.removeFromRight(side), juce::Justification::centredRight, false);
            g.setFont(style::font(style::metrics::heading));
            g.setColour(isEnabled() ? palette::text : palette::disabled);
            g.drawText(name, area.withTrimmedRight(8), juce::Justification::centredLeft, true);
        }
        Choice choice;
        juce::String name, caption, group;
        bool locked = false, unavailable = false, warned = false, marked = false;
    };
    struct Grid final : juce::Component
    {
        void paint(juce::Graphics& g) override
        {
            g.setColour(palette::secondary);
            const auto font = style::font(style::metrics::small);
            for (const auto& [text, y] : captions)
            {
                const auto line = juce::Rectangle<int>(8, y, getWidth() - 16, captionHeight - 6);
                g.setFont(captionsAreGroups ? font.boldened() : font);
                g.drawText(text, line, juce::Justification::centredLeft, true);
                if (captionsAreGroups) { g.drawText("WIDTH", line, juce::Justification::centredRight, false); }
            }
        }
        std::vector<std::pair<juce::String, int>> captions;
        bool captionsAreGroups = true;
    };

    void dismiss() { if (auto* box = findParentComponentOfClass<juce::CallOutBox>()) box->dismiss(); }
    void filter()
    {
        const auto query = search.getText().trim();
        visible.clear();
        for (auto& row : rows)
        {
            const bool shown = query.isEmpty() || row->name.containsIgnoreCase(query);
            row->setVisible(shown);
            row->marked = false;
            if (shown) visible.push_back(row.get());
        }
        pointed = -1;
        layoutGrid();
        view.setViewPosition(0, 0);
    }
    void layoutGrid()
    {
        const int available = getWidth() - 28;
        const auto place = [&](int gridWidth)
        {
            int y = 0;
            const Row* previous = nullptr;
            grid.captions.clear();
            grid.captionsAreGroups = !visible.empty();
            for (auto* row : visible)
            {
                if (previous == nullptr || previous->choice.node != row->choice.node)
                {
                    if (previous != nullptr) y += 8;
                    grid.captions.emplace_back(row->group.toUpperCase(), y);
                    y += captionHeight;
                }
                row->setBounds(0, y, gridWidth, rowHeight);
                y += rowHeight + rowGap;
                previous = row;
            }
            if (visible.empty()) { grid.captions.emplace_back("No output matches this search.", 4); y = captionHeight; }
            grid.setSize(gridWidth, y);
        };
        place(available);
        if (view.getHeight() > 0 && grid.getHeight() > view.getHeight()) place(available - view.getScrollBarThickness() - 4);
        grid.repaint();
    }
    void point(int index)
    {
        for (auto* row : visible) if (std::exchange(row->marked, false)) row->repaint();
        pointed = index;
        auto* row = visible[static_cast<size_t>(index)];
        row->marked = true;
        row->repaint();
        const int top = index == 0 ? 0 : row->getY(), at = view.getViewPositionY();
        if (top < at) view.setViewPosition(0, top);
        else if (row->getBottom() > at + view.getHeight()) view.setViewPosition(0, row->getBottom() - view.getHeight());
    }
    bool keyPressed(const juce::KeyPress& key, juce::Component*) override { return handleKey(key); }

    ProjectSession::InstrumentOutputs list;
    juce::StringArray names;
    juce::String subject;
    style::SearchField search;
    Grid grid;
    std::vector<std::unique_ptr<Row>> rows;
    std::vector<Row*> visible;
    std::vector<Choice> before;
    juce::Viewport view; // after the grid and its rows: it lets go of them first
    int pointed = -1;
};
}
