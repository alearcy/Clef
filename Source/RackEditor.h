#pragma once
#include "ProjectSession.h"
#include "ComposerTheme.h"
#include "PresetList.h"
#include "ArticulationLibraries.h"

namespace composer
{
// D59.1: the lower panel's FX Racks tab. The selected track's racks in chain order: an open rack is a
// box holding its own scrollable graph, the open ones sharing the tab's width; a folded rack is a 32 px
// spine (D59.4 review 3). A "New rack" box closes the row. A box can be detached into its own resizable window. Like the mixer it is a view of the session: every gesture calls one
// ProjectSession edit (one undo step) and the views rebuild from the model. D59.5, D94: a template or preset
// dragged from the Browser onto the row is inserted, onto an empty rack's graph fills it; a plugin dragged onto
// the row gets a rack of its own (an instrument goes to the Plugin slot), onto a graph becomes a node.
class RackEditor final : public juce::Component, public juce::DragAndDropContainer, public juce::DragAndDropTarget, private juce::Timer
{
public:
    explicit RackEditor(ProjectSession&);
    ~RackEditor() override;
    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics&) override;
    void resized() override;
    // Rebuilds when the racks' structure changed, otherwise syncs values in place.
    void refresh();
    // Opens the rack, folds the track's other racks to spines and makes it the target of the rack commands.
    void focusRack(juce::String rackID); // a copy: the views it came from are rebuilt
    // D59.4 review 3: node and rack folding (view state, saved with the rack, never an undo step).
    void foldSelection();
    void foldAll(bool folded);
    void foldFocusedRack();
    bool canFocusAdjacentRack() const;
    void focusAdjacentRack(int step);
    int spineCount() const { return static_cast<int>(spines.size()); }
    juce::Component* spineOf(int index) const;

    // Command targets: the focused box, its selected nodes or cables.
    juce::String focusedRack() const { return focused; }
    bool canAddRack() const;
    void addRack();
    bool canDeleteSelection() const;
    void deleteSelection();
    bool canDuplicateSelection() const { return focused.isNotEmpty() && !nodeSelection.isEmpty(); }
    void duplicateSelection();
    bool canBypassSelection() const;
    void bypassSelection();
    bool canEditArticulationRow(int row) const;
    void showArticulationLinkMenu(int row); // D129: -1 is the active row of the selected split
    // D128: the selected split's library. Update needs a Settings library that differs from the project's copy.
    bool canClearArticulationLibrary() const;
    bool canUpdateArticulationLibrary() const;
    void clearArticulationLibrary();
    void updateArticulationLibrary();
    // D134: the selected split can be measured (library loaded, a row linked); its rack and node.
    bool canMeasureLevels() const;
    std::pair<juce::String, juce::String> articulationNode() const;
    // D128: loads a library into a split, asking first when that replaces edited rows.
    void loadArticulationLibrary(const juce::String& rack, const juce::String& node, const composer::articulationmap::Map&);
    // The Settings library of that name as last read from disk, or null.
    const composer::articulationmap::Map* settingsLibrary(const juce::String& name) const;
    void toggleArticulationFirst(int row);
    void chooseArticulationColour(int row);
    void resetArticulationColour(int row);
    // Distinct random colours for every row of the selected Articulation Split.
    void randomiseArticulationColours();
    std::function<void(const juce::String&, juce::Colour, std::function<void(juce::Colour)>)> onChooseColour;
    std::function<bool(int)> invokeCommand;
    // D128: the Settings libraries an Articulation Split can load (refreshed when its menu opens).
    std::function<composer::articulationmap::LibraryStore*()> libraries;
    style::ScopedDialog libraryConfirmation;
    // D88: a plugin node's menu was opened: its plugin is what the quarantine commands act on.
    std::function<void(const juce::String& pluginIdentifier)> onPluginFocused;
    bool canAddNode() const { return focused.isNotEmpty(); }
    // `normalised` < 0 places the node at the centre of the focused graph's visible area.
    void showAddNodeMenu(juce::Point<float> normalised = { -1.0f, -1.0f });

