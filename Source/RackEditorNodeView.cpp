#include "RackEditor.h"
#include "ChannelStrip.h"
#include "Commands.h"
#include "PluginWindow.h"
#include "RackModulatorNodes.h"
#include "PresetLibrary.h"
#include "PluginList.h"
#include "PluginPicker.h"
#include "RackEditorViews.h"

namespace composer
{
using namespace rackViews;

//==============================================================================
RackEditor::NodeView::NodeView(Graph& owner, const Node& data) : node(data), graph(owner)
{
    setTitle(node.name);
    if (!isEnd(node))
    {
        power.setTitle(node.name + " power");
        power.setTooltip("Bypass or enable this node");
        power.setToggleState(!node.bypassed, juce::dontSendNotification);
        power.onClick = [this]
        { graph.editor.changed(graph.editor.session.setRackNodesBypassed(graph.rack.id, { node.id }, !node.bypassed)); };
        addAndMakeVisible(power);
    }
    setAlpha(node.bypassed ? 0.6f : 1.0f);
    auto& session = graph.editor.session;
    const auto value = [&](const juce::String& key) { return session.rackNodeValue(graph.rack.id, node.id, key); };
    if (node.type == rackNode::gainType)
    {
        auto& fader = knob("gain", "Gain", -60, 24, 0.0);
        fader.setSliderStyle(juce::Slider::LinearHorizontal);
        knob("pan", "Pan", -1, 1, 0.0);
        knob("width", "Width", 0, 2, 1.0);
        for (const auto& [key, title] : { std::pair { juce::String("invertLeft"), juce::String::fromUTF8("Ø L") },
                                          std::pair { juce::String("invertRight"), juce::String::fromUTF8("Ø R") } })
        {
            auto button = std::make_unique<juce::TextButton>(title);
            button->setTitle(key == "invertLeft" ? "Invert left phase" : "Invert right phase");
            button->setClickingTogglesState(false);
            button->setToggleState(value(key) != 0.0, juce::dontSendNotification);
            button->onClick = [this, key = key, raw = button.get()]
            { graph.editor.changed(graph.editor.session.setRackNodeValue(graph.rack.id, node.id, key, raw->getToggleState() ? 0.0 : 1.0)); };
            addAndMakeVisible(*button);
            controls.push_back(std::move(button));
        }
    }
    else if (node.type == rackNode::crossoverType)
    {
        display = std::make_unique<CrossoverDisplay>(graph.editor, session, graph.rack.id, node.id);
        display->onSplitMoved = [this] { sync(); };
        addAndMakeVisible(*display);
        const int bands = juce::roundToInt(value("bands"));
        for (const auto& [delta, label] : { std::pair { -1, "-" }, std::pair { 1, "+" } })
        {
            auto button = std::make_unique<juce::TextButton>(label);
            button->setTitle(delta < 0 ? "Fewer bands" : "More bands");
            button->setEnabled(bands + delta >= rackNode::minimumBands && bands + delta <= rackNode::maximumBands);
            button->onClick = [this, next = bands + delta]
            { graph.editor.changed(graph.editor.session.setRackNodeValue(graph.rack.id, node.id, "bands", next)); };
            addAndMakeVisible(*button);
            controls.push_back(std::move(button));
        }
        for (int split = 1; split < bands; ++split)
        {
            auto field = std::make_unique<juce::Label>();
            const auto key = "split" + juce::String(split);
            field->setTitle("Split " + juce::String(split));
            field->setTooltip("Split " + juce::String(split) + ": drag its line in the spectrum, or double-click to type (\"3.2k\")");
            field->setEditable(false, true, false);
            field->setJustificationType(juce::Justification::centred);
            field->setFont(style::font(style::metrics::small));
            field->setColour(juce::Label::backgroundColourId, palette::canvas);
            field->setText(hertzText(value(key)), juce::dontSendNotification);
            field->onTextChange = [this, key, raw = field.get()]
            { graph.editor.changed(graph.editor.session.setRackNodeValue(graph.rack.id, node.id, key, parseHertz(raw->getText()))); };
            addAndMakeVisible(*field);
            splitFields.push_back(std::move(field));
            fieldKeys.add(key);
        }
    }
    else if (node.type == rackNode::mixType)
        knob("wet", "Wet", 0, 1, 0.5);
    else if (node.type == rackNode::keySplitType || node.type == rackNode::velocitySplitType)
    {
        const bool keys = node.type == rackNode::keySplitType;
        auto display = std::make_unique<MidiSplitDisplay>(graph.editor, session, graph.rack.id, node.id, keys);
        display->onMoved = [this] { sync(); };
        addAndMakeVisible(*display);
        midiDisplay = std::move(display);
        if (keys)
        {
            const int zones = juce::roundToInt(value("zones"));
            for (const auto& [delta, label] : { std::pair { -1, "-" }, std::pair { 1, "+" } })
                action(label, [this, next = zones + delta]
                { graph.editor.changed(graph.editor.session.setRackNodeValue(graph.rack.id, node.id, "zones", next)); })
                    .setEnabled(zones + delta >= rackNode::minimumZones && zones + delta <= rackNode::maximumZones);
            controls[controls.size() - 2]->setTitle("Fewer zones");
            controls.back()->setTitle("More zones");
            for (int k = 1; k < zones; ++k)
                field("split" + juce::String(k), "Split " + juce::String(k), "Split " + juce::String(k) + ": drag its line on the keyboard, or double-click to type a note (\"C3\", \"F#2\")");
            knob("overlap", "Overlap", 0, 24, 0.0).setRange(0, 24, 1);
        }
        else
        {
            field("low", "Overlap low", "Lowest velocity of the overlap, where Loud starts; double-click to type");
            field("high", "Overlap high", "Highest velocity of the overlap, where Soft ends; double-click to type");
        }
        setting("law", "Crossfade law", { "Equal power", "Linear" }, "X-fade:");
    }
    else if (node.type == rackNode::velocityCurveType)
    {
        knob("curve", "Curve", -1, 1, 0.0);
        knob("min", "Min", 1, 127, 1.0).setRange(1, 127, 1);
        knob("max", "Max", 1, 127, 127.0).setRange(1, 127, 1);
        knob("random", "Random", 0, 1, 0.0);
    }
    else if (node.type == rackNode::midiFilterType)
    {
        setting("mode", "Filter mode", { "Pass", "Block" }, "Mode:");
        for (const auto& [key, title] : { std::pair { "notes", "Notes" }, std::pair { "pitchBend", "Pitch bend" },
                                          std::pair { "aftertouch", "Aftertouch" }, std::pair { "program", "Program" } })
            setting(key, title);
        for (const auto cc : session.rackNodeControllers(graph.rack.id, node.id))
            action("CC" + juce::String(cc) + juce::String::fromUTF8(" ×"), [this, cc]
            { graph.editor.changed(graph.editor.session.setRackNodeValue(graph.rack.id, node.id, "cc" + juce::String(cc), 0)); })
                .setTitle("Remove CC " + juce::String(cc));
        ccEntry = std::make_unique<juce::Label>("+ CC", "+ CC");
        ccEntry->setTitle("Add CC");
        ccEntry->setTooltip("Double-click and type a controller number (0-127) to add it to the list");
        ccEntry->setEditable(false, true, false);
        ccEntry->setJustificationType(juce::Justification::centred);
        ccEntry->setFont(style::font(style::metrics::small));
        ccEntry->setColour(juce::Label::backgroundColourId, palette::canvas);
        ccEntry->onTextChange = [this]
        {
            const auto text = ccEntry->getText().retainCharacters("0123456789");
            ccEntry->setText("+ CC", juce::dontSendNotification);
            if (text.isEmpty() || !juce::isPositiveAndBelow(text.getIntValue(), 128))
            {
                if (graph.editor.onResult) graph.editor.onResult(juce::Result::fail("Type a controller number from 0 to 127."));
                return;
            }
            graph.editor.changed(graph.editor.session.setRackNodeValue(graph.rack.id, node.id, "cc" + juce::String(text.getIntValue()), 1));
        };
        addAndMakeVisible(*ccEntry);
    }
    else if (node.type == rackNode::transposeType)
    {
        knob("semitones", "Shift", -48, 48, 0.0).setRange(-48, 48, 1);
        setting("lock", "Scale lock");
        juce::StringArray tonics;
        for (int n = 0; n < 12; ++n) tonics.add(juce::MidiMessage::getMidiNoteName(n, true, false, 3));
        setting("tonic", "Tonic", tonics, "Key:");
        setting("scale", "Scale", rackNode::TransposeNode::scaleNames(), "Scale:");
    }
    else if (node.type == rackNode::channelType)
    {
        juce::StringArray listen { "All" }, send { "Keep" };
        for (int c = 1; c <= 16; ++c) { listen.add("Ch " + juce::String(c)); send.add("Ch " + juce::String(c)); }
        setting("listen", "Listen", listen, "Listen:");
        setting("send", "Send on", send, "Send on:");
    }
    else if (node.type == rackNode::articulationType)
    {
        const int rows = juce::roundToInt(value("rows"));
        for (int r = 1; r <= rows; ++r)
        {
            const auto row = juce::String(r);
            textField("trigger" + row, "Row " + row + " trigger",
                      "The message that selects this articulation: a note (\"C0\"), a CC and its value (\"CC32 3\"), a program "
                      "(\"PC 5\", 1-128) or a channel (\"Ch 2\": that channel's notes only). Double-click to type");
            textField("out" + row, "Row " + row + " keyswitch out",
                      "Sends before the articulation's first note: F0,V50,CC1:23,CH1,PR0:0:1. Commas separate messages; "
                      "V1-V127 sets only generated keyswitch velocity (default 100), never musical-note velocity. "
                      "CH1 sets only the Sends channel (1-16). PR is Bank MSB:Bank LSB:Program (banks 0-127, programs 1-128). "
                      "Empty sends none; follows the trigger until typed. Double-click to type");
            auto& name = textField("name" + row, "Row " + row + " name", "The articulation's name, also its output's; double-click to rename");
            auto rowMenu = std::make_unique<RowMenu>();
            rowMenu->open = [this, r]
            {
                auto& editor = graph.editor;
                editor.select(graph.rack.id, { node.id }, {});
                editor.showArticulationLinkMenu(r - 1);
            };
            name.addMouseListener(rowMenu.get(), false);
            rowMenus.push_back(std::move(rowMenu));
            auto colour = std::make_unique<ArticulationColourButton>();
            colour->setTitle("Row " + row + " colour");
            colour->onClick = [this, r]
            {
                auto& editor = graph.editor;
                editor.select(graph.rack.id, { node.id }, {});
                if (editor.invokeCommand) editor.invokeCommand(command::articulationColour1 + r - 1);
            };
            colour->onPopup = [this, r]
            {
                auto& editor = graph.editor;
                editor.select(graph.rack.id, { node.id }, {});
                const int id = command::articulationResetColour1 + r - 1;
                juce::PopupMenu menu;
                juce::PopupMenu::Item item("Use track colour");
                item.itemID = id;
                item.shortcutKeyDescription = editor.shortcutFor ? editor.shortcutFor(id) : juce::String();
                menu.addItem(std::move(item));
                juce::PopupMenu::Item random("Random colours for all rows");
                random.itemID = command::articulationRandomColours;
                random.shortcutKeyDescription = editor.shortcutFor ? editor.shortcutFor(command::articulationRandomColours) : juce::String();
                menu.addItem(std::move(random));
                const juce::Component::SafePointer<NodeView> safe(this);
                menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(colourButtons[(size_t) r - 1].get()), [safe, id](int result)
                {
                    if (!safe || (result != id && result != command::articulationRandomColours)) return;
                    auto& owner = safe->graph.editor;
                    owner.select(safe->graph.rack.id, { safe->node.id }, {});
                    if (owner.invokeCommand) owner.invokeCommand(result);
                });
            };
            addAndMakeVisible(*colour);
            colourButtons.push_back(std::move(colour));
            field("advance" + row, "Advance " + row,
                  "Plays this output early on clip playback and render (0-500 ms); live input never waits. Double-click to type");
            auto skip = std::make_unique<juce::ToggleButton>("Skip first note");
            skip->setTitle("Row " + row + " skip first note");
            skip->setClickingTogglesState(false);
            skip->onClick = [this, r]
            {
                auto& editor = graph.editor;
                editor.select(graph.rack.id, { node.id }, {});
                if (editor.invokeCommand) editor.invokeCommand(command::articulationSkipFirst1 + r - 1);
            };
            addAndMakeVisible(*skip);
            skipFirstButtons.push_back(std::move(skip));
        }
        for (int r = 0; r < rows; ++r)
        {
            auto& remove = action(juce::String::fromUTF8("×"), [this, r]
            { graph.editor.changed(graph.editor.session.removeArticulationRow(graph.rack.id, node.id, r)); });
            remove.setTitle("Remove row " + juce::String(r + 1));
            remove.setTooltip("Remove this articulation, its output and its cables");
            remove.setEnabled(rows > rackNode::minimumRows);
        }
        action("+ Row", [this, next = rows + 1]
        { graph.editor.changed(graph.editor.session.setRackNodeValue(graph.rack.id, node.id, "rows", next)); }).setEnabled(rows < rackNode::maximumRows);
        controls.back()->setTitle("More rows");
        libraryButton = &action("Library: None " + juce::String::fromUTF8("\xe2\x96\xbe"), [this] { showLibraryMenu(); });
        libraryButton->setTitle("Articulation library");
        libraryButton->setTooltip("Fill the rows from a library in Settings > Articulation Libraries. Edits you make here stay in this project");
        auto gear = std::make_unique<style::ToolButton>(style::Icon::settings, "Articulation Libraries settings");
        gear->onClick = [this] { if (graph.editor.invokeCommand) graph.editor.invokeCommand(command::openArticulationLibraries); };
        librarySettings = gear.get();
        addAndMakeVisible(*gear);
        controls.push_back(std::move(gear));
        libraryChip = &action({}, [this] { libraryChipClicked(); });
        libraryChip->setVisible(false);
        measureButton = &action(juce::String::fromUTF8("Measure\xe2\x80\xa6"), [this]
        {
            graph.editor.select(graph.rack.id, { node.id }, {});
            if (graph.editor.invokeCommand) graph.editor.invokeCommand(command::measureArticulationLevels);
        });
        measureButton->setTitle("Measure levels");
        activeButton = &action("Active", [this] { showArticulationMenu(); });
        activeButton->setTitle("Active articulation");
        activeButton->setTooltip("The articulation playing now; choose one to set it (automatable, so a macro can switch it)");
    }
    else if (node.type == rackNode::rangeGuardType)
    {
        midiDisplay = std::make_unique<RangeDisplay>(session, graph.rack.id, node.id);
        addAndMakeVisible(*midiDisplay);
        setting("preset", "Instrument", rackNode::RangeGuardNode::presetNames()).setTooltip("An instrument's real range; typing Low or High makes it Custom");
        field("low", "Low", "The lowest note kept; double-click to type a note (\"G2\")");
        field("high", "High", "The highest note kept; double-click to type a note (\"E6\")");
    }
    else if (node.type == rackNode::ccRemapType)
        buildCcRemap();
    else if (node.type == rackNode::arpeggiatorType)
    {
        // Board 9: the mode row with Latch; Order, Ends, octaves and direction; Rate with the knobs, Retrig at their end.
        const auto modes = rackNode::ArpeggiatorNode::modeNames();
        for (int i = 0; i < modes.size(); ++i) segment("mode", "Mode " + modes[i], modes[i], i);
        setting("latch", "Latch").setTooltip("Latch: the chord keeps playing after the keys go up, until a new chord");
        setting("order", "Order", rackNode::ArpeggiatorNode::orderNames(), "Order").setTooltip("Order: the order the held notes play in (Notes mode)");
        setting("ends", "Ends", { "Repeat", "Once" }, "Ends")
            .setTooltip("Ends: at a turn (up-down, down-up) the top and bottom notes strike twice (Repeat) or once (Once)");
        for (const auto& [delta, title] : { std::pair { -1, "Fewer octaves" }, std::pair { 1, "More octaves" } })
            action(delta < 0 ? juce::String::fromUTF8("−") : "+", [this, delta]
            {
                auto& session = graph.editor.session;
                const int next = juce::roundToInt(session.rackNodeValue(graph.rack.id, node.id, "octaves")) + delta;
                if (next >= 0 && next <= 3) graph.editor.changed(session.setRackNodeValue(graph.rack.id, node.id, "octaves", next));
                repaint();
            }).setTitle(title);
        setting("direction", "Octave direction", rackNode::ArpeggiatorNode::directionNames());
        feelKnob("Rate", rackNode::ArpeggiatorNode::rateNames(), [](int r) { return std::pow(2.0, -r); }, 4);
        knob("gate", "Gate", 0.05, 2.0, 0.7);
        knob("swing", "Swing", 0, 0.75, 0.0);
        knob("strum", "Strum", 0, 100, 0.0);
        setting("retrigger", "Retrigger", rackNode::ArpeggiatorNode::retriggerNames(), "Retrig").setTooltip("Restart the steps: never, on a fresh chord, or every bar");
        const int steps = juce::roundToInt(value("steps"));
        action(juce::String::fromUTF8("−"), [this, next = steps - 1]
        { graph.editor.changed(graph.editor.session.setRackNodeValue(graph.rack.id, node.id, "steps", next)); }).setEnabled(steps > 1);
        controls.back()->setTitle("Fewer steps");
        action("+", [this, next = steps + 1]
        { graph.editor.changed(graph.editor.session.setRackNodeValue(graph.rack.id, node.id, "steps", next)); })
            .setEnabled(steps < rackNode::ArpeggiatorNode::maximumSteps);
        controls.back()->setTitle("More steps");
        auto grid = std::make_unique<ArpStepGrid>(graph.editor, session, graph.rack.id, node.id);
        grid->onChanged = [this] { sync(); };
        addAndMakeVisible(*grid);
        midiDisplay = std::move(grid);
    }
    else if (node.type == rackNode::lfoType)
    {
        // Board 9: eight shape glyphs and Sync | Hz on one row, the shape box, Rate (one knob) Depth Phase, Retrig and Snap menus.
        const auto shapes = rackNode::LfoNode::shapeNames();
        for (int i = 0; i < shapes.size(); ++i) segment("shape", "Shape " + shapes[i], {}, i).setTooltip(shapes[i]);
        segment("sync", "Rate synced", "Sync", 1).setTooltip("Rate synced to the project grid");
        segment("sync", "Rate free", "Hz", 0).setTooltip("Rate free, in Hz");
        auto display = std::make_unique<LfoShapeDisplay>(session, graph.rack.id, node.id);
        display->onCommit = [this](const juce::Result& result) { graph.editor.changed(result); };
        lfoShape = display.get();
        addAndMakeVisible(*display);
        midiDisplay = std::move(display);
        feelKnob("Rate", rackNode::LfoNode::rateNames(), [](int r) { return std::pow(2.0, r); }, 5).setTitle("Synced rate");
        if (sliders.back().value != nullptr) sliders.back().value->setTitle("Synced rate value");
        knob("rate", "Rate", 0.01, 40.0, 1.0).setSkewFactor(0.3);
        knob("depth", "Depth", 0, 1, 1.0);
        knob("phase", "Phase", 0, 360, 0.0);
        setting("retrigger", "Retrigger", rackNode::LfoNode::retriggerNames(), "Retrig")
            .setTooltip("Retrig: Free runs on (locked to the bars when synced), On play restarts the cycle at play, On note at every note-on at the MIDI pin");
        setting("snap", "Snap", rackNode::LfoNode::snapNames(), "Snap").setTooltip("Snap custom points to a fraction of the cycle");
    }
    else if (node.type == rackNode::envelopeType)
    {
        const auto modes = rackNode::EnvelopeNode::modeNames();
        for (int i = 0; i < modes.size(); ++i) segment("mode", "Mode " + modes[i], modes[i], i);
        midiDisplay = std::make_unique<EnvelopeDisplay>(session, graph.rack.id, node.id);
        addAndMakeVisible(*midiDisplay);
        for (const auto& [key, title, high, fallback] : { std::tuple { "attack", "Attack", 5000.0, 12.0 }, std::tuple { "hold", "Hold", 5000.0, 0.0 },
                                                         std::tuple { "decay", "Decay", 5000.0, 240.0 }, std::tuple { "sustain", "Sustain", 1.0, 0.6 },
                                                         std::tuple { "release", "Release", 10000.0, 400.0 }, std::tuple { "depth", "Depth", 1.0, 0.8 } })
        {
            auto& k = knob(key, title, 0, high, fallback);
            if (high > 1.0) k.setSkewFactor(0.35);
        }
        knob("threshold", "Threshold", -60, 0, -24.0);
        segment("trigger", "Trigger Audio", "Audio", 0).setTooltip("Fire when the Audio pin crosses the threshold; release when it falls back under");
        segment("trigger", "Trigger MIDI", "MIDI", 1).setTooltip("Fire on note-on at the MIDI pin; release on the last note-off");
        setting("retrigger", "Retrigger").setTooltip("Retrigger: a new trigger restarts the attack while the envelope runs");
    }
    else if (node.type == rackNode::pumpType)
    {
        // Board 9: the trigger's own setting swaps in place on the trigger row; Lookahead is the fifth knob.
        const auto triggers = rackNode::PumpNode::triggerNames();
        for (int i = 0; i < triggers.size(); ++i)
            segment("trigger", "Trigger " + triggers[i], triggers[i], i)
                .setTooltip(i == 0 ? "Duck on the project grid, no input needed" : i == 1 ? "Duck on a hit at the Sidechain pin" : "Duck on note-ons at the MIDI pin");
        setting("rate", "Rate", rackNode::PumpNode::rateNames(), "Rate").setTooltip("The grid the pump ducks on");
        noteButton = &action("Note", [this] { showNoteMenu(); });
        noteButton->setTitle("Pump note");
        noteButton->setTooltip("The note that pumps: any note, or one");
        midiDisplay = std::make_unique<PumpDisplay>(session, graph.rack.id, node.id);
        addAndMakeVisible(*midiDisplay);
        knob("depth", "Depth", -48, 0, -12.0);
        knob("attack", "Attack", 0, 100, 2.0).setSkewFactor(0.5);
        knob("release", "Release", 10, 2000, 180.0).setSkewFactor(0.4);
        knob("curve", "Curve", -1, 1, -0.3);
        juce::StringArray tenths;
        for (int t = 0; t <= rackNode::PumpNode::maximumLookaheadTenths; ++t) tenths.add(juce::String(t / 10.0, 1) + " ms");
        // shortcut: each lookahead step restarts playback (it is the node's latency); fine for a setting moved rarely.
        stepKnob("Lookahead", tenths, 0,
                 [this] { return juce::roundToInt(graph.editor.session.rackNodeValue(graph.rack.id, node.id, "lookahead")); },
                 [this](int t) { return graph.editor.session.setRackNodeValue(graph.rack.id, node.id, "lookahead", t); })
            .setTooltip("Lookahead: delays the audio so a hit's duck starts early (0 to 10 ms); added to the track's latency");
    }
    else if (node.type == rackNode::linkType)
    {
        // D151: the instrument of the other track; without one the node says why.
        action("Open", [this] { graph.editor.changed(graph.editor.session.showInstrumentEditor()); })
            .setTooltip("Open the window of the instrument this track plays");
        controls.back()->setEnabled(!node.unlinked);
        controls.back()->setColour(juce::TextButton::buttonColourId, palette::surface);
    }
    else if (node.missing)
    {
        // D59.5: the node keeps its place, cables and state; Replace… picks an installed plugin of the same kind.
        action(juce::String::fromUTF8("Replace…"), [this]
        { graph.editor.choosePlugin(graph.rack.id, node.id, getScreenBounds()); })
            .setTooltip("Choose an installed plugin to take this missing one's place and cables; its state is dropped");
    }
    else if (node.plugin)
    {
        params.setTitle(node.name + " parameters");
        params.setTooltip("Choose the plugin parameters shown as knobs on this node, ready to map to a macro");
        params.onClick = [this] { showParamsMenu(); };
        addAndMakeVisible(params);
        const auto all = session.rackParameters(graph.rack.id, node.id);
        for (const auto& id : node.exposed)
            for (const auto& parameter : all)
                if (parameter.id == id) knob(id, parameter.name, 0, 1, 0, true);
    }
    buildModulationControls();
    sync(); // mode-dependent dimming and visibility hold from the first paint, not from the next value change
    if (isEnd(node)) return;
    // D59.4 review 3: ▾ folds the node to its header line, ▸ opens it; folding is view state, not an undo step.
    foldButton.onClick = [this] { graph.editor.changed(graph.editor.session.setRackNodesFolded(graph.rack.id, { node.id }, !foldedView)); };
    addAndMakeVisible(foldButton);
    juce::String modulatedKey;
    for (const auto& m : graph.mods) if (m.node == node.id) { modulatedKey = m.parameter; break; }
    modulatedChip.setTitle("Edit modulation of " + node.name);
    modulatedChip.setTooltip("Modulated: click to edit the modulation");
    modulatedChip.onClick = [this, modulatedKey]
    { graph.editor.editModulation(graph.rack.id, node.id, modulatedKey, modulatedChip.getScreenBounds()); };
    addChildComponent(modulatedChip);
    labelFoldButton();
    if (node.folded) showFolded(true);
}

