#include "VisibilityPanel.h"
#include "Commands.h"
#include "TrackFilter.h"
#include "TrackIcons.h"
#include "TrackRouting.h"
#include <ComposerStyleTrackIcons.h>
#include <algorithm>
#include <map>

namespace composer
{
namespace
{
// Key capture widget used inside style::Dialog for assigning a keyboard shortcut directly to a Saved View.
struct KeyCaptureField final : juce::Component
{
    explicit KeyCaptureField(const juce::String& existing) : label(existing)
    {
        setWantsKeyboardFocus(true);
        setSize(280, 34);
    }
    void paint(juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat();
        g.setColour(palette::field);
        g.fillRoundedRectangle(area, style::metrics::controlRadius);
        g.setColour(hasKeyboardFocus(true) ? palette::accent : palette::divider);
        g.drawRoundedRectangle(area.reduced(0.5f), style::metrics::controlRadius, 1.0f);
        g.setFont(style::font(style::metrics::body));
        g.setColour(captured ? palette::text : palette::secondary);
        const auto text = captured ? captured->getTextDescriptionWithIcons()
                        : label.isNotEmpty() ? ("Current: " + label + juce::String::fromUTF8(" \xe2\x80\x94 press a new key\xe2\x80\xa6"))
                                             : juce::String::fromUTF8("Press any key combination\xe2\x80\xa6");
        g.drawText(text, getLocalBounds().reduced(10, 0), juce::Justification::centred, true);
    }
    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::escapeKey)
        {
            if (auto* d = style::Dialog::containing(this)) d->answer(0);
            return true;
        }
        captured = key;
        repaint();
        if (onCaptured) onCaptured(key);
        return true;
    }
    juce::String label;
    std::optional<juce::KeyPress> captured;
    std::function<void(const juce::KeyPress&)> onCaptured;
};

void paintTriStateCheckbox(juce::Graphics& g, juce::Rectangle<float> box, bool allShown, bool partial, bool enabled, float hover)
{
    if (!partial)
    {
        style::paintCheckbox(g, box, allShown, enabled, hover);
        return;
    }
    style::paintCheckbox(g, box, false, enabled, hover);
    g.setColour(enabled ? palette::accent : palette::disabled);
    g.fillRoundedRectangle(box.getX() + 3.5f, box.getCentreY() - 0.9f, box.getWidth() - 7.0f, 1.8f, 0.9f);
}
}

VisibilityPanel::VisibilityPanel(ProjectSession& owner) : session(owner)
{
    setTitle("Visibility");
    setWantsKeyboardFocus(true);
    closeButton.onClick = [this] { if (onCommand) onCommand(command::showVisibilityPanel); };
    addAndMakeVisible(closeButton);

    search.setTextToShowWhenEmpty(juce::String::fromUTF8("Filter tracks\xe2\x80\xa6"), palette::disabled);
    search.setTitle("Filter tracks in Visibility panel");
    search.onTextChange = [this] { rebuildRows(); };
    search.onEscape = [this]
    {
        if (search.getText().isNotEmpty()) { search.setSearchText({}); rebuildRows(); }
        else if (session.learningViewPresetMidiTrigger() > 0) { session.learnViewPresetMidiTrigger(0); refresh(); }
    };
    addAndMakeVisible(search);

    allButton.setTitle("Show all tracks");
    allButton.setClickingTogglesState(false);
    allButton.setMouseClickGrabsKeyboardFocus(false);
    allButton.onClick = [this] { if (onCommand) onCommand(command::showAllTracks); else notifyResult(applyAgent(Agent::showAll), "All tracks shown"); };
    addAndMakeVisible(allButton);

    agentsButton.setTitle("Visibility agents");
    agentsButton.setClickingTogglesState(false);
    agentsButton.setMouseClickGrabsKeyboardFocus(false);
    agentsButton.onClick = [this] { showAgentsMenu(); };
    addAndMakeVisible(agentsButton);

    saveViewButton.setTitle("Save current track visibility as view");
    saveViewButton.setClickingTogglesState(false);
    saveViewButton.setMouseClickGrabsKeyboardFocus(false);
    saveViewButton.getProperties().set("primary", true);
    saveViewButton.onClick = [this] { promptSaveView(); };
    addAndMakeVisible(saveViewButton);

    treeViewport.setViewedComponent(&treeList, false);
    treeViewport.setScrollBarsShown(true, false);
    addAndMakeVisible(treeViewport);

    viewsViewport.setViewedComponent(&viewsList, false);
    viewsViewport.setScrollBarsShown(true, false);
    addAndMakeVisible(viewsViewport);

    addAndMakeVisible(grip);
    updateHints();
    refresh();
}

VisibilityPanel::~VisibilityPanel()
{
    activeDialog = {};
    if (session.learningViewPresetMidiTrigger() > 0) session.learnViewPresetMidiTrigger(0);
}

void VisibilityPanel::setPreferredWidth(int w)
{
    width = juce::jlimit(minimumWidth, maximumWidth, w);
    if (onLayoutChanged) onLayoutChanged();
}

void VisibilityPanel::setSearchText(const juce::String& text)
{
    search.setSearchText(text);
    rebuildRows();
}

void VisibilityPanel::updateHints()
{
    const auto hint = [this](int id) { return commandShortcut ? withShortcut({}, commandShortcut(id)) : juce::String(); };
    closeButton.setTooltip("Close visibility panel" + hint(command::showVisibilityPanel));
    allButton.setTooltip("Show all tracks" + hint(command::showAllTracks));
    agentsButton.setTooltip("Quick visibility filters (Agents)");
    saveViewButton.setTooltip("Save current visibility and folder states as a named view" + hint(command::saveViewPreset));
    viewsList.repaint();
}