    // D59.5 presets. Insert: an effect preset at the end of the selected track's chain, an instrument preset in
    // its Plugin slot (asking first when the slot is taken); with `fill`, into that empty rack instead.
    void insertPreset(const juce::ValueTree& preset, const juce::String& name, const juce::String& fill = {});
    bool canSavePreset() const { return focused.isNotEmpty() && session.rack(focused).has_value(); }
    // D59.5 review: deletes a rack (the focused one by default); Delete does it with nothing selected in it.
    bool canDeleteRack() const { return canSavePreset(); }
    void deleteRack(const juce::String& rackID = {});
    // Asks for a name and a category, then whether to overwrite a name already there.
    void savePreset(const juce::String& rackID = {});
    bool savingPreset() const { return saver.dialogOpen(); }
    // The one selected node, when it is a missing plugin, and its Replace… picker.
    bool canReplaceMissing() const;
    void replaceMissing();
    // The picker of installed plugins with a search: replacing an Empty node or a missing plugin.
    void choosePlugin(const juce::String& rackID, const juce::String& nodeID, juce::Rectangle<int> screenArea);
    bool pickerOpen() const { return picker != nullptr; }
    bool presetQuestionOpen() const { return questionOpen || saver.questionOpen(); }

    bool isInterestedInDragSource(const SourceDetails&) override;
    void itemDragEnter(const SourceDetails&) override;
    void itemDragMove(const SourceDetails&) override;
    void itemDragExit(const SourceDetails&) override;
    void itemDropped(const SourceDetails&) override;

    // Detached racks: a rack's box in its own window, beside the tab's view of it.
    void detach(const juce::String& rackID);
    bool isDetached(const juce::String& rackID) const;
    bool hasWindows() const { return !windows.empty(); }
    int windowCount() const { return static_cast<int>(windows.size()); }
    juce::Component* windowOf(const juce::String& rackID) const;
    void closeWindows();
    // True for the tab and its windows: the racks command context.
    bool owns(const juce::Component*) const;

    const juce::StringArray& selectedNodes() const { return nodeSelection; }
    const std::vector<ProjectSession::RackCable>& selectedCables() const { return cableSelection; }
    // Read-only views for checks: the boxes in chain order, each box's graph and node views.
    int boxCount() const { return static_cast<int>(boxes.size()); }
    juce::Component* graphOf(int box) const;
    std::vector<juce::Component*> nodeViews(int box) const;
    juce::Viewport* viewportOf(int box) const;
    juce::String boxRack(int box) const;
    int macroCellCount(int box) const;
    // D59.4 review 3, for checks: a node view's fold state and pins (graph coordinates).
    bool viewFolded(const juce::Component* nodeView) const;
    juce::Point<float> viewPin(const juce::Component* nodeView, bool output, int pin) const;
    juce::Point<float> viewModPin(const juce::Component* nodeView) const;
    float flowPhase() const { return phase; }

    std::function<void(const juce::Result&)> onResult;
    std::function<void()> onChanged;
    std::function<void()> onDiscoverPlugins;
    // D94: a saved preset (the Browser rereads its library), and an instrument dropped on the row.
    std::function<void()> onPresetSaved;
    std::function<void(const juce::ValueTree& track, const juce::PluginDescription&)> onInstrumentDropped;
    // Keys a detached window does not use go to the host, so transport and commands keep working.
    std::function<bool(const juce::KeyPress&)> onWindowKey;
    // The live binding of a registry command, shown beside its context-menu entry.
    std::function<juce::String(int)> shortcutFor;

