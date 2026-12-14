#pragma once
// Private to the rack editor files: the node view and the graph canvas.
#include "RackEditorDisplays.h"

namespace composer
{
using namespace rackViews;

class RackEditor::NodeView final : public juce::Component, public juce::TooltipClient
{
public:
    NodeView(Graph& owner, const Node& data);
    // D59.4 review 3: folded nodes show their header only; `peek` opens one for the length of a mod-pin drag.
    bool folded() const { return foldedView; }
    void showFolded(bool fold);
    juce::String getTooltip() override;
    void labelFoldButton();
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    // In and Out rails centre their pins vertically; ordinary nodes list them under the title.
    int pinsTop(bool output) const
    {
        if (foldedView) return 12 - pinStep / 2 + 4;
        if (node.type == rackNode::articulationType) return pinTop + captionRow;
        if (!isEnd(node)) return pinTop;
        return (getHeight() - static_cast<int>((output ? node.outputs : node.inputs).size()) * pinStep) / 2 + 4;
    }
    juce::Point<float> pinCentre(bool output, int pin) const
    {
        const auto y = static_cast<float>(foldedView ? getY() + 12 + pin * foldedPinStep : getY() + pinsTop(output) + pin * pinStep + pinStep / 2 - 4);
        return { static_cast<float>(output ? getRight() : getX()), y };
    }
    void sync();
    void syncActive(); // an Articulation Split's readout follows triggers played into it
    void paintOverChildren(juce::Graphics&) override;
    void layoutMidi();
    Node node;

private:
    juce::Slider& knob(const juce::String& key, const juce::String& title, double low, double high, double fallback, bool normalised = false);
    void showMenu();
    void showParamsMenu();
    void applyMapState();
    Graph& graph;
    style::PowerButton power { "Node power" };
    bool foldedView = false;
    style::DisclosureGlyphButton foldButton; // the chevron folds an open node and opens a folded one
    style::ModChip modulatedChip; // on a folded node's header: it is modulated
    juce::TextButton params { juce::String::fromUTF8("Params ▾") };
    std::vector<std::unique_ptr<juce::Component>> controls;
    // `normalised` controls are plugin parameters driven 0..1; the others use the node's own units.
    // D59.4: on a modulator a knob's value line is its one readout, typed into on double-click (`value`).
    // A stepped knob (`step` set) shows a setting's options, or a pair of them, rather than a parameter; it has no key.
    struct Control { juce::Slider* slider; juce::String key, title; bool normalised = false; juce::Label* value = nullptr; std::function<int()> step; };
    juce::Slider& stepKnob(const juce::String& title, const juce::StringArray& labels, int fallback, std::function<int()> read, std::function<juce::Result(int)> write);
    juce::Label* valueLine(juce::Slider&, const juce::String& title, std::function<void(const juce::String&)> commit);
    juce::Slider& feelKnob(const juce::String& title, const juce::StringArray& names, double (*length)(int), int fallbackIndex);
    juce::String rateKey() const { return node.type == rackNode::lfoType ? "rateIndex" : "rate"; } // a synced rate's setting
    // D59.4: "~" on a modulated control opens its modulation callout; a modulator's target rows.
    std::vector<std::pair<juce::Button*, juce::String>> modChips;
    struct TargetRow { juce::Label* name; AmountField* amount; juce::Button* edit; juce::TextButton* remove; ProjectSession::Modulation modulation; };
    std::vector<TargetRow> targetRows;
    void buildModulationControls();
    std::vector<Control> sliders;
    std::unique_ptr<CrossoverDisplay> display;
    std::vector<std::unique_ptr<juce::Label>> splitFields;
    juce::StringArray fieldKeys; // the parameter each field edits, aligned with splitFields
    // D59.3a plain settings: a toggle flips 0/1, a choice opens a menu of `options` (value = index).
    // A segment is one option of a segmented control: lit while the setting holds it; a flip segment
    // (T, ·) goes back to 0 when clicked lit.
    struct Setting { juce::TextButton* button; juce::String key; juce::StringArray options; juce::String prefix; int segment = -1; bool flip = false; };
    std::vector<Setting> settings;
    std::unique_ptr<juce::Component> midiDisplay; // the Key Split keyboard or the Velocity Split bar
    std::unique_ptr<juce::Label> ccEntry;         // the MIDI Filter's "+ CC" field
    juce::TextButton& setting(const juce::String& key, const juce::String& title, const juce::StringArray& options = {}, const juce::String& prefix = {});
    juce::TextButton& segment(const juce::String& key, const juce::String& title, const juce::String& text, int option, bool flip = false);
    juce::TextButton* titledControl(const juce::String& title) const;
    void syncSettings();
    juce::TextButton& action(const juce::String& title, std::function<void()> onClick);
    juce::Label& field(const juce::String& key, const juce::String& title, const juce::String& tip);
    // D59.3b: a text setting (articulation name or trigger), committed as typed, refused when invalid.
    juce::Label& textField(const juce::String& key, const juce::String& title, const juce::String& tip);
    // D129: right-click on a row's name links the row to an abstract articulation.
    struct RowMenu final : juce::MouseListener
    {
        std::function<void()> open;
        void mouseDown(const juce::MouseEvent& e) override { if (e.mods.isPopupMenu() && open) open(); }
    };
    std::vector<std::unique_ptr<RowMenu>> rowMenus; // declared before the fields that hold them
    std::vector<std::unique_ptr<juce::Label>> textFields;
    juce::StringArray textKeys; // aligned with textFields
    std::vector<std::unique_ptr<juce::ToggleButton>> skipFirstButtons;
    std::vector<std::unique_ptr<ArticulationColourButton>> colourButtons;
    juce::TextButton* activeButton = nullptr; // an Articulation Split's "Active" readout and menu
    void showArticulationMenu();
    // D128: the node's Library menu, its status chip, and loading a library into the rows.
    juce::TextButton* libraryButton = nullptr;
    juce::Button* librarySettings = nullptr; // the gear beside it: Settings > Articulation Libraries
    juce::TextButton* libraryChip = nullptr;
    enum class LibraryChip { none, changed, missing } libraryChipState = LibraryChip::none;
    void showLibraryMenu();
    void chooseLibrary(const composer::articulationmap::Map& map);
    void libraryChipClicked();
    void syncLibrary();
    void buildCcRemap();
    std::vector<std::pair<juce::Label*, juce::Label*>> remapRows;
    std::vector<std::pair<NodeView*, juce::Point<int>>> moving;
    juce::Point<int> movingScroll; // the viewport's position when the move began
    bool cableDrag = false;
    // D59.4 modulators: the LFO's shape editor, the Pump's note menu.
    LfoShapeDisplay* lfoShape = nullptr;
    juce::TextButton* noteButton = nullptr;
    void layoutModulator();
    void syncModulator();
    void showNoteMenu();
public:
    void showSidechainMenu();
private:
    // Dragging the end of a modulated knob's arc sets its one source's amount.
    struct ArcDrag { juce::String key; ProjectSession::Modulation modulation; double base = 0.0; bool active = false; } arcDrag;
public:
    // D59.2: a mappable control under point (local coordinates), by parameter ID.
    juce::String controlAt(juce::Point<int>) const;
    // False for a control shown dimmed (it does not apply in the node's current mode).
    bool controlEnabled(const juce::String& key) const
    {
        for (auto& control : sliders) if (control.key == key) return control.slider->isEnabled() && control.slider->isVisible();
        for (size_t i = 0; i < splitFields.size(); ++i) if (fieldKeys[(int) i] == key) return splitFields[i]->isEnabled() && splitFields[i]->isVisible();
        return true;
    }
    // The control a parameter is shown on, in this view's coordinates; empty when it is not shown.
    juce::Rectangle<int> controlBounds(const juce::String& key) const;
    // The hollow mod output under the audio outputs (graph coordinates).
    juce::Point<float> modPin() const { return pinCentre(true, static_cast<int>(node.outputs.size())); }
    // Where a mod cable to a folded node ends: under its "~" chip (graph coordinates).
    juce::Point<float> foldedCableEnd() const
    {
        const auto chip = modulatedChip.getBounds().toFloat() + getPosition().toFloat();
        return modulatedChip.isVisible() ? juce::Point<float>(chip.getCentreX(), chip.getBottom() + 1.0f)
                                         : juce::Point<float>(static_cast<float>(getX()), static_cast<float>(getY() + 12));
    }
};

//==============================================================================
class RackEditor::Graph final : public juce::Component, public juce::DragAndDropTarget
{
public:
    Graph(RackEditor& owner, const ProjectSession::Rack& data)
        : editor(owner), rack(data), macros(owner.session.macros(data.id)), mods(owner.session.modulations(data.id))
    {
        // D59.4: Rack In's SC pin is grey until the rack hears a sidechain source.
        const auto plugin = owner.session.rackPluginState(data.id);
        if (plugin.isValid())
            for (const auto& source : owner.session.sidechainSources(plugin)) sidechainLinked = sidechainLinked || source.linked;
        setTitle(rack.name + " graph");
        setWantsKeyboardFocus(true);
        for (const auto& node : rack.nodes)
        {
            auto view = std::make_unique<NodeView>(*this, node);
            addAndMakeVisible(*view);
            nodes.push_back(std::move(view));
        }
        shown = extent();
        setSize(shown.getWidth(), shown.getHeight());
    }
    // A node's place on the fixed canvas (canvas coordinates); positions are 0..1 inside it.
    static juce::Rectangle<int> placeOf(const Node& node)
    {
        const int w = nodeWidth(node), h = nodeHeight(node);
        return { canvasMargin + juce::roundToInt(node.position.x * static_cast<float>(std::max(0, canvasWidth - 2 * canvasMargin - w))),
                 canvasMargin + juce::roundToInt(node.position.y * static_cast<float>(canvasHeight - 2 * canvasMargin - h)), w, h };
    }
    // The part of the canvas worth scrolling: the nodes with room around them (clear of the rails)
    // to drag further, so moving or deleting nodes shrinks the scroll range again. The canvas has no
    // edge: a node may sit anywhere, and stored positions outside 0..1 lie beyond the first canvas.
    juce::Rectangle<int> extent() const
    {
        juce::Rectangle<int> all;
        for (auto& view : nodes)
            if (!isEnd(view->node)) all = all.isEmpty() ? placeOf(view->node) : all.getUnion(placeOf(view->node));
        if (all.isEmpty()) all = juce::Rectangle<int>(canvasWidth, canvasHeight).withSizeKeepingCentre(2, 2);
        return all.expanded(roomX, roomY);
    }
    static constexpr int roomX = 480, roomY = 320;
    // The graph covers the extent, grown to fill a larger viewport with the extent centred in it.
    void fit(int width, int height)
    {
        shown = extent();
        setSize(std::max(shown.getWidth(), width), std::max(shown.getHeight(), height));
    }
    // Where canvas (0, 0) sits in graph coordinates.
    juce::Point<int> origin() const { return { (getWidth() - shown.getWidth()) / 2 - shown.getX(), (getHeight() - shown.getHeight()) / 2 - shown.getY() }; }
    void resized() override
    {
        const auto o = origin();
        for (auto& view : nodes)
            if (!isEnd(view->node))
            {
                // A folded node keeps its top left where the open one sits.
                auto bounds = placeOf(view->node) + o;
                if (view->folded()) bounds.setSize(foldedWidth(view->node), foldedHeight(view->node));
                view->setBounds(bounds);
            }
        placeEnds();
    }
    // In and Out are not boxes: they are rails pinned to the visible area's left and right edges,
    // so the signal always enters left and leaves right whatever is scrolled into view.
    void placeEnds()
    {
        auto* scroller = viewport();
        const auto area = scroller != nullptr ? scroller->getViewArea() : getLocalBounds();
        for (auto& view : nodes)
        {
            if (!isEnd(view->node)) continue;
            const int w = nodeWidth(view->node);
            view->setBounds(view->node.id == ProjectSession::rackInput ? area.getX() : area.getRight() - w, area.getY(), w, area.getHeight());
            view->toFront(false);
        }
    }
    juce::Rectangle<int> contentBounds() const
    {
        juce::Rectangle<int> all;
        for (auto& view : nodes)
            if (!isEnd(view->node)) all = all.isEmpty() ? view->getBounds() : all.getUnion(view->getBounds());
        return all.isEmpty() ? juce::Rectangle<int>(canvasWidth, canvasHeight).withPosition(origin()) : all;
    }
    void paint(juce::Graphics& g) override
    {
        // The graph's dotted grid: a recessed working surface, not a card.
        g.fillAll(palette::canvas);
        g.setColour(palette::grid);
        const auto clip = g.getClipBounds();
        for (int y = (clip.getY() / 16) * 16 + 8; y < clip.getBottom(); y += 16)
            for (int x = (clip.getX() / 16) * 16 + 8; x < clip.getRight(); x += 16) g.fillRect(x, y, 1, 1);
        // D59.5: an empty rack says how to fill it, in the middle of what is in view.
        if (emptyRack() || fillHover)
        {
            auto* scroller = viewport();
            const auto area = scroller != nullptr ? scroller->getViewArea() : getLocalBounds();
            if (emptyRack())
            {
                g.setColour(palette::secondary);
                g.setFont(style::font(12.0f));
                g.drawFittedText("Drag a template or preset here, or right-click to add a node", area.reduced(80, 0), juce::Justification::centred, 2);
            }
            if (fillHover)
            {
                g.setColour(palette::accent.withAlpha(0.8f));
                g.drawRect(area.toFloat().reduced(1.0f), 1.5f);
            }
        }
        const bool playing = editor.flowing;
        for (const auto& cable : rack.cables)
        {
            const auto [from, to] = ends(cable);
            if (from.isOrigin() && to.isOrigin()) continue;
            const bool selected = editor.focused == rack.id
                && std::find(editor.cableSelection.begin(), editor.cableSelection.end(), cable) != editor.cableSelection.end();
            const bool dim = bypassed(cable.source) || bypassed(cable.dest);
            const auto path = cablePath(from, to);
            g.setColour(selected ? palette::text : cableColour(cable).withAlpha(dim ? 0.35f : 1.0f));
            g.strokePath(path, juce::PathStrokeType(selected ? 3.0f : 2.0f));
            if (playing && !dim)
            {
                // While the transport runs, light dots travel each cable from source to destination;
                // text-white with a dark rim so they read against any cable colour.
                const auto length = path.getLength();
                for (auto d = std::fmod(editor.phase, flowSpacing); d < length; d += flowSpacing)
                {
                    const auto dot = juce::Rectangle<float>(5.0f, 5.0f).withCentre(path.getPointAlongPath(d));
                    g.setColour(palette::background);
                    g.fillEllipse(dot.expanded(1.0f));
                    g.setColour(palette::text);
                    g.fillEllipse(dot);
                }
            }
        }
    }
    void paintOverChildren(juce::Graphics& g) override
    {
        // D59.4: mod cables run over the nodes, to the knob they move: dashed capDark, as on the board.
        for (const auto& m : mods)
        {
            const auto [from, to] = modEnds(m);
            if (from.isOrigin()) continue;
            const bool selected = editor.focused == rack.id && editor.modSelection && sameCable(*editor.modSelection, m);
            g.setColour(selected ? palette::text : palette::modulation.withAlpha(bypassed(m.source) ? 0.4f : 1.0f));
            strokeDashed(g, modCable(from, to), selected ? 2.5f : 1.5f);
        }
        for (auto& view : nodes)
        {
            for (size_t i = 0; i < view->node.inputs.size(); ++i) paintPin(g, view->pinCentre(false, static_cast<int>(i)), pinColourOf(view->node.inputs[i]), view->node.bypassed);
            for (size_t i = 0; i < view->node.outputs.size(); ++i) paintPin(g, view->pinCentre(true, static_cast<int>(i)), pinColourOf(view->node.outputs[i]), view->node.bypassed);
            if (view->node.modulator)
            {
                // The mod output: a hollow pin.
                const auto area = juce::Rectangle<float>(pinRadius * 2, pinRadius * 2).withCentre(view->modPin());
                g.setColour(palette::field);
                g.fillEllipse(area);
                g.setColour(palette::modulation.withAlpha(view->node.bypassed ? 0.45f : 1.0f));
                g.drawEllipse(area, 1.5f);
            }
        }
        if (pending)
        {
            g.setColour((pendingMod ? palette::modulation : pinColour(pendingMidi)).withAlpha(0.8f));
            const auto path = pendingMod ? modCable(pendingStart, pendingEnd) : pendingFromOutput ? cablePath(pendingStart, pendingEnd) : cablePath(pendingEnd, pendingStart);
            if (pendingMod) strokeDashed(g, path, 1.5f); else g.strokePath(path, juce::PathStrokeType(2.0f));
        }
        if (!marquee.isEmpty())
        {
            g.setColour(palette::accent.withAlpha(0.12f));
            g.fillRect(marquee);
            g.setColour(palette::accent.withAlpha(0.8f));
            g.drawRect(marquee, 1.0f);
        }
    }
    void mouseDown(const juce::MouseEvent& event) override
    {
        grabKeyboardFocus();
        const auto point = event.position;
        if (event.mods.isMiddleButtonDown() || event.mods.isAltDown())
        {
            // Middle button or Alt drags the canvas inside its viewport.
            panning = true;
            panOrigin = viewport() != nullptr ? viewport()->getViewPosition() : juce::Point<int>();
            return;
        }
        if (beginCable(point)) return;
        if (event.mods.isPopupMenu())
        {
            editor.select(rack.id, {}, {});
            editor.showAddNodeMenu(normalisedAt(point.toInt()));
            return;
        }
        if (const auto* m = modCableAt(point)) { editor.selectModulation(rack.id, *m); return; }
        for (const auto& cable : rack.cables)
        {
            const auto [from, to] = ends(cable);
            if (distanceToPath(cablePath(from, to), point) < 5.0f)
            {
                auto cables = event.mods.isShiftDown() && editor.focused == rack.id ? editor.cableSelection : std::vector<Cable> {};
                cables.push_back(cable);
                editor.select(rack.id, {}, cables);
                return;
            }
        }
        marqueeStart = point;
        marqueeBase = event.mods.isShiftDown() && editor.focused == rack.id ? editor.nodeSelection : juce::StringArray {};
        editor.select(rack.id, marqueeBase, {});
    }
    void mouseDrag(const juce::MouseEvent& event) override
    {
        if (panning)
        {
            if (auto* scroller = viewport()) scroller->setViewPosition(panOrigin - event.getOffsetFromDragStart());
            return;
        }
        if (pending) { dragCable(event.position); return; }
        // A drag on empty canvas draws a marquee; every node it touches joins the selection.
        marquee = juce::Rectangle<float>(marqueeStart, event.position);
        auto selection = marqueeBase;
        for (auto& view : nodes)
            if (!isEnd(view->node) && marquee.intersects(view->getBounds().toFloat())) selection.addIfNotAlreadyThere(view->node.id);
        editor.select(rack.id, selection, {});
        repaint();
    }
    void mouseUp(const juce::MouseEvent& event) override
    {
        panning = false;
        marquee = {};
        repaint();
        endCable(event.position);
    }
    // D59.4: a double-click on a mod cable opens the callout of the control it moves.
    void mouseDoubleClick(const juce::MouseEvent& event) override
    {
        if (const auto* m = modCableAt(event.position))
            editor.editModulation(rack.id, m->node, m->parameter, juce::Rectangle<int>(10, 10).withCentre(localPointToGlobal(event.position).toInt()));
    }