void VisibilityPanel::refresh()
{
    presets = session.viewPresets();
    rebuildRows();
    resized();
    repaint();
    treeList.repaint();
    viewsList.repaint();
}

void VisibilityPanel::notifyResult(const juce::Result& r, const juce::String& okMessage)
{
    if (r.failed())
    {
        if (onStatus) onStatus(r.getErrorMessage());
        return;
    }
    refresh();
    if (onChanged) onChanged();
    if (okMessage.isNotEmpty() && onStatus) onStatus(okMessage);
}

void VisibilityPanel::rebuildRows()
{
    rows.clear();
    const auto filter = trackFilter::normalised(search.getText());
    const bool filtering = filter.isNotEmpty();
    const int count = session.trackNames().size();
    totalChannels = count;
    visibleChannels = 0;
    for (int i = 0; i < count; ++i)
        if (!session.trackHidden(session.trackIdentity(i))) ++visibleChannels;

    allButton.setEnabled(visibleChannels < totalChannels);

    const auto selectedList = session.selectedTrackIdentities();
    const auto isSelected = [&](const juce::ValueTree& id)
    { return std::find(selectedList.begin(), selectedList.end(), id) != selectedList.end(); };

    // Index folders by parent for clean recursive traversal mirroring the arrangement hierarchy.
    const auto allFolders = session.folders();
    std::map<juce::String, ProjectSession::FolderInfo> folderById;
    std::map<juce::String, std::vector<juce::String>> foldersByParent;
    for (const auto& f : allFolders)
    {
        folderById[f.id] = f;
        foldersByParent[f.parent].push_back(f.id);
    }

    // Track index lookup
    std::vector<juce::ValueTree> trackIdentities;
    trackIdentities.reserve(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) trackIdentities.push_back(session.trackIdentity(i));
    const auto findTrackIndex = [&](const juce::ValueTree& target) -> int
    {
        for (int i = 0; i < count; ++i)
            if (trackIdentities[static_cast<size_t>(i)] == target) return i;
        return -1;
    };

    const auto makeTrackRow = [&](int trackIdx, int depth) -> Row
    {
        const auto id = session.trackIdentity(trackIdx);
        Row r;
        r.kind = Row::Kind::track;
        r.depth = depth;
        r.trackIndex = trackIdx;
        r.track = id;
        r.name = session.trackName(id);
        r.icon = trackIcons::read(id);
        r.colour = session.trackColour(id);
        r.hidden = session.trackHidden(id);
        r.muted = session.trackMuted(id);
        r.disabled = session.trackDisabled(id);
        r.selected = isSelected(id);
        r.audio = trackKind::isAudio(id);
        r.output = session.role(id) == ProjectSession::TrackRole::output || trackRole::isPinned(session.role(id));
        return r;
    };

    const auto folderMatches = [&](auto&& self, const juce::String& folderId) -> bool
    {
        if (!filtering) return true;
        if (const auto it = folderById.find(folderId); it != folderById.end() && trackFilter::matches(it->second.name, filter))
            return true;
        for (const auto& member : session.folderTracks(folderId))
            if (trackFilter::matches(session.trackName(member), filter)) return true;
        for (const auto& child : foldersByParent[folderId])
            if (self(self, child)) return true;
        return false;
    };

    std::set<juce::String> emittedFolders;
    std::set<int> emittedTracks;

    const auto emitFolder = [&](auto&& self, const juce::String& folderId, int depth) -> void
    {
        if (!emittedFolders.insert(folderId).second) return;
        const auto it = folderById.find(folderId);
        if (it == folderById.end() || !folderMatches(folderMatches, folderId)) return;
        const auto& info = it->second;
        const auto deep = session.folderTracksDeep(folderId);
        int shownInFolder = 0;
        for (const auto& t : deep) if (!session.trackHidden(t)) ++shownInFolder;

        Row fr;
        fr.kind = Row::Kind::folder;
        fr.depth = depth;
        fr.folderId = info.id;
        fr.name = info.name;
        fr.icon = info.icon;
        fr.colour = info.colour.isTransparent() ? palette::accent : info.colour;
        fr.open = filtering || panelCollapsedFolders.count(info.id) == 0;
        fr.hidden = !deep.empty() && shownInFolder == 0;
        fr.partial = shownInFolder > 0 && shownInFolder < static_cast<int>(deep.size());
        rows.push_back(std::move(fr));

        if (!fr.open) return;

        // Emit direct child folders and direct member tracks in list order.
        for (const auto& childFolder : foldersByParent[folderId])
            self(self, childFolder, depth + 1);
        for (const auto& member : session.folderTracks(folderId))
        {
            const int memberIdx = findTrackIndex(member);
            if (memberIdx < 0) continue;
            if (emittedTracks.count(memberIdx) != 0) continue;
            if (filtering && !trackFilter::matches(session.trackName(member), filter)) continue;
            emittedTracks.insert(memberIdx);
            rows.push_back(makeTrackRow(memberIdx, depth + 1));
        }
    };

    // 1. Pinned root folders and pinned root musical tracks
    for (const auto& f : allFolders)
        if (f.parent.isEmpty() && session.folderPinnedTop(f.id)) emitFolder(emitFolder, f.id, 0);
    for (int i = 0; i < count; ++i)
    {
        const auto id = session.trackIdentity(i);
        const auto role = session.role(id);
        if (trackRole::isPinned(role) || role == ProjectSession::TrackRole::output) continue;
        if (session.trackFolder(id).isEmpty() && session.pinnedTop(id))
        {
            if (filtering && !trackFilter::matches(session.trackName(id), filter)) continue;
            emittedTracks.insert(i);
            rows.push_back(makeTrackRow(i, 0));
        }
    }

    // 2. Unpinned root folders and musical tracks in arrangement order
    for (const auto& f : allFolders)
        if (f.parent.isEmpty() && !session.folderPinnedTop(f.id)) emitFolder(emitFolder, f.id, 0);
    for (int i = 0; i < count; ++i)
    {
        if (emittedTracks.count(i) != 0) continue;
        const auto id = session.trackIdentity(i);
        const auto role = session.role(id);
        if (trackRole::isPinned(role) || role == ProjectSession::TrackRole::output) continue;
        if (session.trackFolder(id).isNotEmpty()) continue;
        if (filtering && !trackFilter::matches(session.trackName(id), filter)) continue;
        emittedTracks.insert(i);
        rows.push_back(makeTrackRow(i, 0));
    }

    // 3. Routing & Master section (buses, FX returns, master)
    std::vector<Row> routingRows;
    for (int i = 0; i < count; ++i)
    {
        if (emittedTracks.count(i) != 0) continue;
        const auto id = session.trackIdentity(i);
        if (!trackRole::isPinned(session.role(id))) continue;
        if (filtering && !trackFilter::matches(session.trackName(id), filter)) continue;
        emittedTracks.insert(i);
        routingRows.push_back(makeTrackRow(i, 0));
    }
    if (!routingRows.empty())
    {
        Row heading;
        heading.kind = Row::Kind::heading;
        heading.name = "ROUTING";
        rows.push_back(std::move(heading));
        for (auto& r : routingRows) rows.push_back(std::move(r));
    }

    treeList.setSize(std::max(1, treeViewport.getMaximumVisibleWidth()),
                     std::max(treeViewport.getHeight(), static_cast<int>(rows.size()) * rowHeight + 4));
    treeList.repaint();
}

