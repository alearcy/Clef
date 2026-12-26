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
// D59.2: one macro in the strip: a knob, a toggle or a momentary button, its name and value.
// A click selects it (the target of the macro commands); right-click opens its menu; a double
// click on the name opens the mapping editor, on the knob resets it to its default.
class RackEditor::MacroCell final : public juce::Component, public juce::SettableTooltipClient
{
public:
    MacroCell(RackEditor& owner, const juce::String& rackID, const ProjectSession::Macro& data) : editor(owner), rack(rackID), macro(data)
    {
        setTitle(macro.name);
        auto& session = editor.session;
        if (macro.kind == ProjectSession::MacroKind::knob)
        {
            knob.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            knob.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
            knob.setRange(0.0, 1.0, 0.0);
            knob.setTitle(macro.name);
            knob.setValue(macro.value, juce::dontSendNotification);
            knob.setDoubleClickReturnValue(true, macro.defaultValue);
            knob.onDragStart = [this] { editor.session.beginChannelGesture("Macro " + macro.name); };
            knob.onDragEnd = [this] { editor.session.endChannelGesture(); editor.changed(juce::Result::ok()); };
            knob.onValueChange = [this, &session]
            {
                const auto result = session.setMacroValue(rack, macro.id, knob.getValue());
                if (result.failed() && editor.onResult) editor.onResult(result);
                editor.syncValues();
            };
            knob.addMouseListener(this, false);
            addAndMakeVisible(knob);
        }
        else
        {
            const bool toggle = macro.kind == ProjectSession::MacroKind::toggle;
            button.setButtonText(toggle ? (macro.value >= 0.5 ? "On" : "Off") : "Hold");
            button.setTitle(macro.name);
            button.setToggleState(macro.value >= 0.5, juce::dontSendNotification);
            if (toggle)
                button.onClick = [this, &session] { editor.changed(session.setMacroValue(rack, macro.id, macro.value >= 0.5 ? 0.0 : 1.0)); };
            else
                button.onStateChange = [this, &session]
                {
                    // 100 % while held: no undo step for a performance gesture.
                    const bool down = button.isDown();
                    if (down == (macro.value >= 0.5)) return;
                    macro.value = down ? 1.0 : 0.0;
                    session.beginChannelGesture("Macro " + macro.name);
                    session.setMacroValue(rack, macro.id, macro.value);
                    session.endChannelGesture();
                    editor.syncValues();
                };
            button.addMouseListener(this, false);
            addAndMakeVisible(button);
        }
        name.setText(macro.name, juce::dontSendNotification);
        name.setTitle(macro.name + " name");
        name.setJustificationType(juce::Justification::centred);
        name.setFont(style::font(11.0f));
        name.setEditable(false, false, false);
        name.setInterceptsMouseClicks(false, false);
        name.onTextChange = [this] { editor.changed(editor.session.renameMacro(rack, macro.id, name.getText())); };
        addAndMakeVisible(name);
        updateTooltip();
    }
    void sync(const ProjectSession::Macro& fresh)
    {
        macro = fresh;
        if (!knob.isMouseButtonDown()) knob.setValue(macro.value, juce::dontSendNotification);
        if (macro.kind == ProjectSession::MacroKind::toggle) button.setButtonText(macro.value >= 0.5 ? "On" : "Off");
        button.setToggleState(macro.value >= 0.5, juce::dontSendNotification);
        updateTooltip();
        repaint();
    }
    void rename() { name.showEditor(); }
    void paint(juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat().reduced(1.0f);
        const bool armed = editor.session.armedMacro() == macro.id;
        if (armed)
        {
            g.setColour(palette::accent.withAlpha(0.16f));
            g.fillRoundedRectangle(area, 2.0f);
        }
        if (editor.macroSelection == macro.id)
        {
            g.setColour(palette::accent.withAlpha(0.8f));
            g.drawRoundedRectangle(area.reduced(0.75f), 2.0f, 1.5f);
        }
        g.setFont(style::font(style::metrics::small));
        g.setColour(palette::secondary);
        const auto learning = editor.session.learningMacro() == macro.id;
        auto value = learning ? juce::String::fromUTF8("learn…") : armed ? juce::String("MAP")
                   : editor.session.macroValueText(rack, macro);

        g.drawText(value, 1, 53, getWidth() - 2, 12, juce::Justification::centred, true);
        if (macro.pinned)
        {
            g.setColour(palette::accent);
            g.fillEllipse(static_cast<float>(getWidth()) - 7.0f, 3.0f, 4.0f, 4.0f);
        }
    }
    void resized() override
    {
        // The channel strip's knob size; name and value each keep their own line.
        const int size = 34;
        knob.setBounds((getWidth() - size) / 2, 3, size, size);
        button.setBounds(getWidth() / 2 - 24, 9, 48, 22);
        name.setBounds(0, 39, getWidth(), 14);
    }
    void mouseDown(const juce::MouseEvent& event) override
    {
        editor.selectMacro(rack, macro.id);
        if (event.mods.isPopupMenu()) showMenu();
    }
    void mouseDoubleClick(const juce::MouseEvent& event) override
    {
        if (event.eventComponent == this) editor.editSelectedMacro();
    }
    void showMenu();
    RackEditor& editor;
    juce::String rack;
    ProjectSession::Macro macro;

private:
    void updateTooltip()
    {
        juce::String text = macro.name + ": " + juce::String(macro.mappings.size()) + (macro.mappings.size() == 1 ? " mapping" : " mappings");
        if (macro.cc >= 0) text << ", CC " << macro.cc << " ch " << macro.channel;
        text << ". Double-click the name to edit its mappings.";
        setTooltip(text);
        knob.setTooltip(text);
        button.setTooltip(text);
    }
    juce::Slider knob;
    juce::TextButton button;
    juce::Label name;
};

void RackEditor::MacroCell::showMenu()
{
    juce::PopupMenu menu, kind;
    const auto binding = [this](int id)
    {
        const auto key = editor.shortcutFor ? editor.shortcutFor(id) : juce::String();
        return key;
    };
    const auto item = [&](int id, const juce::String& text, int command, bool ticked = false)
    {
        juce::PopupMenu::Item entry(text);
        entry.itemID = id;
        entry.isTicked = ticked;
        entry.shortcutKeyDescription = binding(command);
        menu.addItem(std::move(entry));
    };
    item(1, juce::String::fromUTF8("Edit mappings…"), command::rackMacroEdit);
    item(2, editor.session.armedMacro() == macro.id ? "Leave map mode" : "Map", command::rackMacroMap);
    item(3, "MIDI learn", command::rackMacroLearn);
    if (macro.cc >= 0) menu.addItem(4, "Clear MIDI (CC " + juce::String(macro.cc) + ")");
    item(5, macro.pinned ? "Unpin from track" : "Pin in track", command::rackMacroPin);
    menu.addSeparator();
    item(6, "Rename", command::rackMacroRename);
    item(7, "Reset to default", command::rackMacroReset);

    kind.addItem(10, "Knob", true, macro.kind == ProjectSession::MacroKind::knob);
    kind.addItem(11, "Toggle", true, macro.kind == ProjectSession::MacroKind::toggle);
    kind.addItem(12, "Momentary", true, macro.kind == ProjectSession::MacroKind::momentary);
    menu.addSubMenu("Type", kind);
    // D61: the macro's automation lane on its track.
    const auto automationKey = editor.session.macroAutomationKey(rack, macro.id);
    if (automationKey.isNotEmpty() && editor.track.isValid())
    {
        bool hasLane = false;
        for (const auto& lane : editor.session.automationLanes(editor.track)) hasLane |= lane.key == automationKey;
        menu.addSeparator();
        menu.addItem(20, hasLane ? "Automation: show " + macro.name + " lane" : "Automation: add " + macro.name,
                     !(hasLane && editor.session.automationLanesShown(editor.track)));
        menu.addItem(21, "Delete " + macro.name + " automation", !editor.session.automationPoints(editor.track, automationKey).empty());
    }
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this),
        [safe = juce::Component::SafePointer<RackEditor>(&editor), rack = rack, id = macro.id](int choice)
        {
            if (safe == nullptr || choice == 0) return;
            safe->selectMacro(rack, id);
            auto& session = safe->session;
            if (choice == 1) safe->editSelectedMacro();
            else if (choice == 2) safe->toggleMapMode();
            else if (choice == 3) safe->learnSelectedMacro();
            else if (choice == 4) safe->changed(session.clearMacroMidi(rack, id));
            else if (choice == 5) safe->pinSelectedMacro();
            else if (choice == 6) safe->renameSelectedMacro();
            else if (choice == 7) safe->resetSelectedMacro();
            else if (choice == 20 || choice == 21)
            {
                const auto key = session.macroAutomationKey(rack, id);
                safe->changed(choice == 20 ? session.addAutomationLane(safe->track, key) : session.deleteAutomation(safe->track, key));
            }

            else if (choice >= 10) safe->changed(session.setMacroKind(rack, id, static_cast<ProjectSession::MacroKind>(choice - 10)));
        });
}