    // Starts a cable from the pin under point (graph coordinates); a drag ends it on another pin.
    bool beginCable(juce::Point<float> point)
    {
        // D59.4: a drag from a modulator's hollow pin makes a mod cable.
        for (auto& view : nodes)
            if (view->node.modulator && view->modPin().getDistanceFrom(point) <= pinRadius + 4)
            {
                pending = pendingMod = true;
                pendingNode = view->node.id;
                pendingStart = pendingEnd = view->modPin();
                editor.select(rack.id, {}, {});
                editor.modDragSource = view->node.id;
                editor.repaintGraphs();
                return true;
            }
        for (auto& view : nodes)
            for (int output = 0; output < 2; ++output)
            {
                const auto& pins = output ? view->node.outputs : view->node.inputs;
                for (size_t i = 0; i < pins.size(); ++i)
                    if (view->pinCentre(output != 0, static_cast<int>(i)).getDistanceFrom(point) <= pinRadius + 4)
                    {
                        pending = true;
                        pendingFromOutput = output != 0;
                        pendingNode = view->node.id;
                        pendingPin = static_cast<int>(i);
                        pendingMidi = pins[i].midi;
                        pendingStart = pendingEnd = view->pinCentre(output != 0, static_cast<int>(i));
                        editor.select(rack.id, {}, {});
                        return true;
                    }
            }
        return false;
    }
    void dragCable(juce::Point<float> point)
    {
        if (!pending) return;
        pendingEnd = point;
        if (pendingMod)
        {
            // Holding a mod pin over a folded node opens it until the drop, so the cable lands on a knob.
            NodeView* over = nullptr;
            for (auto& view : nodes)
                if (!isEnd(view->node) && view->getBounds().toFloat().contains(point)) over = view.get();
            if (peeked != nullptr && peeked != over) { peeked->showFolded(true); peeked = nullptr; }
            if (over != nullptr && over->folded()) { over->showFolded(false); over->toFront(false); peeked = over; }
        }
        if (auto* scroller = viewport()) scroller->autoScroll(juce::roundToInt(point.x) - scroller->getViewPositionX(),
                                                              juce::roundToInt(point.y) - scroller->getViewPositionY(), 24, 12);
        repaint();
    }
    void endCable(juce::Point<float> point)
    {
        if (!pending) return;
        pending = false;
        repaint();
        if (pendingMod)
        {
            // Dropped on a control of a node, or on a macro in the strip; anything else does nothing.
            pendingMod = false;
            const auto source = editor.modDragSource;
            editor.modDragSource.clear();
            editor.repaintGraphs();
            auto& session = editor.session;
            // Only what is in view can take it: outside the viewport the pointer is over the strip.
            const auto* scroller = viewport();
            const bool inView = scroller == nullptr || scroller->getViewArea().contains(point.toInt());
            NodeView* target = nullptr;
            juce::String key;
            for (auto& view : nodes)
                if (inView && !isEnd(view->node) && view->getBounds().toFloat().contains(point))
                {
                    key = view->controlAt((point - view->getPosition().toFloat()).toInt());
                    // A dimmed control (Strum outside the chord modes, Hold outside AHDSR) takes no mod cable.
                    if (key.isNotEmpty() && view->controlEnabled(key)) target = view.get();
                    break;
                }
            const auto targetID = target != nullptr ? target->node.id : juce::String();
            if (peeked != nullptr) { peeked->showFolded(true); peeked = nullptr; }
            // The rebuild below deletes this graph: nothing of it is touched afterwards.
            if (targetID.isNotEmpty() && session.canModulate(rack.id, source, targetID, key))
                editor.changed(session.modulate(rack.id, source, targetID, key));
            return;
        }
        for (auto& view : nodes)
        {
            const auto& pins = pendingFromOutput ? view->node.inputs : view->node.outputs;
            for (size_t i = 0; i < pins.size(); ++i)
                if (view->pinCentre(!pendingFromOutput, static_cast<int>(i)).getDistanceFrom(point) <= pinRadius + 6)
                {
                    const Cable cable = pendingFromOutput ? Cable { pendingNode, pendingPin, view->node.id, static_cast<int>(i) }
                                                          : Cable { view->node.id, static_cast<int>(i), pendingNode, pendingPin };
                    // Dropping on an incompatible pin or one that would close a loop does nothing.
                    if (!editor.session.canConnectRack(rack.id, cable)) return;
                    const bool silentSidechain = !sidechainLinked && cable.source == ProjectSession::rackInput
                        && cable.sourcePin < static_cast<int>(nodes.front()->node.outputs.size()) && nodes.front()->node.outputs[(size_t) cable.sourcePin].sidechain;
                    // The rebuild below deletes this graph: nothing of it is touched afterwards.
                    auto& owner = editor;
                    const auto id = rack.id;
                    owner.changed(owner.session.connectRack(id, cable));
                    // An SC cable with no source yet is silent: offer the sources right away.
                    if (silentSidechain)
                        juce::MessageManager::callAsync([safe = juce::Component::SafePointer<RackEditor>(&owner), id]
                        { if (safe != nullptr) safe->showSidechainSources(id); });
                    return;
                }
        }
    }
    // The stored position of a node whose view sits at its current bounds (inverse of resized).
    juce::Point<float> positionOf(const NodeView& view) const
    {
        const auto o = origin();
        const int spanX = std::max(1, canvasWidth - 2 * canvasMargin - nodeWidth(view.node));
        const int spanY = std::max(1, canvasHeight - 2 * canvasMargin - nodeHeight(view.node));
        return { static_cast<float>(view.getX() - o.x - canvasMargin) / static_cast<float>(spanX),
                 static_cast<float>(view.getY() - o.y - canvasMargin) / static_cast<float>(spanY) };
    }
    // The stored position that puts a typical node's centre at point (graph coordinates).
    juce::Point<float> normalisedAt(juce::Point<int> point) const
    {
        const auto local = point - origin();
        return { static_cast<float>(local.x - canvasMargin - 80) / static_cast<float>(canvasWidth - 2 * canvasMargin - 160),
                 static_cast<float>(local.y - canvasMargin - 50) / static_cast<float>(canvasHeight - 2 * canvasMargin - 100) };
    }
    juce::Point<float> visibleCentre() const
    {
        auto* scroller = viewport();
        return normalisedAt(scroller != nullptr ? scroller->getViewArea().getCentre() : getLocalBounds().getCentre());
    }
    juce::Viewport* viewport() const { return findParentComponentOfClass<juce::Viewport>(); }