juce::Result VisibilityPanel::applyAgent(Agent agent)
{
    const int count = session.trackNames().size();
    std::vector<juce::ValueTree> show, hide;
    const auto selected = session.selectedTrackIdentities();
    const auto isSelected = [&](const juce::ValueTree& id)
    { return std::find(selected.begin(), selected.end(), id) != selected.end(); };

    for (int i = 0; i < count; ++i)
    {
        const auto id = session.trackIdentity(i);
        const auto role = session.role(id);
        if (role == ProjectSession::TrackRole::output) continue;
        const bool currentlyHidden = session.trackHidden(id);
        bool shouldShow = !currentlyHidden;
        switch (agent)
        {
            case Agent::showAll:      shouldShow = true; break;
            case Agent::selectedOnly: shouldShow = isSelected(id); break;
            case Agent::withParts:    shouldShow = session.trackHasParts(id); break;
            case Agent::midiOnly:     shouldShow = role == ProjectSession::TrackRole::hybrid && trackKind::isMidi(id); break;
            case Agent::audioOnly:    shouldShow = role == ProjectSession::TrackRole::hybrid && trackKind::isAudio(id); break;
            case Agent::routingOnly:  shouldShow = trackRole::isPinned(role); break;
            case Agent::hideMuted:    shouldShow = !currentlyHidden && !session.trackMuted(id); break;
            case Agent::hideDisabled: shouldShow = !currentlyHidden && !session.trackDisabled(id); break;
            case Agent::invert:       shouldShow = currentlyHidden; break;
        }
        (shouldShow ? show : hide).push_back(id);
    }

    juce::String undoName = "Change track visibility";
    switch (agent)
    {
        case Agent::showAll:      undoName = "Show all tracks"; break;
        case Agent::selectedOnly: undoName = "Show selected tracks only"; break;
        case Agent::withParts:    undoName = "Show tracks with parts"; break;
        case Agent::midiOnly:     undoName = "Show MIDI tracks only"; break;
        case Agent::audioOnly:    undoName = "Show audio tracks only"; break;
        case Agent::routingOnly:  undoName = "Show routing tracks only"; break;
        case Agent::hideMuted:    undoName = "Hide muted tracks"; break;
        case Agent::hideDisabled: undoName = "Hide disabled tracks"; break;
        case Agent::invert:       undoName = "Invert track visibility"; break;
    }
    return session.setTrackVisibility(show, hide, undoName);
}

void VisibilityPanel::showAgentsMenu()
{
    juce::PopupMenu menu;
    menu.setLookAndFeel(&getLookAndFeel());
    menu.addSectionHeader("Visibility Agents");
    menu.addItem(1, "Show All Tracks", visibleChannels < totalChannels);
    menu.addItem(2, "Show Selected Tracks Only", !session.selectedTrackIdentities().empty());
    menu.addItem(3, "Show Tracks with Parts");
    menu.addSeparator();
    menu.addItem(4, "Show MIDI Tracks Only");
    menu.addItem(5, "Show Audio Tracks Only");
    menu.addItem(6, "Show Routing & Master Only");
    menu.addSeparator();
    menu.addItem(7, "Hide Muted Tracks");
    menu.addItem(8, "Hide Disabled Tracks");
    menu.addItem(9, "Invert Visibility");

    juce::Component::SafePointer<VisibilityPanel> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&agentsButton), [safe](int choice)
    {
        if (!safe || choice == 0) return;
        const Agent map[] { Agent::showAll, Agent::selectedOnly, Agent::withParts, Agent::midiOnly,
                            Agent::audioOnly, Agent::routingOnly, Agent::hideMuted, Agent::hideDisabled, Agent::invert };
        if (choice >= 1 && choice <= 9)
            safe->notifyResult(safe->applyAgent(map[choice - 1]));
    });
}