void RackEditor::NodeView::labelFoldButton()
{
    foldButton.setOpen(!foldedView);
    foldButton.setTitle(foldedView ? "Unfold node" : "Fold node");
    foldButton.setTooltip(foldedView ? "Open the node's controls" : "Fold the node to one line: power, name and its pins");
}

void RackEditor::NodeView::showFolded(bool fold)
{
    if (isEnd(node) || fold == foldedView) return;
    foldedView = fold;
    for (auto* child : getChildren())
        if (child != &power && child != &foldButton && child != &modulatedChip) child->setVisible(!fold);
    const bool modulated = std::any_of(graph.mods.begin(), graph.mods.end(), [this](const auto& m) { return m.node == node.id; });
    modulatedChip.setVisible(fold && modulated);
    labelFoldButton();
    // Opening again restores what the node's mode hides.
    if (!fold) sync();
    setSize(fold ? foldedWidth(node) : nodeWidth(node), fold ? foldedHeight(node) : nodeHeight(node));
    graph.repaint();
}

juce::String RackEditor::NodeView::getTooltip()
{
    // A folded node's pins carry no labels: the tooltip names the one under the pointer.
    if (!foldedView) return {};
    const auto mouse = getMouseXYRelative().toFloat() + getPosition().toFloat();
    for (int output = 0; output < 2; ++output)
    {
        const auto& pins = output ? node.outputs : node.inputs;
        for (size_t i = 0; i < pins.size(); ++i)
            if (pinCentre(output != 0, static_cast<int>(i)).getDistanceFrom(mouse) <= pinRadius + 4) return pins[i].name;
    }
    if (node.modulator && modPin().getDistanceFrom(mouse) <= pinRadius + 4) return "mod";
    return node.name + " (" + kindOf(node) + juce::String::fromUTF8("): double-click or ▸ to open");
}

juce::TextButton& RackEditor::NodeView::action(const juce::String& title, std::function<void()> onClick)
{
    auto button = std::make_unique<juce::TextButton>(title);
    button->setTitle(title);
    button->onClick = std::move(onClick);
    addAndMakeVisible(*button);
    auto& raw = *button;
    controls.push_back(std::move(button));
    return raw;
}

juce::TextButton& RackEditor::NodeView::setting(const juce::String& key, const juce::String& title, const juce::StringArray& options, const juce::String& prefix)
{
    auto& button = action(title, {});
    button.setTooltip(options.isEmpty() ? title + ": on or off" : title + ": click to choose");
    button.setClickingTogglesState(false);
    button.onClick = [this, key, options, raw = &button]
    {
        auto& session = graph.editor.session;
        const int current = juce::roundToInt(session.rackNodeValue(graph.rack.id, node.id, key));
        if (options.isEmpty())
        {
            graph.editor.changed(session.setRackNodeValue(graph.rack.id, node.id, key, current != 0 ? 0 : 1));
            return;
        }
        juce::PopupMenu menu;
        for (int i = 0; i < options.size(); ++i) menu.addItem(i + 1, options[i], true, i == current);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(raw),
            [safe = juce::Component::SafePointer<RackEditor>(&graph.editor), rack = graph.rack.id, id = node.id, key](int choice)
            {
                if (safe != nullptr && choice > 0) safe->changed(safe->session.setRackNodeValue(rack, id, key, choice - 1));
            });
    };
    settings.push_back({ &button, key, options, prefix });
    syncSettings();
    return button;
}

juce::TextButton& RackEditor::NodeView::segment(const juce::String& key, const juce::String& title, const juce::String& text, int option, bool flip)
{
    auto& button = action(text, {});
    button.setTitle(title);
    button.setTooltip(title);
    button.setClickingTogglesState(false);
    button.onClick = [this, key, option, flip]
    {
        auto& session = graph.editor.session;
        const int current = juce::roundToInt(session.rackNodeValue(graph.rack.id, node.id, key));
        graph.editor.changed(session.setRackNodeValue(graph.rack.id, node.id, key, flip && current == option ? 0 : option));
    };
    settings.push_back({ &button, key, {}, {}, option, flip });
    syncSettings();
    return button;
}

juce::TextButton* RackEditor::NodeView::titledControl(const juce::String& title) const
{
    for (auto& control : controls)
        if (auto* button = dynamic_cast<juce::TextButton*>(control.get()); button != nullptr && button->getTitle() == title) return button;
    return nullptr;
}

