#include "TrackSourceRow.h"
#include "MainComponent.h"
#include "TrackDisable.h"
#include "ProjectPackage.h"
#include "AudioImportViews.h"
#include "GridControls.h"
#include "AudioInputPermission.h"
#include "TrackCreationMenu.h"
#include "AudioSettingsPanel.h"
#include "SettingsPanel.h"
#include "MarkerList.h"
#include "MenuAnchor.h"
#include "InstrumentOutputsView.h"
#include "LinkedTrackViews.h"
#include "PluginPicker.h"
#include "SidechainHeader.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <iterator>
#include <optional>
#include "MainComponentHelpers.h"

namespace composer
{
void MainComponent::selectAllAudioChannels(bool inputs)
{
    if (inputs && !audioInputPermissionGranted())
    {
        juce::Component::SafePointer<MainComponent> safe(this);
        requestAudioInputPermission([safe](bool granted)
        {
            if (!safe) return;
            if (granted) safe->selectAllAudioChannels(true);
            else
            {
                const juce::String message = "Input permission denied. Enable Clef in System Settings > Privacy & Security > Microphone.";
                safe->showStatus(message, true);
                if (auto* panel = safe->audioSettingsPanel()) panel->setFeedback(message);
            }
        });
        return;
    }
    const auto result = session.selectAllAudioChannels(inputs);
    const auto message = result.failed() ? result.getErrorMessage() : inputs
        ? "All input channels enabled. Track monitoring is unchanged." : "All output channels enabled.";
    showStatus(message, result.failed());
    if (auto* panel = audioSettingsPanel()) panel->setFeedback(message);
    updateTransport();
}
void MainComponent::showPluginSettings() { showSettings(settingsPlugins); }
void MainComponent::showTrackRouting(bool input, juce::Component* clicked)
{
    const auto target = session.selectedTrackIdentity();
    if (!target.isValid() || (input && session.isRecording())) return;
    // D100: each track has one input of its kind; an audio track's In is its physical audio input.
    if (input && trackKind::isAudio(target)) { showAudioInputMenu(false, clicked); return; }
    const auto devices = input ? session.midiInputs() : session.audioOutputs();
    const auto current = input ? session.midiInputID(target) : session.audioOutputID(target);
    juce::PopupMenu menu;
    menu.addSectionHeader(session.trackName(target) + (input ? " — MIDI input" : " — Audio output"));
    if (current.isNotEmpty() && std::none_of(devices.begin(), devices.end(), [&](const auto& d) { return d.identifier == current; }))
        menu.addSectionHeader(juce::String::fromUTF8("Unavailable device — choose a replacement"));
    menu.addItem(1, input ? "None" : "Default audio output", true, current.isEmpty());
    for (size_t i = 0; i < devices.size(); ++i)
        menu.addItem(static_cast<int>(i) + 10, devices[i].name, true, devices[i].identifier == current);
    if (!input)
    {
        if (session.midiOutputID(target).isNotEmpty())
            menu.addSectionHeader("Choosing audio replaces the legacy MIDI route. For hardware, load VirtualExternal in FX 1.");
        menu.addSectionHeader("Enable additional channel groups in Audio settings");
    }
    juce::Component::SafePointer<MainComponent> safe(this);
    menu.showMenuAsync(menuOptions(clicked, { input ? "input" : "output" }),
        [safe, target, input, devices](int id)
        {
            if (!safe || !id) return;
            const auto device = id == 1 ? juce::String() :
                id >= 10 && id < 10 + static_cast<int>(devices.size()) ? devices[static_cast<size_t>(id - 10)].identifier : juce::String();
            if (id != 1 && (id < 10 || id >= 10 + static_cast<int>(devices.size()))) return;
            safe->showResult(input ? safe->session.setMidiInput(device, target) : safe->session.setAudioOutput(device, target));
            safe->refresh();
        });
}
// D100: the empty-space menu of the sequencer track column and the mixer bank, at the pointer.
void MainComponent::showTrackCreationMenu(juce::Point<int> screen)
{
    const auto presets = trackPresetMenu();
    auto menu = trackCreationMenu::build([this](int id) { return commands.shortcut(id); }, true,
                                         [this](int id) { return commands.enabled(id); }, &presets);
    menu.setLookAndFeel(&look);
    juce::Component::SafePointer<MainComponent> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea({ screen.x, screen.y, 1, 1 }),
        [safe](int id) { if (safe && id > 0) safe->commands.invoke(id); });
}
void MainComponent::showBusOutputMenu(juce::Component* clicked, const juce::ValueTree& channel)
{
    const auto target = channelOr(channel);
    if (!target.isValid()) return;
    const bool isMaster = session.role(target) == ProjectSession::TrackRole::master;
    const auto destinations = isMaster ? std::vector<juce::ValueTree> {} : session.busDestinations(target);
    const auto current = session.trackOutputDestination(target);
    const auto devices = session.audioOutputs();
    const auto currentDevice = session.audioOutputID(target);
    juce::PopupMenu menu;
    menu.setLookAndFeel(&look);
    menu.addSectionHeader(session.trackName(target) + " — Output: " + session.audioOutputName(target));
    const auto master = session.masterTrackIdentity();
    if (isMaster)
    {
        menu.addItem(1, "Default audio output", true, currentDevice.isEmpty());
    }
    else
    {
        const auto masterName = master.isValid() ? session.trackName(master) : juce::String("Default audio output");
        if (session.trackOutputUnresolved(target))
            menu.addSectionHeader("Saved bus destination is missing: choose an output to resolve it");
        menu.addItem(1, masterName, true, currentDevice.isEmpty() && (!current.isValid() || (master.isValid() && current == master)));
        if (destinations.empty())
            menu.addSectionHeader("No bus destinations yet: create a bus first");
        for (size_t i = 0; i < destinations.size(); ++i)
            menu.addItem(10 + static_cast<int>(i), "Bus: " + session.trackName(destinations[i]), true,
                currentDevice.isEmpty() && current.isValid() && current == destinations[i]);
    }
    if (!devices.empty())
    {
        menu.addSeparator();
        menu.addSectionHeader("Physical outputs");
        for (size_t i = 0; i < devices.size(); ++i)
            menu.addItem(1000 + static_cast<int>(i), devices[i].name, true, devices[i].identifier == currentDevice);
    }
    juce::Component::SafePointer<MainComponent> safe(this);
    menu.showMenuAsync(menuOptions(clicked, { "output" }),
        [safe, target, isMaster, destinations, devices](int id)
        {
            if (!safe || !id) return;
            if (id == 1)
                safe->showResult(isMaster ? safe->session.setAudioOutput({}, target) : safe->session.resetTrackOutput(target));
            else if (juce::isPositiveAndBelow(id - 10, static_cast<int>(destinations.size())))
                safe->showResult(safe->session.setTrackOutput(target, destinations[static_cast<size_t>(id - 10)]));
            else if (juce::isPositiveAndBelow(id - 1000, static_cast<int>(devices.size())))
                safe->showResult(safe->session.setAudioOutput(devices[static_cast<size_t>(id - 1000)].identifier, target));
            safe->refresh();
        });
}
void MainComponent::showControllerLaneMenu()
{
    if (!session.selectedPart().isValid()) return;
    juce::PopupMenu menu;
    menu.setLookAndFeel(&look);
    menu.addSectionHeader("Controller lane");
    // The common controllers first; the rest of the range stays reachable by number.
    const int common[] { 1, 2, 7, 10, 11, 64, 66, 67, 71, 74 };
    juce::PopupMenu controllers;
    for (int number : common)
        controllers.addItem (30000 + number, style::controllerName (number));
    controllers.addSeparator();
    juce::PopupMenu extra;
    extra.addItem (40000 + controller::pitchBendType, "Pitch bend");
    extra.addItem (40000 + controller::channelPressureType, "Channel pressure");
    controllers.addSubMenu ("Pitch bend and pressure", extra);
    controllers.addSeparator();
    controllers.addItem (1, "Other CC...");
    menu.addSubMenu ("Add controller lane", controllers);
    // D61.2: the same picker as the arrangement's, for a Region lane of the part's track.
    juce::PopupMenu::Item region (juce::String::fromUTF8 ("Automation (region)\xe2\x80\xa6"));
    region.itemID = command::automationAddRegionLane;
    region.shortcutKeyDescription = commands.shortcut (command::automationAddRegionLane);
    menu.addItem (std::move (region));
    // D86: the notation dynamics and score lanes join the same stack; ticked while shown.
    juce::PopupMenu::Item marks ("Dynamics (notation)");
    marks.itemID = command::toggleDynamicsLane;
    marks.isTicked = roll.dynamicsShown();
    marks.shortcutKeyDescription = commands.shortcut (command::toggleDynamicsLane);
    menu.addItem (std::move (marks));
    juce::PopupMenu::Item notation ("Score");
    notation.itemID = command::toggleScoreLane;
    notation.isTicked = roll.scoreShown();
    notation.shortcutKeyDescription = commands.shortcut (command::toggleScoreLane);
    menu.addItem (std::move (notation));
    juce::Component::SafePointer<MainComponent> safe(this);
    const auto part = session.selectedPart();
    menu.showMenuAsync (menuAnchor::options(nullptr), [safe, part] (int id)
    {
        if (safe == nullptr || id == 0) return;
        if (id == command::automationAddRegionLane || id == command::toggleScoreLane
            || id == command::toggleDynamicsLane) { safe->commands.invoke (id); return; }
        if (id == 1)
        {
            safe->messageBox = style::Dialog::showScopedAsync (style::Dialog::Options().withTitle ("Other CC")
                .withMessage ("Controller number 0-127").withAssociatedComponent (safe.getComponent())
                .withTextField ("number", "Number", {}).withButton ("Add", 1).withButton ("Cancel", 0),
                [safe, part] (const style::Dialog::Answer& answer)
                {
                    if (safe == nullptr || answer.result != 1) return;
                    const auto number = answer.text ("number").getIntValue();
                    safe->showResult (safe->session.addControllerLane (part, number));
                    safe->refresh();
                    safe->roll.focusControllerLaneType (number);
                });
            return;
        }
        const auto type = id >= 40000 ? id - 40000 : id - 30000;
        safe->showResult (safe->session.addControllerLane (part, type));
        safe->refresh();
        safe->roll.focusControllerLaneType (type);
    });
}
void MainComponent::showControllerLaneContextMenu()
{
    const auto part = session.selectedPart();
    const auto type = roll.controllerLaneType();
    if (! part.isValid() || type < 0) return;
    juce::PopupMenu menu;
    menu.setLookAndFeel(&look);
    for (const auto id : { command::addControllerLane, command::renameControllerLane,
                           command::collapseControllerLane, command::simplifyControllerLane,
                           command::editControllerCurvature, command::resetControllerCurvature,
                           command::removeControllerLane })
        if (const auto* entry = commands.find (id))
        {
            juce::PopupMenu::Item item (entry->name);
            item.itemID = id;
            item.shortcutKeyDescription = commands.shortcut (id);
            item.isEnabled = commands.enabled (id);
            if (id == command::addControllerLane) menu.addSeparator();
            menu.addItem (std::move (item));
        }
    juce::Component::SafePointer<MainComponent> safe (this);
    menu.showMenuAsync (menuAnchor::options(nullptr),
                        [safe] (int id) { if (safe && id) safe->commands.invoke (id); });
}
// D69: the note commands of the selected notes, each with its live binding.
void MainComponent::showNoteContextMenu(juce::Point<int> screen)
{
    juce::PopupMenu menu;
    menu.setLookAndFeel(&look);
    for (const int id : std::initializer_list<int> { command::quantisePitchToScale, command::splitChordIntoTracks, command::chordTrackFromSelection, 0,
                           command::midiQuantize, command::midiHumanize, command::midiTranspose, command::midiNoteOperator, command::midiStrum })
        if (id == 0) menu.addSeparator(); // D102: the drawer's functions with its current values
        else if (const auto* entry = commands.find(id))
        {
            juce::PopupMenu::Item item(entry->name);
            item.itemID = id;
            item.shortcutKeyDescription = commands.shortcut(id);
            item.isEnabled = commands.enabled(id);
            menu.addItem(std::move(item));
        }
    // D129
    juce::PopupMenu articulations;
    for (int i = 0; i < composer::articulationmap::articulationCount; ++i)
        if (const auto* entry = commands.find(command::applyArticulationSustain + i))
        {
            const juce::String name = composer::articulationmap::articulationNames[static_cast<size_t>(i)];
            juce::PopupMenu::Item item(entry->name.fromFirstOccurrenceOf(": ", false, false)
                                       + (roll.articulationLinked(name) ? juce::String() : juce::String(" (not in this split)")));
            item.itemID = entry->id;
            item.shortcutKeyDescription = commands.shortcut(entry->id);
            item.isEnabled = commands.enabled(entry->id);
            articulations.addItem(std::move(item));
        }
    menu.addSeparator();
    menu.addSubMenu("Apply Articulation", articulations, roll.canApplyArticulation());
    for (const int id : { command::classifyArticulations, command::writeDynamics }) // D132
        if (const auto* entry = commands.find(id))
        {
            juce::PopupMenu::Item item(entry->name);
            item.itemID = id;
            item.shortcutKeyDescription = commands.shortcut(id);
            item.isEnabled = commands.enabled(id);
            menu.addItem(std::move(item));
        }
    juce::Component::SafePointer<MainComponent> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea({ screen.x, screen.y, 1, 1 }),
                       [safe](int id) { if (safe && id) safe->commands.invoke(id); });
}
void MainComponent::editControllerCurvature()
{
    if (! roll.hasControllerCurveTarget()) return;
    juce::Component::SafePointer<MainComponent> safe (this);
    messageBox = style::Dialog::showScopedAsync (style::Dialog::Options().withTitle ("Controller curvature")
        .withMessage ("Curvature in percent: 0 is straight, positive bows upward, -100 to 100.").withAssociatedComponent (this)
        .withTextField ("curvature", "Curvature %", juce::String (juce::roundToInt (roll.controllerCurvature())))
        .withButton ("Apply", 1).withButton ("Cancel", 0),
        [safe] (const style::Dialog::Answer& answer)
        {
            if (safe == nullptr || answer.result != 1) return;
            const auto text = answer.text ("curvature").trim().upToFirstOccurrenceOf ("%", false, false).trim();
            const auto valid = text.isNotEmpty() && text.containsOnly ("+-0123456789.");
            safe->showResult (valid ? safe->roll.setControllerCurvature (text.getDoubleValue())
                                    : juce::Result::fail ("Curvature must be a number from -100 to 100 percent."));
            safe->refresh();
        });
}
void MainComponent::toggleControllerLaneCollapsed()
{
    const auto part = session.selectedPart();
    const auto type = roll.controllerLaneType();
    if (part.isValid() && type >= 0)
    {
        const auto lanes = session.controllerLanes (part);
        for (const auto& lane : lanes)
            if (lane.type == type)
            {
                showResult (session.setControllerLaneCollapsed (part, type, ! lane.collapsed));
                break;
            }
    }
    refresh();
}
void MainComponent::showSendsMenu(juce::Component* clicked, const juce::ValueTree& channel)
{
    const auto target = channelOr(channel);
    if (!target.isValid() || session.isRecording()) return;
    const bool canSend = trackRole::acceptsSends(session.role(target));
    // Assigned sends always show, so a send the composer made stays editable; new ones only to
    // destinations that would not close a feedback loop.
    auto buses = session.sendDestinations(target);
    const auto existing = session.sends(target);
    for (const auto& entry : session.fxBuses())
        if (std::any_of(existing.begin(), existing.end(), [&](const auto& s) { return s.bus == entry.bus; })
            && std::none_of(buses.begin(), buses.end(), [&](const auto& b) { return b.bus == entry.bus; }))
            buses.push_back(entry);
    juce::PopupMenu menu;
    menu.setLookAndFeel(&look);
    menu.addSectionHeader(session.trackName(target) + " — Sends");
    if (!canSend)
        menu.addSectionHeader("An FX track feeds from sends only; it cannot send");
    // D93: creating the destination here also creates the send into it, in one undo step.
    menu.addItem(1, "Send to New FX Track", canSend);
    menu.addItem(2, "Send to New Bus Track", canSend);
    menu.addSeparator();
    static constexpr double levels[] { -60.0, -24.0, -18.0, -12.0, -6.0, -3.0, 0.0, 6.0 };
    for (const auto& bus : buses)
    {
        const auto found = std::find_if(existing.begin(), existing.end(), [&](const auto& s) { return s.bus == bus.bus; });
        const bool routed = found != existing.end();
        juce::PopupMenu channel;
        juce::PopupMenu::Item toggle(routed ? (found->enabled ? "Mute send" : "Enable send") : "Create send");
        toggle.itemID = 1000 + bus.bus * 10 + 0;
        channel.addItem(std::move(toggle));
        if (routed)
        {
            juce::PopupMenu level;
            for (size_t i = 0; i < std::size(levels); ++i)
                level.addItem(10000 + bus.bus * 100 + static_cast<int>(i),
                    juce::String(levels[i], 1) + " dB", true, std::abs(found->levelDb - levels[i]) < 0.05);
            channel.addSubMenu("Level: " + juce::String(found->levelDb, 1) + " dB", level);
            channel.addItem(1000 + bus.bus * 10 + 1, sendPosition::label(sendPosition::Type::preFader), true, found->preFader);
            channel.addItem(1000 + bus.bus * 10 + 2, sendPosition::label(sendPosition::Type::postFader), true, !found->preFader);
            channel.addSeparator();
            channel.addItem(1000 + bus.bus * 10 + 3, "Remove send");
        }
        // The submenu title carries the send state; JUCE has no ticked submenu item here.
        menu.addSubMenu("Send to " + bus.name + (routed ? (found->enabled ? "  (on)" : "  (muted)") : "  (off)"),
            channel, trackRole::acceptsSends(session.role(target)));
    }
    if (buses.empty() && canSend) menu.addSectionHeader("No FX or bus track to send into yet");
    juce::Component::SafePointer<MainComponent> safe(this);
    menu.showMenuAsync(menuOptions(clicked, { "sends", "newSend" }),
        [safe, target, existing](int id)
        {
            if (!safe || !id) return;
            if (id == 1 || id == 2)
            {
                // The new channel's sender stays selected, except from the second strip (D109).
                const auto selection = safe->session.trackSelectionState();
                const bool elsewhere = target != safe->session.selectedTrackIdentity();
                safe->showResult(safe->session.sendToNewChannel({ target },
                    id == 1 ? ProjectSession::TrackRole::fx : ProjectSession::TrackRole::bus));
                if (elsewhere) safe->session.restoreTrackSelection(selection);
                safe->refresh();
                return;
            }
            static constexpr double levels[] { -60.0, -24.0, -18.0, -12.0, -6.0, -3.0, 0.0, 6.0 };
            const auto select = [&](int bus) -> std::optional<ProjectSession::SendInfo>
            {
                const auto found = std::find_if(existing.begin(), existing.end(), [&](const auto& s) { return s.bus == bus; });
                return found == existing.end() ? std::optional<ProjectSession::SendInfo>() : std::optional<ProjectSession::SendInfo>(*found);
            };
            if (id >= 10000)
            {
                const int index = (id - 10000) % 100, bus = (id - 10000) / 100;
                if (!juce::isPositiveAndBelow(index, static_cast<int>(std::size(levels)))) return;
                if (const auto send = select(bus))
                    safe->showResult(safe->session.setSend(target, bus, send->enabled, levels[index], send->preFader));
                safe->refresh();
                return;
            }
            if (id >= 1000)
            {
                const int action = (id - 1000) % 10, bus = (id - 1000) / 10;
                const auto send = select(bus);
                if (action == 3) safe->showResult(safe->session.removeSend(target, bus));
                else if (send && action == 0) safe->showResult(safe->session.setSend(target, bus, !send->enabled, send->levelDb, send->preFader));
                else if (send && action == 1) safe->showResult(safe->session.setSend(target, bus, send->enabled, send->levelDb, true));
                else if (send && action == 2) safe->showResult(safe->session.setSend(target, bus, send->enabled, send->levelDb, false));
                else if (!send && action == 0) safe->showResult(safe->session.setSend(target, bus, true, 0.0, false));
                safe->refresh();
            }
        });
}
void MainComponent::showNewFxSendMenu(juce::Component* clicked, const juce::ValueTree& channel)
{
    // UI10.7: the picker opens beside the button; no menu lists plugins.
    const auto target = channelOr(channel);
    if (!target.isValid() || session.isRecording()) return;
    const auto available = session.effects();
    if (available.isEmpty()) { commands.invoke(command::discoverPlugins); return; }
    juce::Component::SafePointer<MainComponent> safe(this);
    PluginPicker::launch(std::make_unique<PluginPicker>(session, "New FX send", available, "Audio effects",
        "Loaded on a new FX return that " + session.trackName(target) + " sends into", "Create",
        [safe, target](const juce::PluginDescription& plugin) { if (safe) safe->createSendWithEffect(plugin, target); }),
        PluginPicker::beside(clicked));
}
void MainComponent::showEffectPicker(int at, juce::Component* clicked, const juce::ValueTree& channel)
{
    // UI10.7: an insert's picker, with "New rack" as its first row.
    const auto target = channelOr(channel);
    if (!target.isValid()) return;
    juce::Component::SafePointer<MainComponent> safe(this);
    auto picker = std::make_unique<PluginPicker>(session, "Add audio effect", session.effects(), "Audio effects",
        session.trackName(target) + (at < 0 ? juce::String::fromUTF8(" \xc2\xb7 after the last insert") : juce::String::fromUTF8(" \xc2\xb7 before insert ") + juce::String(at + 1)), "Load",
        [safe, target, at](const juce::PluginDescription& plugin)
        {
            if (!safe) return;
            safe->showResult(safe->session.loadEffect(plugin, target, at));
            safe->refresh();
        });
    picker->setLeadingAction("New rack", "an empty FX rack in this slot", [safe, target] { if (safe) safe->newRackOn(target); });
    PluginPicker::launch(std::move(picker), PluginPicker::beside(clicked != nullptr ? clicked : menuAnchor::requested().getComponent()));
}
void MainComponent::showInstrumentPicker(juce::Component* clicked)
{
    // UI10.7: the instrument slot's picker, with "New instrument rack" as its first row.
    const auto selectedTrack = session.selectedTrackIdentity();
    if (!selectedTrack.isValid() || session.isLoadingInstrument()) return;
    juce::Component::SafePointer<MainComponent> safe(this);
    const auto selectTarget = [safe, selectedTrack]
    {
        if (!safe) return false;
        for (int i = 0; i < safe->session.trackNames().size(); ++i)
            if (safe->session.trackIdentity(i) == selectedTrack) { safe->session.selectTrack(i); return true; }
        return false;
    };
    auto picker = std::make_unique<PluginPicker>(session, "Choose instrument", session.instruments(), "Instruments",
        "FX 1 (VI) of " + session.trackName(selectedTrack), "Load",
        [safe, selectTarget](const juce::PluginDescription& plugin)
        {
            if (!safe || !selectTarget()) return;
            safe->showResult(safe->session.loadInstrument(plugin));
            safe->refresh();
        });
    if (session.instrumentName() == "None")
        picker->setLeadingAction("New instrument rack", "a rack in FX 1", [safe, selectTarget] { if (safe && selectTarget()) safe->putInstrumentRack(false); });
    PluginPicker::launch(std::move(picker), PluginPicker::beside(clicked != nullptr ? clicked : menuAnchor::requested().getComponent()));
}
// The registry's New rack acts on the selection; another channel gets its rack without moving it (D109).
void MainComponent::newRackOn(const juce::ValueTree& channel)
{
    if (channel == session.selectedTrackIdentity()) { commands.invoke(command::newRack); return; }
    showResult(session.addRack(channel));
    refresh();
}
bool MainComponent::createSendWithEffect(const juce::PluginDescription& description, const juce::ValueTree& channel)
{
    const auto target = channelOr(channel);
    if (!target.isValid() || description.isInstrument) return false;
    const auto selection = session.trackSelectionState();
    const auto fxBefore = session.fxTracks();
    if (!showResult(session.addFxTrack())) return false;
    // The new return is the FX channel that was not there before; the master is not one of them.
    juce::ValueTree fxTrack;
    for (const auto& candidate : session.fxTracks())
        if (std::find(fxBefore.begin(), fxBefore.end(), candidate) == fxBefore.end()) { fxTrack = candidate; break; }
    if (!fxTrack.isValid()) return false;
    if (!showResult(session.loadEffect(description, fxTrack)))
    {
        // A return without the requested effect is not what the composer asked for.
        showResult(session.deleteTracks({ fxTrack }));
        session.restoreTrackSelection(selection);
        refresh();
        return false;
    }
    int bus = -1;
    for (const auto& entry : session.fxBuses())
        if (entry.track == fxTrack) bus = entry.bus;
    const bool sent = bus >= 0 && showResult(session.setSend(target, bus, true, 0.0, false));
    session.restoreTrackSelection(selection);
    refresh();
    return sent;
}
void MainComponent::showEffectMenu(int focusSlot, juce::Component* clicked, const juce::ValueTree& channel)
{
    const auto target = channelOr(channel);
    if (!target.isValid()) return;
    const auto loaded = session.effectNames(target);
    const auto available = session.effects();
    juce::PopupMenu menu;
    menu.setLookAndFeel(&look);
    menu.addSectionHeader(session.trackName(target) + " — Audio effects");
    const bool hasFocusSlot = focusSlot >= 0 && focusSlot < loaded.size();
    // A strip row opens its own slot's actions directly: editor, bypass, order and removal.
    if (hasFocusSlot)
    {
        // D88: the quarantine commands act on this slot's plugin; a quarantined one has no editor or bypass.
        const auto plugin = session.effectPluginIdentifier(focusSlot, target);
        const bool held = session.quarantineReason(plugin).isNotEmpty();
        focusPlugin(plugin);
        menu.addSectionHeader(loaded[focusSlot] + (held ? " — quarantined" : session.effectBypassed(focusSlot, target) ? " — bypassed" : " — active"));
        addQuarantineItems(menu, plugin, 40);
        menu.addItem(30, "Open editor", !held);
        menu.addItem(31, session.effectBypassed(focusSlot, target) ? "Enable insert" : "Bypass insert", !held);
        menu.addItem(32, "Move earlier", focusSlot > 0);
        menu.addItem(33, "Move later", focusSlot + 1 < loaded.size());
        menu.addItem(34, "Remove insert");
        // Inserting between two existing inserts: before or after the slot (UI10.7: the picker, no lists).
        menu.addItem(4, "Insert effect before this slot...", !available.isEmpty());
        menu.addItem(5, "Insert effect after this slot...", !available.isEmpty());
        menu.addSeparator();
    }
    if (available.isEmpty()) menu.addItem(1, "Discover plugins...");
    else menu.addItem(3, "Load audio effect...");
    // D59: a rack is an insert too; it opens in the FX Racks tab.
    menu.addItem(9000, "New rack");
    for (int i = 0; i < loaded.size(); ++i)
    {
        juce::PopupMenu slot;
        // Three IDs per slot, decoded below as (id - 10) / 3: a stride of two made slots collide.
        slot.addItem(10 + i * 3, "Open editor");
        slot.addItem(11 + i * 3, session.effectBypassed(i, target) ? "Enable insert" : "Bypass insert");
        slot.addItem(12 + i * 3, "Remove");
        menu.addSubMenu(loaded[i] + (session.effectBypassed(i, target) ? " (bypassed)" : ""), slot);
    }
    if (loaded.isEmpty()) menu.addSectionHeader("No audio effects on this channel");
    juce::Component::SafePointer<MainComponent> safe(this);
    menu.showMenuAsync(menuOptions(clicked, { "effect:" + juce::String(focusSlot), "effect:-1" }),
        [safe, target, available, focusSlot, loaded](int id)
        {
            if (!safe || !id) return;
            if (id == 1) { safe->commands.invoke(command::discoverPlugins); return; }
            if (id == 9000) { safe->newRackOn(target); return; }
            if (id >= 3 && id <= 5)
            {
                // Load at the end, before this slot or after it, like the lists below.
                const int at = id == 3 ? -1 : id == 4 ? focusSlot : focusSlot + 1 < loaded.size() ? focusSlot + 1 : -1;
                safe->showEffectPicker(at, nullptr, target);
                return;
            }
            if (id >= 100 && id < 100 + available.size())
            {
                safe->showResult(safe->session.loadEffect(available[id - 100], target));
                safe->refresh();
                return;
            }
            if (id >= 200 && id < 200 + available.size())
            {
                safe->showResult(safe->session.loadEffect(available[id - 200], target, focusSlot));
                safe->refresh();
                return;
            }
            if (id >= 300 && id < 300 + available.size())
            {
                const int before = focusSlot + 1 < loaded.size() ? focusSlot + 1 : -1;
                safe->showResult(safe->session.loadEffect(available[id - 300], target, before));
                safe->refresh();
                return;
            }
            if (id >= 40 && id <= 43)
            {
                safe->commands.invoke(id == 40 ? command::pluginRetryQuarantined : id == 41 ? command::pluginReleaseQuarantined
                                    : id == 42 ? command::showQuarantinedPlugins : command::pluginQuarantine);
                return;
            }
            if (id >= 30 && id <= 34)
            {
                if (id == 30) safe->openEffectEditor(focusSlot, target);
                else if (id == 31) safe->toggleEffectBypass(focusSlot, target);
                else if (id == 32) safe->moveEffect(focusSlot, -1, target);
                else if (id == 33) safe->moveEffect(focusSlot, 1, target);
                else if (id == 34) safe->showResult(safe->session.removeEffect(focusSlot, target));
                safe->refresh();
                return;
            }
            if (id >= 10)
            {
                const int slot = (id - 10) / 3, action = (id - 10) % 3;
                if (action == 0) safe->openEffectEditor(slot, target);
                else if (action == 1) safe->toggleEffectBypass(slot, target);
                else safe->showResult(safe->session.removeEffect(slot, target));
                safe->refresh();
            }
        });
}
void MainComponent::showAudioInputMenu(bool groups, juce::Component* clicked)
{
    const auto target = session.selectedTrackIdentity();
    if (session.isRecording() || (!groups && !target.isValid())) return;
    if (!audioInputPermissionGranted())
    {
        juce::Component::SafePointer<MainComponent> safe(this);
        requestAudioInputPermission([safe, groups](bool granted)
        {
            if (!safe) return;
            if (granted) safe->showAudioInputMenu(groups);
            else safe->showStatus("Audio input permission denied. Enable Clef in System Settings > Privacy & Security > Microphone.", true);
        });
        return;
    }
    session.initialisePlayback();
    const auto inputs = session.audioInputs();
    const auto current = session.audioInputID(target);
    juce::PopupMenu menu;
    menu.addSectionHeader(groups ? juce::String::fromUTF8("Audio input groups — computer setting") : session.trackName(target) + " — Audio input");
    menu.addSectionHeader("Enable input channels in Audio settings. Audio recording is not enabled.");
    if (!groups)
    {
        menu.addItem(1, "None", true, current.isEmpty());
        if (current.isNotEmpty()) menu.addSectionHeader("Saved: " + session.audioInputName(target));
    }
    for (size_t i = 0; i < inputs.size(); ++i)
    {
        const int id = 10 + static_cast<int>(i) * 2;
        if (groups)
        {
            juce::PopupMenu group;
            group.addItem(id, "Mono"); group.addItem(id + 1, "Stereo pair with next channel");
            menu.addSubMenu(inputs[i].name, group);
        }
        else menu.addItem(id, inputs[i].name, true, inputs[i].identifier == current);
    }
    if (!groups)
    {
        const auto sources = session.trackInputSources(target);
        if (!sources.empty()) menu.addSectionHeader("Tracks");
        juce::Component::SafePointer<MainComponent> owner(this);
        for (size_t i = 0; i < sources.size(); ++i)
        {
            const auto source = sources[i];
            menu.addCustomItem(1000 + static_cast<int>(i), std::make_unique<TrackSourceRow>(source, [owner, target, source](TrackSourceRow::Action action)
            {
                if (owner == nullptr) return;
                auto& s = owner->session;
                using Action = TrackSourceRow::Action;
                owner->showResult(action == Action::link ? s.setTrackInputSource(target, source.track, !source.linked)
                    : s.setTrackInputSource(target, source.track, true, action == Action::toggle ? source.preFader : action == Action::pre,
                                            action == Action::toggle ? !source.enabled : source.enabled));
                owner->refresh();
            }), nullptr, source.name);
        }
        if (session.trackInputCount(target) > 0) menu.addItem(3, "Clear Track Sources");
        if (!sources.empty()) menu.addSeparator();
    }
    juce::PopupMenu::Item settings("Audio settings...");
    settings.itemID = 2; settings.shortcutKeyDescription = commands.shortcut(command::audioSettings);
    menu.addItem(std::move(settings));
    juce::Component::SafePointer<MainComponent> safe(this);
    menu.showMenuAsync(menuOptions(clicked, { "input" }),
        [safe, target, groups, inputs](int id)
        {
            if (!safe || !id) return;
            if (id == 2) { safe->commands.invoke(command::audioSettings); return; }
            if (id == 3) { safe->showResult(safe->session.clearTrackInputSources(target)); safe->refresh(); return; }
            if (id >= 1000) return; // a track source row acts itself
            const int index = (id - 10) / 2;
            if (!groups && id == 1) safe->showResult(safe->session.setAudioInput({}, target));
            else if (id >= 10 && juce::isPositiveAndBelow(index, inputs.size()))
                safe->showResult(groups ? safe->session.setAudioInputChannels(inputs[index].identifier, (id - 10) % 2 + 1)
                    : safe->session.setAudioInput(inputs[index].identifier, target));
            safe->refresh();
        });
}
void MainComponent::toggleAudioMonitoring()
{
    const auto target = session.selectedTrackIdentity();
    if (!target.isValid() || session.isRecording()) return;
    // No confirmation (the composer's choice, 2026-11-15): the command's description names the feedback risk.
    showResult(session.setAudioMonitoring(!session.audioMonitoring(target), target));
    refresh();
}
void MainComponent::showInstrumentMenu(juce::Component* clicked)
{
    if (!session.selectedTrackIdentity().isValid()) return;
    juce::PopupMenu menu;
    menu.setLookAndFeel(&look);
    const auto list = session.instruments();
    menu.addSectionHeader(session.trackNames()[session.selectedTrackIndex()] + " — FX 1 (VI): " + session.instrumentName());
    if (session.midiOutputID().isNotEmpty())
    {
        menu.addSectionHeader("Legacy MIDI route retained: " + session.midiOutputID());
        menu.addSectionHeader("Choose VirtualExternal below to replace this route; configure MIDI and audio in its editor.");
    }
    const auto addAction = [&](int itemID, int commandID, const juce::String& text, bool enabled)
    {
        juce::PopupMenu::Item item(text);
        item.itemID = itemID;
        item.isEnabled = enabled;
        item.shortcutKeyDescription = commands.shortcut(commandID);
        menu.addItem(std::move(item));
    };
    const auto selected = session.selectedTrackIdentity();
    const bool rack = session.instrumentRack(selected).isNotEmpty(), empty = session.instrumentName() == "None";
    const auto link = session.trackLink(selected); // D151
    const bool linked = link.has_value();
    // D88: the quarantine commands act on the Plugin slot's plugin.
    const auto hosted = session.instrumentPluginIdentifier(selected);
    const bool held = session.quarantineReason(hosted).isNotEmpty();
    focusPlugin(hosted);
    addQuarantineItems(menu, hosted, 40);
    addAction(1, command::discoverPlugins, "Discover plugins...", true);
    addAction(2, command::instrumentEditor, rack && !linked ? "Open instrument rack" : "Open instrument editor", !empty && !held && (!linked || link->problem.isEmpty()));
    // D150: the instruments in the rack open from here too, as before the rack was made.
    std::vector<juce::String> inside;
    if (rack && !linked)
        for (const auto& group : session.instrumentOutputs(selected).groups)
        {
            menu.addItem(20 + static_cast<int>(inside.size()), "Open " + group.name, !session.trackDisabled(selected) && !session.trackFrozen(selected));
            inside.push_back(group.node);
        }
    if (!linked) addAction(3, command::removeInstrument, rack ? "Remove instrument rack" : "Remove instrument", !empty);
    // D59.3a: an instrument rack in the slot; with one there, an instrument chosen below joins it.
    addAction(4, command::newInstrumentRack, "New instrument rack", empty && !session.isLoadingInstrument());
    addAction(5, command::wrapInstrumentRack, "Wrap in rack", !empty && !rack && !session.isLoadingInstrument());
    {
        menu.addSeparator();
        const auto refusal = session.instrumentOutputs(selected).refusal; // D150
        if (!linked) addAction(7, command::instrumentOutputs, instrumentOutputsLabel(refusal), refusal.isEmpty());
        if (!session.outputChannels(selected).empty())
            addAction(8, command::toggleOutputChannels, session.outputsOpen(selected) ? "Hide Output Channels" : "Show Output Channels", true);
        // D151: play an instrument of another track, or give this one more tracks.
        const auto linkRefusal = session.linkRefusal(selected), addRefusal = session.addLinkedRefusal(selected);
        if (!linked && !empty) addAction(51, command::addLinkedTracks, rowWithReason(juce::String::fromUTF8("Add Linked MIDI Tracks\xe2\x80\xa6"), addRefusal), addRefusal.isEmpty());
        addAction(50, command::linkInstrument, rowWithReason(juce::String::fromUTF8("Play Another Track's Instrument\xe2\x80\xa6"), linkRefusal), linkRefusal.isEmpty());
        if (linked)
        {
            addAction(52, command::linkedChannel, rowWithReason(juce::String::fromUTF8("Set Linked MIDI Channel\xe2\x80\xa6"), linkRefusal), linkRefusal.isEmpty());
            juce::PopupMenu::Item unlink(rowWithReason("Unlink Instrument", linkRefusal));
            unlink.itemID = 53;
            unlink.isEnabled = linkRefusal.isEmpty();
            unlink.colour = palette::danger;
            unlink.shortcutKeyDescription = commands.shortcut(command::unlinkInstrument);
            menu.addItem(std::move(unlink));
        }
    }
    if (rack && !linked) menu.addSectionHeader("An instrument chosen below joins the rack");
    menu.addSeparator();
    // UI10.7: no menu lists plugins; the picker chooses.
    if (list.isEmpty()) menu.addSectionHeader("No instruments scanned");
    else menu.addItem(6, empty ? "Choose instrument..." : "Replace instrument...", !session.isLoadingInstrument());
    juce::Component::SafePointer<MainComponent> safe(this);
    const auto selectedTrack = session.selectedTrackIdentity();
    menu.showMenuAsync(menuOptions(clicked, { "instrument" }),
        [safe, list, selectedTrack, inside, anchor = juce::Component::SafePointer<juce::Component>(clicked)](int id)
        {
            if (!safe || id == 0) return;
            if (id == 1) { safe->showPluginSettings(); return; }
            if (id >= 40 && id <= 43)
            {
                safe->commands.invoke(id == 40 ? command::pluginRetryQuarantined : id == 41 ? command::pluginReleaseQuarantined
                                    : id == 42 ? command::showQuarantinedPlugins : command::pluginQuarantine);
                return;
            }
            const auto selectTarget = [safe, selectedTrack]
            {
                for (int i = 0; i < safe->session.trackNames().size(); ++i)
                    if (safe->session.trackIdentity(i) == selectedTrack) { safe->session.selectTrack(i); return true; }
                return false;
            };
            if (id == 6) { safe->showInstrumentPicker(nullptr); return; }
            if (!selectTarget()) return;
            if (id == 2) safe->openEffectEditor(-1);
            else if (id == 3) safe->showResult(safe->session.removeInstrument());
            else if (id == 7) { safe->showInstrumentOutputs(anchor.getComponent()); return; }
            else if (id == 8) { safe->toggleOutputChannels(); return; }
            else if (id == 50 || id == 52) { safe->showLinkInstrument(anchor.getComponent(), id == 52); return; }
            else if (id == 51) { safe->showAddLinkedTracks(); return; }
            else if (id == 53) safe->showResult(safe->session.unlinkInstrument(selectedTrack));
            else if (id == 4 || id == 5) { safe->putInstrumentRack(id == 5); return; }
            else if (id >= 20 && id - 20 < static_cast<int>(inside.size()))
                safe->showResult(safe->session.showRackNodeEditor(safe->session.instrumentRack(selectedTrack), inside[static_cast<size_t>(id - 20)]));
            else if (id >= 10 && id - 10 < list.size()) safe->showResult(safe->session.loadInstrument(list[id - 10]));
            safe->refresh();
        });
}
juce::ValueTree MainComponent::instrumentWithOutputs() const
{
    const auto track = session.selectedTrackIdentity();
    const auto owner = session.outputInstrument(track);
    return owner.isValid() ? owner : track;
}
std::vector<juce::ValueTree> MainComponent::selectedOutputChannels() const
{
    std::vector<juce::ValueTree> result;
    for (const auto& track : freezeTargets())
        if (session.role(track) == ProjectSession::TrackRole::output) result.push_back(track);
    return result;
}
void MainComponent::toggleOutputChannels()
{
    const auto track = instrumentWithOutputs();
    const bool open = session.outputsOpen(track);
    for (const bool inMixer : { false, true }) session.setOutputsCollapsed(track, inMixer, open);
    refresh();
}
void MainComponent::showInstrumentOutputs(juce::Component* clicked)
{
    const auto shown = session.selectedTrackIdentity();
    session.readInstrumentOutputs(shown);
    auto outputs = session.instrumentOutputs(shown);
    if (outputs.refusal.isNotEmpty()) { showStatus(outputs.refusal, true); return; }
    auto* mixerStrip = mixer.stripFor(shown);
    if (clicked == nullptr) clicked = menuAnchor::requested().getComponent();
    for (auto* root : { static_cast<juce::Component*>(&strip), mixerStrip })
        if (clicked == nullptr && root != nullptr) clicked = menuAnchor::find(*root, "instrument");
    if (clicked == nullptr && mixerStrip != nullptr && menuAnchor::onScreen(*mixerStrip)) clicked = mixerStrip;
    const auto track = outputs.track;
    auto view = std::make_unique<InstrumentOutputsView>(session, std::move(outputs));
    juce::Component::SafePointer<MainComponent> safe(this);
    view->onClose = [safe, track](const std::vector<ProjectSession::OutputChoice>& chosen)
    {
        if (!safe) return;
        safe->showResult(safe->session.setInstrumentOutputs(track, chosen));
        safe->refresh();
    };
    auto& box = juce::CallOutBox::launchAsynchronously(std::move(view),
        clicked != nullptr && menuAnchor::onScreen(*clicked) ? clicked->getScreenBounds() : arrangement.getScreenBounds().withSizeKeepingCentre(1, 1), nullptr);
    box.setLookAndFeel(&look);
}
void MainComponent::showLinkInstrument(juce::Component* clicked, bool atChannel)
{
    const auto track = session.selectedTrackIdentity();
    if (const auto refusal = session.linkRefusal(track); refusal.isNotEmpty()) { showStatus(refusal, true); return; }
    const auto link = session.trackLink(track);
    if (atChannel && !link) return;
    if (clicked == nullptr) clicked = menuAnchor::requested().getComponent();
    if (clicked == nullptr) clicked = menuAnchor::find(strip, atChannel ? "linkedChannel" : "instrument");
    auto view = std::make_unique<LinkInstrumentView>(session.trackName(track), session.linkTargets(track), link, atChannel);
    juce::Component::SafePointer<MainComponent> safe(this);
    view->onLink = [safe, track](const ProjectSession::LinkTarget& target, int channel)
    {
        if (!safe) return;
        // The same instrument on another channel keeps the playback going.
        const auto now = safe->session.trackLink(track);
        const bool same = now && now->track == target.track && now->node == target.node;
        safe->showResult(same ? safe->session.setLinkedChannel(track, channel) : safe->session.linkTrack(track, target.track, target.node, channel));
        safe->refresh();
    };
    auto& box = juce::CallOutBox::launchAsynchronously(std::move(view),
        clicked != nullptr && menuAnchor::onScreen(*clicked) ? clicked->getScreenBounds() : arrangement.getScreenBounds().withSizeKeepingCentre(1, 1), nullptr);
    box.setLookAndFeel(&look);
}
void MainComponent::showAddLinkedTracks()
{
    const auto selected = session.selectedTrackIdentity();
    if (const auto refusal = session.addLinkedRefusal(selected); refusal.isNotEmpty()) { showStatus(refusal, true); return; }
    const auto owner = session.outputInstrument(selected);
    const auto track = owner.isValid() ? owner : selected;
    std::vector<ProjectSession::LinkTarget> targets;
    for (const auto& target : session.linkTargets({})) if (target.track == track) targets.push_back(target);
    if (targets.empty()) return;
    auto view = std::make_shared<LinkedCountView>(targets);
    auto* raw = view.get();
    juce::Component::SafePointer<MainComponent> safe(this);
    linkedDialog = style::Dialog::showScopedAsync(style::Dialog::Options().withTitle("Add linked MIDI tracks")
        .withMessage("New MIDI tracks that play " + (targets.size() == 1 ? targets.front().instrumentName : juce::String("an instrument")) + " on " + session.trackName(track) + ".")
        .withContent(view, view->height()).withAssociatedComponent(this).withButton(view->buttonText(), 1).withButton("Cancel", 0),
        [safe, track, view](int answer)
        {
            if (!safe || answer != 1) return;
            std::vector<juce::ValueTree> created;
            if (safe->showResult(safe->session.addLinkedTracks(track, view->target().node, view->tracks(), &created)))
                safe->showStatus(juce::String(static_cast<int>(created.size())) + (created.size() == 1 ? " linked track added." : " linked tracks added."));
            safe->refresh();
        });
    raw->onChange = [raw]
    {
        if (auto* dialog = style::Dialog::containing(raw))
            if (auto* accept = dialog->button(1)) accept->setButtonText(raw->buttonText() + juce::String::fromUTF8(" \xe2\x86\xa9"));
    };
    raw->onDone = [raw](bool accepted) { if (auto* dialog = style::Dialog::containing(raw)) dialog->answer(accepted ? 1 : 0); };
}
void MainComponent::showBrowser(Browser::Segment segment)
{
    const bool closing = browserVisible && browser.segment() == segment;
    browserVisible = !closing;
    if (browserVisible) { playlistVisible = monitorFxVisible = visibilityVisible = false; browser.setSegment(segment); browser.rescan(); }
    resized();
}
void MainComponent::toggleVisibilityPanel()
{
    visibilityVisible = !visibilityVisible;
    if (visibilityVisible) { playlistVisible = monitorFxVisible = browserVisible = assistantVisible = false; visibilityPanel.refresh(); }
    resized();
}
void MainComponent::showInAudioBrowser(const juce::File& file)
{
    if (!file.existsAsFile()) return;
    browserVisible = true;
    playlistVisible = monitorFxVisible = visibilityVisible = false;
    browser.setSegment(Browser::audio);
    browser.rescan();
    resized();
    browser.audioFiles().selectFile(file);
}