void VisibilityPanel::promptSaveView()
{
    int freeSlot = 0;
    for (int slot = 1; slot <= ProjectSession::viewPresetCount; ++slot)
    {
        const bool taken = std::any_of(presets.begin(), presets.end(), [slot](const auto& p) { return p.slot == slot; });
        if (!taken) { freeSlot = slot; break; }
    }
    if (freeSlot > 0)
    {
        promptSaveViewToSlot(freeSlot, "View " + juce::String(freeSlot));
        return;
    }
    // All 10 slots full: let the user pick which slot to overwrite.
    juce::PopupMenu menu;
    menu.setLookAndFeel(&getLookAndFeel());
    menu.addSectionHeader(juce::String::fromUTF8("All 10 slots full \xe2\x80\x94 replace:"));
    for (const auto& p : presets)
        menu.addItem(p.slot, juce::String(p.slot) + ": " + p.name);
    juce::Component::SafePointer<VisibilityPanel> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&saveViewButton), [safe](int slot)
    {
        if (!safe || slot <= 0) return;
        juce::String existing = "View " + juce::String(slot);
        for (const auto& p : safe->presets) if (p.slot == slot) existing = p.name;
        safe->promptSaveViewToSlot(slot, existing);
    });
}

void VisibilityPanel::promptSaveViewToSlot(int slot, const juce::String& initialName)
{
    juce::Component::SafePointer<VisibilityPanel> safe(this);
    activeDialog = style::Dialog::showScopedAsync(
        style::Dialog::Options()
            .withTitle("Save View " + juce::String(slot))
            .withMessage("Store the shown tracks and folder states in slot " + juce::String(slot) + ".")
            .withAssociatedComponent(this)
            .withTextField("name", "View name", initialName)
            .withButton("Save", 1)
            .withButton("Cancel", 0),
        [safe, slot](const style::Dialog::Answer& answer)
        {
            if (safe && answer.result == 1)
                safe->notifyResult(safe->session.saveViewPreset(slot, answer.text("name")),
                                   "Saved view " + juce::String(slot) + ": " + answer.text("name").trim());
        });
}

void VisibilityPanel::promptRenameView(int slot, const juce::String& currentName)
{
    juce::Component::SafePointer<VisibilityPanel> safe(this);
    activeDialog = style::Dialog::showScopedAsync(
        style::Dialog::Options()
            .withTitle("Rename View " + juce::String(slot))
            .withMessage("Enter a new name for this saved view.")
            .withAssociatedComponent(this)
            .withTextField("name", "View name", currentName)
            .withButton("Rename", 1)
            .withButton("Cancel", 0),
        [safe, slot](const style::Dialog::Answer& answer)
        {
            if (safe && answer.result == 1)
                safe->notifyResult(safe->session.renameViewPreset(slot, answer.text("name")),
                                   "Renamed view " + juce::String(slot));
        });
}

void VisibilityPanel::promptAssignShortcut(int slot, const juce::String& viewName)
{
    const int cmdId = command::recallViewPreset1 + slot - 1;
    const auto current = commandShortcut ? commandShortcut(cmdId) : juce::String();
    auto field = std::make_shared<KeyCaptureField>(current);
    juce::Component::SafePointer<VisibilityPanel> safe(this);
    activeDialog = style::Dialog::showScopedAsync(
        style::Dialog::Options()
            .withTitle(juce::String::fromUTF8("Keyboard Shortcut \xe2\x80\x94 ") + viewName)
            .withMessage("Press a key combination to recall View " + juce::String(slot) + " from anywhere.")
            .withAssociatedComponent(this)
            .withContent(field, 36)
            .withButton("Assign", 1)
            .withButton("Clear", 2)
            .withButton("Cancel", 0),
        [safe, slot, field](const style::Dialog::Answer& answer)
        {
            if (!safe || !safe->onAssignViewShortcut) return;
            if (answer.result == 1 && field->captured)
            {
                safe->onAssignViewShortcut(slot, *field->captured);
                safe->refresh();
                if (safe->onStatus) safe->onStatus("Assigned shortcut " + field->captured->getTextDescriptionWithIcons()
                                                   + " to View " + juce::String(slot));
            }
            else if (answer.result == 2)
            {
                safe->onAssignViewShortcut(slot, std::nullopt);
                safe->refresh();
                if (safe->onStatus) safe->onStatus("Cleared keyboard shortcut for View " + juce::String(slot));
            }
        });
    field->grabKeyboardFocus();
}