void RackEditor::NodeView::syncSettings()
{
    auto& session = graph.editor.session;
    for (auto& entry : settings)
    {
        const int value = juce::roundToInt(session.rackNodeValue(graph.rack.id, node.id, entry.key));
        if (entry.segment >= 0) entry.button->setToggleState(value == entry.segment, juce::dontSendNotification);
        else if (entry.options.isEmpty()) entry.button->setToggleState(value != 0, juce::dontSendNotification);
        else
        {
            const auto option = entry.options[juce::jlimit(0, entry.options.size() - 1, value)];
            // A menu with no name before its value shows it opens a list, as "Violin ▾" on the board.
            entry.button->setButtonText((entry.prefix.isEmpty() ? option : entry.prefix + " " + option) + juce::String::fromUTF8(" ▾"));
        }
    }
}

juce::Label& RackEditor::NodeView::field(const juce::String& key, const juce::String& title, const juce::String& tip)
{
    auto label = std::make_unique<juce::Label>();
    label->setTitle(title);
    label->setTooltip(tip);
    label->setEditable(false, true, false);
    label->setJustificationType(juce::Justification::centred);
    label->setFont(style::font(style::metrics::small));
    label->setColour(juce::Label::backgroundColourId, palette::canvas);
    auto& session = graph.editor.session;
    label->setText(session.rackValueText(graph.rack.id, node.id, key, session.rackNodeValue(graph.rack.id, node.id, key)), juce::dontSendNotification);
    label->onTextChange = [this, key, raw = label.get()]
    {
        auto& owner = graph.editor.session;
        const auto parsed = owner.parseRackParameter(graph.rack.id, node.id, key, raw->getText());
        auto result = parsed ? owner.setRackParameterNormalised(graph.rack.id, node.id, key, *parsed)
                             : juce::Result::fail("Type a value such as \"C3\" or \"64\".");
        // D128: a typed advance replaces the row's velocity zones.
        if (result.wasOk() && node.type == rackNode::articulationType && key.startsWith("advance"))
        {
            const auto zonesKey = "velzones" + key.fromFirstOccurrenceOf("advance", false, false);
            if (owner.rackNodeText(graph.rack.id, node.id, zonesKey).isNotEmpty()) result = owner.setRackNodeText(graph.rack.id, node.id, zonesKey, {});
        }
        graph.editor.changed(result);
    };
    addAndMakeVisible(*label);
    auto& raw = *label;
    splitFields.push_back(std::move(label));
    fieldKeys.add(key);
    return raw;
}

juce::Label& RackEditor::NodeView::textField(const juce::String& key, const juce::String& title, const juce::String& tip)
{
    auto label = std::make_unique<juce::Label>();
    label->setTitle(title);
    label->setTooltip(tip);
    label->setDescription(tip);
    label->setEditable(false, true, false);
    label->setJustificationType(juce::Justification::centredLeft);
    label->setFont(style::font(style::metrics::small));
    label->setColour(juce::Label::backgroundColourId, palette::canvas);
    label->setText(graph.editor.session.rackNodeText(graph.rack.id, node.id, key), juce::dontSendNotification);
    label->onTextChange = [this, key, raw = label.get()]
    {
        auto& session = graph.editor.session;
        const auto result = session.setRackNodeText(graph.rack.id, node.id, key, raw->getText());
        if (result.failed()) raw->setText(session.rackNodeText(graph.rack.id, node.id, key), juce::dontSendNotification);
        graph.editor.changed(result);
    };
    addAndMakeVisible(*label);
    auto& raw = *label;
    textFields.push_back(std::move(label));
    textKeys.add(key);
    return raw;
}

void RackEditor::NodeView::showArticulationMenu()
{
    auto& session = graph.editor.session;
    const int rows = juce::roundToInt(session.rackNodeValue(graph.rack.id, node.id, "rows"));
    const int playing = session.rackPlayingArticulation(graph.rack.id, node.id);
    juce::PopupMenu menu;
    for (int r = 0; r < rows; ++r) menu.addItem(r + 1, session.rackNodeText(graph.rack.id, node.id, "name" + juce::String(r + 1)), true, r == playing);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(activeButton),
        [safe = juce::Component::SafePointer<RackEditor>(&graph.editor), rack = graph.rack.id, id = node.id](int choice)
        {
            if (safe != nullptr && choice > 0) safe->changed(safe->session.setRackNodeValue(rack, id, "articulation", choice - 1));
        });
}

// One row per renamed controller: source CC, target CC, remove; "+ Row" adds the first free source.
void RackEditor::NodeView::buildCcRemap()
{
    auto& session = graph.editor.session;
    const auto rows = rackNode::CcRemapNode::parse(session.rackNodeText(graph.rack.id, node.id, "map")).value_or(std::vector<rackNode::CcRemapNode::Row> {});
    const auto commit = [this](std::vector<rackNode::CcRemapNode::Row> next)
    {
        graph.editor.changed(graph.editor.session.setRackNodeText(graph.rack.id, node.id, "map", rackNode::CcRemapNode::format(next)));
    };
    const auto ccLabel = [this](int cc, const juce::String& title, const juce::String& tip)
    {
        auto label = std::make_unique<juce::Label>();
        label->setTitle(title);
        label->setTooltip(tip);
        label->setEditable(false, true, false);
        label->setJustificationType(juce::Justification::centred);
        label->setFont(style::font(style::metrics::small));
        label->setColour(juce::Label::backgroundColourId, palette::canvas);
        label->setText("CC" + juce::String(cc), juce::dontSendNotification);
        addAndMakeVisible(*label);
        auto* raw = label.get();
        controls.push_back(std::move(label));
        return raw;
    };
    for (size_t i = 0; i < rows.size(); ++i)
    {
        const auto row = juce::String(static_cast<int>(i) + 1);
        auto* from = ccLabel(rows[i].first, "Row " + row + " source", "The controller that arrives; double-click to type (0-127). A source appears in one row only");
        auto* to = ccLabel(rows[i].second, "Row " + row + " target", "The controller it becomes, value unchanged; double-click to type (0-127)");
        for (int side = 0; side < 2; ++side)
        {
            auto* label = side == 0 ? from : to;
            label->onTextChange = [this, rows, i, side, label, commit]
            {
                const auto digits = label->getText().retainCharacters("0123456789");
                if (digits.isEmpty() || digits.getIntValue() > 127)
                {
                    graph.editor.changed(juce::Result::fail("Type a controller number from 0 to 127."));
                    return;
                }
                auto next = rows;
                (side == 0 ? next[i].first : next[i].second) = digits.getIntValue();
                commit(next);
            };
        }
        action(juce::String::fromUTF8("×"), [rows, i, commit]
        {
            auto next = rows;
            next.erase(next.begin() + static_cast<std::ptrdiff_t>(i));
            commit(next);
        }).setTitle("Remove row " + row);
        remapRows.push_back({ from, to });
    }
    action("+ Row", [rows, commit]
    {
        auto next = rows;
        int free = 1;
        while (free < 128 && std::any_of(next.begin(), next.end(), [free](const auto& r) { return r.first == free; })) ++free;
        if (free < 128) next.push_back({ free, free });
        commit(next);
    }).setTitle("Add CC row");
}

void RackEditor::NodeView::showParamsMenu()
{
    auto& session = graph.editor.session;
    const auto all = session.rackParameters(graph.rack.id, node.id);
    juce::PopupMenu menu;
    menu.addSectionHeader("Show as knobs");
    // shortcut: the first 300 parameters only; a searchable list if plugins with more ever need it.
    for (int i = 0; i < static_cast<int>(std::min<size_t>(all.size(), 300)); ++i)
        menu.addItem(i + 1, all[(size_t) i].name, true, node.exposed.contains(all[(size_t) i].id));
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&params),
        [safe = juce::Component::SafePointer<RackEditor>(&graph.editor), rack = graph.rack.id, id = node.id, all, exposed = node.exposed](int choice)
        {
            if (safe == nullptr || choice <= 0) return;
            auto next = exposed;
            const auto& picked = all[(size_t) choice - 1].id;
            if (next.contains(picked)) next.removeString(picked); else next.add(picked);
            safe->changed(safe->session.setExposedParameters(rack, id, next));
        });
}

// In map mode every mappable control takes the click (the node maps it); outside it a mapped
// control ignores drags, since its value now comes from its macro.
void RackEditor::NodeView::applyMapState()
{
    const bool mapping = graph.mapping();
    for (auto& control : sliders)
    {
        const bool mapped = graph.mappingFor(node.id, control.key).first != nullptr;
        control.slider->setInterceptsMouseClicks(!mapping && !mapped, false);
    }
    for (size_t i = 0; i < splitFields.size(); ++i)
        splitFields[i]->setInterceptsMouseClicks(!mapping && graph.mappingFor(node.id, fieldKeys[(int) i]).first == nullptr, false);
    if (display) display->setInterceptsMouseClicks(!mapping, false);
    if (midiDisplay) midiDisplay->setInterceptsMouseClicks(!mapping, false);
    power.setInterceptsMouseClicks(!mapping && graph.mappingFor(node.id, ProjectSession::nodePower).first == nullptr, false);
}

juce::String RackEditor::NodeView::controlAt(juce::Point<int> point) const
{
    for (auto& control : sliders)
        if (control.key.isNotEmpty() && control.slider->isVisible() && control.slider->getBounds().expanded(3).contains(point)) return control.key;
    for (size_t i = 0; i < splitFields.size(); ++i)
        if (splitFields[i]->getBounds().contains(point)) return fieldKeys[(int) i];
    if (power.isVisible() && power.getBounds().expanded(2).contains(point)) return ProjectSession::nodePower;
    return {};
}

