#pragma once
#include "ProjectSession.h"
#include "ComposerTheme.h"
#include <optional>
#include <set>

namespace composer
{
// D94: the Browser's Plugins segment (board 14). Favourites, then Instruments and Effects by maker,
// makers foldable; the search matches name and maker. A star toggles a favourite (per-user state).
// Double-click, Return or a drag inserts; Rescan runs the plugin scan (Discover plugins).
// UI10.7: the same list is the plugin picker's body: one row per plugin, every installed format in its
// caption with the preferred one first (the row loads it; its context menu loads another), an optional
// leading action row ("New rack"), RECENT, and Maker or Category grouping.
class PluginList final : public juce::Component
{
public:
    explicit PluginList(ProjectSession&);
    ~PluginList() override;

    struct Row
    {
        enum class Kind { heading, maker, plugin, action };
        Kind kind = Kind::heading;
        juce::String name, group; // a maker's and a plugin's group: "favourites", "instruments", "effects"
        juce::PluginDescription plugin;   // the format the row loads (the preferred one)
        bool favourite = false;
        int count = 0; // a maker's plugins
        std::vector<juce::PluginDescription> formats; // every installed format, the loaded one first
    };
    enum class Grouping { maker, category };
    // A drag carries the whole description, so a drop target needs nothing else to load it.
    static juce::var dragDescription(const juce::PluginDescription&);
    static std::optional<juce::PluginDescription> pluginFor(const juce::var& description);
    static juce::String formatName(const juce::PluginDescription&);

    // Rereads the installed plugins and the favourites.
    void rescan();
    // UI10.7: list only these plugins (a picker's kind); never called, the list shows every plugin.
    void setSource(const juce::Array<juce::PluginDescription>&);
    void setGrouping(Grouping);
    Grouping grouping() const { return groupBy; }
    // A first row that runs an action instead of loading a plugin ("New rack").
    void setLeadingAction(const juce::String& label, const juce::String& caption, std::function<void()> action);
    void setShowRecent(bool);
    // Return on the selection: loads the plugin or runs the action; false when nothing is selected.
    bool activateSelected();
    void focusSearch() { search.grabKeyboardFocus(); }
    int listedPlugins() const;
    int installedPlugins() const { return installed; }
    juce::String searchText() const { return search.getText(); }
    static juce::String categoryOf(const juce::PluginDescription&);
    juce::String captionFor(const Row&) const;
    void setSearch(const juce::String&);
    const std::vector<Row>& rows() const { return list; }
    int selectedRow() const { return selected; }
    void selectRow(int);
    void insertRow(int);
    void toggleFavourite(int);

    std::function<void(const juce::PluginDescription&)> onInsert;
    std::function<void()> onAction; // after the leading action ran
    std::function<void()> onEscape; // Escape in an empty search (a picker closes)
    std::function<void()> onRescan;

    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics&) override;
    void resized() override;
    void mouseEnter(const juce::MouseEvent&) override;
    void visibilityChanged() override;

    class List;
    static constexpr int rowHeight = 22, searchHeight = 24, footerHeight = 22;

private:
    friend class List;
    void rebuildRows();
    juce::Rectangle<int> rowBounds(int) const;
    int rowAt(juce::Point<int> inList) const;

    ProjectSession& session;
    std::unique_ptr<List> body;
    juce::Viewport scroller;
    // The search field keeps the focus while the composer types, so Up and Down move the list selection from it.
    struct SearchField final : juce::TextEditor
    {
        std::function<void(int)> onStep;
        bool keyPressed(const juce::KeyPress& key) override
        {
            if (onStep && key.getModifiers().isAnyModifierKeyDown() == false)
            {
                if (key == juce::KeyPress::downKey) { onStep(1); return true; }
                if (key == juce::KeyPress::upKey) { onStep(-1); return true; }
            }
            return juce::TextEditor::keyPressed(key);
        }
    } search;
    void stepSelection(int direction);
    juce::TextButton rescanButton { "Rescan" };
    std::vector<Row> list;
    std::set<juce::String> foldedMakers; // "group/maker"
    int selected = -1, hovered = -1, installed = 0;
    std::optional<juce::Array<juce::PluginDescription>> source;
    Grouping groupBy = Grouping::maker;
    juce::String actionLabel, actionCaption;
    std::function<void()> leadingAction;
    bool showRecent = false;
};
}
