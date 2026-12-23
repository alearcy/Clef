#pragma once
#include "ProjectSession.h"
#include "ComposerTheme.h"
#include "AutomationMenu.h"

namespace composer
{
// D59.2: a track's pinned macros as a grid of small controls (knob, toggle or hold button, name,
// value), shared by the track header rows and the mixer's macro column. Every gesture is one
// session edit; values sync in place, the cells are rebuilt only when the pinned set changes.
class PinnedMacroGrid final : public juce::Component, private juce::Timer
{
public:
    // Knobs match the channel strip's (34 px); name and value sit on their own lines under them.
    static constexpr int cellWidth = 56, cellHeight = 64, knobSize = 34;
    explicit PinnedMacroGrid(ProjectSession& s) : session(s)
    {
        setTitle("Pinned macros");
        startTimerHz(30);
    }

    // Returns true when the cells were rebuilt.
    bool show(const juce::ValueTree& track)
    {
        target = track;
        const auto pinned = track.isValid() ? session.pinnedMacros(track) : std::vector<std::pair<juce::String, ProjectSession::Macro>> {};
        juce::String signature;
        for (const auto& [rack, macro] : pinned) signature << rack << macro.id << macro.name << int(macro.kind) << "|";
        if (signature == built)
        {
            for (size_t i = 0; i < cells.size() && i < pinned.size(); ++i) cells[i]->sync(pinned[i].second);
            return false;
        }
        built = signature;
        cells.clear();
        for (const auto& [rack, macro] : pinned)
        {
            auto cell = std::make_unique<Cell>(*this, rack, macro);
            addAndMakeVisible(*cell);
            cells.push_back(std::move(cell));
        }
        resized();
        return true;
    }
    int count() const { return static_cast<int>(cells.size()); }
    int columns() const { return std::max(1, getWidth() / cellWidth); }
    int rowsNeeded(int width) const { const int per = std::max(1, width / cellWidth); return (count() + per - 1) / per; }
    // How many cells fit whole in the current bounds; the rest are hidden.
    int fitting() const { return std::min(count(), columns() * std::max(0, getHeight() / cellHeight)); }
    void resized() override
    {
        const int per = columns(), shown = fitting();
        const int width = getWidth() / per;
        for (int i = 0; i < count(); ++i)
        {
            auto& cell = *cells[(size_t) i];
            cell.setVisible(i < shown);
            cell.setBounds((i % per) * width, (i / per) * cellHeight, width, cellHeight);
        }
    }
    std::function<void(const juce::Result&)> onResult;
    std::function<void()> onChanged;
    // D61: live bindings for the cells' automation menu.
    std::function<juce::String(int)> commandShortcut;

private:
    // Values moved anywhere (the rack, another view, a controller) follow at the timer rate.
    void timerCallback() override
    {
        if (!isShowing() || !target.isValid() || session.macroValueRevision() == seen) return;
        seen = session.macroValueRevision();
        show(target);
    }
    class Cell final : public juce::Component
    {
    public:
        Cell(PinnedMacroGrid& g, const juce::String& rackID, const ProjectSession::Macro& data) : grid(g), rack(rackID), macro(data)
        {
            setTitle(macro.name);
            auto& session = grid.session;
            if (macro.kind == ProjectSession::MacroKind::knob)
            {
                knob.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
                knob.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
                knob.setRange(0.0, 1.0, 0.0);
                knob.setTitle(macro.name);
                knob.setTooltip(macro.name);
                knob.setValue(macro.value, juce::dontSendNotification);
                knob.setDoubleClickReturnValue(true, macro.defaultValue);
                knob.onAutomationMenu = [this] { showAutomationMenu(); };
                knob.onDragStart = [this] { grid.session.beginChannelGesture("Macro " + macro.name); };
                knob.onDragEnd = [this] { grid.session.endChannelGesture(); if (grid.onChanged) grid.onChanged(); };
                knob.onValueChange = [this, &session]
                {
                    const auto result = session.setMacroValue(rack, macro.id, knob.getValue());
                    if (result.failed() && grid.onResult) grid.onResult(result);
                    macro.value = knob.getValue();
                    repaint();
                    if (!knob.isMouseButtonDown() && grid.onChanged) grid.onChanged();
                };
                addAndMakeVisible(knob);
            }
            else
            {
                const bool toggle = macro.kind == ProjectSession::MacroKind::toggle;
                button.setTitle(macro.name);
                button.setTooltip(macro.name);
                button.setButtonText(toggle ? (macro.value >= 0.5 ? "On" : "Off") : "Hold");
                button.onAutomationMenu = [this] { showAutomationMenu(); };
                button.setToggleState(macro.value >= 0.5, juce::dontSendNotification);
                if (toggle)
                    button.onClick = [this, &session]
                    {
                        const auto result = session.setMacroValue(rack, macro.id, macro.value >= 0.5 ? 0.0 : 1.0);
                        if (result.failed() && grid.onResult) grid.onResult(result);
                        if (grid.onChanged) grid.onChanged();
                    };
                else
                    button.onStateChange = [this, &session]
                    {
                        const bool down = button.isDown();
                        if (down == (macro.value >= 0.5)) return;
                        macro.value = down ? 1.0 : 0.0;
                        session.beginChannelGesture("Macro " + macro.name);
                        session.setMacroValue(rack, macro.id, macro.value);
                        session.endChannelGesture();
                        if (grid.onChanged) grid.onChanged();
                    };
                addAndMakeVisible(button);
            }
        }
        // D61: a right click on the macro (its control, name or value) adds or shows its automation lane.
        void mouseDown(const juce::MouseEvent& e) override { if (e.mods.isPopupMenu()) showAutomationMenu(); }
        void showAutomationMenu()
        {
            const auto key = grid.session.macroAutomationKey(rack, macro.id);
            if (key.isEmpty() || !grid.target.isValid()) return;
            juce::Component::SafePointer<PinnedMacroGrid> safe(&grid);
            automationMenu::show(grid.session, grid.target, key, *this,
                                 [safe] { if (safe && safe->onChanged) safe->onChanged(); },
                                 [safe](const juce::Result& r) { if (safe && safe->onResult && r.failed()) safe->onResult(r); },
                                 grid.commandShortcut);
        }
        void sync(const ProjectSession::Macro& fresh)
        {
            macro = fresh;
            if (!knob.isMouseButtonDown()) knob.setValue(macro.value, juce::dontSendNotification);
            if (macro.kind == ProjectSession::MacroKind::toggle) button.setButtonText(macro.value >= 0.5 ? "On" : "Off");
            button.setToggleState(macro.value >= 0.5, juce::dontSendNotification);
            repaint();
        }
        void resized() override
        {
            knob.setBounds((getWidth() - knobSize) / 2, 2, knobSize, knobSize);
            button.setBounds(4, 8, getWidth() - 8, 22);
        }
        void paint(juce::Graphics& g) override
        {
            g.setFont(style::font(11.0f));
            g.setColour(palette::text);
            g.drawText(macro.name, 1, 38, getWidth() - 2, 13, juce::Justification::centred, true);
            g.setFont(style::font(style::metrics::small));
            g.setColour(palette::secondary);
            g.drawText(grid.session.macroValueText(rack, macro), 1, 51, getWidth() - 2, 12, juce::Justification::centred, true);
        }

    private:
        PinnedMacroGrid& grid;
        juce::String rack;
        ProjectSession::Macro macro;
        automationMenu::WithMenu<juce::Slider> knob;
        automationMenu::WithMenu<juce::TextButton> button;
    };

    ProjectSession& session;
    juce::ValueTree target;
    juce::String built;
    int seen = -1;
    std::vector<std::unique_ptr<Cell>> cells;
};
}