std::pair<int, juce::String> MainComponent::belowSelection() const
{
    const auto selected = session.selectedTrackIdentity();
    if (!selected.isValid() || session.role(selected) != ProjectSession::TrackRole::hybrid) return { session.trackNames().size(), {} };
    return { session.selectedTrackIndex() + 1, session.trackFolder(selected) };
}

juce::ValueTree MainComponent::insertTrackPreset(const juce::ValueTree& preset, int beforeTrackIndex, const juce::String& folder)
{
    juce::StringArray missing;
    std::vector<juce::ValueTree> created;
    const auto result = session.loadTrackPreset(preset, beforeTrackIndex, folder, &missing, &created);
    refresh();
    if (!showResult(result) || created.empty()) return {};
    juce::String loaded = session.trackName(created.front());
    if (created.size() > 1) loaded << " (" << juce::String(static_cast<int>(created.size())) << " channels)";
    showStatus(missing.isEmpty() ? loaded + " loaded."
                                 : loaded + " loaded. Not found: " + missing.joinIntoString(", ") + juce::String::fromUTF8(" — sends dropped, output to Master."));
    return created.front();
}

void MainComponent::insertPlugin(const juce::PluginDescription& plugin)
{
    if (plugin.isInstrument)
    {
        const auto [index, folder] = belowSelection();
        showResult(session.addInstrumentTrack(plugin, index, folder));
        refresh();
        return;
    }
    const auto target = session.selectedTrackIdentity();
    if (!target.isValid()) { showResult(juce::Result::fail("Select a track for the effect.")); return; }
    showResult(session.loadEffect(plugin, target));
    refresh();
}