//==============================================================================
// D59.2: the box's macro strip: the count menu and Map on the left, the macros in rows of eight.
class RackEditor::MacroStrip final : public juce::Component
{
public:
    static constexpr int perRow = 8, rowHeight = 66, side = 76, snapshotRow = 28;
    static int heightFor(int count) { return std::max(1, (count + perRow - 1) / perRow) * rowHeight + 4 + snapshotRow; }
    MacroStrip(RackEditor& owner, const juce::String& rackID) : editor(owner), rack(rackID)
    {
        setTitle("Macros");
        const auto all = editor.session.macros(rack);
        count.setButtonText("Macros " + juce::String(all.size()) + juce::String::fromUTF8(" ▾"));
        count.setTitle("Macro count");
        count.setTooltip("Set how many macros this rack has (1 to 16)");
        count.onClick = [this, size = static_cast<int>(all.size())]
        {
            juce::PopupMenu menu;
            for (int n = 1; n <= ProjectSession::maximumMacros; ++n) menu.addItem(n, juce::String(n), true, n == size);
            menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&count),
                [safe = juce::Component::SafePointer<RackEditor>(&editor), id = rack](int choice)
                { if (safe != nullptr && choice > 0) safe->setMacroCount(id, choice); });
        };
        addAndMakeVisible(count);
        map.setButtonText("Map");
        map.setTitle("Map");
        map.setClickingTogglesState(false);
        map.setTooltip("Map the selected macro: click or move the parameters it should drive; Esc leaves");
        map.setToggleState(editor.session.armedMacroRack() == rack, juce::dontSendNotification);
        map.onClick = [this]
        {
            if (editor.macroRack != rack || editor.macroSelection.isEmpty())
            {
                const auto all = editor.session.macros(rack);
                if (!all.empty()) editor.selectMacro(rack, all.front().id);
            }
            editor.toggleMapMode();
        };
        addAndMakeVisible(map);
        for (const auto& macro : all)
        {
            auto cell = std::make_unique<MacroCell>(editor, rack, macro);
            addAndMakeVisible(*cell);
            cells.push_back(std::move(cell));
        }
        // D59.4: snapshots A and B of the macros, and the morph fader between them.
        const auto binding = [this](int id)
        {
            const auto key = editor.shortcutFor ? editor.shortcutFor(id) : juce::String();
            return withShortcut({}, key);
        };
        for (const auto& [button, b, store] : { std::tuple { &storeA, false, true }, std::tuple { &storeB, true, true },
                                          std::tuple { &toA, false, false }, std::tuple { &toB, true, false } })
        {
            const juce::String side = b ? "B" : "A";
            button->setButtonText(store ? "Store " + side : side);
            button->setTitle(store ? "Store snapshot " + side : "Morph to " + side);
            button->setClickingTogglesState(false);
            button->setTooltip((store ? "Keep every macro as snapshot " + side : "Morph to snapshot " + side)
                               + binding(store ? (b ? command::rackStoreSnapshotB : command::rackStoreSnapshotA) : (b ? command::rackMorphToB : command::rackMorphToA)));
            button->onClick = [this, b = b, store = store]
            { editor.changed(store ? editor.session.storeSnapshot(rack, b) : editor.session.setMorph(rack, b ? 1.0 : 0.0)); };
            addAndMakeVisible(*button);
        }
        morph.setSliderStyle(juce::Slider::LinearHorizontal);
        morph.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
        morph.setRange(0.0, 1.0, 0.0);
        morph.setTitle("Morph");
        morph.setTooltip("Morph between snapshot A and B: knobs move between them, toggles switch half way. Right-click to pin it in the track");
        morph.setDoubleClickReturnValue(true, 0.0);
        morph.onDragStart = [this] { editor.session.beginChannelGesture("Morph"); };
        morph.onDragEnd = [this] { editor.session.endChannelGesture(); editor.changed(juce::Result::ok()); };
        morph.onValueChange = [this]
        {
            const auto result = editor.session.setMorph(rack, morph.getValue());
            if (result.failed() && editor.onResult) editor.onResult(result);
            editor.syncValues();
        };
        morph.addMouseListener(this, false);
        addAndMakeVisible(morph);
        syncSnapshots();
    }
    void mouseDown(const juce::MouseEvent& event) override
    {
        if (event.eventComponent != &morph || !event.mods.isPopupMenu()) return;
        const auto s = editor.session.snapshots(rack);
        if (s.node.isEmpty()) return;
        juce::PopupMenu menu;
        menu.addItem(1, s.pinned ? "Unpin morph from track" : "Pin morph in track");
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&morph),
            [safe = juce::Component::SafePointer<RackEditor>(&editor), id = rack, pinned = s.pinned](int choice)
            { if (safe != nullptr && choice == 1) safe->changed(safe->session.setMorphPinned(id, !pinned)); });
    }
    void syncSnapshots()
    {
        const auto s = editor.session.snapshots(rack);
        const bool any = s.storedA || s.storedB;
        if (!morph.isMouseButtonDown()) morph.setValue(s.morph, juce::dontSendNotification);
        morph.setEnabled(any);
        toA.setEnabled(any);
        toB.setEnabled(any);
        toA.setToggleState(s.storedA && s.morph <= 0.0, juce::dontSendNotification);
        toB.setToggleState(s.storedB && s.morph >= 1.0, juce::dontSendNotification);
        morphText = "Morph " + juce::String(juce::roundToInt(s.morph * 100.0)) + " %";
        repaint();
    }
    void paint(juce::Graphics& g) override
    {
        g.setColour(palette::canvas.withAlpha(0.6f));
        g.fillRect(getLocalBounds());
        g.setFont(style::font(style::metrics::small));
        g.setColour(morph.isEnabled() ? palette::text : palette::disabled);
        g.drawText(morphText, getWidth() - 76, getHeight() - snapshotRow + 2, 72, 22, juce::Justification::centredRight, false);
    }
    void resized() override
    {
        count.setBounds(4, 4, side - 8, 20);
        map.setBounds(4, 28, side - 8, 18);
        // The snapshot row under the macros: Store A, A, the morph, B, Store B and its value.
        auto row = juce::Rectangle<int>(side, getHeight() - snapshotRow + 2, getWidth() - side - 80, 22);
        storeA.setBounds(row.removeFromLeft(64));
        row.removeFromLeft(6);
        toA.setBounds(row.removeFromLeft(28));
        storeB.setBounds(row.removeFromRight(64));
        row.removeFromRight(6);
        toB.setBounds(row.removeFromRight(28));
        morph.setBounds(row.reduced(6, 0));
        const int width = std::max(1, (getWidth() - side) / perRow);
        for (size_t i = 0; i < cells.size(); ++i)
        {
            const int row = static_cast<int>(i) / perRow, column = static_cast<int>(i) % perRow;
            cells[i]->setBounds(side + column * width, 2 + row * rowHeight, width, rowHeight);
        }
    }
    void sync()
    {
        const auto all = editor.session.macros(rack);
        for (size_t i = 0; i < cells.size() && i < all.size(); ++i) cells[i]->sync(all[i]);
        map.setToggleState(editor.session.armedMacroRack() == rack, juce::dontSendNotification);
        syncSnapshots();
    }
    RackEditor& editor;
    juce::String rack;
    juce::TextButton count, map;
    juce::TextButton storeA, storeB, toA, toB;
    juce::Slider morph;
    juce::String morphText;
    std::vector<std::unique_ptr<MacroCell>> cells;
};

//==============================================================================
// D59.2: the mapping editor, a callout on the macro. Type, name, default and MIDI on top, one row
// per mapping below. It rebuilds on the next message after any change, never inside a callback.
class RackEditor::MappingEditor final : public juce::Component, private juce::AsyncUpdater
{
public:
    MappingEditor(RackEditor& owner, const juce::String& rackID, const juce::String& macroID) : editor(owner), rack(rackID), id(macroID)
    {
        setTitle("Macro mappings");
        build();
    }
    ~MappingEditor() override { cancelPendingUpdate(); }
    void sync() { if (!orphaned) triggerAsyncUpdate(); }
    // Its editor is going: no more rebuilds or edits; the callout closes.
    void orphan()
    {
        orphaned = true;
        cancelPendingUpdate();
        setEnabled(false);
        if (auto* box = findParentComponentOfClass<juce::CallOutBox>()) box->dismiss();
    }
    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key != juce::KeyPress::escapeKey) return false;
        if (auto* box = findParentComponentOfClass<juce::CallOutBox>()) box->dismiss();
        return true;
    }
    void paint(juce::Graphics& g) override
    {
        g.setFont(style::font(style::metrics::small));
        g.setColour(palette::secondary);
        for (const auto& [text, x] : headers) g.drawText(text, x, 62, 120, 14, juce::Justification::centredLeft, false);
        if (rows == 0)
            g.drawText("No mappings yet: press Map, then click or move the parameters this macro should drive.",
                       10, 80, getWidth() - 20, 22, juce::Justification::centredLeft, true);
    }
    static constexpr int width = 600, rowHeight = 26;