void VisibilityPanel::showViewMenu(int slot, const juce::String& viewName, juce::Point<int> screenPos)
{
    const int cmdId = command::recallViewPreset1 + slot - 1;
    const bool hasKey = commandShortcut && commandShortcut(cmdId).isNotEmpty();
    const bool hasMidi = session.viewPresetMidiTrigger(slot).has_value();
    const bool learning = session.learningViewPresetMidiTrigger() == slot;

    juce::PopupMenu menu;
    menu.setLookAndFeel(&getLookAndFeel());
    menu.addSectionHeader(juce::String(slot) + ": " + viewName);
    menu.addItem(1, "Update View");
    menu.addItem(2, juce::String::fromUTF8("Rename\xe2\x80\xa6"));
    menu.addSeparator();
    menu.addItem(3, juce::String::fromUTF8("Assign Keyboard Shortcut\xe2\x80\xa6"));
    menu.addItem(4, "Clear Keyboard Shortcut", hasKey);
    menu.addItem(5, learning ? "Cancel MIDI Learn" : "Learn MIDI Trigger");
    menu.addItem(6, "Clear MIDI Trigger", hasMidi);
    menu.addSeparator();
    {
        juce::PopupMenu::Item del("Delete View");
        del.itemID = 7;
        del.colour = palette::danger;
        menu.addItem(std::move(del));
    }

    juce::Component::SafePointer<VisibilityPanel> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea({ screenPos.x, screenPos.y, 1, 1 }),
        [safe, slot, viewName, learning](int choice)
        {
            if (!safe || choice == 0) return;
            if (choice == 1)
                safe->notifyResult(safe->session.saveViewPreset(slot, viewName), "Updated view: " + viewName);
            else if (choice == 2)
                safe->promptRenameView(slot, viewName);
            else if (choice == 3)
                safe->promptAssignShortcut(slot, viewName);
            else if (choice == 4 && safe->onAssignViewShortcut)
            {
                safe->onAssignViewShortcut(slot, std::nullopt);
                safe->refresh();
                if (safe->onStatus) safe->onStatus("Cleared keyboard shortcut for View " + juce::String(slot));
            }
            else if (choice == 5)
            {
                safe->session.learnViewPresetMidiTrigger(learning ? 0 : slot);
                safe->refresh();
                if (safe->onStatus) safe->onStatus(learning ? "MIDI Learn cancelled"
                                                            : "Listening for MIDI Note, CC or Program Change for View " + juce::String(slot) + " (Esc cancels)");
            }
            else if (choice == 6)
            {
                safe->session.setViewPresetMidiTrigger(slot, std::nullopt);
                safe->refresh();
                if (safe->onStatus) safe->onStatus("Cleared MIDI trigger for View " + juce::String(slot));
            }
            else if (choice == 7)
            {
                if (safe->session.learningViewPresetMidiTrigger() == slot) safe->session.learnViewPresetMidiTrigger(0);
                safe->notifyResult(safe->session.deleteViewPreset(slot), "Deleted view: " + viewName);
            }
        });
}

bool VisibilityPanel::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey && session.learningViewPresetMidiTrigger() > 0)
    {
        session.learnViewPresetMidiTrigger(0);
        refresh();
        if (onStatus) onStatus("MIDI Learn cancelled");
        return true;
    }
    return false;
}

void VisibilityPanel::paint(juce::Graphics& g)
{
    g.setColour(palette::surface);
    g.fillRoundedRectangle(getLocalBounds().toFloat(), 2.0f);

    // Header: eye glyph + bold "Visibility" + shown/total count
    style::drawIcon(g, style::Icon::visibility, { 10.0f, (headerHeight - 14.0f) * 0.5f, 14.0f, 14.0f }, palette::accent);
    g.setColour(palette::text);
    const auto titleFont = style::font(12.0f).boldened();
    g.setFont(titleFont);
    g.drawText("Visibility", 28, 0, 74, headerHeight, juce::Justification::centredLeft, false);

    g.setColour(palette::secondary);
    g.setFont(style::font(style::metrics::small));
    g.drawText(juce::String(visibleChannels) + " / " + juce::String(totalChannels),
               102, 0, getWidth() - 134, headerHeight, juce::Justification::centredLeft, false);

    // Saved Views section divider and header
    if (!viewsSectionArea.isEmpty())
    {
        g.setColour(palette::divider);
        g.fillRect(viewsSectionArea.getX(), viewsSectionArea.getY(), viewsSectionArea.getWidth(), 1);
        g.setColour(palette::secondary);
        g.setFont(style::font(style::metrics::small).boldened());
        const auto heading = "VIEWS" + juce::String::fromUTF8(" · ") + juce::String(static_cast<int>(presets.size()))
                           + " / " + juce::String(ProjectSession::viewPresetCount);
        g.drawText(heading, viewsHeaderArea.withTrimmedRight(62), juce::Justification::centredLeft, false);
    }
}

void VisibilityPanel::resized()
{
    closeButton.setBounds(getWidth() - 30, (headerHeight - 24) / 2, 24, 24);
    int y = headerHeight;
    search.setBounds(8, y, getWidth() - 16, 24);
    y += 28;
    allButton.setBounds(8, y, 42, 22);
    agentsButton.setBounds(54, y, getWidth() - 62, 22);
    y += 28;

    // Saved Views footer grows cleanly from empty hint (64 px) up to 5 rows (~156 px) while leaving room for the tree.
    const int contentH = presets.empty() ? 24 : std::min(5, static_cast<int>(presets.size())) * viewRowHeight;
    const int viewsH = std::min(std::max(62, 34 + contentH + 6), std::max(62, (getHeight() - y) / 2));
    viewsSectionArea = { 0, getHeight() - viewsH, getWidth(), viewsH };
    viewsHeaderArea = { 10, viewsSectionArea.getY() + 6, getWidth() - 20, 22 };
    saveViewButton.setBounds(getWidth() - 66, viewsSectionArea.getY() + 6, 56, 22);
    viewsViewport.setBounds(4, viewsHeaderArea.getBottom() + 4, getWidth() - 8,
                            std::max(0, viewsSectionArea.getBottom() - viewsHeaderArea.getBottom() - 8));
    viewsList.setSize(std::max(1, viewsViewport.getMaximumVisibleWidth()),
                      std::max(viewsViewport.getHeight(), std::max(1, static_cast<int>(presets.size())) * viewRowHeight));

    treeViewport.setBounds(4, y, getWidth() - 8, std::max(0, viewsSectionArea.getY() - y - 4));
    treeList.setSize(std::max(1, treeViewport.getMaximumVisibleWidth()),
                     std::max(treeViewport.getHeight(), static_cast<int>(rows.size()) * rowHeight + 4));

    grip.setBounds(0, 0, edge, getHeight());
    grip.toFront(false);
}