void RackEditor::NodeView::paintOverChildren(juce::Graphics& g)
{
    // Mapped: a solid accent edge and an arc spanning the mapped range. Mappable in map mode: dashed.
    const bool mapping = graph.mapping();
    const auto mark = [&](juce::Rectangle<float> area, const juce::String& key, bool rotary)
    {
        const auto [macro, entry] = graph.mappingFor(node.id, key);
        if (entry != nullptr)
        {
            g.setColour(palette::accent);
            g.drawRoundedRectangle(area.expanded(2.0f), 3.0f, 1.0f);
            if (rotary)
            {
                const auto start = juce::MathConstants<float>::pi * 1.2f, span = juce::MathConstants<float>::pi * 1.6f;
                const auto from = start + span * static_cast<float>(entry->at0), to = start + span * static_cast<float>(entry->at100);
                juce::Path arc;
                const auto radius = std::min(area.getWidth(), area.getHeight()) * 0.5f + 2.0f;
                arc.addCentredArc(area.getCentreX(), area.getCentreY(), radius, radius, 0.0f, std::min(from, to), std::max(from, to), true);
                g.strokePath(arc, juce::PathStrokeType(2.0f));
            }
            else
            {
                const auto x0 = area.getX() + area.getWidth() * static_cast<float>(std::min(entry->at0, entry->at100));
                const auto x1 = area.getX() + area.getWidth() * static_cast<float>(std::max(entry->at0, entry->at100));
                g.fillRect(juce::Rectangle<float>(x0, area.getBottom() + 1.0f, std::max(1.0f, x1 - x0), 2.0f));
            }
        }
        else if (mapping)
        {
            juce::Path edge;
            edge.addRoundedRectangle(area.expanded(2.0f), 3.0f);
            juce::Path dashed;
            const float dashes[] { 3.0f, 2.0f };
            juce::PathStrokeType(1.0f).createDashedStroke(dashed, edge, dashes, 2);
            g.setColour(palette::accent);
            g.fillPath(dashed);
        }
    };
    for (auto& control : sliders)
        if (control.key.isNotEmpty() && control.slider->isVisible())
            mark(control.slider->getBounds().toFloat(), control.key, control.slider->getSliderStyle() != juce::Slider::LinearHorizontal);
    for (size_t i = 0; i < splitFields.size(); ++i)
        mark(splitFields[i]->getBounds().toFloat(), fieldKeys[(int) i], false);
    if (power.isVisible()) mark(power.getBounds().toFloat(), ProjectSession::nodePower, false);
    // D59.4: modulated controls show their swing; while a mod pin is dragged, valid drops are dashed.
    auto& session = graph.editor.session;
    const auto source = graph.editor.modDragSource;
    for (auto& control : sliders)
    {
        const auto area = control.slider->getBounds().toFloat();
        if (const auto view = session.modulationView(graph.rack.id, node.id, control.key))
        {
            if (control.slider->getSliderStyle() == juce::Slider::LinearHorizontal)
            {
                g.setColour(palette::modulation);
                g.fillRect(juce::Rectangle<float>(area.getX() + area.getWidth() * static_cast<float>(view->low), area.getBottom() + 4.0f,
                                                  std::max(1.0f, area.getWidth() * static_cast<float>(view->high - view->low)), 2.0f));
                g.setColour(palette::text);
                g.fillEllipse(juce::Rectangle<float>(5.0f, 5.0f).withCentre({ area.getX() + area.getWidth() * static_cast<float>(view->live), area.getBottom() + 5.0f }));
            }
            else paintModulationRing(g, area, *view, graph.mappingFor(node.id, control.key).first != nullptr ? 6.0f : 3.0f);
        }
        if (source.isNotEmpty() && control.key.isNotEmpty() && control.slider->isVisible() && control.slider->isEnabled()
            && session.canModulate(graph.rack.id, source, node.id, control.key)) paintDropEdge(g, area);
    }
    if (source.isNotEmpty())
        for (size_t i = 0; i < splitFields.size(); ++i)
            if (splitFields[i]->isVisible() && splitFields[i]->isEnabled() && session.canModulate(graph.rack.id, source, node.id, fieldKeys[(int) i]))
                paintDropEdge(g, splitFields[i]->getBounds().toFloat());
    // Board 9: the LFO's shapes are glyphs (the name is the tooltip), drawn in an 18 x 12 box on each segment.
    if (node.type == rackNode::lfoType && !foldedView)
    {
        static const char* glyphs[] { "M1 6 C 4 -1, 6 -1, 9 6 S 14 13, 17 6", "M1 10 L5 2 L13 10 L17 2", "M1 10 L9 2 V10 L17 2",
                                      "M1 2 L9 10 V2 L17 10", "M1 10 V2 H9 V10 H17 V2", "M1 8 H5 V3 H9 V9 H13 V5 H17",
                                      "M1 8 C 4 8, 4 3, 7 3 S 11 9, 13 8 S 16 4, 17 4", "M2 10 L6 3 L10 7 L16 2" };
        for (auto& entry : settings)
            if (entry.key == "shape" && juce::isPositiveAndBelow(entry.segment, 8))
            {
                auto path = juce::Drawable::parseSVGPath(glyphs[entry.segment]);
                const auto box = entry.button->getBounds().toFloat().withSizeKeepingCentre(18.0f, 12.0f);
                path.applyTransform(juce::AffineTransform::translation(box.getX(), box.getY()));
                g.setColour(palette::text);
                g.strokePath(path, juce::PathStrokeType(1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
    }
}

// D128: the Library button names what the node was loaded from; the chip says when that library is gone or has changed.
void RackEditor::NodeView::syncLibrary()
{
    if (libraryButton == nullptr) return;
    auto& session = graph.editor.session;
    const auto link = session.articulationLibraryLink(graph.rack.id, node.id);
    const auto arrow = juce::String::fromUTF8(" \xe2\x96\xbe");
    const auto text = "Library: " + (link ? link->name : juce::String("None")) + arrow;
    if (libraryButton->getButtonText() != text) libraryButton->setButtonText(text);
    const auto binding = graph.editor.shortcutFor ? graph.editor.shortcutFor(command::openArticulationLibraries) : juce::String();
    librarySettings->setTooltip(juce::String::fromUTF8("Settings: Articulation Libraries\xe2\x80\xa6")
                                + (binding.isEmpty() ? juce::String() : " (" + binding + ")"));
    if (measureButton != nullptr)
    {
        juce::String reason;
        const bool can = session.canMeasureLevels(graph.rack.id, node.id, &reason);
        measureButton->setEnabled(can);
        const auto binding = graph.editor.shortcutFor ? graph.editor.shortcutFor(command::measureArticulationLevels) : juce::String();
        measureButton->setTooltip((can ? juce::String("Measure how loud each articulation plays through the instrument, to even them out (Write Dynamics)") : reason)
                                  + (binding.isEmpty() ? juce::String() : " (" + binding + ")"));
    }
    auto state = LibraryChip::none;
    if (link)
    {
        const auto* found = graph.editor.settingsLibrary(link->name);
        if (found == nullptr) state = LibraryChip::missing;
        else if (link->embedded && !(*found == *link->embedded)) state = LibraryChip::changed;
    }
    if (state == libraryChipState && libraryChip->isVisible() == (state != LibraryChip::none)) return;
    libraryChipState = state;
    libraryChip->setVisible(state != LibraryChip::none);
    libraryChip->setButtonText(state == LibraryChip::missing ? juce::String::fromUTF8("Library missing \xc2\xb7 Import\xe2\x80\xa6")
                             : state == LibraryChip::changed ? juce::String::fromUTF8("Library changed \xc2\xb7 Update") : juce::String());
    libraryChip->setColour(juce::TextButton::textColourOffId, state == LibraryChip::missing ? style::colours::danger : style::colours::accent);
    const auto update = graph.editor.shortcutFor ? graph.editor.shortcutFor(command::updateArticulationLibrary) : juce::String();
    libraryChip->setTooltip(state == LibraryChip::missing ? juce::String("No library with this name is in Settings; the rows keep working. Import it to follow it again")
                            : "The library in Settings differs from the copy saved in this project. Update reloads the rows from it"
                                  + (update.isEmpty() ? juce::String() : " (" + update + ")"));
    layoutMidi();
}

void RackEditor::NodeView::showLibraryMenu()
{
    auto& editor = graph.editor;
    auto* store = editor.libraries ? editor.libraries() : nullptr;
    if (store != nullptr) store->refresh();
    const auto link = editor.session.articulationLibraryLink(graph.rack.id, node.id);
    juce::PopupMenu menu;
    {
        juce::PopupMenu::Item none("None");
        none.itemID = 1;
        none.isTicked = !link;
        none.shortcutKeyDescription = editor.shortcutFor ? editor.shortcutFor(command::clearArticulationLibrary) : juce::String();
        menu.addItem(std::move(none));
    }
    menu.addSeparator();
    std::vector<composer::articulationmap::Map> maps;
    if (store != nullptr)
        for (const auto& entry : store->entries())
            if (entry.result.map) maps.push_back(*entry.result.map);
    for (size_t i = 0; i < maps.size(); ++i)
        menu.addItem(100 + static_cast<int>(i), maps[i].library, true, link && link->name == maps[i].library);
    if (!maps.empty()) menu.addSeparator();
    menu.addItem(2, juce::String::fromUTF8("Import Library\xe2\x80\xa6"));
    {
        // D128: the Settings page itself, one click from the node (the command is also in Actions and Commands search).
        juce::PopupMenu::Item settings(juce::String::fromUTF8("Articulation Libraries Settings\xe2\x80\xa6"));
        settings.itemID = 3;
        settings.shortcutKeyDescription = editor.shortcutFor ? editor.shortcutFor(command::openArticulationLibraries) : juce::String();
        menu.addItem(std::move(settings));
    }
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(libraryButton),
        [safe = juce::Component::SafePointer<RackEditor>(&editor), rack = graph.rack.id, id = node.id, maps](int choice)
        {
            if (safe == nullptr || choice == 0) return;
            if (choice == 1) safe->changed(safe->session.unloadArticulationLibrary(rack, id));
            else if (choice == 2 || choice == 3) { if (safe->invokeCommand) safe->invokeCommand(command::openArticulationLibraries); }
            else if (choice >= 100 && choice - 100 < static_cast<int>(maps.size())) safe->loadArticulationLibrary(rack, id, maps[static_cast<size_t>(choice - 100)]);
        });
}

void RackEditor::NodeView::libraryChipClicked()
{
    auto& editor = graph.editor;
    const auto command = libraryChipState == LibraryChip::missing ? command::openArticulationLibraries : command::updateArticulationLibrary;
    editor.select(graph.rack.id, { node.id }, {});
    if (editor.invokeCommand) editor.invokeCommand(command);
}

void RackEditor::NodeView::syncActive()
{
    if (activeButton == nullptr) return;
    auto& session = graph.editor.session;
    const int playing = session.rackPlayingArticulation(graph.rack.id, node.id);
    const auto text = "Active: " + session.rackNodeText(graph.rack.id, node.id, "name" + juce::String(std::max(0, playing) + 1));
    if (activeButton->getButtonText() != text) activeButton->setButtonText(text);
}

void RackEditor::NodeView::sync()
{
    auto& session = graph.editor.session;
    for (auto& control : sliders)
    {
        if (!control.slider->isMouseButtonDown())
            control.slider->setValue(control.step ? control.step()
                                     : control.normalised ? session.rackParameterNormalised(graph.rack.id, node.id, control.key)
                                                          : session.rackNodeValue(graph.rack.id, node.id, control.key), juce::dontSendNotification);
        if (control.value != nullptr && !control.value->isBeingEdited())
            control.value->setText(control.slider->getTextFromValue(control.slider->getValue()), juce::dontSendNotification);
    }
    for (auto& row : targetRows)
        for (const auto& m : graph.mods)
            if (Graph::sameCable(m, row.modulation)) { row.modulation = m; row.amount->show(m.amount); }
    applyMapState();
    for (auto& control : controls)
        if (auto* button = dynamic_cast<juce::TextButton*>(control.get()); button != nullptr && button->getTitle().startsWith("Invert"))
            button->setToggleState(session.rackNodeValue(graph.rack.id, node.id,
                button->getTitle().contains("left") ? "invertLeft" : "invertRight") != 0.0, juce::dontSendNotification);
    for (size_t i = 0; i < splitFields.size(); ++i)
        if (!splitFields[i]->isBeingEdited())
        {
            const auto key = fieldKeys[(int) i];
            const auto value = session.rackNodeValue(graph.rack.id, node.id, key);
            // D128: a row that advances by velocity zone shows "by vel." and lists the zones in its tooltip.
            const auto zones = node.type == rackNode::articulationType && key.startsWith("advance")
                                   ? session.rackNodeText(graph.rack.id, node.id, "velzones" + key.fromFirstOccurrenceOf("advance", false, false)) : juce::String();
            if (zones.isNotEmpty())
            {
                splitFields[i]->setText("by vel.", juce::dontSendNotification);
                splitFields[i]->setTooltip("Advance by velocity (low-high:ms), from the library: " + zones + ". Type a value to use one advance for every velocity");
                continue;
            }
            splitFields[i]->setText(node.type == rackNode::crossoverType ? hertzText(value) : session.rackValueText(graph.rack.id, node.id, key, value),
                                    juce::dontSendNotification);
        }
    for (size_t i = 0; i < textFields.size(); ++i)
        if (!textFields[i]->isBeingEdited())
            textFields[i]->setText(session.rackNodeText(graph.rack.id, node.id, textKeys[(int) i]), juce::dontSendNotification);
    for (size_t r = 0; r < skipFirstButtons.size() && r * 3 + 2 < textFields.size(); ++r)
    {
        const auto link = session.articulationRowLink(graph.rack.id, node.id, static_cast<int>(r));
        auto& name = *textFields[r * 3 + 2];
        name.setTooltip((link.isEmpty() ? juce::String("Not linked to an articulation") : "Linked to " + link.substring(0, 1).toUpperCase() + link.substring(1))
                        + ". Right-click to change the link; double-click to rename");
        name.setDescription(name.getTooltip());
    }
    for (size_t r = 0; r < skipFirstButtons.size(); ++r)
    {
        auto& button = *skipFirstButtons[r];
        button.setToggleState(session.rackNodeValue(graph.rack.id, node.id, "skipFirst" + juce::String(static_cast<int>(r) + 1)) != 0,
                              juce::dontSendNotification);
        const auto binding = graph.editor.shortcutFor ? graph.editor.shortcutFor(command::articulationSkipFirst1 + static_cast<int>(r)) : juce::String();
        const auto tip = "Keep phrase starts on time; apply Advance only to overlapping notes on the same channel and articulation."
            + (binding.isEmpty() ? juce::String() : " (" + binding + ")");
        button.setTooltip(tip); button.setDescription(tip);
    }
    for (size_t r = 0; r < colourButtons.size(); ++r)
    {
        auto& button = *colourButtons[r];
        button.setColour(juce::TextButton::buttonColourId, session.articulationColour(graph.rack.id, node.id, node.outputs[r].via));
        const auto shortcut = [&](int id) { return graph.editor.shortcutFor ? graph.editor.shortcutFor(id) : juce::String(); };
        const auto choose = shortcut(command::articulationColour1 + static_cast<int>(r));
        const auto reset = shortcut(command::articulationResetColour1 + static_cast<int>(r));
        const auto tip = "Choose articulation colour" + (choose.isEmpty() ? juce::String() : " (" + choose + ")")
            + "; right-click: Use track colour" + (reset.isEmpty() ? juce::String() : " (" + reset + ")");
        button.setTooltip(tip); button.setDescription(tip);
    }
    syncActive();
    syncLibrary();
    if (display) display->repaint();
    if (midiDisplay) midiDisplay->repaint();
    syncSettings();
    if (node.modulator) syncModulator();
    // D59.3b: strum spreads the notes of one stroke, so it only means something with chords.
    if (node.type == rackNode::arpeggiatorType)
    {
        const bool notes = juce::roundToInt(session.rackNodeValue(graph.rack.id, node.id, "mode")) == rackNode::ArpeggiatorNode::notes;
        for (auto& control : sliders)
            if (control.key == "strum") control.slider->setEnabled(!notes);
        // The order only shapes Notes mode.
        if (auto* order = titledControl("Order")) order->setEnabled(notes);
    }
    if (!isEnd(node))
    {
        const bool bypassed = session.rackParameterNormalised(graph.rack.id, node.id, ProjectSession::nodePower) < 0.5;
        if (bypassed != node.bypassed)
        {
            node.bypassed = bypassed;
            power.setToggleState(!bypassed, juce::dontSendNotification);
            setAlpha(bypassed ? 0.6f : 1.0f);
            graph.repaint();
        }
    }
    repaint();
}

juce::Slider& RackEditor::NodeView::knob(const juce::String& key, const juce::String& title, double low, double high, double fallback, bool normalised)
{
    auto slider = std::make_unique<juce::Slider>(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox);
    auto& session = graph.editor.session;
    slider->setTitle(title);
    slider->setRange(low, high, 0.0);
    // Every readout carries its unit and a sensible precision: dB to a tenth, pan and percent whole.
    if (normalised)
        slider->textFromValueFunction = [&session, rack = graph.rack.id, id = node.id, key](double v)
        { return session.rackParameterText(rack, id, key, v); };
    else if (rackNode::isMidiType(node.type) || node.modulator)
        slider->textFromValueFunction = [&session, rack = graph.rack.id, id = node.id, key](double v) { return session.rackValueText(rack, id, key, v); };
    else if (key == "gain") slider->textFromValueFunction = [](double v) { return juce::String(v, 1) + " dB"; };
    else if (key == "pan")
        slider->textFromValueFunction = [](double v)
        { const int amount = juce::roundToInt(std::abs(v) * 100.0); return amount == 0 ? juce::String("C") : (v < 0 ? "L " : "R ") + juce::String(amount); };
    else slider->textFromValueFunction = [](double v) { return juce::String(juce::roundToInt(v * 100.0)) + " %"; };
    slider->setValue(normalised ? session.rackParameterNormalised(graph.rack.id, node.id, key) : session.rackNodeValue(graph.rack.id, node.id, key),
                     juce::dontSendNotification);
    slider->setDoubleClickReturnValue(!normalised, fallback);
    slider->setColour(juce::Slider::rotarySliderFillColourId, palette::surface); // darker than the node, as on the boards
    // Caption and value are drawn under every node knob: no value popup or tooltip repeating them.
    slider->onDragStart = [this, title] { graph.editor.session.beginChannelGesture("Rack node " + title); };
    slider->onDragEnd = [this] { graph.editor.session.endChannelGesture(); graph.editor.changed(juce::Result::ok()); };
    slider->onValueChange = [this, key, normalised, raw = slider.get()]
    {
        auto& owner = graph.editor.session;
        const auto result = normalised ? owner.setRackParameterNormalised(graph.rack.id, node.id, key, raw->getValue())
                                       : owner.setRackNodeValue(graph.rack.id, node.id, key, raw->getValue());
        if (result.failed() && graph.editor.onResult) graph.editor.onResult(result);
        for (auto& control : sliders)
            if (control.slider == raw && control.value != nullptr) control.value->setText(raw->getTextFromValue(raw->getValue()), juce::dontSendNotification);
        repaint();
    };
    addAndMakeVisible(*slider);
    auto* raw = slider.get();
    controls.push_back(std::move(slider));
    juce::Label* line = nullptr;
    if (node.modulator)
        line = valueLine(*raw, title, [this, key](const juce::String& text)
        {
            auto& owner = graph.editor.session;
            const auto parsed = owner.parseRackParameter(graph.rack.id, node.id, key, text);
            graph.editor.changed(parsed ? owner.setRackParameterNormalised(graph.rack.id, node.id, key, *parsed)
                                        : juce::Result::fail("Type a value such as \"2.5 Hz\" or \"-18 dB\"."));
        });
    sliders.push_back({ raw, key, title, normalised, line });
    return *raw;
}

// D59.4: on a modulator a knob's one readout is the value under it, typed into on double-click; no popup beside it.
juce::Label* RackEditor::NodeView::valueLine(juce::Slider& slider, const juce::String& title, std::function<void(const juce::String&)> commit)
{
    slider.setPopupDisplayEnabled(false, false, nullptr);
    auto line = std::make_unique<juce::Label>();
    line->setTitle(title + " value");
    line->setTooltip(title + ": double-click to type a value");
    line->setEditable(false, true, false);
    line->setJustificationType(juce::Justification::centred);
    line->setFont(style::font(style::metrics::small));
    line->setColour(juce::Label::textColourId, palette::text);
    line->setBorderSize({});
    line->setText(slider.getTextFromValue(slider.getValue()), juce::dontSendNotification);
    line->onTextChange = [commit, raw = line.get()] { commit(raw->getText()); };
    auto* result = line.get();
    addAndMakeVisible(*line);
    controls.push_back(std::move(line));
    return result;
}

// Board 9: a knob over a setting's options (Lookahead's tenths, a synced rate's note values); one undo step per drag.
juce::Slider& RackEditor::NodeView::stepKnob(const juce::String& title, const juce::StringArray& labels, int fallback,
                                             std::function<int()> read, std::function<juce::Result(int)> write)
{
    auto slider = std::make_unique<juce::Slider>(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox);
    auto* raw = slider.get();
    slider->setTitle(title);
    slider->setRange(0, std::max(1, labels.size() - 1), 1);
    slider->textFromValueFunction = [labels](double v) { return labels[juce::jlimit(0, labels.size() - 1, juce::roundToInt(v))]; };
    slider->setValue(read(), juce::dontSendNotification);
    slider->setDoubleClickReturnValue(true, fallback);
    slider->setColour(juce::Slider::rotarySliderFillColourId, palette::surface);
    // Caption and value are drawn under every node knob: no value popup or tooltip repeating them.
    slider->onDragStart = [this, title] { graph.editor.session.beginChannelGesture("Rack node " + title); };
    slider->onDragEnd = [this] { graph.editor.session.endChannelGesture(); graph.editor.changed(juce::Result::ok()); };
    slider->onValueChange = [this, title, read, write, raw]
    {
        const int index = juce::roundToInt(raw->getValue());
        if (index == read()) return;
        auto& owner = graph.editor.session;
        // A drag is already one gesture; a click, wheel or double-click is one of its own.
        const bool dragging = raw->isMouseButtonDown();
        if (!dragging) owner.beginChannelGesture("Rack node " + title);
        const auto result = write(index);
        if (!dragging) owner.endChannelGesture();
        if (result.failed() && graph.editor.onResult) graph.editor.onResult(result);
        for (auto& control : sliders)
            if (control.slider == raw && control.value != nullptr) control.value->setText(raw->getTextFromValue(raw->getValue()), juce::dontSendNotification);
        if (!dragging) graph.editor.changed(juce::Result::ok());
        else repaint();
    };
    addAndMakeVisible(*slider);
    controls.push_back(std::move(slider));
    juce::Label* line = nullptr;
    if (node.modulator)
        line = valueLine(*raw, title, [this, labels, raw](const juce::String& text)
        {
            // A typed value picks the option it names ("1/8 T", "2.5 ms", or "2.5" for a time).
            const auto squeeze = [](const juce::String& t) { return t.removeCharacters(" ").toLowerCase(); };
            const auto wanted = squeeze(text);
            int found = -1;
            for (int i = 0; i < labels.size() && found < 0; ++i)
                if (squeeze(labels[i]) == wanted) found = i;
            // A time typed as a number takes the nearest step ("4" is 4.0 ms).
            const auto number = wanted.upToFirstOccurrenceOf("ms", false, false);
            if (found < 0 && number.isNotEmpty() && number.containsOnly("0123456789."))
            {
                double nearest = 1.0e9;
                for (int i = 0; i < labels.size(); ++i)
                    if (squeeze(labels[i]).endsWith("ms") && std::abs(labels[i].getDoubleValue() - number.getDoubleValue()) < nearest)
                    { nearest = std::abs(labels[i].getDoubleValue() - number.getDoubleValue()); found = i; }
            }
            if (found < 0) { graph.editor.changed(juce::Result::fail("Type one of the values, such as \"" + labels[0] + "\".")); return; }
            raw->setValue(found, juce::sendNotificationSync);
        });
    sliders.push_back({ raw, {}, title, false, line, read });
    return *raw;
}

// Board 9: the synced rate as one knob over the note values and their triplet and dotted forms.
juce::Slider& RackEditor::NodeView::feelKnob(const juce::String& title, const juce::StringArray& names, double (*length)(int), int fallbackIndex)
{
    const auto steps = feelSteps(names.size(), length);
    int fallback = 0;
    for (size_t i = 0; i < steps.size(); ++i) if (steps[i] == std::pair { fallbackIndex, 0 }) fallback = static_cast<int>(i);
    const auto read = [this, steps]
    {
        auto& session = graph.editor.session;
        const std::pair current { juce::roundToInt(session.rackNodeValue(graph.rack.id, node.id, rateKey())),
                                  juce::roundToInt(session.rackNodeValue(graph.rack.id, node.id, "feel")) };
        for (size_t i = 0; i < steps.size(); ++i) if (steps[i] == current) return static_cast<int>(i);
        return 0;
    };
    return stepKnob(title, feelLabels(steps, names), fallback, read, [this, steps](int index)
    {
        auto& session = graph.editor.session;
        const auto [rate, feel] = steps[(size_t) juce::jlimit(0, static_cast<int>(steps.size()) - 1, index)];
        const auto result = session.setRackNodeValue(graph.rack.id, node.id, rateKey(), rate);
        return result.failed() ? result : session.setRackNodeValue(graph.rack.id, node.id, "feel", feel);
    });
}

void RackEditor::NodeView::resized()
{
    power.setBounds(4, 3, 16, 16);
    foldButton.setBounds(getWidth() - 20, 3, 16, 16);
    if (foldedView)
    {
        modulatedChip.setBounds(std::min(24 + foldedNameWidth(node) + 4, getWidth() - 42), 5, 18, 12);
        return;
    }
    if (node.type == rackNode::gainType && sliders.size() == 3)
    {
        const auto body = getLocalBounds().withTrimmedTop(26).reduced(34, 4);
        sliders[0].slider->setBounds(body.getX(), body.getY(), body.getWidth(), 22);
        sliders[1].slider->setBounds(body.getX(), body.getY() + 36, nodeKnob, nodeKnob);
        sliders[2].slider->setBounds(body.getX() + 48, body.getY() + 36, nodeKnob, nodeKnob);
        for (auto& control : controls)
            if (auto* button = dynamic_cast<juce::TextButton*>(control.get()))
                button->setBounds(body.getRight() - (button->getTitle().contains("left") ? 64 : 30), body.getY() + 42, 28, 20);
    }
    else if (node.type == rackNode::crossoverType && display)
    {
        // The display keeps clear of the input label on the left and the band labels on the right.
        const auto body = getLocalBounds().withTrimmedTop(24).withTrimmedLeft(30).withTrimmedRight(60).withTrimmedBottom(6);
        display->setBounds(body.withHeight(body.getHeight() - 28));
        int x = body.getX();
        for (auto& control : controls)
            if (auto* button = dynamic_cast<juce::TextButton*>(control.get()))
            {
                button->setBounds(x, body.getBottom() - 22, 22, 20);
                x += 24;
            }
        x += 6;
        const int fieldWidth = splitFields.empty() ? 0 : std::min(62, (body.getRight() - x) / static_cast<int>(splitFields.size()) - 4);
        for (auto& field : splitFields)
        {
            field->setBounds(x, body.getBottom() - 22, fieldWidth, 20);
            x += fieldWidth + 4;
        }
    }
    else if (node.type == rackNode::mixType && !sliders.empty())
        sliders[0].slider->setBounds(getWidth() / 2 - nodeKnob / 2, 30, nodeKnob, nodeKnob);
    else if (rackNode::isMidiType(node.type))
        layoutMidi();
    else if (node.modulator)
        layoutModulator();
    // D59.4: value lines under a modulator's knobs, its target rows at the bottom, "~" chips on modulated controls.
    for (auto& control : sliders)
        if (control.value != nullptr)
            control.value->setBounds(control.slider->getX() - 12, control.slider->getBottom() + 12, control.slider->getWidth() + 24, 12);
    int rowY = getHeight() - 6 - static_cast<int>(targetRows.size()) * 18;
    for (auto& row : targetRows)
    {
        auto line = juce::Rectangle<int>(node.type == rackNode::lfoType ? 42 : 66, rowY, getWidth() - (node.type == rackNode::lfoType ? 42 : 66) - 46, 16);
        row.remove->setBounds(line.removeFromRight(18));
        row.edit->setBounds(line.removeFromRight(18));
        line.removeFromRight(4);
        row.amount->setBounds(line.removeFromRight(48));
        line.removeFromRight(6);
        row.name->setBounds(line);
        rowY += 18;
    }
    // The chip sits on the knob's bottom, in the gap of its sweep where no arc or pointer goes (a
    // fader's right end), so it never covers a caption or the arc's ends.
    for (auto& [chip, key] : modChips)
        for (auto& control : sliders)
            if (control.key == key)
            {
                const auto b = control.slider->getBounds();
                if (control.slider->getSliderStyle() == juce::Slider::LinearHorizontal)
                    chip->setBounds(b.getRight() + 2, b.getCentreY() - 7, 14, 14);
                else
                    chip->setBounds(b.getCentreX() - 7, b.getBottom() - 12, 14, 12);
                chip->setVisible(control.slider->isVisible());
            }
    if (node.missing && !controls.empty()) controls.front()->setBounds(8, getHeight() - 28, 76, 20);
    if (node.type == rackNode::linkType && !controls.empty()) controls.front()->setBounds(64, 62, 62, 22);
    if (node.plugin)
    {
        params.setBounds(getWidth() - 84, 3, 60, 16);
        const int step = getWidth() / exposedPerRow;
        for (size_t i = 0; i < sliders.size(); ++i)
        {
            const int row = static_cast<int>(i) / exposedPerRow, column = static_cast<int>(i) % exposedPerRow;
            sliders[i].slider->setBounds(column * step + (step - nodeKnob) / 2, pluginBody + row * exposedRow, nodeKnob, nodeKnob);
        }
    }
}

// D59.3a: every MIDI node keeps its body between the pin label columns (MIDI in left, zones right).
void RackEditor::NodeView::layoutMidi()
{
    auto body = getLocalBounds().withTrimmedTop(26).withTrimmedBottom(6).withTrimmedLeft(42)
                    .withTrimmedRight(node.type == rackNode::articulationType ? 66 : rackNode::isSplitType(node.type) ? 52 : 42);
    const auto buttons = [&](juce::Rectangle<int> row, const std::vector<juce::Component*>& items, int gapX = 4)
    {
        if (items.empty()) return;
        const int width = (row.getWidth() - gapX * (static_cast<int>(items.size()) - 1)) / static_cast<int>(items.size());
        for (auto* item : items) { item->setBounds(row.removeFromLeft(width)); row.removeFromLeft(gapX); }
    };
    std::vector<juce::Component*> settingButtons;
    for (auto& entry : settings) settingButtons.push_back(entry.button);
    std::vector<juce::Component*> fieldViews;
    for (auto& f : splitFields) fieldViews.push_back(f.get());
    if (node.type == rackNode::keySplitType)
    {
        midiDisplay->setBounds(body.removeFromTop(64));
        body.removeFromTop(6);
        auto row = body.removeFromTop(20);
        row.removeFromLeft(38); // "Zones", painted
        for (int i = 0; i < 2 && i < static_cast<int>(controls.size()); ++i)
            if (auto* button = dynamic_cast<juce::TextButton*>(controls[(size_t) i].get())) { button->setBounds(row.removeFromLeft(22)); row.removeFromLeft(2); }
        row.removeFromLeft(36); // "Split", painted
        const int width = fieldViews.empty() ? 0 : std::min(44, (row.getWidth() - 4 * static_cast<int>(fieldViews.size())) / static_cast<int>(fieldViews.size()));
        for (auto* f : fieldViews) { f->setBounds(row.removeFromLeft(width)); row.removeFromLeft(4); }
        body.removeFromTop(6);
        auto lower = body.removeFromTop(nodeKnob);
        if (!sliders.empty()) sliders[0].slider->setBounds(lower.removeFromLeft(nodeKnob).translated(12, 0));
        lower.removeFromLeft(40);
        buttons(lower.withSizeKeepingCentre(std::min(lower.getWidth(), 140), 20), settingButtons);
    }
    else if (node.type == rackNode::velocitySplitType)
    {
        midiDisplay->setBounds(body.removeFromTop(36));
        body.removeFromTop(8);
        auto row = body.removeFromTop(20);
        row.removeFromLeft(52); // "Overlap", painted
        for (auto* f : fieldViews) { f->setBounds(row.removeFromLeft(44)); row.removeFromLeft(4); }
        body.removeFromTop(6);
        buttons(body.removeFromTop(20).withWidth(150), settingButtons);
    }
    else if (node.type == rackNode::velocityCurveType || node.type == rackNode::transposeType)
    {
        auto row = body.removeFromTop(nodeKnob + 4).withTrimmedTop(4);
        const int step = node.type == rackNode::velocityCurveType ? row.getWidth() / std::max(1, static_cast<int>(sliders.size())) : nodeKnob + 24;
        for (size_t i = 0; i < sliders.size(); ++i)
            sliders[i].slider->setBounds(row.getX() + static_cast<int>(i) * step + (step - nodeKnob) / 2, row.getY(), nodeKnob, nodeKnob);
        if (node.type == rackNode::transposeType)
        {
            auto side = getLocalBounds().withTrimmedTop(30).withTrimmedRight(42).withTrimmedLeft(42 + step + 8).withHeight(70);
            for (auto* button : settingButtons) { button->setBounds(side.removeFromTop(20)); side.removeFromTop(3); }
        }
    }
    else if (node.type == rackNode::midiFilterType)
    {
        std::vector<juce::Component*> kinds(settingButtons.begin() + 1, settingButtons.end());
        settingButtons.front()->setBounds(body.removeFromTop(20).withWidth(110));
        body.removeFromTop(4);
        buttons(body.removeFromTop(20), { kinds[0], kinds[1] });
        body.removeFromTop(3);
        buttons(body.removeFromTop(20), { kinds[2], kinds[3] });
        body.removeFromTop(6);
        // CC chips, then the "+ CC" field, wrapping as wide as the body.
        std::vector<juce::Component*> chips;
        for (auto& control : controls)
            if (control->getTitle().startsWith("Remove CC")) chips.push_back(control.get());
        if (ccEntry) chips.push_back(ccEntry.get());
        int x = body.getX(), y = body.getY();
        for (auto* chip : chips)
        {
            if (x + 52 > body.getRight()) { x = body.getX(); y += 23; }
            chip->setBounds(x, y, 52, 20);
            x += 56;
        }
    }
    else if (node.type == rackNode::channelType)
        for (auto* button : settingButtons) { button->setBounds(body.removeFromTop(20)); body.removeFromTop(4); }
    else if (node.type == rackNode::articulationType)
    {
        // Each row beside its output pin: trigger, keyswitch out, name, advance, remove.
        for (size_t r = 0; r < splitFields.size(); ++r)
        {
            auto row = juce::Rectangle<int>(body.getX(), pinsTop(true) + static_cast<int>(r) * pinStep - 4, body.getWidth(), pinStep - 2);
            controls[r]->setBounds(row.removeFromRight(18));
            row.removeFromRight(2);
            textFields[r * 3]->setBounds(row.removeFromLeft(58));
            row.removeFromLeft(4);
            textFields[r * 3 + 1]->setBounds(row.removeFromLeft(sendsWidth(node)));
            row.removeFromLeft(4);
            skipFirstButtons[r]->setBounds(row.removeFromRight(130));
            row.removeFromRight(4);
            splitFields[r]->setBounds(row.removeFromRight(56));
            row.removeFromRight(4);
            colourButtons[r]->setBounds(row.removeFromLeft(24));
            row.removeFromLeft(4);
            textFields[r * 3 + 2]->setBounds(row);
        }
        auto lower = juce::Rectangle<int>(body.getX(), pinsTop(true) + static_cast<int>(splitFields.size()) * pinStep + 4, body.getWidth(), 20);
        controls[splitFields.size()]->setBounds(lower.removeFromLeft(56));
        lower.removeFromLeft(12);
        if (libraryButton != nullptr)
        {
            libraryButton->setBounds(lower.removeFromLeft(std::min(200, lower.getWidth() / 2)));
            lower.removeFromLeft(2);
            librarySettings->setBounds(lower.removeFromLeft(24));
            lower.removeFromLeft(8);
            if (libraryChip != nullptr && libraryChip->isVisible()) { libraryChip->setBounds(lower.removeFromLeft(std::min(170, lower.getWidth() / 2))); lower.removeFromLeft(8); }
        }
        if (measureButton != nullptr) { measureButton->setBounds(lower.removeFromLeft(std::min(78, lower.getWidth() / 3))); lower.removeFromLeft(8); }
        if (activeButton) activeButton->setBounds(lower);
    }
    else if (node.type == rackNode::rangeGuardType)
    {
        midiDisplay->setBounds(body.removeFromTop(34));
        body.removeFromTop(8);
        auto row = body.removeFromTop(20);
        if (!settingButtons.empty()) settingButtons.front()->setBounds(row.removeFromLeft(92));
        row.removeFromLeft(34);
        if (fieldViews.size() == 2)
        {
            fieldViews[0]->setBounds(row.removeFromLeft(40));
            row.removeFromLeft(34);
            fieldViews[1]->setBounds(row.removeFromLeft(40));
        }
    }
    else if (node.type == rackNode::ccRemapType)
    {
        // Rows: source ▸ target ×, then "+ Row".
        int y = body.getY() + 2;
        size_t button = 0;
        std::vector<juce::Component*> buttonsInOrder;
        for (auto& control : controls)
            if (dynamic_cast<juce::TextButton*>(control.get()) != nullptr) buttonsInOrder.push_back(control.get());
        for (auto& [from, to] : remapRows)
        {
            auto row = juce::Rectangle<int>(body.getX(), y, body.getWidth(), 20);
            from->setBounds(row.removeFromLeft(56));
            row.removeFromLeft(18);
            to->setBounds(row.removeFromLeft(56));
            row.removeFromLeft(6);
            if (button < buttonsInOrder.size()) buttonsInOrder[button++]->setBounds(row.removeFromLeft(20));
            y += 22;
        }
        if (button < buttonsInOrder.size()) buttonsInOrder[button]->setBounds(body.getX(), y + 4, 60, 20);
    }
    else if (node.type == rackNode::arpeggiatorType)
    {
        // Board 9: two rows of settings, the knob row, then the steps.
        const auto widthOf = [](juce::TextButton* b)
        { return std::max(22, juce::roundToInt(juce::TextLayout::getStringWidth(style::font(style::metrics::small), b->getButtonText())) + 16); };
        const auto modes = rackNode::ArpeggiatorNode::modeNames();
        auto row = body.removeFromTop(20);
        if (auto* latch = titledControl("Latch")) latch->setBounds(row.removeFromRight(56));
        for (const auto& mode : modes)
            if (auto* b = titledControl("Mode " + mode)) { b->setBounds(row.removeFromLeft(widthOf(b))); row.removeFromLeft(3); }
        body.removeFromTop(8);
        row = body.removeFromTop(20);
        if (auto* order = titledControl("Order")) order->setBounds(row.removeFromLeft(118));
        row.removeFromLeft(4);
        if (auto* ends = titledControl("Ends")) ends->setBounds(row.removeFromLeft(94));
        if (auto* direction = titledControl("Octave direction")) direction->setBounds(row.removeFromRight(58));
        row.removeFromRight(6);
        if (auto* more = titledControl("More octaves")) more->setBounds(row.removeFromRight(22));
        row.removeFromRight(20); // the octave count, painted
        if (auto* fewer = titledControl("Fewer octaves")) fewer->setBounds(row.removeFromRight(22));
        body.removeFromTop(8);
        auto knobs = body.removeFromTop(nodeKnob + 26);
        if (auto* retrigger = titledControl("Retrigger")) retrigger->setBounds(knobs.getRight() - 100, knobs.getY() + 7, 100, 20);
        for (auto& control : sliders) control.slider->setBounds(knobs.removeFromLeft(52).withSizeKeepingCentre(nodeKnob, nodeKnob).withY(knobs.getY()));
        body.removeFromTop(8);
        // Steps − n + over the grid, its key on the right of the same line.
        auto stepsRow = body.removeFromTop(20);
        stepsRow.removeFromLeft(38); // "Steps", painted
        if (auto* fewer = titledControl("Fewer steps")) fewer->setBounds(stepsRow.removeFromLeft(22));
        stepsRow.removeFromLeft(20); // the count, painted
        if (auto* more = titledControl("More steps")) more->setBounds(stepsRow.removeFromLeft(22));
        body.removeFromTop(4);
        if (midiDisplay) midiDisplay->setBounds(body);
    }
}

// D59.4: the modulators' rows, as the "D59.4 · Modulators" board. Pin labels keep their column on the
// left (MIDI, Audio, Sidechain) and on the right (Out, mod); the controls fill the body between.
void RackEditor::NodeView::layoutModulator()
{
    const bool lfo = node.type == rackNode::lfoType, envelope = node.type == rackNode::envelopeType;
    auto body = getLocalBounds().withTrimmedTop(26).withTrimmedBottom(6).withTrimmedLeft(lfo ? 42 : 66).withTrimmedRight(node.outputs.empty() ? 46 : 60);
    const auto font = style::font(style::metrics::small);
    const auto widthOf = [&](juce::TextButton* b) { return std::max(22, juce::roundToInt(juce::TextLayout::getStringWidth(font, b->getButtonText())) + 14); };
    // Buttons sized to their text, wrapping onto new rows; the area loses the rows used.
    const auto chips = [&](juce::Rectangle<int>& area, const std::vector<juce::TextButton*>& items, int indent = 0)
    {
        auto row = area.removeFromTop(20).withTrimmedLeft(indent);
        for (auto* item : items)
        {
            if (item == nullptr) continue;
            const int w = widthOf(item);
            if (w > row.getWidth() && row.getX() > area.getX() + indent) { area.removeFromTop(4); row = area.removeFromTop(20).withTrimmedLeft(indent); }
            item->setBounds(row.removeFromLeft(w));
            row.removeFromLeft(3);
        }
        return row;
    };
    const auto titled = [this](const juce::String& prefix)
    {
        std::vector<juce::TextButton*> found;
        for (auto& entry : settings) if (entry.button->getTitle().startsWith(prefix)) found.push_back(entry.button);
        return found;
    };
    const auto knobs = [&](juce::Rectangle<int> row, int column)
    {
        for (auto& control : sliders)
            control.slider->setBounds(row.removeFromLeft(column).withSizeKeepingCentre(nodeKnob, nodeKnob).withY(row.getY()));
    };
    if (lfo)
    {
        // Board 9: the shape glyphs on the left, Sync | Hz on the right of the same row.
        auto row = body.removeFromTop(20);
        for (auto* sync : { titledControl("Rate free"), titledControl("Rate synced") })
            if (sync != nullptr) { sync->setBounds(row.removeFromRight(widthOf(sync))); row.removeFromRight(3); }
        for (auto* shape : titled("Shape ")) { shape->setBounds(row.removeFromLeft(24)); row.removeFromLeft(2); }
        body.removeFromTop(8);
        if (midiDisplay) midiDisplay->setBounds(body.removeFromTop(64));
        body.removeFromTop(8);
        auto knobRow = body.removeFromTop(nodeKnob + 26);
        auto side = knobRow.removeFromRight(110);
        if (auto* retrigger = titledControl("Retrigger")) retrigger->setBounds(side.removeFromTop(20));
        side.removeFromTop(4);
        if (auto* snap = titledControl("Snap")) snap->setBounds(side.removeFromTop(20));
        // The synced and the free Rate share the first place; the mode shows one of them.
        const auto first = knobRow.removeFromLeft(52).withSizeKeepingCentre(nodeKnob, nodeKnob).withY(knobRow.getY());
        for (auto& control : sliders)
            if (control.step || control.key == "rate") control.slider->setBounds(first);
            else control.slider->setBounds(knobRow.removeFromLeft(52).withSizeKeepingCentre(nodeKnob, nodeKnob).withY(knobRow.getY()));
    }
    else if (envelope)
    {
        auto top = chips(body, titled("Mode "));
        juce::ignoreUnused(top);
        body.removeFromTop(4);
        if (midiDisplay) midiDisplay->setBounds(body.removeFromTop(64));
        body.removeFromTop(6);
        knobs(body.removeFromTop(58), body.getWidth() / std::max(1, static_cast<int>(sliders.size())));
        body.removeFromTop(4);
        auto row = chips(body, titled("Trigger "), 46); // "Trigger", painted
        row.removeFromLeft(5);
        if (auto* retrigger = titledControl("Retrigger")) retrigger->setBounds(row.removeFromRight(70));
    }
    else
    {
        // Board 9: the trigger's own setting on the right of the trigger row, swapped in place.
        auto row = chips(body, titled("Trigger "));
        for (auto* own : { titledControl("Rate"), noteButton })
            if (own != nullptr) own->setBounds(row.withTrimmedLeft(row.getWidth() - widthOf(own) - 10));
        body.removeFromTop(8);
        if (midiDisplay) midiDisplay->setBounds(body.removeFromTop(64));
        body.removeFromTop(8);
        knobs(body.removeFromTop(nodeKnob + 26), 56);
    }
}

void RackEditor::NodeView::syncModulator()
{
    auto& session = graph.editor.session;
    const auto value = [&](const char* key) { return juce::roundToInt(session.rackNodeValue(graph.rack.id, node.id, key)); };
    const auto enable = [this](const juce::String& key, bool on)
    {
        for (auto& control : sliders)
            if (control.key == key)
            {
                control.slider->setEnabled(on);
                if (control.value != nullptr) control.value->setEnabled(on);
            }
        for (size_t i = 0; i < splitFields.size(); ++i) if (fieldKeys[(int) i] == key) splitFields[i]->setEnabled(on);
    };
    if (node.type == rackNode::lfoType)
    {
        const bool synced = value("sync") != 0, custom = value("shape") == rackNode::LfoNode::custom;
        // One Rate knob: the note values when synced, Hz when free. A folded node shows none of them.
        for (auto& control : sliders)
            if (control.step || control.key == "rate")
            {
                const bool shown = !foldedView && (control.step ? synced : !synced);
                control.slider->setVisible(shown);
                if (control.value != nullptr) control.value->setVisible(shown);
            }
        if (auto* snap = titledControl("Snap")) snap->setEnabled(custom);
        if (lfoShape != nullptr) lfoShape->reload();
    }
    else if (node.type == rackNode::envelopeType)
    {
        const int mode = value("mode");
        const bool follow = mode == rackNode::EnvelopeNode::follow;
        enable("hold", mode == rackNode::EnvelopeNode::ahdsr);
        enable("decay", !follow);
        enable("sustain", mode >= rackNode::EnvelopeNode::ads);
        enable("release", follow || mode >= rackNode::EnvelopeNode::adsr);
        enable("threshold", !follow && value("trigger") == rackNode::EnvelopeNode::audio);
        for (auto& entry : settings) if (entry.key == "trigger" || entry.key == "retrigger") entry.button->setEnabled(!follow);

    }
    else if (node.type == rackNode::pumpType)
    {
        // The trigger's own setting swaps in place: Rate on the grid, Note for MIDI, nothing for the sidechain.
        const int trigger = value("trigger"), note = value("note");
        if (auto* rate = titledControl("Rate")) rate->setVisible(!foldedView && trigger == rackNode::PumpNode::grid);
        if (noteButton != nullptr)
        {
            noteButton->setVisible(!foldedView && trigger == rackNode::PumpNode::midiNote);
            noteButton->setButtonText((note < 0 ? juce::String("Note Any") : "Note " + rackNode::noteName(note)) + juce::String::fromUTF8(" ▾"));
        }
    }
}

void RackEditor::NodeView::showNoteMenu()
{
    juce::PopupMenu menu;
    const int current = juce::roundToInt(graph.editor.session.rackNodeValue(graph.rack.id, node.id, "note"));
    menu.addItem(1, "Any note", true, current < 0);
    for (int octave = 0; octave < 11; ++octave)
    {
        juce::PopupMenu notes;
        for (int n = octave * 12; n < std::min(128, octave * 12 + 12); ++n) notes.addItem(n + 2, rackNode::noteName(n), true, n == current);
        menu.addSubMenu(rackNode::noteName(octave * 12) + juce::String::fromUTF8(" – ") + rackNode::noteName(std::min(127, octave * 12 + 11)), notes);
    }
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(noteButton),
        [safe = juce::Component::SafePointer<RackEditor>(&graph.editor), rack = graph.rack.id, id = node.id](int choice)
        {
            if (safe != nullptr && choice > 0) safe->changed(safe->session.setRackNodeValue(rack, id, "note", choice - 2));
        });
}

juce::Rectangle<int> RackEditor::NodeView::controlBounds(const juce::String& key) const
{
    for (auto& control : sliders) if (control.key == key && control.slider->isVisible()) return control.slider->getBounds();
    for (size_t i = 0; i < splitFields.size(); ++i) if (fieldKeys[(int) i] == key && splitFields[i]->isVisible()) return splitFields[i]->getBounds();
    return {};
}

void RackEditor::NodeView::paint(juce::Graphics& g)
{
    const bool selected = graph.editor.focused == graph.rack.id && graph.editor.nodeSelection.contains(node.id);
    const auto area = getLocalBounds().toFloat();
    if (isEnd(node))
    {
        // A rail on the visible edge: a faint band, a divider toward the graph and the pin labels.
        const bool input = node.id == ProjectSession::rackInput;
        g.setColour(palette::canvas.withAlpha(0.85f));
        g.fillRect(area);
        g.setColour(palette::divider);
        g.fillRect(input ? area.getRight() - 1.0f : 0.0f, 0.0f, 1.0f, area.getHeight());
        g.setFont(style::font(style::metrics::small));
        g.setColour(palette::secondary);
        const auto& pins = input ? node.outputs : node.inputs;
        for (size_t i = 0; i < pins.size(); ++i)
        {
            g.setColour(pins[i].sidechain && !graph.sidechainLinked ? palette::disabled : palette::secondary);
            style::drawMenuCaption(g, pins[i].sidechain ? pins[i].name + juce::String::fromUTF8(" ▾") : pins[i].name,
                                   { input ? 2 : 10, pinsTop(input) + static_cast<int>(i) * pinStep - 3, getWidth() - 12, 14 },
                                   input ? juce::Justification::centredRight : juce::Justification::centredLeft,
                                   pins[i].sidechain && !graph.sidechainLinked ? palette::disabled : palette::secondary);
        }
        g.setFont(style::font(style::metrics::small).boldened());
        g.drawText(input ? "IN" : "OUT", 0, 6, getWidth(), 12, juce::Justification::centred, false);
        if (node.caption.isNotEmpty()) // D151
        {
            g.setFont(style::font(style::metrics::small));
            g.setColour(palette::disabled);
            g.drawText(node.caption, 10, pinsTop(input) - 3, getWidth() - 12, 14, juce::Justification::centredLeft, true);
        }
        return;
    }
    g.setColour(palette::field);
    g.fillRoundedRectangle(area, 2.0f);
    const bool empty = node.type == rackNode::emptyType, target = empty && graph.dropEmpty == node.id;
    if (empty)
    {
        // D59.5: a dashed edge says "nothing here yet"; accent while a plugin node is held over it.
        juce::Path edge;
        edge.addRoundedRectangle(area.reduced(0.5f), 2.0f);
        const float dashes[] { 4.0f, 3.0f };
        juce::PathStrokeType(1.0f).createDashedStroke(edge, edge, dashes, 2);
        g.setColour(target ? palette::accent : palette::barLine);
        g.fillPath(edge);
    }
    else
    {
        // D88: a quarantined plugin carries the slot's 1.5 px danger outline.
        g.setColour(node.missing || node.quarantined || node.unlinked ? palette::danger : palette::divider);
        if (node.quarantined) g.drawRoundedRectangle(area.reduced(0.75f), 2.0f, 1.5f);
        else g.drawRoundedRectangle(area.reduced(0.5f), 2.0f, 1.0f);
    }
    if (selected)
    {
        // The shared selection cue: a 1.5 px accent edge at 80 % inside the bounds.
        g.setColour(palette::accent.withAlpha(0.8f));
        g.drawRoundedRectangle(area.reduced(0.75f), 2.0f, 1.5f);
    }
    if (foldedView)
    {
        // One line: power, name (and the "~" chip), ▸; the pins sit on the edges, unlabelled.
        g.setColour(node.quarantined ? palette::danger : node.bypassed ? palette::secondary : palette::text);
        g.setFont(style::font(12.0f).boldened());
        const int right = modulatedChip.isVisible() ? modulatedChip.getX() - 4 : getWidth() - 22;
        g.drawText(node.name, 24, 3, right - 24, 16, juce::Justification::centredLeft, true);
        return;
    }
    // The kind on the right takes the room its text needs ("FX · modulator"), the name the rest.
    const auto kind = kindOf(node);
    const int kindWidth = std::max(56, juce::roundToInt(juce::TextLayout::getStringWidth(style::font(style::metrics::small), kind)) + 4);
    g.setColour(node.quarantined ? palette::danger : node.bypassed ? palette::secondary : palette::text);
    g.setFont(style::font(12.0f).boldened());
    g.drawText(node.name, 24, 3, getWidth() - kindWidth - 46, 16, juce::Justification::centredLeft, true);
    g.setFont(style::font(style::metrics::small));
    g.setColour(node.missing || node.quarantined || node.unlinked ? palette::danger : palette::secondary);
    if (!params.isVisible()) g.drawText(kind, getWidth() - kindWidth - 24, 3, kindWidth, 16, juce::Justification::centredRight, true);
    // Pin labels stay inside their own column, clear of the body, so they never overlap a control.
    constexpr int labelWidth = 56;
    for (size_t i = 0; i < node.inputs.size(); ++i)
        g.drawText(node.inputs[i].name, 7, pinsTop(false) + static_cast<int>(i) * pinStep - 3, labelWidth, 14, juce::Justification::centredLeft, true);
    for (size_t i = 0; i < node.outputs.size(); ++i)
        g.drawText(node.outputs[i].name, getWidth() - labelWidth - 7, pinsTop(true) + static_cast<int>(i) * pinStep - 3, labelWidth, 14,
                   juce::Justification::centredRight, true);
    if (empty && !foldedView)
    {
        const auto body = getLocalBounds().withTrimmedTop(pinTop - 4).reduced(44, 0);
        g.setFont(style::font(11.0f));
        if (target)
        {
            g.setColour(palette::accent);
            g.drawFittedText("Release to place " + graph.dropName, body, juce::Justification::centred, 2);
        }
        else
        {
            g.setColour(palette::secondary);
            g.drawText("Drop a plugin", body.withHeight(body.getHeight() / 2), juce::Justification::centredBottom, false);
            g.setFont(style::font(style::metrics::small));
            g.drawText("or click to choose", body.withTrimmedTop(body.getHeight() / 2 + 1), juce::Justification::centredTop, false);
        }
    }
    if (node.missing)
    {
        g.setColour(palette::danger);
        g.setFont(style::font(style::metrics::small));
        g.drawText(juce::String::fromUTF8("Missing · audio passes · state kept"), 8, getHeight() - 46, getWidth() - 16, 14, juce::Justification::centredLeft, true);
    }
    else if (node.plugin)
    {
        // The plugin's format as a large centred badge: VST3 or AU at a glance.
        const auto badge = juce::Rectangle<float>(54, 26).withCentre({ area.getCentreX(), (pinTop + pluginBody) / 2.0f + 2.0f });
        g.setColour(node.quarantined ? palette::danger.withAlpha(0.18f) : palette::canvas);
        g.fillRoundedRectangle(badge, 2.0f);
        g.setColour(node.quarantined ? palette::danger : palette::secondary);
        g.drawRoundedRectangle(badge, 2.0f, 1.0f);
        g.setFont(style::font(style::metrics::heading).boldened());
        // D88: the warning glyph takes the format's place; the node's tooltip gives the reason.
        if (node.quarantined) style::drawIcon(g, style::Icon::warning, badge.withSizeKeepingCentre(16.0f, 16.0f), palette::danger);
        else g.drawText(formatBadge(node.format), badge, juce::Justification::centred, false);
    }
    if (node.type == rackNode::linkType)
    {
        g.setColour(node.unlinked ? palette::danger : palette::text);
        g.setFont(style::font(node.unlinked ? static_cast<float>(style::metrics::small) : 12.0f));
        g.drawFittedText(node.caption, node.unlinked ? juce::Rectangle<int>(64, 28, getWidth() - 72, 30) : juce::Rectangle<int>(64, 34, getWidth() - 72, 20),
                         juce::Justification::centredLeft, 2, 1.0f);
    }
    if (node.type == rackNode::gainType && !sliders.empty())
    {
        g.setColour(palette::secondary);
        g.setFont(style::font(style::metrics::small));
        g.drawText(sliders[0].slider->getTextFromValue(sliders[0].slider->getValue()), sliders[0].slider->getBounds().translated(0, 18).withHeight(12),
                   juce::Justification::centred, false);
    }
    g.setColour(palette::secondary);
    g.setFont(style::font(style::metrics::small));
    // D59.3b captions the controls need beside them.
    if (node.type == rackNode::articulationType && textFields.size() >= 3 && !splitFields.empty())
    {
        const auto caption = [&](const juce::Component& under, const juce::String& text)
        { g.drawText(text, under.getX() + 2, pinTop - 3, under.getWidth(), 14, juce::Justification::centredLeft, false); };
        caption(*textFields[0], "Trigger");
        caption(*textFields[1], "Sends");
        const auto& swatch = *colourButtons[0];
        g.drawText("Colour", swatch.getX(), pinTop - 3, 42, 14, juce::Justification::centredLeft, false);
        const auto name = textFields[2]->getBounds();
        g.drawText("Articulation", name.getX() + 12, pinTop - 3, name.getWidth() - 12, 14, juce::Justification::centredLeft, false);
        caption(*splitFields[0], "Advance");
    }
    const auto captionLeft = [&](const juce::Component& c, const juce::String& text, int width)
    { g.drawText(text, c.getX() - width - 4, c.getY(), width, c.getHeight(), juce::Justification::centredRight, false); };
    if (node.type == rackNode::keySplitType && controls.size() >= 2)
    {
        captionLeft(*controls[0], "Zones", 34);
        if (!splitFields.empty()) captionLeft(*splitFields[0], "Split", 32);
    }
    if (node.type == rackNode::velocitySplitType && !splitFields.empty()) captionLeft(*splitFields[0], "Overlap", 48);
    if (node.type == rackNode::arpeggiatorType)
    {
        if (auto* fewer = titledControl("Fewer octaves"))
        {
            captionLeft(*fewer, "Oct", 26);
            g.drawText(juce::String(juce::roundToInt(graph.editor.session.rackNodeValue(graph.rack.id, node.id, "octaves")) + 1),
                       fewer->getRight(), fewer->getY(), 20, fewer->getHeight(), juce::Justification::centred, false);
        }
    }
    if (node.type == rackNode::rangeGuardType && splitFields.size() == 2)
        for (size_t i = 0; i < 2; ++i)
            g.drawText(i == 0 ? "Low" : "High", splitFields[i]->getBounds().translated(-34, 0).withWidth(30), juce::Justification::centredRight, false);
    if (node.type == rackNode::ccRemapType)
        for (const auto& [from, to] : remapRows)
            style::drawDisclosure(g, juce::Rectangle<int>(from->getRight(), from->getY(), to->getX() - from->getRight(), from->getHeight()).toFloat(),
                                  false, palette::secondary, 14.0f);
    if (node.type == rackNode::arpeggiatorType)
        for (auto& control : controls)
            if (auto* b = dynamic_cast<juce::TextButton*>(control.get()); b != nullptr && b->getTitle() == "Fewer steps")
            {
                captionLeft(*b, "Steps", 34);
                g.drawText(juce::String(juce::roundToInt(graph.editor.session.rackNodeValue(graph.rack.id, node.id, "steps"))),
                           b->getBounds().translated(b->getWidth(), 0).withWidth(20), juce::Justification::centred, false);
                // The grid's key on the same line: bar height is velocity, r rests, t ties.
                g.drawText(juce::String::fromUTF8("bar = velocity · r rest · t tie"), b->getX(), b->getY(), getWidth() - b->getX() - 46, b->getHeight(),
                           juce::Justification::centredRight, false);
            }
    if (node.modulator)
    {
        // D59.4: name and value on their own lines under each knob; captions beside their rows; the mod output's label.
        for (auto& control : sliders)
        {
            g.setColour(control.slider->isEnabled() ? palette::secondary : palette::disabled);
            const auto under = juce::Rectangle<int>(control.slider->getX() - 12, control.slider->getBottom() + 1, control.slider->getWidth() + 24, 12);
            if (control.slider->isVisible()) g.drawText(control.title, under, juce::Justification::centred, false);
        }
        g.setColour(palette::secondary);
        const auto firstOf = [this](const juce::String& prefix) -> juce::Component*
        {
            for (auto& entry : settings) if (entry.button->getTitle().startsWith(prefix)) return entry.button;
            return nullptr;
        };
        if (auto* trigger = node.type == rackNode::envelopeType ? firstOf("Trigger ") : nullptr) captionLeft(*trigger, "Trigger", 42);
        g.drawText("mod", getWidth() - labelWidth - 7, pinsTop(true) + static_cast<int>(node.outputs.size()) * pinStep - 3, labelWidth, 14,
                   juce::Justification::centredRight, false);
        return;
    }
    // Board 9: every knob's caption, then its value, on two lines under it.
    for (auto& control : sliders)
        if (control.slider->getSliderStyle() != juce::Slider::LinearHorizontal && control.slider->isVisible())
        {
            const auto under = juce::Rectangle<int>(control.slider->getX() - 12, control.slider->getBottom() + 1, control.slider->getWidth() + 24, 12);
            g.setColour(control.slider->isEnabled() ? palette::secondary : palette::disabled);
            g.drawText(control.title, under, juce::Justification::centred, false);
            g.setColour(control.slider->isEnabled() ? palette::text : palette::disabled);
            g.drawText(control.slider->getTextFromValue(control.slider->getValue()), under.translated(0, 12), juce::Justification::centred, false);
        }
}

void RackEditor::NodeView::showMenu()
{
    juce::PopupMenu menu;
    const bool several = graph.editor.nodeSelection.size() > 1;
    const auto binding = [this](int id)
    {
        const auto key = graph.editor.shortcutFor ? graph.editor.shortcutFor(id) : juce::String();
        return key;
    };
    menu.addItem(1, node.bypassed ? "Enable node" : "Bypass node");
    menu.addItem(2, "Open plugin window", node.plugin && !node.missing && !node.quarantined);
    // D88: the quarantine commands act on this node's plugin.
    if (node.plugin && !node.missing)
    {
        if (graph.editor.onPluginFocused) graph.editor.onPluginFocused(node.pluginIdentifier);
        const auto add = [&](int itemID, int commandID, const juce::String& text)
        {
            juce::PopupMenu::Item item(text);
            item.itemID = itemID;
            item.shortcutKeyDescription = binding(commandID);
            menu.addItem(std::move(item));
        };
        if (node.quarantined)
        {
            add(10, command::pluginRetryQuarantined, "Retry quarantined plugin");
            add(11, command::pluginReleaseQuarantined, "Release plugin from quarantine");
            add(12, command::showQuarantinedPlugins, juce::String::fromUTF8("Show quarantined plugins…"));
        }
        else add(13, command::pluginQuarantine, "Quarantine plugin");
        menu.addSeparator();
    }
    if (node.missing || node.type == rackNode::emptyType)
    {
        juce::PopupMenu::Item replace(node.missing ? juce::String::fromUTF8("Replace…") : juce::String::fromUTF8("Choose a plugin…"));
        replace.itemID = 5;
        if (node.missing) replace.shortcutKeyDescription = binding(command::rackReplaceMissing);
        menu.addItem(std::move(replace));
    }
    juce::PopupMenu::Item duplicate(several ? "Duplicate nodes" : "Duplicate node");
    duplicate.itemID = 4;
    duplicate.shortcutKeyDescription = binding(command::duplicate);
    menu.addItem(std::move(duplicate));
    juce::PopupMenu::Item remove(several ? "Delete nodes" : "Delete node");
    remove.itemID = 3;
    remove.shortcutKeyDescription = binding(command::deleteSelection);
    menu.addItem(std::move(remove));
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this),
        [safe = juce::Component::SafePointer<RackEditor>(&graph.editor), self = juce::Component::SafePointer<NodeView>(this), rack = graph.rack.id, id = node.id,
         bypassed = node.bypassed](int choice)
        {
            if (safe == nullptr || choice == 0) return;
            auto& session = safe->session;
            if (choice == 1) safe->changed(session.setRackNodesBypassed(rack, safe->nodeSelection.isEmpty() ? juce::StringArray { id } : safe->nodeSelection, !bypassed));
            else if (choice == 2) safe->changed(session.showRackNodeEditor(rack, id));
            else if (choice == 3) safe->deleteSelection();
            else if (choice == 4) safe->duplicateSelection();
            else if (choice == 5) safe->choosePlugin(rack, id, self != nullptr ? self->getScreenBounds() : safe->getScreenBounds());
            else if (choice >= 10 && choice <= 13 && safe->invokeCommand)
                safe->invokeCommand(choice == 10 ? command::pluginRetryQuarantined : choice == 11 ? command::pluginReleaseQuarantined
                                  : choice == 12 ? command::showQuarantinedPlugins : command::pluginQuarantine);
        });
}