void MainComponent::dropRackPreset(const juce::ValueTree& preset, const juce::String& name, const juce::ValueTree& track,
                                   int beforeTrackIndex, const juce::String& folder)
{
    if (track.isValid())
    {
        // On a channel: the rack joins its chain (an instrument preset asks before replacing the Plugin slot).
        for (int i = 0; i < session.trackNames().size(); ++i)
            if (session.trackIdentity(i) == track) { session.selectTrack(i); break; }
        refresh();
        rackEditor.insertPreset(preset, name);
        refresh();
        return;
    }
    juce::String created;
    const auto result = session.addTrackWithRack(preset, name, beforeTrackIndex, folder, &created);
    refresh();
    if (showResult(result)) rackEditor.focusRack(created);
}

void MainComponent::dropInstrument(const juce::ValueTree& track, const juce::PluginDescription& plugin)
{
    if (!track.isValid()) return;
    juce::Component::SafePointer<MainComponent> safe(this);
    const auto load = [safe, track, plugin]
    {
        if (safe == nullptr) return;
        safe->showResult(safe->session.loadInstrument(plugin, { track }));
        safe->refresh();
    };
    const auto current = session.instrumentName(track);
    if (current == "None") { load(); return; }
    instrumentQuestion = style::Dialog::showScopedAsync(style::Dialog::Options()
        .withTitle("Replace the instrument " + current + " on " + session.trackName(track) + "?")
        .withMessage(plugin.name + " takes the Plugin slot.")
        .withAssociatedComponent(this).withButton("Cancel", 0).withButton("Replace", 1),
        [load](int answer) { if (answer == 1) load(); });
}