juce::Rectangle<int> VisibilityPanel::rowBoundsInPanel(int rowIndex) const
{
    if (rowIndex < 0 || rowIndex >= static_cast<int>(rows.size())) return {};
    return getLocalArea(&treeList, juce::Rectangle<int>(0, rowIndex * rowHeight, treeList.getWidth(), rowHeight));
}

juce::Rectangle<int> VisibilityPanel::checkboxBoundsInPanel(int rowIndex) const
{
    if (rowIndex < 0 || rowIndex >= static_cast<int>(rows.size())) return {};
    return getLocalArea(&treeList, treeList.checkboxRect(rowIndex).getSmallestIntegerContainer());
}

juce::Rectangle<int> VisibilityPanel::viewRowBoundsInPanel(int slot) const
{
    for (int i = 0; i < static_cast<int>(presets.size()); ++i)
        if (presets[(size_t) i].slot == slot)
            return getLocalArea(&viewsList, juce::Rectangle<int>(0, i * viewRowHeight, viewsList.getWidth(), viewRowHeight));
    return {};
}

//==============================================================================
// TreeList
int VisibilityPanel::TreeList::rowAt(float y) const
{
    const int i = static_cast<int>(std::floor(y / static_cast<float>(rowHeight)));
    return i >= 0 && i < static_cast<int>(panel.rows.size()) ? i : -1;
}

juce::Rectangle<float> VisibilityPanel::TreeList::checkboxRect(int row) const
{
    const float y = static_cast<float>(row * rowHeight) + (rowHeight - 14.0f) * 0.5f;
    return { 6.0f, y, 14.0f, 14.0f };
}

juce::Rectangle<float> VisibilityPanel::TreeList::disclosureRect(int row) const
{
    const int depth = panel.rows[(size_t) row].depth;
    const float x = 24.0f + static_cast<float>(depth * 12);
    const float y = static_cast<float>(row * rowHeight) + (rowHeight - 14.0f) * 0.5f;
    return { x, y, 14.0f, 14.0f };
}

void VisibilityPanel::TreeList::paint(juce::Graphics& g)
{
    const auto font = style::font(style::metrics::body);
    const auto smallFont = style::font(style::metrics::small);
    for (int i = 0; i < static_cast<int>(panel.rows.size()); ++i)
    {
        const auto& r = panel.rows[(size_t) i];
        const auto bounds = juce::Rectangle<int>(0, i * rowHeight, getWidth(), rowHeight);
        if (!g.getClipBounds().intersects(bounds)) continue;

        if (r.kind == Row::Kind::heading)
        {
            g.setColour(palette::secondary);
            g.setFont(style::font(style::metrics::small).boldened());
            g.drawText(r.name, bounds.withTrimmedLeft(8), juce::Justification::centredLeft, false);
            continue;
        }

        if (r.selected)
        {
            g.setColour(style::colours::peacock.withAlpha(0.24f));
            g.fillRoundedRectangle(bounds.reduced(2, 1).toFloat(), 3.0f);
        }
        else if (i == hoverRow)
        {
            g.setColour(palette::field.withAlpha(0.75f));
            g.fillRoundedRectangle(bounds.reduced(2, 1).toFloat(), 3.0f);
        }

        const bool effectiveHidden = dragPainting && dragVisited.count(i) != 0 ? dragTargetHidden : r.hidden;
        paintTriStateCheckbox(g, checkboxRect(i), !effectiveHidden, r.kind == Row::Kind::folder && r.partial, true,
                              i == hoverRow ? 1.0f : 0.0f);

        float x = 24.0f + static_cast<float>(r.depth * 12);
        if (r.kind == Row::Kind::folder)
        {
            style::drawDisclosure(g, disclosureRect(i), r.open, i == hoverRow ? palette::accent : palette::secondary, 13.0f);
            x += 15.0f;
        }

        // 3 px track/folder colour stripe
        g.setColour(r.colour.withAlpha(effectiveHidden ? 0.35f : 1.0f));
        g.fillRoundedRectangle(x, bounds.getY() + 4.0f, 3.0f, static_cast<float>(rowHeight - 8), 1.0f);
        x += 7.0f;

        // Folder / track icon or kind glyph
        const juce::Rectangle<float> glyphBox(x, bounds.getY() + (rowHeight - 13.0f) * 0.5f, 13.0f, 13.0f);
        if (r.kind == Row::Kind::folder)
        {
            const auto iconColour = r.colour.withAlpha(effectiveHidden ? 0.45f : 0.9f);
            if (r.icon.isEmpty() || !style::drawTrackIcon(g, r.icon, glyphBox, iconColour))
                style::drawIcon(g, style::Icon::folder, glyphBox, iconColour);
            x += 17.0f;
        }
        else
        {
            const auto glyphColour = palette::secondary.withAlpha(effectiveHidden ? 0.45f : 0.9f);
            if (r.icon.isEmpty() || !style::drawTrackIcon(g, r.icon, glyphBox, glyphColour))
                style::drawIcon(g, r.output ? style::Icon::trackOutput : r.audio ? style::Icon::trackAudio : style::Icon::trackMidi,
                                glyphBox, glyphColour);
            x += 17.0f;
        }

        float rightLimit = static_cast<float>(getWidth() - 6);
        if (r.kind == Row::Kind::track && r.muted)
        {
            const juce::Rectangle<float> badge(rightLimit - 14.0f, bounds.getY() + 5.0f, 14.0f, 14.0f);
            g.setColour(style::colours::oxblood);
            g.fillRoundedRectangle(badge, 2.0f);
            g.setColour(juce::Colours::white);
            g.setFont(style::font(style::metrics::small).boldened());
            g.drawText("M", badge.toNearestInt(), juce::Justification::centred, false);
            rightLimit -= 18.0f;
        }

        const auto nameFont = r.kind == Row::Kind::folder ? font.boldened() : font;
        g.setFont(nameFont);
        g.setColour(r.disabled ? palette::disabled
                    : effectiveHidden ? palette::secondary.withAlpha(0.65f) : palette::text);
        const auto nameWidth = std::max(0.0f, rightLimit - x);
        const auto shownName = style::shortenName(nameFont, r.name, nameWidth);
        g.drawText(shownName, juce::Rectangle<float>(x, static_cast<float>(bounds.getY()), nameWidth, static_cast<float>(rowHeight)).toNearestInt(),
                   juce::Justification::centredLeft, false);
    }
}