void RackEditor::NodeView::mouseDown(const juce::MouseEvent& event)
{
    graph.grabKeyboardFocus();
    const auto inGraph = event.getEventRelativeTo(&graph).position;
    cableDrag = graph.beginCable(inGraph);
    if (cableDrag) return;
    auto& editor = graph.editor;
    // A rail is not a node: a click on it beside its pins only clears the selection; Rack In's SC
    // label opens its sidechain sources (D59.4).
    if (isEnd(node))
    {
        editor.select(graph.rack.id, {}, {});
        if (node.id == ProjectSession::rackInput)
            for (size_t i = 0; i < node.outputs.size(); ++i)
                if (node.outputs[i].sidechain && std::abs(event.y - (pinsTop(true) + static_cast<int>(i) * pinStep + 4)) <= 9) showSidechainMenu();
        return;
    }
    // D59.4: the end of a modulated knob's arc drags its one source's amount.
    for (auto& control : sliders)
    {
        const auto view = editor.session.modulationView(graph.rack.id, node.id, control.key);
        if (!view || control.slider->getSliderStyle() == juce::Slider::LinearHorizontal) continue;
        std::vector<const ProjectSession::Modulation*> sources;
        for (auto& m : graph.mods) if (m.node == node.id && m.parameter == control.key) sources.push_back(&m);
        if (sources.size() != 1) continue;
        const auto area = control.slider->getBounds().toFloat();
        const auto radius = std::min(area.getWidth(), area.getHeight()) * 0.5f + (graph.mappingFor(node.id, control.key).first != nullptr ? 6.0f : 3.0f);
        const auto end = sources.front()->amount >= 0 ? view->high : view->low;
        if (onSweep(area, radius, end).getDistanceFrom(event.position) <= 6.0f)
        {
            arcDrag = { control.key, *sources.front(), view->base, true };
            editor.session.beginChannelGesture("Modulation amount");
            return;
        }
    }
    // D59.2: in map mode a click on a control maps it; outside it a mapped control selects its macro.
    if (const auto key = controlAt(event.getPosition()); key.isNotEmpty() && !event.mods.isPopupMenu())
    {
        if (graph.mapping())
        {
            editor.changed(editor.session.mapMacro(graph.rack.id, editor.session.armedMacro(), node.id, key));
            return;
        }
        if (const auto [macro, entry] = graph.mappingFor(node.id, key); macro != nullptr)
        {
            editor.selectMacro(graph.rack.id, macro->id);
            return;
        }
    }
    const bool inSelection = editor.focused == graph.rack.id && editor.nodeSelection.contains(node.id);
    // D61: a right click on a node control opens its automation menu.
    if (event.mods.isPopupMenu())
        if (const auto key = controlAt(event.getPosition()); key.isNotEmpty())
            if (const auto automationKey = ProjectSession::nodeAutomationKey(node.id, key);
                editor.session.automationTarget(editor.track, automationKey))
            {
                automationMenu::show(editor.session, editor.track, automationKey, *this,
                                     [safe = juce::Component::SafePointer<RackEditor>(&editor)] { if (safe) safe->changed(juce::Result::ok()); },
                                     [safe = juce::Component::SafePointer<RackEditor>(&editor)](const juce::Result& r) { if (safe) safe->changed(r); },
                                     editor.shortcutFor);
                return;
            }
    if (event.mods.isPopupMenu())
    {
        if (!inSelection) editor.select(graph.rack.id, { node.id }, {});
        showMenu();
        return;
    }
    if (event.mods.isShiftDown() && editor.focused == graph.rack.id)
    {
        auto nodes = editor.nodeSelection;
        if (inSelection) nodes.removeString(node.id); else nodes.add(node.id);
        editor.select(graph.rack.id, nodes, {});
    }
    else if (!inSelection) editor.select(graph.rack.id, { node.id }, {});
    // Dragging a selected node moves the whole selection together.
    moving.clear();
    for (auto& view : graph.nodes)
        if (editor.nodeSelection.contains(view->node.id)) moving.push_back({ view.get(), view->getPosition() });
    if (auto* scroller = graph.viewport()) movingScroll = scroller->getViewPosition();
    if (!moving.empty()) beginDragAutoRepeat(30); // the view keeps scrolling while the pointer rests at an edge
}