private:
    void handleAsyncUpdate() override
    {
        if (orphaned) return;
        for (auto& child : parts)
            if (auto* label = dynamic_cast<juce::Label*>(child.get()); label != nullptr && label->isBeingEdited()) return;
        build();
    }
    bool orphaned = false;
    template <typename T> T& part(std::unique_ptr<T> created)
    {
        auto& raw = *created;
        addAndMakeVisible(raw);
        parts.push_back(std::move(created));
        return raw;
    }
    juce::Label& field(const juce::String& text, const juce::String& title, juce::Rectangle<int> bounds, std::function<void(const juce::String&)> commit)
    {
        auto& label = part(std::make_unique<juce::Label>());
        label.setText(text, juce::dontSendNotification);
        label.setTitle(title);
        label.setEditable(false, true, false);
        label.setFont(style::font(style::metrics::small));
        label.setColour(juce::Label::backgroundColourId, palette::canvas);
        label.setBounds(bounds);
        label.onTextChange = [&label, commit] { commit(label.getText()); };
        return label;
    }
    juce::TextButton& button(const juce::String& text, const juce::String& title, juce::Rectangle<int> bounds, bool on, std::function<void()> click)
    {
        auto& b = part(std::make_unique<juce::TextButton>(text));
        b.setTitle(title);
        b.setToggleState(on, juce::dontSendNotification);
        b.setBounds(bounds);
        b.onClick = std::move(click);
        return b;
    }
    void apply(const juce::Result& result)
    {
        if (result.failed() && editor.onResult) editor.onResult(result);
        juce::MessageManager::callAsync([safe = juce::Component::SafePointer<RackEditor>(&editor)] { if (safe != nullptr) safe->changed(juce::Result::ok()); });
    }
    void build()
    {
        parts.clear();
        headers.clear();
        auto& session = editor.session;
        const auto found = session.macro(rack, id);
        if (!found) { setSize(width, 60); return; }
        const auto& macro = *found;
        // Row 1: name, type, default.
        field(macro.name, "Macro name", { 10, 8, 130, 22 }, [this](const juce::String& text) { apply(editor.session.renameMacro(rack, id, text)); });
        const char* kinds[] { "Knob", "Toggle", "Momentary" };
        for (int k = 0; k < 3; ++k)
            button(kinds[k], juce::String(kinds[k]) + " type", { 150 + k * 74, 8, 70, 22 }, static_cast<int>(macro.kind) == k,
                   [this, k] { apply(editor.session.setMacroKind(rack, id, static_cast<ProjectSession::MacroKind>(k))); });
        field(juce::String(juce::roundToInt(macro.defaultValue * 100.0)) + " %", "Default", { 440, 8, 60, 22 }, [this](const juce::String& text)
        { apply(editor.session.setMacroDefault(rack, id, text.retainCharacters("0123456789.").getDoubleValue() / 100.0)); });
        // Row 2: MIDI.
        const bool learning = session.learningMacro() == id;
        const auto midi = learning ? juce::String::fromUTF8("Move a controller…")
                        : macro.cc >= 0 ? "CC " + juce::String(macro.cc) + " ch " + juce::String(macro.channel) + (macro.device.isNotEmpty() ? juce::String::fromUTF8(" · ") + macro.device : juce::String())
                                        : juce::String::fromUTF8("No MIDI controller");
        auto& midiText = part(std::make_unique<juce::Label>());
        midiText.setText(midi, juce::dontSendNotification);
        midiText.setTitle("MIDI controller");
        midiText.setFont(style::font(style::metrics::small));
        midiText.setBounds(10, 34, 300, 22);
        button("Learn", "MIDI learn", { 320, 34, 70, 22 }, learning, [this] { editor.selectMacro(rack, id); editor.learnSelectedMacro(); sync(); });
        button("Clear", "Clear MIDI", { 396, 34, 70, 22 }, false, [this] { apply(editor.session.clearMacroMidi(rack, id)); });
        headers = { { "TARGET", 10 }, { "AT 0 %", 196 }, { "AT 100 %", 280 }, { "CURVE", 364 }, { "INVERT", 478 } };
        rows = static_cast<int>(macro.mappings.size());
        for (int i = 0; i < rows; ++i)
        {
            const auto mapping = macro.mappings[(size_t) i];
            const int y = 80 + i * rowHeight;
            auto& target = part(std::make_unique<juce::Label>());
            target.setText(mapping.label, juce::dontSendNotification);
            target.setFont(style::font(style::metrics::small));
            target.setBounds(10, y, 180, 22);
            const auto end = [this, i, mapping](bool high)
            {
                return [this, i, mapping, high](const juce::String& text)
                {
                    const auto value = editor.session.parseRackParameter(rack, mapping.node, mapping.parameter, text);
                    if (!value) { apply(juce::Result::fail("Type a value in the parameter's units.")); return; }
                    auto next = mapping;
                    (high ? next.at100 : next.at0) = *value;
                    apply(editor.session.setMacroMapping(rack, id, i, next));
                };
            };
            field(session.rackParameterText(rack, mapping.node, mapping.parameter, mapping.at0), "Value at 0 %", { 196, y, 78, 22 }, end(false));
            field(session.rackParameterText(rack, mapping.node, mapping.parameter, mapping.at100), "Value at 100 %", { 280, y, 78, 22 }, end(true));
            auto& curve = part(std::make_unique<juce::ComboBox>());
            curve.setTitle("Curve");
            curve.addItemList({ "Linear", "Equal power", "Exponential", "Logarithmic", "Step" }, 1);
            curve.setSelectedItemIndex(static_cast<int>(mapping.curve), juce::dontSendNotification);
            curve.setBounds(364, y, 108, 22);
            curve.onChange = [this, i, mapping, raw = &curve]
            {
                auto next = mapping;
                next.curve = static_cast<ProjectSession::MacroCurve>(raw->getSelectedItemIndex());
                apply(editor.session.setMacroMapping(rack, id, i, next));
            };
            button(mapping.invert ? "On" : "Off", "Invert", { 478, y, 50, 22 }, mapping.invert, [this, i, mapping]
            {
                auto next = mapping;
                next.invert = !mapping.invert;
                apply(editor.session.setMacroMapping(rack, id, i, next));
            });
            button(juce::String::fromUTF8("✕"), "Remove mapping", { 536, y, 24, 22 }, false, [this, i] { apply(editor.session.unmapMacro(rack, id, i)); });
        }
        setSize(width, 80 + std::max(1, rows) * rowHeight + 10);
        repaint();
    }
    RackEditor& editor;
    juce::String rack, id;
    std::vector<std::unique_ptr<juce::Component>> parts;
    std::vector<std::pair<juce::String, int>> headers;
    int rows = 0;
};

//==============================================================================
class RackEditor::Box final : public juce::Component
{
public:
    Box(RackEditor& owner, const ProjectSession::Rack& data, bool inWindow)
        : editor(owner), rack(data), graph(owner, data), strip(owner, data.id), windowed(inWindow), memoryKey(rack.id + (inWindow ? "#window" : ""))
    {
        addAndMakeVisible(strip);
        setTitle(rack.name);
        power.setTitle(rack.name + " power");
        power.setTooltip("Bypass or enable the whole rack");
        power.setToggleState(!rack.bypassed, juce::dontSendNotification);
        // The instrument rack's power is the Plugin slot's bypass; an insert's is its slot's.
        power.onClick = [this]
        {
            editor.changed(rack.slot < 0 ? editor.session.setInstrumentBypassed(editor.track, !rack.bypassed)
                                         : editor.session.setEffectBypassed(rack.slot, editor.track, !rack.bypassed));
        };
        addAndMakeVisible(power);
        name.setText(rack.name, juce::dontSendNotification);
        name.setTitle("Rack name");
        name.setFont(style::font().boldened());
        name.setEditable(false, true, false);
        name.setTooltip("Double-click to rename the rack");
        name.onTextChange = [this] { editor.changed(editor.session.renameRack(rack.id, name.getText())); };
        addAndMakeVisible(name);
        // D59.5: the rack's menu: Save rack as preset….
        more.setTitle("Rack menu");
        more.setTooltip(juce::String::fromUTF8("Rack menu: Save rack as preset…, Delete rack"));
        more.onClick = [this]
        {
            juce::PopupMenu menu;
            juce::PopupMenu::Item save(juce::String::fromUTF8("Save rack as preset…"));
            save.itemID = 1;
            const auto key = editor.shortcutFor ? editor.shortcutFor(command::rackSavePreset) : juce::String();
            save.shortcutKeyDescription = key;
            menu.addItem(std::move(save));
            juce::PopupMenu::Item remove("Delete rack");
            remove.itemID = 2;
            const auto removeKey = editor.shortcutFor ? editor.shortcutFor(command::rackDelete) : juce::String();
            remove.shortcutKeyDescription = removeKey;
            menu.addItem(std::move(remove));
            menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&more),
                [safe = juce::Component::SafePointer<RackEditor>(&editor), id = rack.id](int choice)
                {
                    if (safe == nullptr) return;
                    if (choice == 1) safe->savePreset(id);
                    if (choice == 2) safe->deleteRack(id);
                });
        };
        addAndMakeVisible(more);
        if (!windowed)
        {
            detach.setTooltip(editor.isDetached(rack.id) ? "Bring the rack's window to the front" : "Open the rack in its own resizable window");
            detach.onClick = [this] { editor.detach(rack.id); };
            addAndMakeVisible(detach);
        }
        scroller.setViewedComponent(&graph, false);
        scroller.setScrollBarsShown(true, true);
        scroller.setScrollBarThickness(10);
        scroller.onMoved = [this](juce::Point<int> position)
        {
            graph.placeEnds();
            graph.repaint();
            // Remembered in canvas coordinates: the graph's origin moves as its extent changes.
            if (placed) editor.scrollMemory[memoryKey] = position - graph.origin();
        };
        addAndMakeVisible(scroller);
    }
    void paint(juce::Graphics& g) override
    {
        g.setColour(palette::surface);
        g.fillRoundedRectangle(getLocalBounds().toFloat(), 2.0f);
        if (editor.focused == rack.id && !windowed)
        {
            g.setColour(palette::accent.withAlpha(0.8f));
            g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.75f), 2.0f, 1.5f);
        }
        g.setFont(style::font(style::metrics::small));
        g.setColour(palette::secondary);
        g.drawText(rack.slotName, 28, 0, 70, headerHeight, juce::Justification::centredLeft, true);
        if (rack.latencySamples > 0)
            g.drawText(juce::String(rack.latencySamples) + " smp", getWidth() - 166, 0, 100, headerHeight, juce::Justification::centredRight, true);
    }
    void resized() override
    {
        power.setBounds(8, (headerHeight - 16) / 2, 16, 16);
        name.setBounds(96, 4, std::max(0, getWidth() - 250), headerHeight - 8);
        detach.setBounds(getWidth() - 30, (headerHeight - 20) / 2, 20, 20);
        more.setBounds(getWidth() - (windowed ? 30 : 56), (headerHeight - 20) / 2, 22, 20);
        const int stripHeight = MacroStrip::heightFor(static_cast<int>(strip.cells.size()));
        strip.setBounds(4, headerHeight, getWidth() - 8, stripHeight);
        scroller.setBounds(getLocalBounds().withTrimmedTop(headerHeight + stripHeight + 2).reduced(4, 0).withTrimmedBottom(4));
        // The graph fills a viewport larger than its extent; a scroll bar is only paid for on the axis
        // that scrolls. The view stays on the same canvas spot while the extent changes.
        const int bar = scroller.getScrollBarThickness();
        const auto extent = graph.extent();
        const bool scrollsX = scroller.getWidth() < extent.getWidth(), scrollsY = scroller.getHeight() < extent.getHeight();
        const auto before = graph.origin();
        const auto view = scroller.getViewPosition();
        graph.fit(scroller.getWidth() - (scrollsY ? bar : 0), scroller.getHeight() - (scrollsX ? bar : 0));
        if (placed) scroller.setViewPosition(view + graph.origin() - before);
        graph.placeEnds();
        if (!placed && scroller.getWidth() > 0)
        {
            // The first layout restores where this graph was scrolled, or centres its nodes.
            const auto remembered = editor.scrollMemory.find(memoryKey);
            const auto content = graph.contentBounds();
            const auto start = remembered != editor.scrollMemory.end() ? remembered->second + graph.origin()
                             : content.getCentre() - juce::Point<int>(scroller.getMaximumVisibleWidth() / 2, scroller.getMaximumVisibleHeight() / 2);
            scroller.setViewPosition(start);
            placed = true;
        }
    }
    void mouseDown(const juce::MouseEvent&) override { editor.select(rack.id, {}, {}); }
    // Esc leaves map mode wherever focus sits inside the box.
    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key != juce::KeyPress::escapeKey || !editor.mapModeOn()) return false;
        editor.toggleMapMode();
        return true;
    }

    struct Scroller final : juce::Viewport
    {
        std::function<void(juce::Point<int>)> onMoved;
        void visibleAreaChanged(const juce::Rectangle<int>& area) override { if (onMoved) onMoved(area.getPosition()); }
    };
    RackEditor& editor;
    ProjectSession::Rack rack;
    Graph graph;
    MacroStrip strip;
    bool windowed;
    juce::String memoryKey;
    Scroller scroller;
    style::PowerButton power { "Rack power" };
    juce::Label name;
    style::DetachButton detach { "Detach rack" };
    juce::TextButton more { juce::String::fromUTF8("⋯") };
    bool placed = false;
};

