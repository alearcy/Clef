#pragma once
#include "ComposerTheme.h"
#include "ProjectSession.h"

namespace composer
{
// D151: a menu row has no tooltip, so an unavailable one says why itself.
inline juce::String rowWithReason(const juce::String& label, const juce::String& refusal)
{
    return label + (refusal.isEmpty() ? juce::String() : " (" + refusal.trimCharactersAtEnd(".") + ")");
}
inline juce::String linkedCountText(int count) { return juce::String(count) + (count == 1 ? " linked track" : " linked tracks"); }

// D151: the call-out that links a MIDI track to an instrument of another track and chooses its channel; the same one
// changes the channel later. Nothing changes until Link (or Return); Escape, Cancel or a click outside discards.
class LinkInstrumentView final : public juce::Component, public juce::SettableTooltipClient, private juce::KeyListener
{
public:
    using Target = ProjectSession::LinkTarget;
    static constexpr int width = 420, pad = 14, rowHeight = 28, rowGap = 2, captionHeight = 22, listHeight = 174, cellGap = 4;

    LinkInstrumentView(const juce::String& trackName, std::vector<Target> found, const std::optional<ProjectSession::TrackLink>& current, bool atChannel = false)
        : targets(std::move(found)), subject(juce::String::fromUTF8("\xc2\xb7 ") + trackName), startAtChannel(atChannel)
    {
        setTitle(heading);
        search.setTitle("Find instrument");
        search.setTextToShowWhenEmpty("Find instrument", palette::disabled);
        search.onTextChange = [this] { filter(); };
        search.onEscape = [this] { dismiss(); };
        search.addKeyListener(this);
        addAndMakeVisible(search);
        for (size_t i = 0; i < targets.size(); ++i)
        {
            const auto& target = targets[i];
            auto& row = *rows.emplace_back(std::make_unique<Row>());
            row.name = target.trackName;
            const bool several = std::count_if(targets.begin(), targets.end(), [&](const auto& t) { return t.track == target.track; }) > 1;
            row.instrument = target.instrumentName + (several ? ", in a rack" : "");
            const int players = target.playedBy.size();
            row.count = players == 0 ? juce::String() : juce::String(players) + (players == 1 ? " track" : " tracks");
            row.setButtonText(row.name + ", " + row.instrument + (row.count.isEmpty() ? juce::String() : ", played by " + row.count));
            row.setTooltip(target.refusal.isNotEmpty() ? target.refusal : target.playedBy.joinIntoString(", "));
            row.setEnabled(target.refusal.isEmpty());
            row.onClick = [this, i] { pick(i); };
            if (current && current->track == target.track && current->node == target.node) { linked = i; linkedChannel = current->channel; }
            grid.addChildComponent(row);
        }
        for (int n = 1; n <= 16; ++n)
        {
            auto& cell = cells[static_cast<size_t>(n - 1)];
            cell.number = n;
            cell.onClick = [this, n] { channel = n; sync(); };
            addAndMakeVisible(cell);
        }
        cancel.onClick = [this] { dismiss(); };
        addAndMakeVisible(cancel);
        link.setColour(juce::TextButton::buttonColourId, palette::content);
        link.onClick = [this] { accept(); };
        addAndMakeVisible(link);
        view.setViewedComponent(&grid, false);
        view.setScrollBarsShown(true, false);
        view.setScrollBarThickness(10);
        view.setWantsKeyboardFocus(false);
        addAndMakeVisible(view);
        for (size_t i = 0; i < targets.size() && !chosen; ++i) if (targets[i].refusal.isEmpty() && (!linked || linked == i)) pick(i);
        for (size_t i = 0; i < targets.size() && !chosen; ++i) if (targets[i].refusal.isEmpty()) pick(i); // the linked one cannot be played now
        setSize(width, pad + 18 + 10 + style::metrics::controlHeight + 10 + listHeight + 10 + 16 + 6 + rowHeight * 2 + cellGap + 10 + 32 + 10
                       + style::metrics::controlHeight + pad);
        filter();
        sync();
    }
    ~LinkInstrumentView() override { search.removeKeyListener(this); }