void RackEditor::NodeView::mouseDrag(const juce::MouseEvent& event)
{
    if (cableDrag) { graph.dragCable(event.getEventRelativeTo(&graph).position); return; }
    if (arcDrag.active)
    {
        // The pointer's angle on the knob's sweep sets where the arc ends; the amount is that minus the base.
        const auto area = controlBounds(arcDrag.key).toFloat();
        auto angle = area.getCentre().getAngleToPoint(event.position);
        if (angle < 0) angle += juce::MathConstants<float>::twoPi;
        if (angle < sweepStart - juce::MathConstants<float>::twoPi + sweepSpan) angle += juce::MathConstants<float>::twoPi;
        const auto at = juce::jlimit(0.0, 1.0, static_cast<double>((angle - sweepStart) / sweepSpan));
        auto change = arcDrag.modulation;
        change.amount = juce::jlimit(-1.0, 1.0, at - arcDrag.base);
        graph.editor.session.setModulation(graph.rack.id, change);
        repaint();
        return;
    }
    if (moving.empty()) return;
    // Nodes go anywhere: the view scrolls when the pointer nears its edge, and the canvas grows
    // around the nodes when they are dropped. Only the graph's own bounds hold them during the drag.
    auto* scroller = graph.viewport();
    if (scroller != nullptr)
    {
        const auto inView = event.getEventRelativeTo(scroller).getPosition();
        scroller->autoScroll(inView.x, inView.y, 40, 24);
    }
    const auto offset = event.getOffsetFromDragStart() + (scroller != nullptr ? scroller->getViewPosition() - movingScroll : juce::Point<int>());
    const auto area = graph.getLocalBounds();
    for (auto& [view, origin] : moving)
        view->setTopLeftPosition(juce::jlimit(area.getX(), area.getRight() - view->getWidth(), origin.x + offset.x),
                                 juce::jlimit(area.getY(), area.getBottom() - view->getHeight(), origin.y + offset.y));
    // D59.5: one plugin node held over an Empty node lights it; the release puts the plugin there.
    juce::String over;
    if (moving.size() == 1 && node.plugin && !node.missing)
    {
        const auto point = event.getEventRelativeTo(&graph).getPosition();
        for (auto& view : graph.nodes)
            if (view.get() != this && view->node.type == rackNode::emptyType && view->getBounds().contains(point)) over = view->node.id;
    }
    if (over != graph.dropEmpty)
    {
        graph.dropEmpty = over;
        graph.dropName = node.name;
        for (auto& view : graph.nodes) if (view->node.type == rackNode::emptyType) view->repaint();
    }
    graph.repaint();
}