//==============================================================================
// A detached rack: its box in a resizable window that stays in front of the project and passes
// the keys it does not use to the project, like a plugin window.
class RackEditor::Window final : public PluginWindow
{
public:
    Window(RackEditor& owner, const juce::String& rackID)
        : PluginWindow("Rack", palette::background, [&owner](const juce::KeyPress& key) { return owner.onWindowKey && owner.onWindowKey(key); },
                       Size::followsInterfaceScale),
          editor(owner), id(rackID)
    {
        // A top-level window does not inherit the app's look and feel; without it the scroll bars fall back to JUCE blue.
        setLookAndFeel(&owner.getLookAndFeel());
        setResizable(true, false);
        setResizeLimits(520, 320, 4000, 3000);
        rebuild();
        centreWithSize(1100, 680);
        setVisible(true);
    }
    ~Window() override { setLookAndFeel(nullptr); }
    void rebuild()
    {
        const auto rack = editor.session.rack(id);
        if (!rack) return;
        setName(rack->name + juce::String::fromUTF8(" — ") + editor.session.trackName(editor.track));
        const auto size = box != nullptr ? box->getBounds() : juce::Rectangle<int>(0, 0, 1100, 680);
        auto next = std::make_unique<Box>(editor, *rack, true);
        next->setSize(std::max(520, size.getWidth()), std::max(320, size.getHeight()));
        setContentNonOwned(next.get(), true);
        box = std::move(next);
    }
    void closeButtonPressed() override
    {
        // Deleting the window inside its own callback is unsafe; the editor drops it on the next turn.
        setVisible(false);
        juce::MessageManager::callAsync([safe = juce::Component::SafePointer<RackEditor>(&editor), rack = id]
        {
            if (safe == nullptr) return;
            safe->windows.erase(rack);
            safe->built.clear();
            safe->refresh();
        });
    }
    RackEditor& editor;
    juce::String id;
    std::unique_ptr<Box> box;
};

//==============================================================================
// D59.4 review 3: a folded rack in the tab: power, name and slot on a 32 px spine. A click opens it in
// place of the others; Shift-click opens it beside them.
class RackEditor::Spine final : public juce::Component, public juce::SettableTooltipClient
{
public:
    Spine(RackEditor& owner, const ProjectSession::Rack& data) : editor(owner), rack(data)
    {
        setTitle(rack.name + " (folded rack)");
        setTooltip(rack.name + " (" + rack.slotName + "): click to open this rack; Shift-click opens it beside the open ones");
        power.setTitle(rack.name + " power");
        power.setTooltip("Bypass or enable the whole rack");
        power.setToggleState(!rack.bypassed, juce::dontSendNotification);
        power.onClick = [this]
        {
            editor.changed(rack.slot < 0 ? editor.session.setInstrumentBypassed(editor.track, !rack.bypassed)
                                         : editor.session.setEffectBypassed(rack.slot, editor.track, !rack.bypassed));
        };
        addAndMakeVisible(power);
    }
    void paint(juce::Graphics& g) override
    {
        g.setColour(palette::surface);
        g.fillRoundedRectangle(getLocalBounds().toFloat(), 2.0f);
        if (editor.focused == rack.id)
        {
            g.setColour(palette::accent.withAlpha(0.8f));
            g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.75f), 2.0f, 1.5f);
        }
        // Name, then slot, reading upward from under the power glyph.
        const auto bold = style::font(12.0f).boldened(), small = style::font(style::metrics::small);
        const int nameLength = juce::roundToInt(juce::TextLayout::getStringWidth(bold, rack.name)) + 2;
        const int slotLength = juce::roundToInt(juce::TextLayout::getStringWidth(small, rack.slotName)) + 2;
        const auto upward = [&](const juce::String& text, const juce::Font& font, juce::Colour colour, int top, int length)
        {
            juce::Graphics::ScopedSaveState state(g);
            g.addTransform(juce::AffineTransform::rotation(-juce::MathConstants<float>::halfPi).translated(0.0f, static_cast<float>(top + length)));
            g.setFont(font);
            g.setColour(colour);
            g.drawText(text, 0, (getWidth() - 16) / 2, length, 16, juce::Justification::centredLeft, false);
        };
        upward(rack.name, bold, rack.bypassed ? palette::secondary : palette::text, 30, std::min(nameLength, std::max(0, getHeight() - 30 - slotLength - 16)));
        upward(rack.slotName, small, palette::secondary, 30 + std::min(nameLength, std::max(0, getHeight() - 30 - slotLength - 16)) + 8, slotLength);
    }
    void resized() override { power.setBounds((getWidth() - 16) / 2, 8, 16, 16); }
    void mouseDown(const juce::MouseEvent& event) override
    {
        if (event.mods.isShiftDown()) editor.changed(editor.session.setRackFolded(rack.id, false));
        else editor.focusRack(rack.id);
    }
    RackEditor& editor;
    ProjectSession::Rack rack;
    style::PowerButton power { "Rack power" };
};

//==============================================================================
// D59.4: every mod cable on one control: source, amount (-100 % to +100 %), curve, invert, remove;
// the base and the resulting swing under them. A callout like the mapping editor; each edit is one undo step.
class RackEditor::ModulationEditor final : public juce::Component, private juce::AsyncUpdater
{
public:
    ModulationEditor(RackEditor& owner, juce::String rackID, juce::String nodeID, juce::String parameterID)
        : editor(owner), rack(std::move(rackID)), node(std::move(nodeID)), parameter(std::move(parameterID))
    {
        setTitle("Modulation");
        build();
    }
    ~ModulationEditor() override { cancelPendingUpdate(); }
    void sync() { if (!orphaned) triggerAsyncUpdate(); }
    void orphan()
    {
        orphaned = true;
        cancelPendingUpdate();
        setEnabled(false);
        if (auto* box = findParentComponentOfClass<juce::CallOutBox>()) box->dismiss();
    }
    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key != juce::KeyPress::escapeKey) return false;
        if (auto* box = findParentComponentOfClass<juce::CallOutBox>()) box->dismiss();
        return true;
    }
    void paint(juce::Graphics& g) override
    {
        g.setFont(style::font(style::metrics::small));
        g.setColour(palette::secondary);
        g.drawText(title, 10, 6, width - 20, 16, juce::Justification::centredLeft, true);
        for (const auto& [text, x] : std::initializer_list<std::pair<const char*, int>> { { "SOURCE", 10 }, { "AMOUNT", 130 }, { "CURVE", 290 }, { "INVERT", 404 } })
            g.drawText(text, x, 26, 100, 14, juce::Justification::centredLeft, false);
        g.drawText(footer, 10, getHeight() - 24, width - 20, 16, juce::Justification::centredLeft, true);
    }
    static constexpr int width = 480, rowHeight = 26;

private:
    void handleAsyncUpdate() override
    {
        if (orphaned) return;
        for (auto& child : parts)
            if (auto* label = dynamic_cast<juce::Label*>(child.get()); label != nullptr && label->isBeingEdited()) return;
        build();
    }
    bool orphaned = false;
    template <typename T> T& part(std::unique_ptr<T> created)
    {
        auto& raw = *created;
        addAndMakeVisible(raw);
        parts.push_back(std::move(created));
        return raw;
    }
    void apply(const juce::Result& result)
    {
        if (result.failed() && editor.onResult) editor.onResult(result);
        juce::MessageManager::callAsync([safe = juce::Component::SafePointer<RackEditor>(&editor)] { if (safe != nullptr) safe->changed(juce::Result::ok()); });
    }
    static juce::String percentText(double amount) { return (amount > 0 ? "+" : "") + juce::String(juce::roundToInt(amount * 100.0)) + " %"; }
    void build()
    {
        parts.clear();
        auto& session = editor.session;
        std::vector<ProjectSession::Modulation> rows;
        for (const auto& m : session.modulations(rack)) if (m.node == node && m.parameter == parameter) rows.push_back(m);
        title = rows.empty() ? juce::String("Modulation") : rows.front().label + juce::String::fromUTF8(" · modulation");
        int y = 42;
        for (const auto& m : rows)
        {
            auto& source = part(std::make_unique<juce::Label>());
            source.setText(m.sourceName, juce::dontSendNotification);
            source.setTitle("Source");
            source.setFont(style::font(style::metrics::small));
            source.setColour(juce::Label::backgroundColourId, palette::field);
            source.setBounds(10, y, 112, 22);
            auto& amount = part(std::make_unique<juce::Slider>(juce::Slider::LinearHorizontal, juce::Slider::NoTextBox));
            amount.setTitle("Amount");
            amount.setRange(-1.0, 1.0, 0.0);
            amount.setValue(m.amount, juce::dontSendNotification);
            amount.setDoubleClickReturnValue(true, 0.0);
            amount.setTooltip("The amount, -100 % to +100 % of the control's range; double-click for 0");
            amount.setBounds(130, y, 100, 22);
            auto& typed = part(std::make_unique<juce::Label>());
            typed.setText(percentText(m.amount), juce::dontSendNotification);
            typed.setTitle("Amount value");
            typed.setEditable(false, true, false);
            typed.setFont(style::font(style::metrics::small));
            typed.setColour(juce::Label::backgroundColourId, palette::canvas);
            typed.setBounds(234, y, 50, 22);
            amount.onDragStart = [this] { editor.session.beginChannelGesture("Modulation amount"); };
            amount.onDragEnd = [this] { editor.session.endChannelGesture(); apply(juce::Result::ok()); };
            amount.onValueChange = [this, m, raw = &amount, text = &typed]
            {
                auto next = m;
                next.amount = raw->getValue();
                text->setText(percentText(next.amount), juce::dontSendNotification);
                const auto result = editor.session.setModulation(rack, next);
                if (result.failed() && editor.onResult) editor.onResult(result);
            };
            typed.onTextChange = [this, m, raw = &typed]
            {
                auto next = m;
                next.amount = raw->getText().retainCharacters("0123456789.-").getDoubleValue() / 100.0;
                apply(editor.session.setModulation(rack, next));
            };
            auto& curve = part(std::make_unique<juce::ComboBox>());
            curve.setTitle("Curve");
            curve.addItemList({ "Linear", "Equal power", "Exponential", "Logarithmic", "Step" }, 1);
            curve.setSelectedItemIndex(static_cast<int>(m.curve), juce::dontSendNotification);
            curve.setBounds(290, y, 108, 22);
            curve.onChange = [this, m, raw = &curve]
            {
                auto next = m;
                next.curve = static_cast<ProjectSession::MacroCurve>(raw->getSelectedItemIndex());
                apply(editor.session.setModulation(rack, next));
            };
            auto& invert = part(std::make_unique<juce::TextButton>(m.invert ? "On" : "Off"));
            invert.setTitle("Invert");
            invert.setToggleState(m.invert, juce::dontSendNotification);
            invert.setBounds(404, y, 40, 22);
            invert.onClick = [this, m] { auto next = m; next.invert = !m.invert; apply(editor.session.setModulation(rack, next)); };
            auto& remove = part(std::make_unique<juce::TextButton>(juce::String::fromUTF8("✕")));
            remove.setTitle("Remove modulation");
            remove.setTooltip("Remove this mod cable");
            remove.setBounds(450, y, 22, 22);
            remove.onClick = [this, m] { apply(editor.session.unmodulate(rack, m.source, m.node, m.parameter)); };
            y += rowHeight;
        }
        footer.clear();
        if (const auto view = session.modulationView(rack, node, parameter))
        {
            const auto text = [&](double normalised) { return session.rackParameterText(rack, node, parameter, normalised); };
            footer << "Base " << text(view->base) << "    Swing " << text(view->low) << juce::String::fromUTF8(" – ") << text(view->high);
        }
        setSize(width, y + 34);
        repaint();
    }
    RackEditor& editor;
    juce::String rack, node, parameter, title, footer;
    std::vector<std::unique_ptr<juce::Component>> parts;
};

