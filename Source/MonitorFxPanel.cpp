#include "MonitorFxPanel.h"
#include "Commands.h"
#include "ChannelStrip.h"
#include "PluginPicker.h"

namespace composer
{
MonitorFxPanel::MonitorFxPanel(ProjectSession& s) : session(s)
{
    setTitle("Monitor FX");
    setDescription("Listening-only effects per output pair, never rendered: every pair receives the master through its "
                   "chain while Monitor is on. Double-click a pair name to rename it, Tab moves to the next. Click a slot "
                   "to open its editor, drag it to reorder, right-click for its actions; the power glyph bypasses it.");
    addAndMakeVisible(closeButton);
    addChildComponent(nameEditor);
    nameEditor.setTitle("Output name");
    nameEditor.addKeyListener(this);
    nameEditor.onReturnKey = [this] { commitRename(); endRename(); };
    nameEditor.onEscapeKey = [this] { endRename(); };
    nameEditor.onFocusLost = [this] { commitRename(); endRename(); };
    closeButton.onClick = [this] { if (onCommand) onCommand(command::toggleMonitorFxPanel); };
}
void MonitorFxPanel::refresh()
{
    closeButton.setTooltip(withShortcut("Close Monitor FX", commandShortcut ? commandShortcut(command::toggleMonitorFxPanel) : juce::String()));
    layoutRows();
    repaint();
}
void MonitorFxPanel::layoutRows()
{
    rows.clear();
    int y = headerHeight - scroll;
    const auto add = [&](Row row) { row.bounds = { 8, y, getWidth() - 16, rowHeight - 2 }; rows.push_back(std::move(row)); y += rowHeight; };
    auto& fx = session.monitorFx();
    for (const auto& pair : fx.pairs())
    {
        add({ pair, -1, false, {} });
        const auto* chain = fx.chain(pair);
        const int count = chain != nullptr ? static_cast<int>(chain->slots.size()) : 0;
        for (int i = 0; i < count; ++i) add({ pair, i, false, {} });
        if (pair.available) add({ pair, -1, true, {} });
        y += 6;
    }
    contentHeight = y + scroll - headerHeight;
    if (renaming)
        for (const auto& row : rows)
            if (row.slot < 0 && !row.add && row.pair.same(*renaming))
                nameEditor.setBounds(nameArea(row.bounds));
}
void MonitorFxPanel::resized()
{
    closeButton.setBounds(getWidth() - 30, 3, 24, 24);
    layoutRows();
}
void MonitorFxPanel::paint(juce::Graphics& g)
{
    g.fillAll(palette::surface);
    g.setColour(palette::secondary);
    g.setFont(style::font(static_cast<float>(style::metrics::small)).withExtraKerningFactor(0.06f));
    g.drawText("MONITOR FX", 10, 6, getWidth() - 20, 18, juce::Justification::centredLeft);
    auto& fx = session.monitorFx();
    // Rows scroll under the fixed header.
    g.reduceClipRegion(0, headerHeight, getWidth(), getHeight() - headerHeight);
    for (const auto& row : rows)
    {
        if (row.bounds.getBottom() < headerHeight || row.bounds.getY() > getHeight()) continue;
        const auto* chain = fx.chain(row.pair);
        const auto r = row.bounds;
        if (row.add)
        {
            g.setColour(palette::secondary);
            g.setFont(12.0f);
            g.drawText("+ Add effect", r.withTrimmedLeft(10), juce::Justification::centredLeft);
            continue;
        }
        if (row.slot < 0)
        {
            g.setColour(fx.enabled() || !row.pair.available ? palette::text : palette::secondary);
            g.setFont(13.0f);
            g.drawText(fx.pairName(row.pair), nameArea(r), juce::Justification::centredLeft, true);
            const int latency = fx.latencySamples(row.pair);
            g.setColour(palette::secondary);
            g.setFont(11.0f);
            if (!row.pair.available)
                g.drawText("unavailable", r, juce::Justification::centredRight);
            else if (latency > 0 && fx.sampleRate() > 0)
                g.drawText(juce::String(latency * 1000.0 / fx.sampleRate(), 1) + " ms", r, juce::Justification::centredRight);
            continue;
        }
        const auto& slot = chain->slots[static_cast<size_t>(row.slot)];
        const bool lifted = dragging && dragPair && dragPair->same(row.pair) && row.slot == dragFrom;
        g.setColour(lifted ? palette::field : palette::surface.brighter(0.04f));
        g.fillRoundedRectangle(r.toFloat(), 3);
        g.setColour(slot.instance != nullptr && !slot.bypassed ? palette::text : palette::secondary);
        g.setFont(13.0f);
        const auto name = slot.description.name + (slot.error.isNotEmpty() ? " (missing)" : "");
        g.drawText(name, r.withTrimmedLeft(10).withTrimmedRight(34), juce::Justification::centredLeft, true);
        // The track inserts' power glyph: solid accent pill while active, muted field pill while bypassed.
        const auto powerArea = chip(r).toFloat().reduced(1.0f);
        const bool active = !slot.bypassed && row.pair.available;
        if (active)
        {
            g.setColour(palette::accent);
            g.fillRoundedRectangle(powerArea, 4.0f);
            style::PowerButton::paintGlyph(g, powerArea, true, true, false, true);
        }
        else
        {
            g.setColour(palette::field);
            g.fillRoundedRectangle(powerArea, 4.0f);
            g.setColour(palette::divider);
            g.drawRoundedRectangle(powerArea.reduced(0.5f), 4.0f, 1.0f);
            style::PowerButton::paintGlyph(g, powerArea, false, row.pair.available, false);
        }
    }
    if (dragging && dropIndex >= 0 && dragPair)
        for (const auto& row : rows)
            if (row.pair.same(*dragPair) && row.slot < 0 && !row.add)
            {
                g.setColour(palette::accent);
                g.fillRect(8, row.bounds.getY() + (dropIndex + 1) * rowHeight - 2, getWidth() - 16, 2);
            }
    if (rows.empty())
    {
        g.setColour(palette::secondary);
        g.setFont(11.0f);
        g.drawFittedText("No audio device is open. Choose one in Audio settings.", 10, headerHeight, getWidth() - 20, 40,
                         juce::Justification::topLeft, 3);
    }
}
const MonitorFxPanel::Row* MonitorFxPanel::rowAt(juce::Point<int> p) const
{
    if (p.y < headerHeight) return nullptr;
    const auto found = std::find_if(rows.begin(), rows.end(), [&](const Row& r) { return r.bounds.contains(p); });
    return found == rows.end() ? nullptr : &*found;
}
int MonitorFxPanel::dropIndexAt(const MonitorFx::Pair& pair, int y) const
{
    const auto* chain = session.monitorFx().chain(pair);
    const int count = chain != nullptr ? static_cast<int>(chain->slots.size()) : 0;
    for (const auto& row : rows)
        if (row.pair.same(pair) && row.slot < 0 && !row.add)
            return juce::jlimit(0, count, (y - row.bounds.getBottom() + rowHeight / 2) / rowHeight);
    return -1;
}
void MonitorFxPanel::mouseDown(const juce::MouseEvent& e)
{
    dragPair.reset(); dragFrom = -1; dropIndex = -1; dragging = false;
    const auto* row = rowAt(e.getPosition());
    if (row == nullptr || row->slot < 0)
    {
        if (row != nullptr && row->add) showAddMenu(row->pair);
        return;
    }
    auto& fx = session.monitorFx();
    if (e.mods.isPopupMenu()) { showSlotMenu(row->pair, row->slot); return; }
    if (chip(row->bounds).contains(e.getPosition()))
    {
        const auto* chain = fx.chain(row->pair);
        fx.setSlotBypassed(row->pair, row->slot, !chain->slots[static_cast<size_t>(row->slot)].bypassed);
        return;
    }
    // A press on the name opens the editor on release, unless it turns into a drag.
    dragPair = row->pair;
    dragFrom = row->slot;
}
void MonitorFxPanel::mouseDrag(const juce::MouseEvent& e)
{
    if (!dragPair || dragFrom < 0 || (!dragging && e.getDistanceFromDragStart() < 4)) return;
    dragging = true;
    dropIndex = dropIndexAt(*dragPair, e.y);
    repaint();
}
void MonitorFxPanel::mouseUp(const juce::MouseEvent&)
{
    if (!dragPair || dragFrom < 0) return;
    const auto pair = *dragPair;
    const int from = dragFrom, to = dropIndex;
    const bool moved = dragging;
    dragPair.reset(); dragFrom = -1; dropIndex = -1; dragging = false;
    auto& fx = session.monitorFx();
    if (moved) { if (to >= 0) fx.movePluginTo(pair, from, to); repaint(); }
    else apply(fx.showEditor(pair, from));
}
void MonitorFxPanel::mouseDoubleClick(const juce::MouseEvent& e)
{
    const auto* row = rowAt(e.getPosition());
    if (row != nullptr && row->slot < 0 && !row->add && nameArea(row->bounds).contains(e.getPosition()))
        beginRename(row->pair);
}
void MonitorFxPanel::beginRename(const MonitorFx::Pair& pair)
{
    renaming = pair;
    layoutRows();
    nameEditor.setText(session.monitorFx().pairName(pair), false);
    nameEditor.setVisible(true);
    nameEditor.grabKeyboardFocus();
    nameEditor.selectAll();
}
void MonitorFxPanel::commitRename()
{
    if (!renaming) return;
    const auto pair = *renaming;
    renaming.reset(); // setPairName refreshes the panel, which must not move the editor meanwhile.
    if (nameEditor.getText().trim().isNotEmpty() && nameEditor.getText() != session.monitorFx().pairName(pair))
        session.monitorFx().setPairName(pair, nameEditor.getText());
    renaming = pair;
}
void MonitorFxPanel::endRename()
{
    renaming.reset();
    nameEditor.setVisible(false);
    repaint();
}
bool MonitorFxPanel::keyPressed(const juce::KeyPress& key, juce::Component*)
{
    if (!renaming || key.getKeyCode() != juce::KeyPress::tabKey) return false;
    // Tab commits and moves to the next pair (Shift+Tab the previous), wrapping around.
    const auto pairs = session.monitorFx().pairs();
    const auto current = *renaming;
    commitRename();
    const auto at = std::find_if(pairs.begin(), pairs.end(), [&](const auto& p) { return p.same(current); });
    if (at == pairs.end()) { endRename(); return true; }
    const int count = static_cast<int>(pairs.size());
    const int step = key.getModifiers().isShiftDown() ? -1 : 1;
    beginRename(pairs[static_cast<size_t>((static_cast<int>(at - pairs.begin()) + step + count) % count)]);
    return true;
}
void MonitorFxPanel::showAddMenu(const MonitorFx::Pair& pair, int beforeSlot)
{
    // UI10.7: the picker opens at once; no menu lists plugins.
    const auto available = session.effects();
    if (available.isEmpty()) { if (onCommand) onCommand(command::discoverPlugins); return; }
    juce::Component::SafePointer<MonitorFxPanel> safe(this);
    PluginPicker::launch(std::make_unique<PluginPicker>(session, "Monitor FX " + session.monitorFx().pairName(pair), available,
        "Audio effects", "Monitoring only: never rendered", "Add",
        [safe, pair, beforeSlot](const juce::PluginDescription& plugin) { if (safe) safe->addPlugin(pair, plugin, beforeSlot); }),
        PluginPicker::atPointer());
}
void MonitorFxPanel::showSlotMenu(const MonitorFx::Pair& pair, int slot)
{
    auto& fx = session.monitorFx();
    const auto* chain = fx.chain(pair);
    if (chain == nullptr || !juce::isPositiveAndBelow(slot, static_cast<int>(chain->slots.size()))) return;
    const auto& entry = chain->slots[static_cast<size_t>(slot)];
    const int count = static_cast<int>(chain->slots.size());
    juce::PopupMenu menu;
    menu.setLookAndFeel(&getLookAndFeel());
    menu.addSectionHeader(entry.description.name + (entry.bypassed ? " — bypassed" : " — active"));
    menu.addItem(1, "Open editor", entry.instance != nullptr);
    menu.addItem(2, entry.bypassed ? "Enable effect" : "Bypass effect");
    menu.addItem(3, "Move earlier", slot > 0);
    menu.addItem(4, "Move later", slot + 1 < count);
    menu.addItem(5, "Insert effect before...", pair.available);
    menu.addItem(6, "Remove effect");
    juce::Component::SafePointer<MonitorFxPanel> safe(this);
    const bool bypassed = entry.bypassed;
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition(),
        [safe, pair, slot, bypassed](int id)
        {
            if (!safe) return;
            auto& monitor = safe->session.monitorFx();
            if (id == 1) safe->apply(monitor.showEditor(pair, slot));
            else if (id == 2) monitor.setSlotBypassed(pair, slot, !bypassed);
            else if (id == 3) monitor.movePlugin(pair, slot, -1);
            else if (id == 4) monitor.movePlugin(pair, slot, 1);
            else if (id == 5) safe->showAddMenu(pair, slot);
            else if (id == 6) monitor.removePlugin(pair, slot);
        });
}
void MonitorFxPanel::addPlugin(const MonitorFx::Pair& pair, const juce::PluginDescription& plugin, int beforeSlot)
{
    auto& fx = session.monitorFx();
    const auto result = fx.addPlugin(pair, plugin, beforeSlot);
    // D99: with Open plugin on load, the new slot opens its editor once the plugin picker (closed
    // asynchronously) is no longer modal.
    if (result.wasOk() && session.openPluginOnLoad())
        if (const auto* chain = fx.chain(pair); chain != nullptr && !chain->slots.empty())
            showEditorWhenFree(pair, beforeSlot >= 0 && beforeSlot < static_cast<int>(chain->slots.size()) ? beforeSlot : static_cast<int>(chain->slots.size()) - 1, 50);
    apply(result);
}
void MonitorFxPanel::showEditorWhenFree(const MonitorFx::Pair& pair, int slot, int attempts)
{
    juce::Component::SafePointer<MonitorFxPanel> safe(this);
    juce::Timer::callAfterDelay(50, [safe, pair, slot, attempts]
    {
        if (!safe) return;
        if (juce::Component::getCurrentlyModalComponent() != nullptr && attempts > 0) { safe->showEditorWhenFree(pair, slot, attempts - 1); return; }
        if (const auto* chain = safe->session.monitorFx().chain(pair); chain != nullptr && slot < static_cast<int>(chain->slots.size()))
            safe->session.monitorFx().showEditor(pair, slot);
    });
}
void MonitorFxPanel::apply(const juce::Result& result)
{
    if (result.failed() && onError) onError(result.getErrorMessage());
    refresh();
}
void MonitorFxPanel::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    const int limit = std::max(0, contentHeight - (getHeight() - headerHeight));
    scroll = juce::jlimit(0, limit, scroll - juce::roundToInt(wheel.deltaY * 240.0f));
    layoutRows();
    repaint();
}
}