void VisibilityPanel::TreeList::mouseMove(const juce::MouseEvent& e)
{
    const int row = rowAt(e.position.y);
    if (row != hoverRow)
    {
        hoverRow = row;
        if (row >= 0 && panel.rows[(size_t) row].kind != Row::Kind::heading)
            setTooltip(panel.rows[(size_t) row].name);
        else
            setTooltip({});
        repaint();
    }
}

void VisibilityPanel::TreeList::mouseExit(const juce::MouseEvent&)
{
    if (hoverRow != -1) { hoverRow = -1; setTooltip({}); repaint(); }
}

void VisibilityPanel::TreeList::mouseDown(const juce::MouseEvent& e)
{
    const int row = rowAt(e.position.y);
    if (row < 0) return;
    const auto& r = panel.rows[(size_t) row];
    if (r.kind == Row::Kind::heading) return;

    if (checkboxRect(row).expanded(3.0f).contains(e.position))
    {
        if (r.kind == Row::Kind::folder)
        {
            const auto members = panel.session.folderTracksDeep(r.folderId);
            const bool hideAll = !r.hidden && !r.partial;
            panel.notifyResult(panel.session.setTracksHidden(members, hideAll));
            return;
        }
        // Start vertical drag-paint across tracks; commits as one atomic undo step on mouseUp.
        dragPainting = true;
        dragTargetHidden = !r.hidden;
        dragTracks.clear();
        dragVisited.clear();
        dragVisited.insert(row);
        dragTracks.push_back(r.track);
        repaint();
        return;
    }

    if (r.kind == Row::Kind::folder)
    {
        if (panel.panelCollapsedFolders.count(r.folderId) != 0) panel.panelCollapsedFolders.erase(r.folderId);
        else panel.panelCollapsedFolders.insert(r.folderId);
        panel.rebuildRows();
        return;
    }

    if (r.trackIndex >= 0)
    {
        std::vector<juce::ValueTree> shown;
        for (const auto& other : panel.rows) if (other.trackIndex >= 0) shown.push_back(panel.session.trackIdentity(other.trackIndex));
        if (!e.mods.isShiftDown() || !panel.session.selectTrackRange(shown, panel.session.trackIdentity(r.trackIndex)))
            panel.session.selectTrack(r.trackIndex);
        panel.refresh();
        if (panel.onChanged) panel.onChanged();
    }
}

void VisibilityPanel::TreeList::mouseDrag(const juce::MouseEvent& e)
{
    if (!dragPainting) return;
    const int row = rowAt(e.position.y);
    if (row < 0 || dragVisited.count(row) != 0) return;
    const auto& r = panel.rows[(size_t) row];
    if (r.kind != Row::Kind::track) return;
    dragVisited.insert(row);
    dragTracks.push_back(r.track);
    repaint();
}

void VisibilityPanel::TreeList::mouseUp(const juce::MouseEvent&)
{
    if (!dragPainting) return;
    dragPainting = false;
    const auto targets = std::move(dragTracks);
    const bool hide = dragTargetHidden;
    dragTracks.clear();
    dragVisited.clear();
    if (!targets.empty())
        panel.notifyResult(panel.session.setTracksHidden(targets, hide));
    else
        repaint();
}

void VisibilityPanel::TreeList::mouseDoubleClick(const juce::MouseEvent& e)
{
    const int row = rowAt(e.position.y);
    if (row < 0 || checkboxRect(row).expanded(3.0f).contains(e.position)) return;
    const auto& r = panel.rows[(size_t) row];
    if (r.kind == Row::Kind::track && r.hidden)
    {
        panel.notifyResult(panel.session.setTracksHidden({ r.track }, false));
        if (r.trackIndex >= 0) { panel.session.selectTrack(r.trackIndex); if (panel.onChanged) panel.onChanged(); }
    }
}

//==============================================================================
// ViewsList
int VisibilityPanel::ViewsList::indexAt(float y) const
{
    const int i = static_cast<int>(std::floor(y / static_cast<float>(viewRowHeight)));
    return i >= 0 && i < static_cast<int>(panel.presets.size()) ? i : -1;
}