    std::function<void(const Target&, int channel)> onLink;

    void setSearch(const juce::String& text) { search.setSearchText(text); filter(); }
    juce::StringArray shown() const
    {
        juce::StringArray result;
        for (const auto* row : visible) result.add(row->name + ", " + row->instrument);
        return result;
    }
    int chosenChannel() const { return channel; }
    juce::Button& channelCell(int n) { return cells[static_cast<size_t>(n - 1)]; }
    juce::Button* row(size_t index) const { return index < rows.size() ? rows[index].get() : nullptr; }
    juce::Button& linkButton() { return link; }
    juce::String hint() const
    {
        if (!chosen) return targets.empty() ? "No other track holds an instrument." : "Choose an instrument.";
        const auto& player = targets[*chosen].channels[static_cast<size_t>(channel - 1)];
        return player.isNotEmpty() ? "Channel " + juce::String(channel) + " is also played by " + player + ". Their notes and controllers add up."
                                   : "Channel " + juce::String(channel) + " is free. Use the same channel inside " + targets[*chosen].instrumentName + ".";
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(pad);
        area.removeFromTop(18 + 10);
        search.setBounds(area.removeFromTop(style::metrics::controlHeight));
        area.removeFromTop(10);
        auto buttons = area.removeFromBottom(style::metrics::controlHeight);
        link.setBounds(buttons.removeFromRight(96));
        buttons.removeFromRight(8);
        cancel.setBounds(buttons.removeFromRight(96));
        view.setBounds(area.removeFromTop(listHeight).withTrimmedTop(captionHeight));
        area.removeFromTop(10 + 16 + 6);
        for (int line = 0; line < 2; ++line)
        {
            auto strip = area.removeFromTop(rowHeight);
            area.removeFromTop(cellGap);
            for (int i = 0; i < 8; ++i)
                cells[static_cast<size_t>(line * 8 + i)].setBounds(strip.getX() + i * (strip.getWidth() + cellGap) / 8, strip.getY(),
                                                                   (strip.getWidth() - 7 * cellGap) / 8, rowHeight);
        }
        layoutGrid();
    }
    void paint(juce::Graphics& g) override
    {
        auto area = getLocalBounds().reduced(pad);
        auto top = area.removeFromTop(18);
        const auto bold = style::font(style::metrics::heading).boldened();
        g.setColour(palette::text);
        g.setFont(bold);
        g.drawText(heading, top, juce::Justification::centredLeft, false);
        top.removeFromLeft(juce::GlyphArrangement::getStringWidthInt(bold, heading) + 6);
        const auto small = style::font(style::metrics::small);
        g.setColour(palette::secondary);
        g.setFont(small);
        g.drawText(subject, top, juce::Justification::centredLeft, true);
        const auto caption = [&](const juce::String& text, juce::Rectangle<int> line, juce::Justification at)
        { g.setFont(small.boldened()); g.drawText(text, line.reduced(8, 0), at, false); };
        const auto list = juce::Rectangle<int>(area.getX(), view.getY() - captionHeight, area.getWidth(), 16);
        if (visible.empty())
            g.drawText(targets.empty() ? "No other track holds an instrument." : "No instrument matches this search.", list.reduced(8, 0), juce::Justification::centredLeft, true);
        else
        {
            caption("INSTRUMENT", list, juce::Justification::centredLeft);
            caption("PLAYED BY", list, juce::Justification::centredRight);
        }
        caption("MIDI CHANNEL", { area.getX(), cells[0].getY() - 22, area.getWidth(), 16 }, juce::Justification::centredLeft);
        g.setFont(small);
        g.drawFittedText(hint(), { area.getX(), cells[8].getBottom() + 10, area.getWidth(), 32 }, juce::Justification::topLeft, 2, 1.0f);
    }
    void parentHierarchyChanged() override
    {
        if (!isShowing()) return;
        if (startAtChannel) cells[static_cast<size_t>(channel - 1)].grabKeyboardFocus();
        else search.grabKeyboardFocus();
    }
    bool handleKey(const juce::KeyPress& key)
    {
        if (key == juce::KeyPress::returnKey) { accept(); return true; }
        if (key != juce::KeyPress::upKey && key != juce::KeyPress::downKey) return false;
        const auto at = std::find_if(visible.begin(), visible.end(), [&](const Row* row) { return chosen && row == rows[*chosen].get(); });
        const int step = key == juce::KeyPress::downKey ? 1 : -1, count = static_cast<int>(visible.size());
        for (int i = at == visible.end() ? (step > 0 ? 0 : count - 1) : static_cast<int>(at - visible.begin()) + step; i >= 0 && i < count; i += step)
            if (auto* row = visible[static_cast<size_t>(i)]; row->isEnabled())
            {
                pick(static_cast<size_t>(std::find_if(rows.begin(), rows.end(), [&](const auto& r) { return r.get() == row; }) - rows.begin()));
                const int up = view.getViewPositionY();
                if (row->getY() < up) view.setViewPosition(0, row->getY());
                else if (row->getBottom() > up + view.getHeight()) view.setViewPosition(0, row->getBottom() - view.getHeight());
                break;
            }
        return true;
    }

private:
    struct Row final : juce::Button
    {
        Row() : juce::Button(juce::String()) { setWantsKeyboardFocus(false); setMouseClickGrabsKeyboardFocus(false); }
        void paintButton(juce::Graphics& g, bool over, bool) override
        {
            auto area = getLocalBounds();
            const bool on = getToggleState();
            if (on || (over && isEnabled()))
            {
                g.setColour(palette::field.withMultipliedAlpha(on ? 1.0f : 0.6f));
                g.fillRoundedRectangle(area.toFloat(), style::metrics::controlRadius);
            }
            area = area.reduced(8, 0);
            const auto mark = area.removeFromLeft(14).toFloat().withSizeKeepingCentre(14, 14);
            if (on)
            {
                juce::Path tick;
                tick.startNewSubPath(mark.getX() + 2, mark.getCentreY());
                tick.lineTo(mark.getX() + 5.5f, mark.getCentreY() + 3.5f);
                tick.lineTo(mark.getRight() - 1.5f, mark.getY() + 2.5f);
                g.setColour(palette::accent);
                g.strokePath(tick, juce::PathStrokeType(1.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
            area.removeFromLeft(10);
            const auto ink = isEnabled() ? palette::secondary : palette::disabled;
            g.setFont(style::font(style::metrics::small));
            g.setColour(ink);
            if (count.isNotEmpty())
            {
                g.drawText(count, area.removeFromRight(juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), count) + 2), juce::Justification::centredRight, false);
                area.removeFromRight(8);
            }
            const auto large = style::font(style::metrics::heading);
            const int nameWidth = std::min(area.getWidth() * 3 / 5, juce::GlyphArrangement::getStringWidthInt(large, name) + 2);
            const auto nameArea = area.removeFromLeft(nameWidth);
            g.drawText(instrument, area.withTrimmedLeft(10), juce::Justification::centredLeft, true);
            g.setFont(large);
            g.setColour(isEnabled() ? palette::text : palette::disabled);
            g.drawText(name, nameArea, juce::Justification::centredLeft, true);
        }
        juce::String name, instrument, count;
    };
    struct Cell final : juce::Button
    {
        Cell() : juce::Button(juce::String()) {}
        void paintButton(juce::Graphics& g, bool over, bool) override
        {
            const auto area = getLocalBounds().toFloat();
            const bool on = getToggleState();
            g.setColour(on ? palette::content : over ? palette::field.brighter(0.08f) : palette::field);
            g.fillRoundedRectangle(area, style::metrics::controlRadius);
            const auto ink = on ? foregroundOn(palette::content) : palette::text;
            g.setColour(isEnabled() ? ink : palette::disabled);
            g.setFont(style::font(12.0f));
            g.drawText(juce::String(number), getLocalBounds(), juce::Justification::centred, false);
            if (played)
            {
                g.setColour(on ? ink.withMultipliedAlpha(0.8f) : palette::secondary);
                g.fillRoundedRectangle(area.getCentreX() - 6, area.getBottom() - 5, 12, 2, 1);
            }
            if (hasKeyboardFocus(true))
            {
                g.setColour(palette::accent);
                g.drawRoundedRectangle(area.reduced(0.75f), style::metrics::controlRadius, 1.5f);
            }
        }
        int number = 1;
        bool played = false;
    };

