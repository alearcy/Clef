#pragma once
#include "ProjectSession.h"
#include "ComposerTheme.h"
#include <ComposerStyle.h>
#include <ComposerStyleDialog.h>

namespace composer
{
// D153: Cubase-style right-side Visibility drawer docked beside Assistant and Browser.
// Shows the project's track and folder hierarchy with tri-state folder checkboxes, vertical drag-paint,
// quick Visibility Agents, and D54's 10 named Saved Views with keyboard shortcut and MIDI trigger bindings.
class VisibilityPanel final : public juce::Component
{
public:
    enum class Agent
    {
        showAll,
        selectedOnly,
        withParts,
        midiOnly,
        audioOnly,
        routingOnly,
        hideMuted,
        hideDisabled,
        invert
    };

    struct Row
    {
        enum class Kind { folder, track, heading };
        Kind kind = Kind::track;
        int depth = 0, trackIndex = -1;
        juce::ValueTree track;
        juce::String folderId, name, icon;
        juce::Colour colour;
        bool open = true, hidden = false, partial = false, muted = false, disabled = false, selected = false, audio = false, output = false;
    };

    explicit VisibilityPanel(ProjectSession&);
    ~VisibilityPanel() override;

    int preferredWidth() const { return width; }
    void setPreferredWidth(int w);
    void refresh();
    void updateHints();
    juce::Result applyAgent(Agent);
    const std::vector<Row>& displayedRows() const { return rows; }
    void setSearchText(const juce::String&);
    juce::Rectangle<int> rowBoundsInPanel(int rowIndex) const;
    juce::Rectangle<int> checkboxBoundsInPanel(int rowIndex) const;
    juce::Rectangle<int> viewRowBoundsInPanel(int slot) const;

    std::function<void(int)> onCommand;
    std::function<juce::String(int)> commandShortcut;
    std::function<void()> onChanged, onLayoutChanged;
    std::function<void(const juce::String&)> onStatus;
    std::function<void(int, std::optional<juce::KeyPress>)> onAssignViewShortcut;

    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;

    static constexpr int headerHeight = 32, rowHeight = 24, viewRowHeight = 24,
                         minimumWidth = 200, maximumWidth = 400, defaultWidth = 248, edge = 6;

private:
    void rebuildRows();
    void showAgentsMenu();
    void promptSaveView();
    void promptSaveViewToSlot(int slot, const juce::String& initialName);
    void promptRenameView(int slot, const juce::String& currentName);
    void promptAssignShortcut(int slot, const juce::String& viewName);
    void showViewMenu(int slot, const juce::String& viewName, juce::Point<int> screenPos);
    void notifyResult(const juce::Result&, const juce::String& okMessage = {});

    struct TreeList final : juce::Component, public juce::SettableTooltipClient
    {
        explicit TreeList(VisibilityPanel& p) : panel(p) {}
        void paint(juce::Graphics&) override;
        void mouseMove(const juce::MouseEvent&) override;
        void mouseExit(const juce::MouseEvent&) override;
        void mouseDown(const juce::MouseEvent&) override;
        void mouseDrag(const juce::MouseEvent&) override;
        void mouseUp(const juce::MouseEvent&) override;
        void mouseDoubleClick(const juce::MouseEvent&) override;
        int rowAt(float y) const;
        juce::Rectangle<float> checkboxRect(int row) const;
        juce::Rectangle<float> disclosureRect(int row) const;
        VisibilityPanel& panel;
        int hoverRow = -1;
        bool dragPainting = false;
        bool dragTargetHidden = false;
        std::vector<juce::ValueTree> dragTracks;
        std::set<int> dragVisited;
    };

    struct ViewsList final : juce::Component, public juce::SettableTooltipClient
    {
        explicit ViewsList(VisibilityPanel& p) : panel(p) {}
        void paint(juce::Graphics&) override;
        void mouseMove(const juce::MouseEvent&) override;
        void mouseExit(const juce::MouseEvent&) override;
        void mouseDown(const juce::MouseEvent&) override;
        int indexAt(float y) const;
        VisibilityPanel& panel;
        int hoverIndex = -1;
    };

    struct Grip final : juce::Component
    {
        explicit Grip(VisibilityPanel& p) : panel(p)
        { setMouseCursor(juce::MouseCursor::LeftRightResizeCursor); setTitle("Resize visibility panel"); }
        void paint(juce::Graphics&) override;
        void mouseDown(const juce::MouseEvent&) override { start = panel.width; }
        void mouseDrag(const juce::MouseEvent&) override;
        VisibilityPanel& panel;
        int start = defaultWidth;
    };

    ProjectSession& session;
    style::ToolButton closeButton { style::Icon::close, "Close visibility panel" };
    style::SearchField search;
    juce::TextButton allButton { "All" };
    juce::TextButton agentsButton { juce::String::fromUTF8("Agents \xe2\x96\xbe") };
    juce::TextButton saveViewButton { "+ Save" };
    juce::Viewport treeViewport, viewsViewport;
    TreeList treeList { *this };
    ViewsList viewsList { *this };
    Grip grip { *this };
    std::vector<Row> rows;
    std::vector<ProjectSession::ViewPreset> presets;
    std::set<juce::String> panelCollapsedFolders;
    int width = defaultWidth, visibleChannels = 0, totalChannels = 0;
    juce::Rectangle<int> viewsHeaderArea, viewsSectionArea;
    style::ScopedDialog activeDialog;
};
}
