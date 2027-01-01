#pragma once
#include "ChannelStrip.h"

namespace composer
{
// D56: the mixer bank in the lower panel. Ordinary tracks (and bus folders' buses) scroll
// horizontally under their folder bars; FX returns, other buses and the master stay docked right.
// Send and bus-output cables hang in a band under the strips. Like the D25 strip it is a view of the
// Tracktion channels: every control reads and writes the session, and only the meter ballistics
// live here. A control on a selected strip moves every selected strip (relative for continuous
// values), one undo step per gesture.
class Mixer final : public juce::Component, public juce::DragAndDropTarget, private juce::Timer, private juce::ScrollBar::Listener
{
public:
    explicit Mixer(ProjectSession&);
    ~Mixer() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    // Rebuilds when the bank's structure changed, otherwise only syncs the shown values.
    void refresh();
    void syncValues();

    // The host acts on the selected channel; a strip selects its own channel before asking.
    std::function<void()> onInputMenu, onInstrumentMenu, onSendsMenu, onOutputMenu, onInstrumentBypass;
    std::function<void()> onInstrumentPick; // UI10.7: an empty instrument slot opens the picker
    std::function<void()> onAraSlot, onAraMenu; // D123: an audio track's ARA slot (click, right click)
    std::function<void(int)> onEffectMenu, onEffectOpen, onEffectBypass;
    std::function<void(const juce::ValueTree&, juce::Point<int>)> onTrackMenu;
    std::function<void(const juce::ValueTree&, juce::Rectangle<int> screen)> onTrackIcon; // D149: a double-click on the icon
    // D62: a strip's mode chip was pressed; the host shows the mode menu there.
    std::function<void(const juce::ValueTree&, juce::Component&)> onAutomationModeMenu;
    std::function<void(const juce::Result&)> onResult;
    // D100: a right-click on empty bank space; the owner shows the creation menu at the point.
    std::function<void(juce::Point<int>)> onEmptySpaceMenu;
    // D100: a registry command on the clicked channel (the owner selects it first).
    std::function<void(int, const juce::ValueTree&)> onTrackCommand;
    std::function<void()> onChanged;
    std::function<void()> onLiveChanged;
    // D61: live bindings for the automation menus.
    std::function<juce::String(int)> commandShortcut;
    // D94: a track preset dropped between strips, an instrument dropped on a strip.
    std::function<void(const juce::ValueTree& preset, int beforeTrackIndex, const juce::String& folder)> onTrackPresetDropped;
    std::function<void(const juce::ValueTree& track, const juce::PluginDescription&)> onInstrumentDropped;
    std::function<void(const juce::ValueTree& preset, const juce::String& name, const juce::ValueTree& track, int beforeTrackIndex, const juce::String& folder)> onRackPresetDropped;
    // An insert slot dragged onto another strip's inserts: moved, or copied with Cmd held at the drop.
    void startInsertDrag(const juce::ValueTree& track, int slot, juce::Component& source);
    static inline const juce::String insertDragDescription { "clef:insert" };
    bool isInterestedInDragSource(const SourceDetails&) override;
    void itemDragMove(const SourceDetails&) override;
    void itemDragExit(const SourceDetails&) override;
    void itemDropped(const SourceDetails&) override;

    // Read-only description for checks: strip channels in bank and dock order.
    std::vector<juce::ValueTree> bankChannels() const;
    std::vector<juce::ValueTree> dockChannels() const;
    juce::Component* stripFor(const juce::ValueTree&) const;
    juce::Rectangle<int> folderBarBounds(const juce::String& folder) const;
    juce::Rectangle<int> outputsBarBounds(const juce::ValueTree& instrument) const; // D150
    int sectionScrollRange() const;
    // Smallest height that keeps every strip's fixed bottom (pan to name) whole.
    int minimumHeight() const;
    // D101: the mixer's own track search, independent of the arrangement's. It filters the bank only.
    void focusSearch();
    bool searchFocused() const { return search.hasKeyboardFocus(true); }
    juce::String searchText() const { return search.getText(); }
    void setSearchText(const juce::String& text) { search.setSearchText(text); filterChanged(); }
    void setSearchHint(const juce::String& shortcut);
    static constexpr int searchHeight = 30;