    void dismiss() { if (auto* box = findParentComponentOfClass<juce::CallOutBox>()) box->dismiss(); }
    void accept()
    {
        if (!chosen) return;
        // The call-out may delete this view once dismissed.
        if (onLink) juce::MessageManager::callAsync([done = onLink, target = targets[*chosen], channel = channel] { done(target, channel); });
        dismiss();
    }
    void pick(size_t index)
    {
        if (chosen != index) channel = linked == index ? linkedChannel : std::max(1, targets[index].firstFree);
        chosen = index;
        sync();
    }
    void sync()
    {
        for (size_t i = 0; i < rows.size(); ++i) rows[i]->setToggleState(chosen == i, juce::dontSendNotification);
        for (auto& cell : cells)
        {
            const auto player = chosen ? targets[*chosen].channels[static_cast<size_t>(cell.number - 1)] : juce::String();
            cell.played = player.isNotEmpty();
            cell.setToggleState(chosen && channel == cell.number, juce::dontSendNotification);
            cell.setEnabled(chosen.has_value());
            cell.setTooltip("Channel " + juce::String(cell.number) + (cell.played ? ", played by " + player : juce::String(", free")));
            cell.setTitle(cell.getTooltip());
            cell.repaint();
        }
        link.setEnabled(chosen.has_value());
        repaint();
    }
    void filter()
    {
        const auto query = search.getText().trim();
        visible.clear();
        for (auto& row : rows)
        {
            const bool match = query.isEmpty() || (row->name + " " + row->instrument).containsIgnoreCase(query);
            row->setVisible(match);
            if (match) visible.push_back(row.get());
        }
        layoutGrid();
        view.setViewPosition(0, 0);
        repaint();
    }
    void layoutGrid()
    {
        const int total = static_cast<int>(visible.size()) * (rowHeight + rowGap);
        const int inner = view.getWidth() - (total > view.getHeight() ? view.getScrollBarThickness() + 4 : 0);
        int y = 0;
        for (auto* row : visible) { row->setBounds(0, y, inner, rowHeight); y += rowHeight + rowGap; }
        grid.setSize(std::max(0, inner), total);
    }
    bool keyPressed(const juce::KeyPress& key, juce::Component*) override { return handleKey(key); }