bool MainComponent::canSaveTrackPreset() const
{
    if (session.selectedFolder().isNotEmpty()) return true;
    const auto track = session.selectedTrackIdentity();
    return track.isValid() && session.role(track) != ProjectSession::TrackRole::master;
}

void MainComponent::saveTrackPreset()
{
    const auto folder = session.selectedFolder();
    const auto track = session.selectedTrackIdentity();
    if (!canSaveTrackPreset()) return;
    const auto preset = session.trackPreset(track, folder);
    if (!preset.isValid()) { showResult(juce::Result::fail("This channel cannot be saved as a preset.")); return; }
    const auto kind = preset["kind"].toString();
    const auto name = folder.isNotEmpty() ? session.folder(folder).name : session.trackName(track);
    const int count = preset["count"];
    const auto message = kind == "folder" || kind == "busfolder"
        ? "Saves the folder " + name + " and its " + juce::String(count) + (count == 1 ? " track" : " tracks")
              + ": instruments and their state, racks, volume, pan, sends and routing. No parts."
        : juce::String("Saves the track: its instrument and state, racks, volume, pan, sends and routing. No parts.");
    trackSaver.open(*this, { session.trackLibraryRoot(), presetLibrary::trackExtension, "Save track as preset", message, name,
                             [preset] { return preset; } });
}