void RackEditor::NodeView::mouseUp(const juce::MouseEvent& event)
{
    if (cableDrag) { cableDrag = false; graph.endCable(event.getEventRelativeTo(&graph).position); return; }
    if (arcDrag.active)
    {
        arcDrag.active = false;
        graph.editor.session.endChannelGesture();
        graph.editor.changed(juce::Result::ok());
        return;
    }
    if (graph.dropEmpty.isNotEmpty())
    {
        const auto empty = graph.dropEmpty;
        graph.dropEmpty.clear();
        for (auto& [view, origin] : moving) view->setTopLeftPosition(origin);
        moving.clear();
        graph.editor.changed(graph.editor.session.placeOnEmptyNode(graph.rack.id, empty, node.id));
        return;
    }
    const auto moved = std::any_of(moving.begin(), moving.end(), [](const auto& entry) { return entry.first->getPosition() != entry.second; });
    // D59.5: a click on an Empty node picks the plugin for it.
    if (!moved && node.type == rackNode::emptyType && !event.mods.isPopupMenu() && !event.mods.isShiftDown() && event.getNumberOfClicks() == 1)
    {
        moving.clear();
        graph.editor.choosePlugin(graph.rack.id, node.id, getScreenBounds());
        return;
    }
    if (moved)
    {
        // One undo step for the whole group: every position is written inside one gesture.
        auto& session = graph.editor.session;
        session.beginChannelGesture(moving.size() == 1 ? "Move rack node" : "Move rack nodes");
        auto result = juce::Result::ok();
        for (auto& [view, origin] : moving)
            if (const auto step = session.moveRackNode(graph.rack.id, view->node.id, graph.positionOf(*view)); step.failed()) result = step;
        session.endChannelGesture();
        moving.clear();
        graph.editor.changed(result);
        return;
    }
    moving.clear();
}