void RackEditor::selectModulation(const juce::String& rack, const ProjectSession::Modulation& m)
{
    select(rack, {}, {});
    modSelection = m;
    repaintGraphs();
}

void RackEditor::editModulation(const juce::String& rack, const juce::String& node, const juce::String& parameter, juce::Rectangle<int> screenArea)
{
    if (modulationEditor != nullptr)
        if (auto* box = modulationEditor->findParentComponentOfClass<juce::CallOutBox>()) box->dismiss();
    auto content = std::make_unique<ModulationEditor>(*this, rack, node, parameter);
    modulationEditor = content.get();
    auto& callout = juce::CallOutBox::launchAsynchronously(std::move(content), screenArea, nullptr);
    callout.setLookAndFeel(&getLookAndFeel());
}

void RackEditor::showSidechainSources(const juce::String& rack)
{
    NodeView* rail = nullptr;
    forEachBox([&](Box& box)
    {
        if (box.rack.id != rack || (rail != nullptr && !box.windowed)) return;
        for (auto& view : box.graph.nodes) if (view->node.id == ProjectSession::rackInput) rail = view.get();
    });
    if (rail != nullptr && rail->isShowing()) rail->showSidechainMenu();
}


//==============================================================================
//==============================================================================
// D59.5: the installed plugins of one kind with a search, in a callout beside the node it replaces
// (an Empty node or a missing plugin). Return or a double-click chooses; the node keeps its cables.
RackEditor::RackEditor(ProjectSession& owner) : session(owner)
{
    setTitle("FX Racks");
    view.setViewedComponent(&content, false);
    view.setScrollBarsShown(false, true);
    addAndMakeVisible(view);
    empty.setJustificationType(juce::Justification::centred);
    empty.setColour(juce::Label::textColourId, palette::secondary);
    addChildComponent(empty);
    saver.onResult = [this](const juce::Result& result) { if (onResult) onResult(result); };
    saver.onSaved = [this] { if (onPresetSaved) onPresetSaved(); };
    startTimerHz(30);
}

RackEditor::~RackEditor()
{
    stopTimer();
    // An open callout refers to this editor: it stops listening now and closes on the next message.
    if (auto* open = dynamic_cast<MappingEditor*>(mappingEditor.getComponent())) open->orphan();
    if (auto* open = dynamic_cast<ModulationEditor*>(modulationEditor.getComponent())) open->orphan();
    windows.clear();
}

void RackEditor::paint(juce::Graphics& g) { g.fillAll(palette::canvas); }

void RackEditor::resized()
{
    view.setBounds(getLocalBounds());
    empty.setBounds(view.getBounds());
    // Spines and New rack keep their width; the open racks share the rest, never under a usable minimum
    // (the row scrolls then).
    const int open = static_cast<int>(boxes.size());
    const int fixed = gap + static_cast<int>(spines.size()) * (spineWidth + gap) + (newRack ? newRackWidth + gap : 0);
    const int boxWidth = open > 0 ? std::max(minimumBoxWidth, (view.getWidth() - fixed) / open - gap) : 0;
    const int width = fixed + open * (boxWidth + gap);
    const int height = std::max(0, getHeight() - (width > view.getWidth() ? view.getScrollBarThickness() : 0));
    int x = gap;
    for (auto* item : row)
    {
        const int w = dynamic_cast<Spine*>(item) != nullptr ? spineWidth : boxWidth;
        item->setBounds(x, gap, w, std::max(0, height - gap * 2));
        x += w + gap;
    }
    if (newRack) newRack->setBounds(x, gap, newRackWidth, std::max(0, height - gap * 2));
    content.setSize(std::max(width, view.getWidth()), height);
}

void RackEditor::paintOverChildren(juce::Graphics& g)
{
    // D59.5: where a dropped preset lands: the end of the chain, before New rack; an instrument preset
    // in the Plugin slot, first in the row.
    if (!dropHover || newRack == nullptr) return;
    // D100: an audio track has no Plugin slot, so an instrument or instrument preset shows no target.
    if (dropInstrument && trackKind::isAudio(track)) return;
    const auto at = getLocalArea(&content, dropInstrument && !boxes.empty() ? boxes.front()->getBounds() : newRack->getBounds());
    g.setColour(palette::accent);
    g.fillRoundedRectangle(static_cast<float>(at.getX() - gap / 2 - 1), static_cast<float>(at.getY()), 2.0f, static_cast<float>(at.getHeight()), 1.0f);
}

void RackEditor::insertPreset(const juce::ValueTree& preset, const juce::String& name, const juce::String& fill)
{
    const auto target = session.selectedTrackIdentity();
    if (!target.isValid()) return;
    if (!preset.hasType(ProjectSession::rackPresetType)) { changed(juce::Result::fail(name + " could not be read as a rack preset.")); return; }
    juce::Component::SafePointer<RackEditor> safe(this);
    const auto load = [safe, target, preset, fill](bool replace)
    {
        if (safe == nullptr) return;
        juce::String created;
        const auto result = safe->session.loadRackPreset(target, preset, fill, replace, &created);
        safe->changed(result);
        if (result.wasOk()) safe->focusRack(created);
    };
    if (fill.isEmpty() && ProjectSession::presetIsInstrument(preset) && session.instrumentName(target) != "None")
    {
        questionOpen = true;
        presetQuestion = style::Dialog::showScopedAsync(style::Dialog::Options()
            .withTitle("Replace the instrument " + session.instrumentName(target) + " on " + session.trackName(target) + "?")
            .withMessage(name + " takes the Plugin slot. One undo step.")
            .withAssociatedComponent(this).withButton("Cancel", 0).withButton("Replace", 1),
            [safe, load](int answer)
            {
                if (safe == nullptr) return;
                safe->questionOpen = false;
                if (answer == 1) load(true);
            });
        return;
    }
    load(false);
}

void RackEditor::deleteRack(const juce::String& rackID)
{
    const auto id = rackID.isNotEmpty() ? rackID : focused;
    if (!session.rack(id)) return;
    const auto result = session.deleteRack(id);
    if (id == focused) select({}, {}, {});
    changed(result);
}

void RackEditor::savePreset(const juce::String& rackID)
{
    const auto id = rackID.isNotEmpty() ? rackID : focused;
    const auto rack = session.rack(id);
    if (!rack) return;
    saver.open(*this, { session.rackLibraryRoot(), presetLibrary::rackExtension, juce::String::fromUTF8("Save rack as preset"),
                        "Saves the graph, plugin states, macros, mappings, modulators, snapshots and pinned macros.", rack->name,
                        [this, id] { return session.rackPreset(id); } });
}

bool RackEditor::canReplaceMissing() const
{
    if (focused.isEmpty() || nodeSelection.size() != 1) return false;
    const auto rack = session.rack(focused);
    if (!rack) return false;
    for (const auto& node : rack->nodes) if (node.id == nodeSelection[0]) return node.missing;
    return false;
}

void RackEditor::replaceMissing()
{
    if (!canReplaceMissing()) return;
    juce::Rectangle<int> area = getScreenBounds().withSizeKeepingCentre(10, 10);
    forEachBox([&](Box& box)
    {
        if (box.rack.id != focused) return;
        for (auto& view : box.graph.nodes) if (view->node.id == nodeSelection[0] && view->isShowing()) area = view->getScreenBounds();
    });
    choosePlugin(focused, nodeSelection[0], area);
}

void RackEditor::choosePlugin(const juce::String& rackID, const juce::String& nodeID, juce::Rectangle<int> screenArea)
{
    const auto rack = session.rack(rackID);
    if (!rack) return;
    const Node* target = nullptr;
    for (const auto& node : rack->nodes) if (node.id == nodeID) target = &node;
    if (target == nullptr || !(target->missing || target->type == rackNode::emptyType)) return;
    // A missing plugin is replaced by one of its kind (an instrument keeps its MIDI pin); an Empty node in an
    // instrument rack takes an instrument or an effect, elsewhere an effect.
    const bool missingInstrument = target->missing && !target->inputs.empty() && target->inputs.front().midi;
    juce::Array<juce::PluginDescription> plugins;
    juce::String kind = "Audio effects";
    if (target->missing ? missingInstrument : rack->instrument) { plugins = session.instruments(); kind = "Instruments"; }
    if (!target->missing && rack->instrument) { plugins.addArray(session.effects()); kind = "Plugins"; }
    if (plugins.isEmpty() && kind == "Audio effects") plugins = session.effects();
    const auto title = target->missing ? "Replace " + target->name : juce::String("Choose a plugin");
    const auto note = target->missing ? juce::String::fromUTF8("Keeps position and cables · ") + target->name + juce::String::fromUTF8("'s state is dropped · one undo step")
                                      : juce::String::fromUTF8("Takes the Empty node's place and cables · one undo step");
    juce::Component::SafePointer<RackEditor> safe(this);
    picker = PluginPicker::launch(std::make_unique<PluginPicker>(session, title, plugins, kind, note, target->missing ? "Replace" : "Choose",
        [safe, rackID, nodeID](const juce::PluginDescription& plugin)
        { if (safe != nullptr) safe->changed(safe->session.replaceRackNode(rackID, nodeID, plugin)); }), screenArea);
}

bool RackEditor::isInterestedInDragSource(const SourceDetails& details)
{
    // JUCE asks with the drag's start position (inside the browser), so where it hovers is checked on move and drop.
    return (PresetList::isPresetDrag(details.description) || PluginList::pluginFor(details.description)) && track.isValid();
}

void RackEditor::itemDragEnter(const SourceDetails& details) { itemDragMove(details); }