void MainComponent::putInstrumentRack(bool wrap)
{
    const auto target = session.selectedTrackIdentity();
    if (!target.isValid()) return;
    const auto result = wrap ? session.wrapInstrumentInRack(target) : session.addInstrumentRack(target);
    showResult(result);
    refresh();
    if (result.wasOk())
    {
        showView(CentreView::racks);
        rackEditor.focusRack(session.instrumentRack(target));
    }
}

juce::PopupMenu MainComponent::AppMenuModel::getMenuForIndex(int index, const juce::String&)
{
    juce::PopupMenu menu;
    const auto add = [this, &menu](int id, bool separatorBefore = false)
    {
        const auto* entry = owner.commands.find(id);
        if (entry == nullptr) return; // A menu row never invents an action.
        if (separatorBefore) menu.addSeparator();
        juce::PopupMenu::Item item(entry->name);
        item.itemID = id;
        item.shortcutKeyDescription = owner.commands.shortcut(id);
        item.isEnabled = owner.commands.enabled(id);
        menu.addItem(std::move(item));
    };
    if (index == 0)
    {
        add(command::newDocument);
        // D110: Empty, then one submenu per category; the default carries a check.
        menu.addSubMenu("New from Template", owner.newFromTemplateMenu());
        add(command::newFromDefaultTemplate);
        add(command::openDocument);
        // D98: the recent sessions, newest first; a missing file is listed but cannot be opened.
        menu.addSubMenu("Open Recent", owner.recentMenu());
        add(command::save); add(command::saveAs);
        add(command::saveAsTemplate); add(command::editTemplate);
        add(command::closeDocument, true);
        add(command::importAudio, true); add(command::relinkMissingAudio); // D05
        add(command::renderDialog, true); add(command::renderAgain); add(command::cancelRender); // D80
        add(command::importMidi, true); add(command::importMidiIntoProject); add(command::exportMidi); add(command::exportMusicXml);
        add(command::scoreLayout); add(command::scoreExportPdf); add(command::scorePrint); // D120
        add(command::importFromSession); // D148
        add(command::importDawProject); add(command::exportDawProject); // D85
        {
            // D75 board 2: the project's stretch mode, ticked (no Auto: the project always has one).
            juce::PopupMenu modes;
            for (const auto mode : stretch::modes)
            {
                const auto id = command::projectStretchModePolyphonic + static_cast<int>(mode);
                juce::PopupMenu::Item item(stretch::nameOf(mode));
                item.itemID = id;
                item.shortcutKeyDescription = owner.commands.shortcut(id);
                item.isEnabled = owner.commands.enabled(id);
                item.isTicked = owner.session.projectStretchMode() == mode;
                modes.addItem(std::move(item));
            }
            menu.addSeparator();
            menu.addSubMenu("Project Stretch Mode", modes, owner.commands.enabled(command::projectStretchModePolyphonic));
        }
       #if !JUCE_MAC
        // macOS keeps the settings in the app menu; elsewhere File is their menu-bar home.
        add(command::settings, true);
       #endif
    }
    else if (index == 2)
    {
        // D93: track creation lives in the menu bar, not behind a "+" glyph.
        add(command::addTrack); add(command::addAudioTrack); add(command::addFxTrack); add(command::addBusTrack);
        add(command::addMultipleTracks, true);
        add(command::routeSelectionToNewBus, true); add(command::sendSelectionToNewFx);
        add(command::newFromTrackPreset, true);
        add(command::saveTrackPreset);
    }
    else if (index == 3)
    {
        // D48: each command is enabled only while its surface has focus.
        add(command::fitArrangementWidth); add(command::fitArrangementHeight);
        add(command::arrangementZoomIn); add(command::arrangementZoomOut);
        add(command::arrangementZoomInVertically); add(command::arrangementZoomOutVertically);
        add(command::fitRollWidth, true); add(command::fitRollHeight);
        add(command::zoomIn); add(command::zoomOut);
        add(command::rollZoomInVertically); add(command::rollZoomOutVertically);
        {
            // D77: ticked while the arrangement shows its gain lines.
            if (const auto* entry = owner.commands.find(command::showGainLines))
            {
                menu.addSeparator();
                juce::PopupMenu::Item item(entry->name);
                item.itemID = command::showGainLines;
                item.shortcutKeyDescription = owner.commands.shortcut(command::showGainLines);
                item.isEnabled = owner.commands.enabled(command::showGainLines);
                item.isTicked = owner.session.showGainLines();
                menu.addItem(std::move(item));
            }
        }
        // D54: track visibility and view presets.
        add(command::trackVisibility, true); add(command::hideSelectedTracks); add(command::showAllTracks);
        add(command::saveViewPreset);
        add(command::togglePlaylistPanel, true);
        add(command::showVisibilityPanel, true);
        add(command::toggleAssistant, true);
        add(command::toggleMonitorFxPanel); add(command::bypassMonitorFx);
        add(command::showBrowser); add(command::browserTracks); add(command::browserRacks); add(command::browserPlugins);
        add(command::closeEditor, true); add(command::showPianoRoll); add(command::showOrchestra); add(command::showFxRacks); add(command::toggleEditor); add(command::showMixer);
        add(command::showMidiParts); add(command::showAudioParts);
    }
    else if (index == 4)
    {
        add(command::minimiseWindow); add(command::zoomWindow);
        add(command::showAbout, true); add(command::showLicenses);
    }
    else
    {
        add(command::undo); add(command::redo, true);
        add(command::cutSelection, true); add(command::rangeCutCloseGap); // D112
        add(command::copy); add(command::paste);
        add(command::duplicate); add(command::deleteSelection); add(command::rangeDeleteCloseGap);
        add(command::splitAtPlayhead, true); add(command::glueParts); // D79
        add(command::arrangementRange); add(command::tabTargetNext);
        add(command::bounceInPlace, true); add(command::bounceAgain); // D82
        add(command::mergeMonoTracks); add(command::resampleSelected); // D127
        add(command::legato, true);
        // D87: ARA on the selected audio parts.
        add(command::araEdit, true); add(command::araRender); add(command::araRemove); add(command::araFollowTrack); add(command::araOpenEditor);
        // D45: marker tracks are reachable from the menu bar, not only from Commands search.
        add(command::addMarkerTrack, true); add(command::addMarkerAtPlayhead); add(command::showMarkerList);
        // D06.1: the chord track.
        add(command::showChordTrack, true); add(command::addChordAtPlayhead); add(command::addScaleChangeAtPlayhead); add(command::toggleChordLaneArm);
        // D06.2: from chords to notes.
        add(command::writeChordsToTrack); add(command::stampChord);
        // D78: the transposition track.
        add(command::showTransposeTrack, true); add(command::addTranspositionAtPlayhead);
        add(command::transpositionUp); add(command::transpositionDown); add(command::resetTransposition);
        // D53: the arrangement track.
        add(command::showArrangementTrack, true); add(command::addArrangementBlock); add(command::insertArrangementBlock);
        add(command::toggleArrangementWeld); add(command::togglePlaylistPlayback); add(command::flattenPlaylist);
        menu.addSubMenu("Locators", owner.locatorMenu());
        // D46: the part selection and the multi-part editor.
        juce::PopupMenu parts;
        for (const auto id : { command::selectAllPartsOfTrack, command::deselectParts, command::nextActivePart, command::previousActivePart,
                               command::cyclePartVisibility, command::showAllParts, command::showOnlyActivePart,
                               command::togglePartColumn })
            if (const auto* entry = owner.commands.find(id))
            {
                juce::PopupMenu::Item item(entry->name);
                item.itemID = id;
                item.shortcutKeyDescription = owner.commands.shortcut(id);
                item.isEnabled = owner.commands.enabled(id);
                item.isTicked = id == command::togglePartColumn && !owner.roll.isPartColumnHidden();
                parts.addItem(std::move(item));
            }
        menu.addSubMenu("Parts", parts);
        juce::PopupMenu articulations;
        for (int id = command::articulationShow; id <= command::articulationMoveDown; ++id)
            if (const auto* entry = owner.commands.find(id))
            {
                juce::PopupMenu::Item item(entry->name);
                item.itemID = id;
                item.shortcutKeyDescription = owner.commands.shortcut(id);
                item.isEnabled = owner.commands.enabled(id);
                item.isTicked = (id == command::articulationShow && owner.roll.articulationsShown())
                    || (id == command::articulationFold && owner.roll.articulationsFolded());
                articulations.addItem(std::move(item));
            }
        articulations.addSeparator();
        for (int row = 0; row < 16; ++row)
        {
            juce::PopupMenu colours;
            for (const int id : { command::articulationColour1 + row, command::articulationResetColour1 + row })
                if (const auto* entry = owner.commands.find(id))
                {
                    juce::PopupMenu::Item item(entry->name);
                    item.itemID = id; item.isEnabled = owner.commands.enabled(id);
                    item.shortcutKeyDescription = owner.commands.shortcut(id);
                    colours.addItem(std::move(item));
                }
            articulations.addSubMenu("Row " + juce::String(row + 1) + " colour", colours);
        }
        if (const auto* entry = owner.commands.find(command::articulationRandomColours))
        {
            juce::PopupMenu::Item item(entry->name);
            item.itemID = command::articulationRandomColours;
            item.isEnabled = owner.commands.enabled(command::articulationRandomColours);
            item.shortcutKeyDescription = owner.commands.shortcut(command::articulationRandomColours);
            articulations.addItem(std::move(item));
        }
        menu.addSubMenu("Articulations", articulations);
        // D31: settings that change transport behaviour stay visible with their live state ticked.
        if (const auto* entry = owner.commands.find(command::chaseMidiState))
        {
            menu.addSeparator();
            juce::PopupMenu::Item item(entry->name);
            item.itemID = command::chaseMidiState;
            item.shortcutKeyDescription = owner.commands.shortcut(command::chaseMidiState);
            item.isEnabled = owner.commands.enabled(command::chaseMidiState);
            item.isTicked = owner.session.midiChaseEnabled();
            menu.addItem(std::move(item));
        }
    }
    owner.bindToRegistry(menu);
    return menu;
}
}