void RackEditor::NodeView::mouseDoubleClick(const juce::MouseEvent&)
{
    if (foldedView) graph.editor.changed(graph.editor.session.setRackNodesFolded(graph.rack.id, { node.id }, false));
    else if (node.plugin) graph.editor.changed(graph.editor.session.showRackNodeEditor(graph.rack.id, node.id));
    else if (node.type == rackNode::linkType && !node.unlinked) graph.editor.changed(graph.editor.session.showInstrumentEditor()); // D151
}

// D59.4: the ways to a modulation: a "~" chip beside every modulated control's caption, and on a
// modulator one row per target (its amount dragged or typed, ▸ for the callout, ✕ to remove).
void RackEditor::NodeView::buildModulationControls()
{
    for (auto& control : sliders)
    {
        juce::StringArray sources;
        for (const auto& m : graph.mods) if (m.node == node.id && m.parameter == control.key) sources.add(m.sourceName);
        if (sources.isEmpty()) continue;
        auto owned = std::make_unique<style::ModChip>();
        auto& chip = *owned;
        addAndMakeVisible(chip);
        controls.push_back(std::move(owned));
        chip.setTitle("Edit modulation of " + control.title);
        chip.setTooltip("Modulated by " + sources.joinIntoString(", ") + ": click to edit; drag the arc's end to set the amount");
        chip.onClick = [this, key = control.key, raw = &chip] { graph.editor.editModulation(graph.rack.id, node.id, key, raw->getScreenBounds()); };
        modChips.push_back({ &chip, control.key });
    }
    if (!node.modulator) return;
    for (const auto& m : graph.mods)
    {
        if (m.source != node.id) continue;
        auto label = std::make_unique<juce::Label>();
        label->setText(juce::String::fromUTF8("→ ") + m.label, juce::dontSendNotification);
        label->setTitle("Target " + m.label);
        label->setFont(style::font(style::metrics::small));
        label->setColour(juce::Label::textColourId, palette::secondary);
        label->setBorderSize({});
        label->setInterceptsMouseClicks(false, false);
        auto amount = std::make_unique<AmountField>();
        amount->setTitle("Amount to " + m.label);
        amount->setTooltip("The amount, -100 % to +100 %: drag up or down, or double-click to type");
        amount->setEditable(false, true, false);
        amount->setJustificationType(juce::Justification::centredRight);
        amount->setFont(style::font(style::metrics::small));
        amount->setColour(juce::Label::backgroundColourId, palette::canvas);
        amount->show(m.amount);
        amount->onDragStart = [this] { graph.editor.session.beginChannelGesture("Modulation amount"); };
        amount->onDragged = [this, m](double value)
        { auto next = m; next.amount = value; graph.editor.session.setModulation(graph.rack.id, next); graph.repaint(); };
        amount->onDragEnd = [this] { graph.editor.session.endChannelGesture(); graph.editor.changed(juce::Result::ok()); };
        amount->onTextChange = [this, m, raw = amount.get()]
        {
            auto next = m;
            next.amount = raw->getText().retainCharacters("0123456789.-").getDoubleValue() / 100.0;
            graph.editor.changed(graph.editor.session.setModulation(graph.rack.id, next));
        };
        auto opener = std::make_unique<style::DisclosureGlyphButton>(); // closed chevron: it opens the callout
        auto& edit = *opener;
        edit.onClick = [this, m] { graph.editor.editModulation(graph.rack.id, m.node, m.parameter, getScreenBounds()); };
        addAndMakeVisible(edit);
        controls.push_back(std::move(opener));
        edit.setTitle("Edit modulation to " + m.label);
        edit.setTooltip("Curve, invert and amount of this mod cable");
        auto& remove = action(juce::String::fromUTF8("✕"), [this, m] { graph.editor.changed(graph.editor.session.unmodulate(graph.rack.id, m.source, m.node, m.parameter)); });
        remove.setTitle("Remove modulation to " + m.label);
        remove.setTooltip("Remove this mod cable");
        addAndMakeVisible(*label);
        addAndMakeVisible(*amount);
        targetRows.push_back({ label.get(), amount.get(), &edit, &remove, m });
        controls.push_back(std::move(label));
        controls.push_back(std::move(amount));
    }
}

// D59.4: Rack In's SC pin hears the rack's sidechain: the D58 sources, linked from this menu.
void RackEditor::NodeView::showSidechainMenu()
{
    auto& session = graph.editor.session;
    const auto plugin = session.rackPluginState(graph.rack.id);
    if (!plugin.isValid()) return;
    const auto sources = session.sidechainSources(plugin);
    juce::PopupMenu menu;
    menu.addSectionHeader("Sidechain sources");
    for (int i = 0; i < static_cast<int>(sources.size()); ++i)
        menu.addItem(i + 1, sources[(size_t) i].name, sources[(size_t) i].available, sources[(size_t) i].linked);
    if (sources.empty()) menu.addItem(-1, "No other channels", false);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this),
        [safe = juce::Component::SafePointer<RackEditor>(&graph.editor), plugin, sources](int choice)
        {
            if (safe == nullptr || choice <= 0) return;
            const auto& source = sources[(size_t) choice - 1];
            safe->changed(safe->session.setSidechainSource(plugin, source.track, !source.linked));
        });
}
}