void VisibilityPanel::ViewsList::paint(juce::Graphics& g)
{
    if (panel.presets.empty())
    {
        g.setColour(palette::secondary);
        g.setFont(style::font(style::metrics::small));
        g.drawText("No saved views yet", getLocalBounds().reduced(8, 2), juce::Justification::centredLeft, false);
        return;
    }

    const int learningSlot = panel.session.learningViewPresetMidiTrigger();
    const auto bodyFont = style::font(style::metrics::body);
    const auto smallFont = style::font(style::metrics::small);
    for (int i = 0; i < static_cast<int>(panel.presets.size()); ++i)
    {
        const auto& preset = panel.presets[(size_t) i];
        const auto bounds = juce::Rectangle<int>(0, i * viewRowHeight, getWidth(), viewRowHeight);
        const bool learning = learningSlot == preset.slot;
        const bool active = panel.session.viewPresetMatchesCurrent(preset.slot);

        if (learning)
        {
            g.setColour(palette::accent.withAlpha(0.18f));
            g.fillRoundedRectangle(bounds.reduced(2, 1).toFloat(), 3.0f);
            g.setColour(palette::accent);
            g.drawRoundedRectangle(bounds.reduced(2, 1).toFloat().reduced(0.5f), 3.0f, 1.0f);
        }
        else if (active || i == hoverIndex)
        {
            g.setColour(palette::field.withAlpha(active ? 0.95f : 0.65f));
            g.fillRoundedRectangle(bounds.reduced(2, 1).toFloat(), 3.0f);
        }

        // Slot number
        g.setFont(smallFont);
        g.setColour(active || learning ? palette::accent : palette::secondary);
        g.drawText(juce::String(preset.slot), bounds.getX() + 6, bounds.getY(), 16, viewRowHeight, juce::Justification::centred, false);

        // Active indicator dot
        if (active && !learning)
        {
            g.setColour(palette::accent);
            g.fillEllipse(static_cast<float>(bounds.getX() + 24), bounds.getCentreY() - 2.5f, 5.0f, 5.0f);
        }

        // Right-aligned live shortcut + MIDI badge
        int right = bounds.getRight() - 6;
        if (learning)
        {
            g.setFont(smallFont);
            g.setColour(palette::accent);
            g.drawText(juce::String::fromUTF8("Listening for MIDI\xe2\x80\xa6"), bounds.getX() + 34, bounds.getY(), std::max(0, right - bounds.getX() - 34),
                       viewRowHeight, juce::Justification::centredLeft, true);
            continue;
        }
        if (const auto midi = panel.session.viewPresetMidiTrigger(preset.slot))
        {
            const auto tag = midi->shortLabel();
            const int tw = juce::GlyphArrangement::getStringWidthInt(smallFont, tag) + 8;
            const juce::Rectangle<float> chip(static_cast<float>(right - tw), bounds.getY() + 4.0f, static_cast<float>(tw), 16.0f);
            g.setColour(style::colours::peacock.withAlpha(0.35f));
            g.fillRoundedRectangle(chip, 3.0f);
            g.setColour(palette::accent);
            g.setFont(smallFont);
            g.drawText(tag, chip.toNearestInt(), juce::Justification::centred, false);
            right -= tw + 4;
        }
        const int cmdId = command::recallViewPreset1 + preset.slot - 1;
        if (const auto key = panel.commandShortcut ? panel.commandShortcut(cmdId) : juce::String(); key.isNotEmpty())
        {
            const int kw = juce::GlyphArrangement::getStringWidthInt(smallFont, key) + 4;
            g.setFont(smallFont);
            g.setColour(palette::secondary);
            g.drawText(key, right - kw, bounds.getY(), kw, viewRowHeight, juce::Justification::centredRight, false);
            right -= kw + 4;
        }

        g.setFont(bodyFont);
        g.setColour(palette::text);
        const int nameX = bounds.getX() + 34;
        g.drawText(preset.name, nameX, bounds.getY(), std::max(0, right - nameX), viewRowHeight, juce::Justification::centredLeft, true);
    }
}

void VisibilityPanel::ViewsList::mouseMove(const juce::MouseEvent& e)
{
    const int idx = indexAt(e.position.y);
    if (idx != hoverIndex)
    {
        hoverIndex = idx;
        if (idx >= 0)
        {
            const auto& p = panel.presets[(size_t) idx];
            juce::String tip = juce::String(p.slot) + ": " + p.name;
            const int cmdId = command::recallViewPreset1 + p.slot - 1;
            if (panel.commandShortcut)
                if (const auto key = panel.commandShortcut(cmdId); key.isNotEmpty())
                    tip << juce::String::fromUTF8(" · Key: ") << key;
            if (const auto midi = panel.session.viewPresetMidiTrigger(p.slot))
                tip << juce::String::fromUTF8(" · MIDI: ") << midi->describe();
            tip << " (right-click to update, rename, bind key or MIDI)";
            setTooltip(tip);
        }
        else setTooltip({});
        repaint();
    }
}

void VisibilityPanel::ViewsList::mouseExit(const juce::MouseEvent&)
{
    if (hoverIndex != -1) { hoverIndex = -1; setTooltip({}); repaint(); }
}

void VisibilityPanel::ViewsList::mouseDown(const juce::MouseEvent& e)
{
    const int idx = indexAt(e.position.y);
    if (idx < 0) return;
    const auto preset = panel.presets[(size_t) idx];
    if (e.mods.isPopupMenu())
    {
        panel.showViewMenu(preset.slot, preset.name, e.getScreenPosition());
        return;
    }
    panel.notifyResult(panel.session.recallViewPreset(preset.slot),
                       "Recalled view " + juce::String(preset.slot) + ": " + preset.name);
}

//==============================================================================
// Grip
void VisibilityPanel::Grip::paint(juce::Graphics& g)
{
    g.setColour(palette::divider);
    g.fillRoundedRectangle(1.0f, getHeight() * 0.5f - 16.0f, 3.0f, 32.0f, 1.5f);
}

void VisibilityPanel::Grip::mouseDrag(const juce::MouseEvent& e)
{
    panel.setPreferredWidth(start - e.getDistanceFromDragStartX());
}
}