    class Strip;
    // D59.2: a column of pinned macros beside a track's strip; open by default on the selected
    // track, toggled by the strip's ◆ beside M/S or its own ◂ (or the command). A short mixer
    // wraps it into more columns.
    class MacroColumn;
    static constexpr int columnOpenWidth = 72;
    bool macroColumnOpen(const juce::ValueTree& track) const;
    void toggleMacroColumn(const juce::ValueTree& track);
    juce::Component* macroColumnFor(const juce::ValueTree& track) const;

private:
    struct InsertDrag { juce::ValueTree track; int slot = -1; };
    InsertDrag insertDrag;
    bool isInsertDrag(const SourceDetails&) const;
    friend class Strip;
    friend class MacroColumn;
    int columnWidth(const juce::ValueTree& track, int height) const;
    void syncMacroColumns();
    friend struct MixerChecks;
    friend struct MultiPartChecks;
    friend struct InstrumentOutputUIChecks;
    friend struct UIPerformanceChecks;
    friend struct LoadTestChecks; // E08
    friend struct TrackKindChecks;
    friend struct SidechainChecks;
    struct Painted : juce::Component, juce::TooltipClient
    {
        std::function<void(juce::Graphics&)> onPaint;
        void paint(juce::Graphics& g) override { if (onPaint) onPaint(g); }
        std::function<juce::String()> onTooltip;
        juce::String getTooltip() override { return onTooltip ? onTooltip() : juce::String(); }
    };
    // Folder bars: one row per nesting depth above the strips, spanning their columns.
    struct Bar { juce::String folder; int depth = 0, first = 0, last = 0; juce::ValueTree instrument = {}; }; // instrument: a D150 group instead of a folder
    juce::Rectangle<int> barBounds(const Bar&) const;
    // D144: the folder's name as its bar has room for it, and whole when the bar at `position` shortens it.
    juce::String shownBarName(const Bar&) const;
    juce::String barTooltip(juce::Point<int> position) const;
    bool emptyBankSpace(const juce::MouseEvent&) const;

    void timerCallback() override;
    void scrollBarMoved(juce::ScrollBar*, double) override { layoutStrips(); repaint(0, getHeight() - cableHeight, getWidth(), cableHeight); }
    void rebuild();
    juce::String structureSignature() const;
    void layoutStrips();
    void paintBars(juce::Graphics&);
    void paintOutputsBar(juce::Graphics&, const Bar&);
    bool outputsBarOpen(const Bar&) const;
    struct Cable { float from, to; juce::Colour colour; bool active; };
    std::vector<Cable> cables() const;
    void paintCables(juce::Graphics&);
    // Mute/solo sweep across strips: one state, one undo step, like the arrangement's M/S columns.
    void beginSweep(Strip&, bool solo, juce::Point<float> screen);
    void sweepTo(juce::Point<float> screen);
    void applySweep(const std::vector<juce::ValueTree>&);
    void endSweep();
    void changed();
    // Opens the name editor of the track strip after (or before) `from`, bank then dock, wrapping round.
    void renameNext(const juce::ValueTree& from, int delta);
    void select(const juce::ValueTree&, bool extend);
    void dragStrip(juce::Point<int> screen);
    void dropStrip(const juce::ValueTree& track, juce::Point<int> screen);
    int dropColumn(juce::Point<int> screen) const;
    // The channel index and folder a drop at `screen` goes before; `before` gets the channel there.
    std::pair<int, juce::String> dropPlace(juce::Point<int> screen, juce::ValueTree* before = nullptr) const;
    Strip* stripAt(juce::Point<int> screen) const;

    ProjectSession& session;
    style::SearchField search;
    juce::String filter; // normalised search text (trackFilter)
    int unfilteredCount = 0; // bank channels without the search, for its count
    void filterChanged();
    ProjectSession::MixerLayout layout;
    juce::Viewport bankView;
    Painted bankContent;
    std::vector<std::unique_ptr<Strip>> bank, dock;
    juce::ScrollBar sectionScroll { true };
    juce::String renderedStructure;
    std::vector<Bar> bars;
    std::map<juce::String, std::unique_ptr<MacroColumn>> macroColumns;
    std::map<juce::String, bool> columnOpen;
    std::vector<int> bankX; // each bank strip's left edge, columns included
    int barDepth = 0, dropMarker = -1, tick = 0;
    static constexpr int cableHeight = 40;
    bool sweeping = false, sweepSolo = false, sweepValue = false;
    juce::Point<float> sweepPoint;
};
}