    // D59.2 macro commands: the selected macro of the focused rack.
    juce::String selectedMacro() const { return macroSelection; }
    juce::String selectedMacroRack() const { return macroRack; }
    void selectMacro(const juce::String& rack, const juce::String& macro);
    bool hasSelectedMacro() const;
    bool mapModeOn() const { return session.armedMacro().isNotEmpty(); }
    void toggleMapMode();
    void learnSelectedMacro();
    void pinSelectedMacro();
    void editSelectedMacro();
    void renameSelectedMacro();
    void resetSelectedMacro();
    bool editorOpen() const { return mappingEditor != nullptr; }
    // Lowering the count removes the highest macros: when they carry mappings, MIDI or pins the
    // user confirms first. `macroCountLoss` is what would go ("" when nothing would).
    juce::String macroCountLoss(const juce::String& rack, int count) const;
    void setMacroCount(const juce::String& rack, int count);
    bool confirmingMacroCount() const { return countQuestionOpen; }

    // D59.4 mod cables: the selected one (Delete removes it), the modulator being dragged from, and
    // the callout listing every source on one control.
    const std::optional<ProjectSession::Modulation>& selectedModulation() const { return modSelection; }
    void selectModulation(const juce::String& rack, const ProjectSession::Modulation&);
    void editModulation(const juce::String& rack, const juce::String& node, const juce::String& parameter, juce::Rectangle<int> screenArea);
    bool modulationEditorOpen() const { return modulationEditor != nullptr; }
    juce::String modulationDragSource() const { return modDragSource; }

    class Box;
    class Graph;
    class NodeView;
    class Window;
    class MacroCell;
    class MacroStrip;
    class MappingEditor;
    class ModulationEditor;
    class Spine;

private:
    friend struct RackEditorChecks;
    friend class Box;
    friend class Graph;
    friend class NodeView;
    friend class MacroCell;
    friend class MacroStrip;
    friend class MappingEditor;
    friend class ModulationEditor;
    friend class Spine;
    // D59.4: the sources menu of a rack's SC pin, after an SC cable was made with none chosen.
    void showSidechainSources(const juce::String& rack);
    MacroCell* cellOf(const juce::String& rack, const juce::String& macro) const;
    void rebuild();
    juce::String signature() const;
    juce::String macroSignature(const juce::String& rackID) const;
    void syncValues();
    void changed(const juce::Result&);
    void select(const juce::String& rack, const juce::StringArray& nodes, const std::vector<ProjectSession::RackCable>& cables);
    void repaintGraphs();
    void forEachBox(const std::function<void(Box&)>&) const;
    void timerCallback() override;

    ProjectSession& session;
    juce::Viewport view;
    juce::Component content;
    juce::Label empty;
    std::vector<std::unique_ptr<Box>> boxes;
    std::vector<std::unique_ptr<Spine>> spines;
    std::vector<juce::Component*> row; // boxes and spines in chain order
    std::map<juce::String, std::unique_ptr<Window>> windows;
    std::unique_ptr<juce::TextButton> newRack;
    PresetSaver saver;
    bool dropHover = false; // a preset dragged over the row: the accent bar where it lands
    bool dropInstrument = false; // an instrument preset lands in the Plugin slot, first in the row
    style::ScopedDialog presetQuestion;
    bool questionOpen = false;
    juce::Component::SafePointer<juce::Component> picker;
    juce::ValueTree track;
    std::vector<ProjectSession::Rack> racks;
    juce::String built, focused;
    juce::StringArray nodeSelection;
    std::vector<ProjectSession::RackCable> cableSelection;
    juce::String macroRack, macroSelection;
    juce::Component::SafePointer<juce::Component> mappingEditor; // the open MappingEditor, if any
    juce::Component::SafePointer<juce::Component> modulationEditor; // the open ModulationEditor, if any
    std::optional<ProjectSession::Modulation> modSelection;
    juce::String modDragSource;
    float phase = 0;
    bool flowing = false;
    int quietTicks = 0;
    int seenMacroRevision = 0;
    style::ScopedDialog countConfirmation;
    bool countQuestionOpen = false;
    // Each graph keeps where it was scrolled across rebuilds; keyed by rack ID ("#window" for windows).
    std::map<juce::String, juce::Point<int>> scrollMemory;
};
}
