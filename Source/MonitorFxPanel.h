#pragma once
#include "ComposerTheme.h"
#include "ProjectSession.h"

namespace composer
{
// D60: Monitor FX docked right of the arrangement, in the playlist panel's place. One section per
// output pair: its name (double-click renames, Tab moves to the next pair) and latency, then its
// slots, which behave like track inserts (power-glyph bypass, click opens the editor, drag
// reorders, right-click the slot menu), and "+ Add effect". Never in the project history.
class MonitorFxPanel final : public juce::Component, private juce::KeyListener
{
public:
    static constexpr int rowHeight = 26, headerHeight = 34;
    explicit MonitorFxPanel(ProjectSession&);
    void refresh();
    std::function<void(juce::String)> onError;
    std::function<void(int)> onCommand;
    std::function<juce::String(int)> commandShortcut;

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    friend struct ArrangementStateChecks;
    // A laid-out row: a pair header (slot = -1), one of its slots, or its "+ Add effect" line.
    struct Row { MonitorFx::Pair pair; int slot = -1; bool add = false; juce::Rectangle<int> bounds; };
    static juce::Rectangle<int> chip(juce::Rectangle<int> row) { return row.removeFromRight(28).withSizeKeepingCentre(22, 22); }
    static juce::Rectangle<int> nameArea(juce::Rectangle<int> row) { return row.withTrimmedRight(80); }
    bool keyPressed(const juce::KeyPress&, juce::Component*) override;
    void layoutRows();
    const Row* rowAt(juce::Point<int>) const;
    // The slot gap (0..count) of `pair` nearest to y, for the drop indicator.
    int dropIndexAt(const MonitorFx::Pair&, int y) const;
    void beginRename(const MonitorFx::Pair&);
    void commitRename();
    void endRename();
    void showAddMenu(const MonitorFx::Pair&, int beforeSlot = -1);
    void showSlotMenu(const MonitorFx::Pair&, int slot);
    void apply(const juce::Result&);
    void addPlugin(const MonitorFx::Pair&, const juce::PluginDescription&, int beforeSlot);
    void showEditorWhenFree(const MonitorFx::Pair&, int slot, int attempts);
    ProjectSession& session;
    std::vector<Row> rows;
    int scroll = 0, contentHeight = 0;
    // Slot drag: the pair and slot pressed, and the gap it would land in.
    std::optional<MonitorFx::Pair> dragPair;
    int dragFrom = -1, dropIndex = -1;
    bool dragging = false;
    std::optional<MonitorFx::Pair> renaming;
    juce::TextEditor nameEditor;
    style::ToolButton closeButton { style::Icon::close, "Close Monitor FX" };
};
}