    static inline const juce::String heading { "Play Another Track's Instrument" };
    std::vector<Target> targets;
    juce::String subject;
    style::SearchField search;
    juce::Component grid;
    std::vector<std::unique_ptr<Row>> rows;
    std::vector<Row*> visible;
    std::array<Cell, 16> cells;
    juce::TextButton cancel { "Cancel" }, link { juce::String::fromUTF8("Link \xe2\x86\xa9") };
    juce::Viewport view; // after the grid and its rows: it lets go of them first
    std::optional<size_t> chosen, linked;
    int channel = 1, linkedChannel = 1;
    bool startAtChannel = false;
};

// D151: the body of the "Add linked MIDI tracks" dialog: which instrument, when the rack holds several, and how many.
class LinkedCountView final : public juce::Component
{
public:
    using Target = ProjectSession::LinkTarget;
    explicit LinkedCountView(std::vector<Target> found) : targets(std::move(found))
    {
        if (targets.size() > 1)
        {
            instrument.setTitle("Instrument");
            for (size_t i = 0; i < targets.size(); ++i)
            {
                instrument.addItem(targets[i].instrumentName, static_cast<int>(i) + 1);
                instrument.setItemEnabled(static_cast<int>(i) + 1, targets[i].free > 0);
            }
            const auto open = std::find_if(targets.begin(), targets.end(), [](const auto& t) { return t.free > 0; });
            instrument.setSelectedId(open == targets.end() ? 1 : static_cast<int>(open - targets.begin()) + 1, juce::dontSendNotification);
            instrument.onChange = [this] { set(value); };
            addAndMakeVisible(instrument);
        }
        fewer.setTitle("One fewer");
        more.setTitle("One more");
        fewer.onClick = [this] { set(value - 1); };
        more.onClick = [this] { set(value + 1); };
        count.setTitle("Number of tracks");
        count.setJustification(juce::Justification::centred);
        count.setIndents(0, 0);
        count.setBorder({});
        count.setInputRestrictions(2, "0123456789");
        count.setSelectAllWhenFocused(true);
        count.onTextChange = [this] { value = juce::jlimit(1, limit(), count.getText().getIntValue()); update(); };
        count.onFocusLost = [this] { set(value); };
        count.onReturnKey = [this] { if (onDone) onDone(true); };
        count.onEscapeKey = [this] { if (onDone) onDone(false); };
        for (juce::Component* c : std::initializer_list<juce::Component*> { &fewer, &count, &more }) addAndMakeVisible(c);
        set(std::min(4, limit()));
    }
    int height() const { return (targets.size() > 1 ? 58 : 0) + 46; }
    const Target& target() const { return targets[static_cast<size_t>(std::max(1, targets.size() > 1 ? instrument.getSelectedId() : 1) - 1)]; }
    int tracks() const { return value; }
    void setTracks(int wanted) { set(wanted); }
    juce::String buttonText() const { return "Add " + juce::String(value) + (value == 1 ? " track" : " tracks"); }
    // "Channels 5 to 8. 12 channels are free."
    juce::String note() const
    {
        juce::StringArray runs;
        int left = value;
        bool one = value == 1;
        for (int n = 1; n <= 16 && left > 0; ++n)
        {
            if (!free(n)) continue;
            int last = n;
            for (--left; left > 0 && last < 16 && free(last + 1); --left) ++last;
            runs.add(last == n ? juce::String(n) : juce::String(n) + (last == n + 1 ? " and " : " to ") + juce::String(last));
            n = last;
        }
        return (one ? "Channel " : "Channels ") + runs.joinIntoString(", ") + ". " + juce::String(target().free) + (target().free == 1 ? " channel is free." : " channels are free.");
    }
    std::function<void()> onChange;
    std::function<void(bool accepted)> onDone;