void RackEditor::itemDragMove(const SourceDetails& details)
{
    const auto plugin = PluginList::pluginFor(details.description);
    dropInstrument = plugin ? plugin->isInstrument : PresetList::dragIsInstrument(details.description);
    if (!dropHover) { dropHover = true; repaint(); }
}

void RackEditor::itemDragExit(const SourceDetails&)
{
    dropHover = false;
    repaint();
}

void RackEditor::itemDropped(const SourceDetails& details)
{
    const bool over = dropHover;
    dropHover = false;
    repaint();
    if (!over) return;
    // D94: a plugin on the row: an effect is a normal insert at the end of the chain, an instrument takes the Plugin slot.
    if (const auto plugin = PluginList::pluginFor(details.description))
    {
        if (plugin->isInstrument) { if (onInstrumentDropped) onInstrumentDropped(track, *plugin); return; }
        changed(session.loadEffect(*plugin, track));
        return;
    }
    juce::String name;
    const auto preset = PresetList::presetFor(details.description, &name);
    insertPreset(preset, name);
}

void RackEditor::forEachBox(const std::function<void(Box&)>& visit) const
{
    for (auto& box : boxes) visit(*box);
    for (auto& [id, window] : windows) if (window->box) visit(*window->box);
}

void RackEditor::repaintGraphs()
{
    forEachBox([](Box& box) { box.graph.repaint(); });
}

void RackEditor::timerCallback()
{
    // The flow animation runs while the transport plays or the track sounds (an instrument played
    // live), held half a second past the last signal so it does not flicker; only with a graph on screen.
    // shortcut: the signal is the selected track's meter, so a window kept for another track's rack
    // animates with the selected track; read the rack's own track if that ever matters.
    const bool visible = isShowing() || !windows.empty();
    // Macro values moved anywhere (a lane, the mixer, a controller) follow here at the timer rate.
    if (visible && session.macroValueRevision() != seenMacroRevision)
    {
        seenMacroRevision = session.macroValueRevision();
        syncValues();
    }
    if (visible) forEachBox([](Box& box) { for (auto& node : box.graph.nodes) node->syncActive(); });
    // D59.4: modulators and the controls they move show their live values at this rate.
    if (visible)
        forEachBox([](Box& box)
        {
            const bool live = std::any_of(box.graph.nodes.begin(), box.graph.nodes.end(), [](auto& view) { return view->node.modulator; });
            if (!live) return;
            for (auto& view : box.graph.nodes) view->repaint();
            box.strip.repaint();
        });
    const auto level = visible && track.isValid() ? session.trackMeter(track, 2) : ProjectSession::MeterReading {};
    quietTicks = std::max(level.leftDb, level.rightDb) > -70.0 ? 15 : std::max(0, quietTicks - 1);
    flowing = visible && (session.isPlaying() || quietTicks > 0);
    if (flowing) { phase = std::fmod(phase + 1.1f, flowSpacing * 1000.0f); repaintGraphs(); }
    else if (phase != 0.0f) { phase = 0.0f; repaintGraphs(); }
}

// D59.2: what about macros needs new views (not their values): count, names, kinds, pins, MIDI and mapping targets.
juce::String RackEditor::macroSignature(const juce::String& rackID) const
{
    juce::String text;
    for (const auto& macro : session.macros(rackID))
    {
        text << "^" << macro.id << macro.name << int(macro.kind) << int(macro.pinned) << macro.cc;
        for (const auto& mapping : macro.mappings) text << "@" << mapping.node << mapping.parameter;
    }
    return text << "!" << session.armedMacro() << session.learningMacro();
}

juce::String RackEditor::signature() const
{
    juce::String text = track.isValid() ? session.trackName(track) : juce::String();
    for (const auto& rack : racks)
    {
        text << "|" << rack.id << rack.name << rack.slot << int(rack.bypassed) << rack.latencySamples << int(isDetached(rack.id)) << int(rack.folded);
        for (const auto& node : rack.nodes)
        {
            text << ";" << node.id << node.name << node.position.toString() << int(node.bypassed) << int(node.outputs.size()) << int(node.inputs.size())
                 << int(node.folded) << (node.type == rackNode::articulationType ? sendsWidth(node) : 0);
            // D59.3b: articulation names label the output pins; CC Remap rows are views of their own.
            for (const auto& pin : node.outputs) text << pin.name;
            text << node.listRows << session.rackNodeText(rack.id, node.id, "map");
            // D59.3a: a MIDI Filter shows one chip per listed CC.
            for (const auto cc : session.rackNodeControllers(rack.id, node.id)) text << "c" << cc;
        }
        for (const auto& cable : rack.cables) text << "," << cable.source << cable.sourcePin << cable.dest << cable.destPin;
        for (const auto& node : rack.nodes) text << "~" << node.exposed.joinIntoString(",");
        text << macroSignature(rack.id);
        // D59.4: mod cables (not their amounts, which sync in place) and the snapshots' existence.
        for (const auto& m : session.modulations(rack.id)) text << "%" << m.source << m.node << m.parameter;
        const auto snapshots = session.snapshots(rack.id);
        text << "s" << int(snapshots.storedA) << int(snapshots.storedB) << int(snapshots.pinned);
        // Linking a sidechain source lights Rack In's SC pin and its cables.
        if (const auto plugin = session.rackPluginState(rack.id); plugin.isValid())
            for (const auto& source : session.sidechainSources(plugin)) text << "c" << int(source.linked);
    }
    return text;
}

void RackEditor::refresh()
{
    track = session.selectedTrackIdentity();
    racks = track.isValid() ? session.racks(track) : std::vector<ProjectSession::Rack> {};
    // A window outlives a track change, but not its rack.
    for (auto it = windows.begin(); it != windows.end();)
        it = session.rack(it->first) ? std::next(it) : windows.erase(it);
    if (focused.isNotEmpty() && !session.rack(focused)) select({}, {}, {});
    juce::String now = signature() + "#" + juce::String(int(track.isValid()));
    for (auto& [id, window] : windows)
        if (const auto rack = session.rack(id))
        {
            now << "#w" << id << rack->name << int(rack->bypassed);
            for (const auto& node : rack->nodes)
            {
                now << node.id << node.position.toString() << int(node.bypassed) << int(node.outputs.size()) << int(node.inputs.size()) << int(node.folded)
                    << (node.type == rackNode::articulationType ? sendsWidth(node) : 0);
                for (const auto cc : session.rackNodeControllers(id, node.id)) now << "c" << cc;
            }
            for (const auto& cable : rack->cables) now << cable.source << cable.sourcePin << cable.dest << cable.destPin;
            for (const auto& node : rack->nodes) now << "~" << node.exposed.joinIntoString(",");
            now << macroSignature(id);
        }
    if (now != built)
    {
        rebuild();
        for (auto& [id, window] : windows) window->rebuild();
    }
    else syncValues();
    built = now;
    // Map mode and learning end when their rack is gone.
    if (session.armedMacroRack().isNotEmpty() && !session.rack(session.armedMacroRack())) session.armMacroMap({}, {});
    if (macroRack.isNotEmpty() && !session.macro(macroRack, macroSelection)) { macroRack.clear(); macroSelection.clear(); }
    if (auto* open = dynamic_cast<MappingEditor*>(mappingEditor.getComponent())) open->sync();
    if (auto* open = dynamic_cast<ModulationEditor*>(modulationEditor.getComponent())) open->sync();
    repaint();
}

void RackEditor::syncValues()
{
    forEachBox([this](Box& box)
    {
        box.graph.macros = session.macros(box.rack.id);
        box.graph.mods = session.modulations(box.rack.id);
        box.strip.sync();
        for (auto& node : box.graph.nodes) node->sync();
    });
}

RackEditor::MacroCell* RackEditor::cellOf(const juce::String& rack, const juce::String& macro) const
{
    MacroCell* found = nullptr;
    forEachBox([&](Box& box)
    {
        if (box.rack.id != rack) return;
        for (auto& cell : box.strip.cells)
            if (cell->macro.id == macro && (found == nullptr || box.windowed)) found = cell.get();
    });
    return found;
}

void RackEditor::selectMacro(const juce::String& rack, const juce::String& macro)
{
    macroRack = rack;
    macroSelection = macro;
    if (focused != rack) select(rack, {}, {});
    // Map mode stays on while macros change: the macro clicked is the one the next touches map.
    if (mapModeOn() && session.armedMacro() != macro)
    {
        session.armMacroMap(rack, macro);
        built.clear();
        refresh();
        return;
    }
    forEachBox([](Box& box) { for (auto& cell : box.strip.cells) cell->repaint(); });
}

bool RackEditor::hasSelectedMacro() const { return macroRack.isNotEmpty() && session.macro(macroRack, macroSelection).has_value(); }

void RackEditor::toggleMapMode()
{
    if (session.armedMacro().isNotEmpty() && (session.armedMacro() == macroSelection || !hasSelectedMacro())) session.armMacroMap({}, {});
    else if (hasSelectedMacro()) session.armMacroMap(macroRack, macroSelection);
    built.clear(); // controls change how they take clicks
    refresh();
}

juce::String RackEditor::macroCountLoss(const juce::String& rack, int count) const
{
    const auto all = session.macros(rack);
    int mappings = 0, controllers = 0, pins = 0;
    for (size_t i = static_cast<size_t>(std::max(0, count)); i < all.size(); ++i)
    {
        mappings += static_cast<int>(all[i].mappings.size());
        controllers += all[i].cc >= 0 ? 1 : 0;
        pins += all[i].pinned ? 1 : 0;
    }
    if (mappings + controllers + pins == 0) return {};
    juce::StringArray parts;
    const auto counted = [&](int n, const char* one, const char* many) { if (n > 0) parts.add(juce::String(n) + " " + (n == 1 ? one : many)); };
    counted(mappings, "mapping", "mappings");
    counted(controllers, "learned MIDI controller", "learned MIDI controllers");
    counted(pins, "pin", "pins");
    const auto first = count + 1, last = static_cast<int>(all.size());
    return (first == last ? "Macro " + juce::String(first) + " has " : "Macros " + juce::String(first) + juce::String::fromUTF8("–") + juce::String(last) + " have ")
         + parts.joinIntoString(", ") + ".";
}

void RackEditor::setMacroCount(const juce::String& rack, int count)
{
    const auto loss = macroCountLoss(rack, count);
    if (loss.isEmpty()) { changed(session.setMacroCount(rack, count)); return; }
    juce::Component::SafePointer<RackEditor> safe(this);
    countConfirmation = style::Dialog::showScopedAsync(style::Dialog::Options().withTitle("Remove macros?")
        .withMessage(loss + " Remove them with their mappings? This can be undone.")
        .withAssociatedComponent(this).withButton("Cancel", 0).withButton("Remove", 1),
        [safe, rack, count](int result)
        {
            // The box owns this callback: it must not be destroyed from inside it.
            if (safe == nullptr) return;
            safe->countQuestionOpen = false;
            if (result == 1) safe->changed(safe->session.setMacroCount(rack, count));
        });
    countQuestionOpen = true;
}