    RackEditor& editor;
    ProjectSession::Rack rack;
    std::vector<std::unique_ptr<NodeView>> nodes;
    // D59.2: the rack's macros, read on every refresh, so mapped controls draw their range.
    std::vector<ProjectSession::Macro> macros;
    // D59.4: the rack's mod cables, read with the macros.
    std::vector<ProjectSession::Modulation> mods;
    bool sidechainLinked = false;
    static bool sameCable(const ProjectSession::Modulation& a, const ProjectSession::Modulation& b)
    { return a.source == b.source && a.node == b.node && a.parameter == b.parameter; }
    // A mod cable runs from its modulator's hollow pin to the control it moves (to the node's edge
    // when that control is not shown). Cables to macros are not drawn: the strip is outside the graph.
    std::pair<juce::Point<float>, juce::Point<float>> modEnds(const ProjectSession::Modulation& m) const
    {
        juce::Point<float> from, to;
        for (auto& view : nodes)
        {
            if (view->node.id == m.source) from = view->modPin();
            if (view->node.id == m.node && view->folded()) to = view->foldedCableEnd();
            else if (view->node.id == m.node)
            {
                const auto control = view->controlBounds(m.parameter);
                to = control.isEmpty() ? juce::Point<float>(static_cast<float>(view->getX()), static_cast<float>(view->getY() + 12))
                                       : (control.toFloat() + view->getPosition().toFloat()).getCentre().translated(0.0f, static_cast<float>(control.getHeight()) * 0.5f + 2.0f);
            }
        }
        return { from, to };
    }
    static juce::Path modCable(juce::Point<float> from, juce::Point<float> to)
    {
        juce::Path path;
        path.startNewSubPath(from);
        const auto pull = std::max(30.0f, std::abs(to.x - from.x) * 0.4f);
        path.cubicTo(from.translated(pull, 0.0f), to.translated(0.0f, 40.0f), to);
        return path;
    }
    static void strokeDashed(juce::Graphics& g, const juce::Path& path, float width)
    {
        juce::Path dashed;
        const float dashes[] { 5.0f, 4.0f };
        juce::PathStrokeType(width).createDashedStroke(dashed, path, dashes, 2);
        g.fillPath(dashed);
    }
    const ProjectSession::Modulation* modCableAt(juce::Point<float> point) const
    {
        for (auto& m : mods)
        {
            const auto [from, to] = modEnds(m);
            if (!from.isOrigin() && distanceToPath(modCable(from, to), point) < 5.0f) return &m;
        }
        return nullptr;
    }
    juce::Rectangle<int> shown { canvasWidth, canvasHeight };
    bool mapping() const { return editor.session.armedMacroRack() == rack.id && editor.session.armedMacro().isNotEmpty(); }
    std::pair<const ProjectSession::Macro*, const ProjectSession::MacroMapping*> mappingFor(const juce::String& node, const juce::String& parameter) const
    {
        for (auto& macro : macros)
            for (auto& entry : macro.mappings)
                if (entry.node == node && entry.parameter == parameter) return { &macro, &entry };
        return {};
    }

private:
    std::pair<juce::Point<float>, juce::Point<float>> ends(const Cable& cable) const
    {
        juce::Point<float> from, to;
        for (auto& view : nodes)
        {
            if (view->node.id == cable.source && cable.sourcePin < static_cast<int>(view->node.outputs.size()))
                from = view->pinCentre(true, cable.sourcePin);
            if (view->node.id == cable.dest && cable.destPin < static_cast<int>(view->node.inputs.size()))
                to = view->pinCentre(false, cable.destPin);
        }
        return { from, to };
    }
    bool bypassed(const juce::String& id) const
    {
        for (auto& view : nodes) if (view->node.id == id) return view->node.bypassed;
        return false;
    }
    juce::Colour pinColourOf(const ProjectSession::RackPin& pin) const
    {
        return pin.sidechain ? (pin.count > 0 && !sidechainLinked && isRailPin(pin) ? palette::disabled : palette::sidechain) : pinColour(pin.midi);
    }
    // Rack In's own SC pin (Tracktion pins 3-4), as against a Pump's Sidechain input.
    static bool isRailPin(const ProjectSession::RackPin& pin) { return pin.name == "SC"; }
    juce::Colour cableColour(const Cable& cable) const
    {
        for (auto& view : nodes)
            if (view->node.id == cable.source && cable.sourcePin < static_cast<int>(view->node.outputs.size()))
                return pinColourOf(view->node.outputs[(size_t) cable.sourcePin]);
        return pinColour(cable.midi);
    }
    static void paintPin(juce::Graphics& g, juce::Point<float> centre, juce::Colour colour, bool dim)
    {
        const auto area = juce::Rectangle<float>(pinRadius * 2, pinRadius * 2).withCentre(centre);
        g.setColour(colour.withAlpha(dim ? 0.45f : 1.0f));
        g.fillEllipse(area);
        g.setColour(palette::background);
        g.drawEllipse(area, 1.0f);
    }
    bool pending = false, pendingFromOutput = true, pendingMidi = false, panning = false, pendingMod = false;
    juce::String pendingNode;
    int pendingPin = 0;
    juce::Point<float> pendingStart, pendingEnd, marqueeStart;
    juce::Point<int> panOrigin;
    juce::Rectangle<float> marquee;
    juce::StringArray marqueeBase;
    NodeView* peeked = nullptr; // a folded node opened while a mod pin is held over it
    bool fillHover = false;
public:
    // D59.5: the Empty node a dragged plugin node would land on, and that plugin's name.
    juce::String dropEmpty, dropName;
    bool emptyRack() const { return rack.nodes.size() <= 2; }
    // A template or preset of the rack's kind dropped on an empty rack fills it. D94: a plugin from the
    // browser becomes a node where it is dropped, or takes an Empty node's place; instruments only in an
    // instrument rack.
    bool isInterestedInDragSource(const SourceDetails& details) override
    {
        if (const auto plugin = PluginList::pluginFor(details.description)) return !plugin->isInstrument || rack.instrument;
        return PresetList::isPresetDrag(details.description) && editor.session.rackIsEmpty(rack.id)
            && PresetList::dragIsInstrument(details.description) == rack.instrument;
    }
    void itemDragEnter(const SourceDetails& details) override
    {
        if (!PluginList::pluginFor(details.description)) { fillHover = true; repaint(); }
    }
    void itemDragMove(const SourceDetails& details) override
    {
        const auto plugin = PluginList::pluginFor(details.description);
        if (!plugin) return;
        juce::String over;
        for (auto& view : nodes)
            if (view->node.type == rackNode::emptyType && view->getBounds().contains(details.localPosition)) over = view->node.id;
        if (over == dropEmpty) return;
        dropEmpty = over;
        dropName = plugin->name;
        for (auto& view : nodes) if (view->node.type == rackNode::emptyType) view->repaint();
    }
    void itemDragExit(const SourceDetails&) override
    {
        fillHover = false;
        dropEmpty.clear();
        for (auto& view : nodes) if (view->node.type == rackNode::emptyType) view->repaint();
        repaint();
    }
    void itemDropped(const SourceDetails& details) override
    {
        fillHover = false;
        const auto empty = std::exchange(dropEmpty, {});
        repaint();
        if (const auto plugin = PluginList::pluginFor(details.description))
        {
            editor.changed(empty.isNotEmpty() ? editor.session.replaceRackNode(rack.id, empty, *plugin)
                                              : editor.session.addRackPlugin(rack.id, *plugin, normalisedAt(details.localPosition)));
            return;
        }
        juce::String name;
        const auto preset = PresetList::presetFor(details.description, &name);
        editor.insertPreset(preset, name, rack.id);
    }
};
}