    void resized() override
    {
        auto area = getLocalBounds();
        if (targets.size() > 1) { instrument.setBounds(area.removeFromTop(58).withTrimmedTop(20).withHeight(style::metrics::controlHeight)); }
        auto line = area.withTrimmedTop(20).withHeight(style::metrics::controlHeight);
        fewer.setBounds(line.removeFromLeft(style::metrics::controlHeight));
        line.removeFromLeft(4);
        count.setBounds(line.removeFromLeft(56));
        line.removeFromLeft(4);
        more.setBounds(line.removeFromLeft(style::metrics::controlHeight));
        noteArea = line.withTrimmedLeft(16);
    }
    void paint(juce::Graphics& g) override
    {
        g.setColour(palette::secondary);
        g.setFont(style::font(style::metrics::small));
        if (targets.size() > 1) g.drawText("INSTRUMENT", 0, 0, getWidth(), 14, juce::Justification::centredLeft, false);
        g.drawText("TRACKS", 0, targets.size() > 1 ? 58 : 0, getWidth(), 14, juce::Justification::centredLeft, false);
        g.setFont(style::font(12.0f));
        g.drawText(note(), noteArea, juce::Justification::centredLeft, true);
    }

private:
    bool free(int channel) const { return target().channels[static_cast<size_t>(channel - 1)].isEmpty(); }
    int limit() const { return std::max(1, target().free); }
    void set(int wanted)
    {
        value = juce::jlimit(1, limit(), wanted);
        if (count.getText() != juce::String(value)) count.setText(juce::String(value), juce::dontSendNotification);
        update();
    }
    void update()
    {
        fewer.setEnabled(value > 1);
        more.setEnabled(value < limit());
        repaint();
        if (onChange) onChange();
    }
    std::vector<Target> targets;
    juce::ComboBox instrument;
    juce::TextButton fewer { juce::String::fromUTF8("\xe2\x88\x92") }, more { "+" };
    juce::TextEditor count;
    juce::Rectangle<int> noteArea;
    int value = 1;
};
}