void RackEditor::learnSelectedMacro()
{
    if (!hasSelectedMacro()) return;
    session.learnMacroMidi(macroRack, macroSelection);
    built.clear();
    refresh();
}

void RackEditor::pinSelectedMacro()
{
    if (const auto macro = hasSelectedMacro() ? session.macro(macroRack, macroSelection) : std::nullopt)
        changed(session.setMacroPinned(macroRack, macroSelection, !macro->pinned));
}

void RackEditor::resetSelectedMacro()
{
    if (hasSelectedMacro()) changed(session.resetMacro(macroRack, macroSelection));
}

void RackEditor::renameSelectedMacro()
{
    if (auto* cell = hasSelectedMacro() ? cellOf(macroRack, macroSelection) : nullptr) cell->rename();
}

void RackEditor::editSelectedMacro()
{
    auto* cell = hasSelectedMacro() ? cellOf(macroRack, macroSelection) : nullptr;
    if (cell == nullptr || !cell->isShowing()) return;
    if (mappingEditor != nullptr)
        if (auto* box = mappingEditor->findParentComponentOfClass<juce::CallOutBox>()) box->dismiss();
    auto content = std::make_unique<MappingEditor>(*this, macroRack, macroSelection);
    mappingEditor = content.get();
    auto& callout = juce::CallOutBox::launchAsynchronously(std::move(content), cell->getScreenBounds(), nullptr);
    callout.setLookAndFeel(&getLookAndFeel());
}

void RackEditor::rebuild()
{
    row.clear();
    boxes.clear();
    spines.clear();
    newRack.reset();
    empty.setVisible(!track.isValid());
    empty.setText("Select a track to see its racks.", juce::dontSendNotification);
    if (track.isValid())
    {
        for (const auto& rack : racks)
        {
            if (rack.folded)
            {
                spines.push_back(std::make_unique<Spine>(*this, rack));
                row.push_back(spines.back().get());
            }
            else
            {
                boxes.push_back(std::make_unique<Box>(*this, rack, false));
                row.push_back(boxes.back().get());
            }
            content.addAndMakeVisible(*row.back());
        }
        const bool linked = session.isLinkedTrack(track);
        if (!linked || racks.empty())
        {
            newRack = std::make_unique<juce::TextButton>("+ New rack");
            newRack->setTitle("New rack");
            newRack->setTooltip(linked ? "Put a rack around the instrument it plays, for MIDI nodes and articulations"
                                       : "Add an empty rack as the last insert of " + session.trackName(track));
            newRack->onClick = [this] { addRack(); };
            content.addAndMakeVisible(*newRack);
        }
    }
    resized();
}

void RackEditor::focusRack(juce::String rackID)
{
    refresh();
    // Swaps the rack in: it opens and the track's other racks fold to spines.
    for (const auto& rack : racks) session.setRackFolded(rack.id, rack.id != rackID);
    refresh();
    select(rackID, {}, {});
    for (auto& box : boxes)
        if (box->rack.id == rackID) view.setViewPosition(std::max(0, box->getX() - gap), 0);
}

juce::Component* RackEditor::spineOf(int index) const
{
    return juce::isPositiveAndBelow(index, spineCount()) ? spines[static_cast<size_t>(index)].get() : nullptr;
}

void RackEditor::foldSelection()
{
    const auto rack = focused.isNotEmpty() ? session.rack(focused) : std::nullopt;
    if (!rack || nodeSelection.isEmpty()) return;
    // Mixed selection: one press folds all; when every node is already folded it opens them.
    bool allFolded = true;
    for (const auto& node : rack->nodes)
        if (nodeSelection.contains(node.id) && !node.folded) allFolded = false;
    changed(session.setRackNodesFolded(focused, nodeSelection, !allFolded));
}

void RackEditor::foldAll(bool folded)
{
    const auto rack = focused.isNotEmpty() ? session.rack(focused) : std::nullopt;
    if (!rack) return;
    juce::StringArray all;
    for (const auto& node : rack->nodes) if (!isEnd(node)) all.add(node.id);
    changed(session.setRackNodesFolded(focused, all, folded));
}

void RackEditor::foldFocusedRack()
{
    const auto rack = focused.isNotEmpty() ? session.rack(focused) : std::nullopt;
    if (!rack) return;
    bool folded = false;
    for (const auto& shown : racks) if (shown.id == focused) folded = shown.folded;
    changed(session.setRackFolded(focused, !folded));
}

bool RackEditor::canFocusAdjacentRack() const
{
    const auto target = session.selectedTrackIdentity();
    return target.isValid() && session.racks(target).size() > 1;
}

void RackEditor::focusAdjacentRack(int step)
{
    refresh();
    if (racks.empty()) return;
    int at = -1;
    for (size_t i = 0; i < racks.size(); ++i) if (racks[i].id == focused) at = static_cast<int>(i);
    if (at < 0) for (size_t i = 0; i < racks.size(); ++i) if (!racks[i].folded) { at = static_cast<int>(i); break; }
    const int count = static_cast<int>(racks.size());
    const int next = at < 0 ? (step > 0 ? 0 : count - 1) : ((at + step) % count + count) % count;
    focusRack(racks[(size_t) next].id);
}


void RackEditor::select(const juce::String& rack, const juce::StringArray& nodes, const std::vector<ProjectSession::RackCable>& cables)
{
    focused = rack;
    modSelection.reset();
    nodeSelection = nodes;
    nodeSelection.removeString(ProjectSession::rackInput);
    nodeSelection.removeString(ProjectSession::rackOutput);
    cableSelection = cables;
    forEachBox([](Box& box)
    {
        box.repaint();
        box.graph.repaint();
        for (auto& node : box.graph.nodes) node->repaint();
    });
}

bool RackEditor::canEditArticulationRow(int row) const
{
    if (nodeSelection.size() != 1 || row < 0) return false;
    const auto rack = session.rack(focused);
    if (!rack) return false;
    for (const auto& node : rack->nodes)
        if (node.id == nodeSelection[0]) return node.type == rackNode::articulationType && row < static_cast<int>(node.outputs.size());
    return false;
}

void RackEditor::toggleArticulationFirst(int row)
{
    if (!canEditArticulationRow(row)) return;
    const auto rack = focused, id = nodeSelection[0], key = "skipFirst" + juce::String(row + 1);
    changed(session.setRackNodeValue(rack, id, key, session.rackNodeValue(rack, id, key) == 0 ? 1 : 0));
}

void RackEditor::chooseArticulationColour(int row)
{
    if (!canEditArticulationRow(row) || !onChooseColour) return;
    const auto rack = focused, node = nodeSelection[0];
    const auto model = session.rack(rack);
    for (const auto& n : model->nodes) if (n.id == node)
    {
        const auto output = n.outputs[(size_t) row];
        const juce::Component::SafePointer<RackEditor> safe(this);
        onChooseColour(output.name, session.articulationColour(rack, node, output.via), [safe, rack, node, id = output.via](juce::Colour colour)
        { if (safe) safe->changed(safe->session.setArticulationColour(rack, node, id, colour)); });
        return;
    }
}

void RackEditor::randomiseArticulationColours()
{
    if (canEditArticulationRow(0)) changed(session.randomiseArticulationColours(focused, nodeSelection[0]));
}

void RackEditor::resetArticulationColour(int row)
{
    if (!canEditArticulationRow(row)) return;
    const auto model = session.rack(focused);
    for (const auto& node : model->nodes) if (node.id == nodeSelection[0])
    { changed(session.setArticulationColour(focused, node.id, node.outputs[(size_t) row].via, {})); return; }
}

void RackEditor::showArticulationLinkMenu(int row)
{
    if (!canEditArticulationRow(std::max(0, row))) return;
    const auto rack = focused, node = nodeSelection[0];
    const int target = row >= 0 ? row : std::max(0, session.rackPlayingArticulation(rack, node));
    const auto current = session.articulationRowLink(rack, node, target);
    juce::PopupMenu menu;
    menu.addSectionHeader(session.rackNodeText(rack, node, "name" + juce::String(target + 1)) + " stands for");
    menu.addItem(1, "None", true, current.isEmpty());
    menu.addSeparator();
    for (int i = 0; i < composer::articulationmap::articulationCount; ++i)
    {
        const juce::String name = composer::articulationmap::articulationNames[static_cast<size_t>(i)];
        menu.addItem(2 + i, name.substring(0, 1).toUpperCase() + name.substring(1), true, current == name);
    }
    menu.showMenuAsync({}, [safe = juce::Component::SafePointer<RackEditor>(this), rack, node, target](int choice)
    {
        if (safe == nullptr || choice == 0) return;
        const juce::String name = choice == 1 ? juce::String() : juce::String(composer::articulationmap::articulationNames[static_cast<size_t>(choice - 2)]);
        safe->changed(safe->session.setArticulationRowLink(rack, node, target, name));
    });
}

const composer::articulationmap::Map* RackEditor::settingsLibrary(const juce::String& name) const
{
    if (libraries)
        if (auto* store = libraries())
            for (const auto& entry : store->entries())
                if (entry.result.map && entry.result.map->library == name) return &*entry.result.map;
    return nullptr;
}

bool RackEditor::canClearArticulationLibrary() const
{
    return canEditArticulationRow(0) && session.articulationLibraryLink(focused, nodeSelection[0]).has_value();
}

bool RackEditor::canUpdateArticulationLibrary() const
{
    if (!canClearArticulationLibrary()) return false;
    const auto link = session.articulationLibraryLink(focused, nodeSelection[0]);
    const auto* map = settingsLibrary(link->name);
    return map != nullptr && link->embedded && !(*map == *link->embedded);
}

bool RackEditor::canMeasureLevels() const
{
    return canClearArticulationLibrary() && session.canMeasureLevels(focused, nodeSelection[0]);
}

std::pair<juce::String, juce::String> RackEditor::articulationNode() const
{
    if (!canClearArticulationLibrary()) return {};
    return { focused, nodeSelection[0] };
}

void RackEditor::clearArticulationLibrary()
{
    if (canClearArticulationLibrary()) changed(session.unloadArticulationLibrary(focused, nodeSelection[0]));
}

void RackEditor::updateArticulationLibrary()
{
    if (!canClearArticulationLibrary()) return;
    if (libraries)
        if (auto* store = libraries()) store->refresh();
    if (const auto* map = settingsLibrary(session.articulationLibraryLink(focused, nodeSelection[0])->name))
        loadArticulationLibrary(focused, nodeSelection[0], *map);
}

void RackEditor::loadArticulationLibrary(const juce::String& rack, const juce::String& node, const composer::articulationmap::Map& map)
{
    const auto run = [safe = juce::Component::SafePointer<RackEditor>(this), rack, node, map]
    {
        if (safe == nullptr) return;
        juce::StringArray warnings;
        const auto result = safe->session.loadArticulationLibrary(rack, node, map, &warnings);
        safe->changed(result);
        if (result.wasOk() && !warnings.isEmpty())
            style::Dialog::notify(safe.getComponent(), "Some rows are not complete", warnings.joinIntoString("\n"));
    };
    if (session.articulationRowsReplaceable(rack, node)) { run(); return; }
    libraryConfirmation = style::Dialog::showScopedAsync(style::Dialog::Options().withTitle("Replace the rows of this Articulation Split?")
        .withMessage("\"" + map.library + "\" will replace the rows of this node, including the changes you made to them. You can undo it.")
        .withAssociatedComponent(this).withButton("Replace", 1).withButton("Cancel", 0),
        [run](int result) { if (result == 1) run(); });
}

void RackEditor::changed(const juce::Result& result)
{
    if (result.failed() && onResult) onResult(result);
    if (onChanged) onChanged();
    else refresh();
}

void RackEditor::detach(const juce::String& rackID)
{
    if (!session.rack(rackID)) return;
    auto& window = windows[rackID];
    if (window == nullptr) window = std::make_unique<Window>(*this, rackID);
    window->setVisible(true);
    window->toFront(true);
    select(rackID, {}, {});
    built.clear(); // the tab's box reflects the window in its tooltip
    refresh();
}

bool RackEditor::isDetached(const juce::String& rackID) const { return windows.count(rackID) != 0; }

juce::Component* RackEditor::windowOf(const juce::String& rackID) const
{
    const auto found = windows.find(rackID);
    return found != windows.end() ? found->second.get() : nullptr;
}

void RackEditor::closeWindows()
{
    windows.clear();
    built.clear();
    refresh();
}

bool RackEditor::owns(const juce::Component* component) const
{
    if (component == nullptr) return false;
    if (component == this || isParentOf(component)) return true;
    for (auto& [id, window] : windows)
        if (component == window.get() || window->isParentOf(component)) return true;
    return false;
}

juce::Component* RackEditor::graphOf(int box) const
{
    return juce::isPositiveAndBelow(box, boxCount()) ? &boxes[static_cast<size_t>(box)]->graph : nullptr;
}

std::vector<juce::Component*> RackEditor::nodeViews(int box) const
{
    std::vector<juce::Component*> views;
    if (juce::isPositiveAndBelow(box, boxCount()))
        for (auto& view : boxes[static_cast<size_t>(box)]->graph.nodes) views.push_back(view.get());
    return views;
}

juce::String RackEditor::boxRack(int box) const
{
    return juce::isPositiveAndBelow(box, boxCount()) ? boxes[static_cast<size_t>(box)]->rack.id : juce::String();
}

bool RackEditor::viewFolded(const juce::Component* nodeView) const
{
    auto* view = dynamic_cast<const NodeView*>(nodeView);
    return view != nullptr && view->folded();
}

juce::Point<float> RackEditor::viewPin(const juce::Component* nodeView, bool output, int pin) const
{
    auto* view = dynamic_cast<const NodeView*>(nodeView);
    return view != nullptr ? view->pinCentre(output, pin) : juce::Point<float>();
}

juce::Point<float> RackEditor::viewModPin(const juce::Component* nodeView) const
{
    auto* view = dynamic_cast<const NodeView*>(nodeView);
    return view != nullptr ? view->modPin() : juce::Point<float>();
}

int RackEditor::macroCellCount(int box) const
{
    return juce::isPositiveAndBelow(box, boxCount()) ? static_cast<int>(boxes[static_cast<size_t>(box)]->strip.cells.size()) : 0;
}

juce::Viewport* RackEditor::viewportOf(int box) const
{
    return juce::isPositiveAndBelow(box, boxCount()) ? &boxes[static_cast<size_t>(box)]->scroller : nullptr;
}

bool RackEditor::canAddRack() const
{
    const auto target = session.selectedTrackIdentity();
    return target.isValid() && (!session.isLinkedTrack(target) || session.instrumentRack(target).isEmpty()); // D151
}

void RackEditor::addRack()
{
    const auto target = session.selectedTrackIdentity();
    if (!target.isValid()) return;
    // D151: a linked track has one rack, around the instrument it plays, for its MIDI nodes.
    const auto result = session.isLinkedTrack(target) ? session.wrapInstrumentInRack(target) : session.addRack(target);
    changed(result);
    if (result.wasOk())
    {
        const auto all = session.racks(target);
        if (!all.empty()) focusRack(all.back().id);
    }
}

// With nothing selected in the focused rack, Delete deletes the rack itself.
bool RackEditor::canDeleteSelection() const { return focused.isNotEmpty() && (!nodeSelection.isEmpty() || !cableSelection.empty() || modSelection.has_value() || canDeleteRack()); }

void RackEditor::deleteSelection()
{
    if (!canDeleteSelection()) return;
    if (nodeSelection.isEmpty() && cableSelection.empty() && !modSelection) { deleteRack(); return; }
    const auto rack = focused;
    const auto result = modSelection ? session.unmodulate(rack, modSelection->source, modSelection->node, modSelection->parameter)
                      : !nodeSelection.isEmpty() ? session.removeRackNodes(rack, nodeSelection) : session.disconnectRack(rack, cableSelection);
    select(rack, {}, {});
    changed(result);
}

void RackEditor::duplicateSelection()
{
    if (!canDuplicateSelection()) return;
    const auto rack = focused;
    juce::StringArray created;
    const auto result = session.duplicateRackNodes(rack, nodeSelection, &created);
    changed(result);
    // The copies become the selection, ready to be dragged into place.
    if (result.wasOk()) select(rack, created, {});
}

bool RackEditor::canBypassSelection() const { return focused.isNotEmpty() && !nodeSelection.isEmpty(); }

void RackEditor::bypassSelection()
{
    if (!canBypassSelection()) return;
    const auto rack = session.rack(focused);
    if (!rack) return;
    // Mixed selection: one press bypasses all; when every node is already off it enables them.
    bool allOff = true;
    for (const auto& node : rack->nodes)
        if (nodeSelection.contains(node.id) && !node.bypassed) allOff = false;
    changed(session.setRackNodesBypassed(focused, nodeSelection, !allOff));
}

void RackEditor::showAddNodeMenu(juce::Point<float> position)
{
    if (focused.isEmpty()) return;
    Graph* graph = nullptr;
    forEachBox([&](Box& box) { if (box.rack.id == focused && (graph == nullptr || box.windowed)) graph = &box.graph; });
    if (position.x < 0 && graph != nullptr) position = graph->visibleCentre();
    if (position.x < 0) position = { 0.5f, 0.5f };
    // D59.3a: an instrument rack also takes instruments (cabled on arrival) and the MIDI nodes.
    const bool instrumentRack = session.rack(focused).has_value() && session.rack(focused)->instrument;
    auto plugins = session.effects();
    const int effectCount = plugins.size();
    if (instrumentRack) plugins.addArray(session.instruments());
    juce::ignoreUnused(effectCount);
    juce::PopupMenu menu;
    menu.addSectionHeader("Add node");
    // UI10.7: no menu lists plugins; "Plugin…" opens the picker.
    menu.addItem(4, "Plugin...", !plugins.isEmpty());
    if (plugins.isEmpty()) menu.addItem(3, "Discover plugins...");
    static const char* types[] { rackNode::gainType, rackNode::msEncodeType, rackNode::msDecodeType, rackNode::crossoverType, rackNode::mixType,
                                 rackNode::keySplitType, rackNode::velocitySplitType, rackNode::velocityCurveType, rackNode::midiFilterType,
                                 rackNode::transposeType, rackNode::channelType, rackNode::midiMergeType,
                                 rackNode::articulationType, rackNode::rangeGuardType, rackNode::ccRemapType, rackNode::arpeggiatorType,
                                 rackNode::lfoType, rackNode::envelopeType, rackNode::pumpType };
    const char* names[] { "Gain", "M/S Encode", "M/S Decode", "Crossover", "Mix",
                          "Key Split", "Velocity Split", "Velocity Curve", "MIDI Filter", "Transpose", "Channel", "MIDI Merge",
                          "Articulation Split", "Range Guard", "CC Remap", "Arpeggiator", "LFO", "Envelope", "Pump" };
    constexpr int audioTypes = 5, midiEnd = 16, allTypes = 19;
    for (int i = 0; i < audioTypes; ++i) menu.addItem(10 + i, names[i]);
    // D59.4: modulators go in any rack.
    menu.addSectionHeader("Modulators");
    for (int i = midiEnd; i < allTypes; ++i) menu.addItem(10 + i, names[i]);
    if (instrumentRack)
    {
        menu.addSectionHeader("MIDI");
        for (int i = audioTypes; i < midiEnd; ++i)
            menu.addItem(10 + i, names[i], types[i] != rackNode::articulationType || session.canAddArticulationSplit(focused));
    }
    juce::Component* anchor = graph != nullptr ? static_cast<juce::Component*>(graph) : this;
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(anchor).withMousePosition(),
        [safe = juce::Component::SafePointer<RackEditor>(this), rack = focused, position, plugins](int choice)
        {
            if (safe == nullptr || choice == 0) return;
            if (choice == 3) { if (safe->onDiscoverPlugins) safe->onDiscoverPlugins(); return; }
            if (choice == 4)
            {
                safe->picker = PluginPicker::launch(std::make_unique<PluginPicker>(safe->session, "Add a plugin", plugins, "Plugins",
                    juce::String::fromUTF8("Adds a node to the rack · one undo step"), "Add",
                    [safe, rack, position](const juce::PluginDescription& plugin)
                    { if (safe != nullptr) safe->changed(safe->session.addRackPlugin(rack, plugin, position)); }),
                    PluginPicker::atPointer());
                return;
            }
            if (choice >= 10 && choice < 10 + allTypes) safe->changed(safe->session.addRackNode(rack, types[choice - 10], position));
            else if (choice >= 100 && choice - 100 < plugins.size()) safe->changed(safe->session.addRackPlugin(rack, plugins[choice - 100], position));
        });
}
}
