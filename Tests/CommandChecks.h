#pragma once
#include "MainComponent.h"
#include "AutomationControls.h"
#include "MonitorButtonState.h"

namespace composer
{
struct CommandChecks
{
    static void checkTrackControls(const juce::File& directory, const juce::File& renders)
    {
        MainComponent main(directory.getChildFile("TrackControls"));
        main.setSize(1040, 740);
        // D19/D15 manual semantics: with automatic monitoring Manual, Auto behaves as Off.
        main.session.setAutoMonitoring(ProjectSession::AutoMonitoring::manual);
        require(main.playButton.isEnabled() && main.commands.enabled(command::playStop),
            "Play button and shared command remain available without a virtual instrument");
        require(!main.commands.find(command::trackMidiOutput)
            && !main.commands.enabled(command::trackMidiOutput)
            && !main.commands.invoke(command::trackMidiOutput)
            && main.commands.search("Choose external MIDI destination").empty(),
            "Retired track MIDI output is absent from Actions and Commands and cannot run");
        const auto first = main.session.trackIdentity(0);
        require(main.commands.find(command::trackMute) && main.commands.find(command::trackSolo)
            && !main.commands.search("Toggle Track Mute").empty()
            && !main.commands.search("Toggle Track Solo").empty(), "M/S commands discoverable");
        const juce::KeyPress muteKey(juce::KeyPress::F8Key);
        main.commands.manager.getKeyMappings()->addKeyPress(command::trackMute, muteKey);
        require(main.commands.dispatch(muteKey) && main.session.trackMuted(first), "Remapped Mute targets selected track");
        require(main.commands.invoke(command::trackSolo) && main.session.trackSoloed(first), "Solo command shares operation");
        require(main.session.undo() && !main.session.trackSoloed(first) && main.session.trackMuted(first), "Command flags have independent history");
        require(main.commands.invoke(command::trackMute) && !main.session.trackMuted(first), "Mute command restores state");
        require(main.session.addTrack().wasOk(), "Create second control target");
        const auto second = main.session.trackIdentity(1);
        const auto inputActions = main.commands.search("Choose Track Input");
        const auto outputActions = main.commands.search("Choose Track Output");
        require(std::find(inputActions.begin(), inputActions.end(), command::trackInput) != inputActions.end()
            && std::find(outputActions.begin(), outputActions.end(), command::trackOutput) != outputActions.end(),
            "Routing commands are discoverable");
        require(main.commands.find(command::trackArm) && main.commands.enabled(command::trackArm),
            "Arm command is registered and available");
        auto& mappings = *main.commands.manager.getKeyMappings();
        const juce::KeyPress armKey('R', juce::ModifierKeys::commandModifier | juce::ModifierKeys::altModifier, 0);
        mappings.addKeyPress(command::trackArm, armKey);
        main.refresh();
        main.updateCommandHints();
        require(main.commands.dispatch(armKey) && main.session.armedTrackIdentity() == second,
            "Assigned arm shortcut uses selected track");
        main.session.selectTrack(0);
        require(main.session.recordingTarget() == second, "Selection cannot move armed recording target");
        main.arrangement.onTrackCommand(command::monitor, second);
        require(main.session.monitoring(second) && !main.session.monitoring(first),
            "Track control addresses its own identity, not previous selection");
        main.arrangement.onTrackCommand(command::trackArm, first);
        require(main.session.armedTrackIdentity() == first && main.session.recordingTarget() == first,
            "Arming another track replaces the single target");
        require(main.session.undo() && main.session.armedTrackIdentity() == second,
            "Single arm replacement undoes atomically");
        require(main.session.redo() && main.session.armedTrackIdentity() == first, "Redo arm replacement");
        main.session.selectTrack(1);
        // A new MIDI track listens to "Any" when the engine offers it: the rejected choice must change neither track.
        const auto inputBefore = std::pair(main.session.midiInputID(first), main.session.midiInputID(second));
        require(main.session.setMidiInput("unavailable-d19-device", first).failed()
            && main.session.midiInputID(first) == inputBefore.first && main.session.midiInputID(second) == inputBefore.second,
            "Unavailable input rejects before changing either track");
        require(main.session.setMidiOutput("unavailable-d19-device", first).failed()
            && main.session.setAudioOutput("unavailable-d19-device", first).failed(),
            "Unavailable MIDI/audio outputs reject explicit target");
        main.session.setMonitoring(true, first);
        require(main.session.monitoring(first) && main.session.selectedTrackIdentity() == second,
            "Explicit model target does not change selection");
        main.session.stop();
        require(main.session.monitoring(first), "Stop preserves stored manual monitoring");
        const auto file = directory.getChildFile("TrackControls.composer");
        require(main.session.save(file).wasOk() && main.session.open(file).wasOk(), "Persist controls");
        const auto reopened = main.session.trackIdentity(0);
        require(main.session.armedTrackIdentity() == reopened && main.session.monitoring(reopened),
            "Arm and monitoring survive save/reopen");
        require(main.session.setMidiInput("", first).failed() && main.session.setMidiOutput("", first).failed()
            && main.session.setAudioOutput("", first).failed()
            && main.session.toggleRecordArm(first).failed(), "Stale identities cannot redirect to selected track");
        main.session.selectTrack(1);
        require(main.commands.invoke(command::trackArm), "Arm second reopened track");
        require(main.session.deleteTrack(main.session.trackIdentity(1)).wasOk(), "Delete armed track");
        require(!main.session.armedTrackIdentity().isValid()
            && main.session.recordingTarget() == main.session.selectedTrackIdentity(), "Deletion falls back safely");
        require(main.session.undo() && main.session.armedTrackIdentity().isValid(), "Undo restores armed identity");
        require(main.session.toggleRecordArm(main.session.armedTrackIdentity()).wasOk(), "Disarm without transport");
        require(!main.session.isPlaying() && !main.session.armedTrackIdentity().isValid(), "Arming never starts transport");

        juce::Viewport* viewport = nullptr;
        for (auto* child : main.arrangement.getChildren()) if (auto* v = dynamic_cast<juce::Viewport*>(child)) viewport = v;
        require(viewport != nullptr, "Find control viewport");
        auto* timeline = viewport->getViewedComponent();
        const auto collect = [&](auto&& self, juce::Component* parent, std::vector<juce::Button*>& buttons) -> void
        {
            for (auto* child : parent->getChildren())
            {
                if (auto* b = dynamic_cast<juce::Button*>(child)) buttons.push_back(b);
                self(self, child, buttons);
            }
        };
        for (int width : {130, 220, 400, 600})
        for (int height : {24, 30, 38, 76, 152, 83, 320})
        {
            main.arrangement.setTrackColumnWidth(width);
            require(main.arrangement.trackColumnWidth() == width, "Continuous column width applies to all headers");
            require(main.session.setTrackHeight(main.session.trackIdentity(0), height).wasOk(), "Set control height");
            main.refresh();
            viewport->setViewPosition(100, 0);
            main.arrangement.updateTrackControls();
            std::vector<juce::Button*> buttons;
            collect(collect, timeline, buttons);
            int arms = 0, monitors = 0, overflow = 0;
            for (auto* b : buttons)
            {
                if (b->getTitle().contains("Arm recording") || b->getTitle().contains("disarm recording"))
                {
                    ++arms;
                    require(b->getWantsKeyboardFocus() && b->getWidth() >= 20 && b->getHeight() >= 20,
                        "Compact arm remains focusable with intact hit target");
                    require(b->getTooltip().contains(main.commands.shortcut(command::trackArm)), "Arm hint uses live binding");
                }
                if (b->getTitle().contains("Monitoring")) ++monitors;
                // UI10 Fix 6: no overflow button; every track action lives in the context menu.
                if (b->getButtonText() == "..." || b->getTitle().contains(": track controls")) ++overflow;
                if (b->isVisible() && b->getParentComponent() != timeline)
                {
                    // UI10 Fix 6: the header controls end at least 8 px left of the row's meter.
                    for (auto* sibling : b->getParentComponent()->getChildren())
                        if (auto* tip = dynamic_cast<juce::SettableTooltipClient*>(sibling); tip != nullptr && sibling->isVisible()
                            && dynamic_cast<juce::Button*>(sibling) == nullptr && tip->getTooltip().startsWith("Post-fader level"))
                            require(b->getRight() + 8 <= sibling->getX(), "Header controls keep 8 px from the meter");
                    require(b->getParentComponent()->getLocalBounds().contains(b->getBounds()), "Controls fit every height");
                    require(b->getParentComponent()->getX() == viewport->getViewPositionX(), "Controls stay fixed horizontally");
                    for (auto* other : buttons)
                        if (other != b && other->isVisible() && other->getParentComponent() == b->getParentComponent())
                        {
                            if (b->getBounds().intersects(other->getBounds()))
                                std::cerr << "DBG overlap w=" << width << " h=" << height << " ["
                                          << b->getTitle() << "]" << b->getBounds().toString() << " vs ["
                                          << other->getTitle() << "]" << other->getBounds().toString() << "\n";
                            require(!b->getBounds().intersects(other->getBounds()), "Control hit targets do not overlap");
                        }
                }
            }
            // D29: two musical channels plus the pinned master; the master's record and monitor
            // controls exist but stay hidden. UI10 Fix 6: no row has an overflow button.
            require(arms == 3 && monitors == 3 && overflow == 0, "Each track has independent controls at every height, without an overflow button");
        }
        const auto oldWidth = main.arrangement.trackColumnWidth();
        require(main.commands.invoke(command::trackColumnNarrower)
            && main.arrangement.trackColumnWidth() == oldWidth - 24, "Width command uses shared resize operation");
        require(main.commands.invoke(command::trackColumnWider)
            && main.arrangement.trackColumnWidth() == oldWidth, "Widen command");
        require(main.commands.invoke(command::trackColumnReset) && main.arrangement.trackColumnWidth() == 130, "Reset column command");
        main.arrangement.setTrackColumnWidth(-1);
        require(main.arrangement.trackColumnWidth() == 130, "Column clamps minimum");
        main.arrangement.setTrackColumnWidth(10000);
        require(main.arrangement.trackColumnWidth() == 600, "Column clamps maximum and leaves musical canvas");
        auto* divider = static_cast<juce::Component*>(nullptr);
        for (auto* child : timeline->getChildren()) if (child->getTitle() == "Resize track column") divider = child;
        require(divider != nullptr, "Column has an accessible drag divider");
        const auto event = [&](float x)
        {
            const juce::Point<float> p(x, 10);
            const auto now = juce::Time::getCurrentTime();
            return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), p,
                juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 1, 0, 0, 0, 0,
                divider, divider, now, p, now, 1, false);
        };
        main.arrangement.setTrackColumnWidth(400);
        const auto partBeforeResize = main.session.selectedPart();
        const auto positionBeforeResize = main.session.parts().front().start;
        divider->mouseDown(event(3)); divider->mouseDrag(event(46));
        require(main.arrangement.trackColumnWidth() == 443, "Divider tracks continuous intermediate pixel widths");
        require(divider->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)) && main.arrangement.trackColumnWidth() == 400,
            "Escape cancels column resize");
        divider->mouseUp(event(46));
        require(main.session.selectedPart() == partBeforeResize && main.session.parts().front().start == positionBeforeResize,
            "View resize never changes musical selection or part positions");
        main.arrangement.setTrackColumnWidth(500);
        // Track headers omit route/Plugin/FX slots (those live in the left channel strip).
        for (int i = 0; i < 2; ++i) require(main.session.setTrackHeight(main.session.trackIdentity(i), 76).wasOk(), "Large rows for the header check");
        main.refresh();
        std::vector<juce::Button*> wideButtons;
        collect(collect, timeline, wideButtons);
        int visibleSlots = 0;
        for (auto* b : wideButtons) if (b->isVisible() && b->getTitle().contains("Plugin slot")) ++visibleSlots;
        require(visibleSlots == 0, "Track headers omit Plugin route slots even on large rows");
        for (auto* child : main.getChildren())
        {
            require(dynamic_cast<juce::ComboBox*>(child) == nullptr || child == &main.snapBox || child == &main.feelBox || child == &main.lengthBox || child == &main.stepLengthBox,
                "Track selectors no longer occupy app header");
            if (auto* b = dynamic_cast<juce::Button*>(child))
                require(b->getButtonText() != "Monitor" && !b->getButtonText().startsWith("Instrument"),
                    "Track monitor/instrument buttons are not global");
        }
        main.session.selectTrack(0);
        main.session.selectedTrackIdentity().setProperty("composerMidiInput", "missing-input", nullptr);
        main.refresh();
        std::vector<juce::Button*> buttons;
        collect(collect, timeline, buttons);
        require(std::any_of(buttons.begin(), buttons.end(), [](auto* b) { return b->getTooltip().contains("Unavailable input"); }),
            "Missing stored input is visible in track-local hints");
        if (renders != juce::File())
        {
            renders.createDirectory();
            main.session.setTrackHeight(main.session.trackIdentity(0), 76);
            main.session.setTrackHeight(main.session.trackIdentity(1), 24);
            main.arrangement.setTrackColumnWidth(500);
            main.refresh();
            juce::PNGImageFormat png;
            juce::FileOutputStream stream(renders.getChildFile("d19-track-controls.png"));
            require(png.writeImageToStream(main.createComponentSnapshot(main.getLocalBounds()), stream), "Render D19 controls");
        }
    }
    static void checkInlineRenameCommand(const juce::File& directory)
    {
        MainComponent main(directory.getChildFile("RenameCommands"));
        main.setSize(1040, 740);
        const juce::KeyPress binding('J', juce::ModifierKeys::commandModifier | juce::ModifierKeys::altModifier, 0);
        auto& mappings = *main.commands.manager.getKeyMappings();
        mappings.clearAllKeyPresses(command::renameTrack);
        mappings.addKeyPress(command::renameTrack, binding);
        main.updateCommandHints();
        const auto results = main.commands.search("Rename selected track");
        require(std::find(results.begin(), results.end(), command::renameTrack) != results.end()
            && main.commands.shortcut(command::renameTrack).isNotEmpty(), "Rename remains searchable with live remapping");
        require(main.commands.dispatch(binding), "Remapped rename command executes");
        juce::Viewport* viewport = nullptr;
        for (auto* child : main.arrangement.getChildren())
            if (auto* v = dynamic_cast<juce::Viewport*>(child)) viewport = v;
        juce::TextEditor* editor = nullptr;
        for (auto* child : viewport->getViewedComponent()->getChildren())
            if (auto* e = dynamic_cast<juce::TextEditor*>(child); e && e->getTitle() == "Track name") editor = e;
        require(editor && editor->isVisible(), "Shared command opens inline editor without a dialog");
        main.commandContextOverride = MainComponent::CommandContext::text;
        require(!main.commands.enabled(command::deleteSelection) && !main.commands.dispatch(binding), "Text context blocks musical commands and rename retrigger");
        main.commandContextOverride.reset();
        static_cast<juce::Component*>(editor)->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
    }
    static void checkColourCommands(const juce::File& directory)
    {
        MainComponent main(directory.getChildFile("ColourCommands"));
        main.setSize(1040, 740);
        const auto first = main.session.trackIdentity(0);
        require(main.commands.find(command::chooseTrackColour) && main.commands.find(command::resetTrackColour)
            && !main.commands.search("Choose Track Colour").empty()
            && !main.commands.search("Reset Track Colour").empty(), "Colour commands discoverable in search");
        require(main.commands.enabled(command::chooseTrackColour) && main.commands.enabled(command::resetTrackColour),
            "Colour commands available with a selected track");
        const juce::Colour blue(0xff3a6ea5);
        require(main.session.setTrackColour(first, blue).wasOk(), "Seed colour on first track");
        const juce::KeyPress resetKey(juce::KeyPress::F9Key);
        main.commands.manager.getKeyMappings()->addKeyPress(command::resetTrackColour, resetKey);
        require(main.commands.dispatch(resetKey) && !main.session.trackHasCustomColour(first)
            && main.session.trackColour(first) == defaultTrackColour, "Remapped Reset targets the selected track");
        require(main.session.undo() && main.session.trackColour(first) == blue,
            "Reset command is one undoable step");
        require(main.session.addTrack().wasOk(), "Second command target");
        const auto second = main.session.trackIdentity(1);
        require(main.session.setTrackColour(second, blue).wasOk(), "Seed second target colour");
        const auto keepSelection = main.session.selectedTrackIdentity();
        main.arrangement.onTrackCommand(command::resetTrackColour, second);
        require(main.session.trackHasCustomColour(first) && !main.session.trackHasCustomColour(second)
            && main.session.selectedTrackIdentity() == keepSelection,
            "Menu colour reset addresses its own identity, not the selection");
        require(main.session.undo() && main.session.trackColour(second) == blue, "Menu reset undoes atomically");
        require(main.session.deleteTracks({first, second}).wasOk(), "Delete all musical tracks for disabling");
        // D29: the master survives, so the disabling evidence clears the selection explicitly.
        main.session.clearTrackSelection();
        main.refresh();
        require(main.session.musicalTrackCount() == 0 && main.session.hasMasterTrack(),
            "Only the master channel survives the batch deletion");
        require(!main.commands.enabled(command::chooseTrackColour) && !main.commands.enabled(command::resetTrackColour),
            "Colour commands disable without a valid target");
    }
    // D67: Auto / On / Off per track, the application-wide automatic mode and both commands.
    static void checkAutomaticMonitoring(const juce::File& directory)
    {
        using Mode = ProjectSession::MonitorMode;
        using Auto = ProjectSession::AutoMonitoring;
        const auto settings = directory.getChildFile("AutoMonitoring");
        const auto file = settings.getChildFile("AutoMonitoring.composer");
        {
            MainComponent main(settings);
            auto& session = main.session;
            require(session.autoMonitoring() == Auto::onArmOrSelection, "D67 default mode is On arm or selection");
            require(session.addTrack().wasOk() && session.addTrack().wasOk(), "D67 three tracks");
            const auto a = session.trackIdentity(0), b = session.trackIdentity(1);
            auto c = session.trackIdentity(2);
            require(session.monitorMode(a) == Mode::automatic && session.monitorMode(c) == Mode::automatic, "D67 new tracks start on Auto");
            session.selectTrack(0);
            require(session.monitoring(a) && !session.monitoring(b) && !session.monitoring(c), "D67 selected Auto track monitors alone");
            session.selectTrack(1);
            require(!session.monitoring(a) && session.monitoring(b), "D67 selection moves Auto monitoring");
            require(session.toggleRecordArm(c).wasOk(), "D67 arm third track");
            require(session.monitoring(b) && session.monitoring(c) && !session.monitoring(a), "D67 arm or selection: both monitor");
            const bool modifiedBefore = session.isModified();
            session.setAutoMonitoring(Auto::onArm);
            require(!session.monitoring(b) && session.monitoring(c), "D67 On arm ignores selection");
            session.setAutoMonitoring(Auto::onSelection);
            require(session.monitoring(b) && !session.monitoring(c), "D67 On selection ignores arm");
            session.setAutoMonitoring(Auto::manual);
            require(!session.monitoring(a) && !session.monitoring(b) && !session.monitoring(c), "D67 Manual silences Auto");
            require(session.isModified() == modifiedBefore, "D67 mode change never dirties the document");
            session.setAutoMonitoring(Auto::onArmOrSelection);
            // Cycle on the selected track through the shared command: Auto -> On -> Off -> Auto.
            require(main.commands.find(command::monitor) && main.commands.invoke(command::monitor)
                && session.monitorMode(b) == Mode::on && session.monitoring(b), "D67 cycle Auto -> On");
            session.selectTrack(0);
            require(session.monitoring(b) && session.monitoring(a), "D67 On monitors whatever the selection");
            session.selectTrack(1);
            require(main.commands.invoke(command::monitor) && session.monitorMode(b) == Mode::off && !session.monitoring(b),
                "D67 cycle On -> Off silences the selected track");
            require(!static_cast<bool>(b["composerMonitor"]) && b["composerMonitorMode"].toString() == "off", "D67 Off writes the mode and the legacy boolean");
            require(session.undo() && session.monitorMode(b) == Mode::on && static_cast<bool>(b["composerMonitor"]), "D67 undo restores On in one step");
            require(session.redo() && session.monitorMode(b) == Mode::off, "D67 redo restores Off");
            require(main.commands.invoke(command::monitor) && session.monitorMode(b) == Mode::automatic && session.monitoring(b), "D67 cycle Off -> Auto");
            // Display: one reading for header, strip and mixer.
            style::TrackStateButton button(style::TrackStateButton::Kind::monitor);
            require(showMonitorState(button, session, b).contains("Auto (on") && button.getToggleState()
                && button.monitorMark() == style::TrackStateButton::MonitorMark::automatic, "D67 live Auto shows the accent A");
            require(showMonitorState(button, session, a).contains("Auto (off") && !button.getToggleState()
                && button.monitorMark() == style::TrackStateButton::MonitorMark::automatic, "D67 idle Auto shows the secondary A");
            session.setMonitorMode(Mode::off, a);
            require(showMonitorState(button, session, a) == "MIDI Monitoring: Off" && !button.getToggleState()
                && button.monitorMark() == style::TrackStateButton::MonitorMark::manual, "D67 Off shows the X");
            // Legacy documents: composerMonitor alone maps on to On, anything else to Auto.
            c.removeProperty("composerMonitorMode", nullptr);
            c.setProperty("composerMonitor", true, nullptr);
            require(session.monitorMode(c) == Mode::on, "D67 legacy monitor on reads as On");
            c.setProperty("composerMonitor", false, nullptr);
            require(session.monitorMode(c) == Mode::automatic, "D67 legacy monitor off reads as Auto");
            // The global command, its discovery and an assignable key.
            require(main.commands.find(command::cycleAutoMonitoring)
                && !main.commands.search("Cycle Automatic MIDI Monitoring").empty(), "D67 mode command is discoverable");
            const juce::KeyPress key(juce::KeyPress::F9Key);
            main.commands.manager.getKeyMappings()->addKeyPress(command::cycleAutoMonitoring, key);
            main.updateCommandHints();
            require(main.commands.shortcut(command::cycleAutoMonitoring).isNotEmpty() && main.commands.dispatch(key)
                && session.autoMonitoring() == Auto::manual, "D67 assigned key cycles to Manual");
            require(main.commands.invoke(command::cycleAutoMonitoring) && session.autoMonitoring() == Auto::onArm, "D67 Manual -> On arm");
            require(session.save(file).wasOk() && session.open(file).wasOk(), "D67 save and reopen");
            require(session.monitorMode(session.trackIdentity(0)) == Mode::off && session.monitorMode(session.trackIdentity(1)) == Mode::automatic,
                "D67 track modes survive save/reopen");
        }
        {
            MainComponent main(settings);
            require(main.session.autoMonitoring() == ProjectSession::AutoMonitoring::onArm, "D67 mode persists as an application preference");
        }
    }
    static void run(const juce::File& directory, const juce::File& renders = {})
    {
        checkInlineRenameCommand(directory);
        checkTrackControls(directory, renders);
        checkAutomaticMonitoring(directory);
        checkColourCommands(directory);
        const auto cmdKey = [](int code, int extra = 0)
        { return juce::KeyPress(code, juce::ModifierKeys::commandModifier | extra, 0); };
        const auto file = directory.getChildFile("Commands/keybindings.xml");
        int invoked = 0;
        bool active = false;
        const auto entries = [&]
        {
            return std::vector<Commands::Entry> {
                {command::copy, "Copy part", "Edit", "MIDI snapshot", {cmdKey('C')}, [&] { ++invoked; }, {}},
                {command::duplicate, "Duplicate selection", "Edit", "Part or note", {cmdKey('D')}, [&] { invoked += 10; }, [&] { return active; }}
            };
        };
        {
            Commands commands(file);
            commands.initialise(entries());
            require(commands.search("MIDI COPY") == std::vector<int>{command::copy}, "Search matches tokens across name and description case-insensitively");
            require(commands.search("unmatchable").empty(), "Search has an empty state");
            require(!commands.invoke(command::duplicate) && invoked == 0, "Disabled commands cannot invoke directly");
            require(!commands.dispatch(cmdKey('D')) && invoked == 0, "Disabled shortcuts cannot invoke");
            require(commands.dispatch(cmdKey('C')) && invoked == 1, "Default shortcut reaches shared registry");
            auto& mappings = *commands.manager.getKeyMappings();
            mappings.clearAllKeyPresses(command::copy);
            mappings.addKeyPress(command::copy, cmdKey('K'));
            require(!commands.dispatch(cmdKey('C')) && commands.dispatch(cmdKey('K')) && invoked == 2,
                "Remapping removes the original hardcoded binding");
            // The native editor explicitly removes a conflicting key after its reassignment prompt.
            mappings.removeKeyPress(cmdKey('K'));
            mappings.addKeyPress(command::duplicate, cmdKey('K'));
            require(mappings.findCommandForKeyPress(cmdKey('K')) == command::duplicate
                && !mappings.containsMapping(command::copy, cmdKey('K')), "A reassigned shortcut has only one owner");
            active = true;
            require(commands.dispatch(cmdKey('K')) && invoked == 12, "Reassigned shortcut invokes new owner");
            require(commands.saveMappings().wasOk(), "Save bindings atomically");
            juce::KeyMappingEditorComponent editor(mappings, true);
            editor.setColours(palette::surface, palette::text);
            editor.setSize(720, 520);
        }
        {
            Commands restored(file);
            restored.initialise(entries());
            auto& mappings = *restored.manager.getKeyMappings();
            require(mappings.findCommandForKeyPress(cmdKey('K')) == command::duplicate
                && !mappings.containsMapping(command::copy, cmdKey('C')), "Restart restores remapping and removed defaults");
            mappings.resetToDefaultMappings();
            require(mappings.containsMapping(command::copy, cmdKey('C'))
                && mappings.containsMapping(command::duplicate, cmdKey('D')), "Reset restores defaults");
            // Destructor must flush a reset even before the queued mapping-change callback runs.
        }
        {
            Commands restored(file);
            restored.initialise(entries());
            require(restored.manager.getKeyMappings()->containsMapping(command::copy, cmdKey('C')), "Reset survives immediate close and restart");
        }
        const auto bad = directory.getChildFile("MalformedKeys.xml");
        require(bad.replaceWithText("not xml"), "Create malformed keybindings");
        {
            Commands commands(bad);
            int errors = 0;
            commands.onError = [&](auto) { ++errors; };
            commands.initialise(entries());
            commands.manager.getKeyMappings()->dispatchPendingMessages();
            require(errors == 1 && commands.manager.getKeyMappings()->containsMapping(command::copy, cmdKey('C'))
                && bad.loadFileAsString() == "not xml", "Malformed settings use defaults without overwriting the file");
        }
        require(bad.loadFileAsString() == "not xml", "Closing does not overwrite malformed settings");
        const auto blocked = directory.getChildFile("BlockedParent");
        require(blocked.replaceWithText("keep"), "Create a blocked settings path");
        {
            Commands commands(blocked.getChildFile("keybindings.xml"));
            commands.initialise(entries());
            require(commands.saveMappings().failed() && blocked.loadFileAsString() == "keep", "Failed settings write preserves existing data");
        }
        {
            // D42: the tempo-track actions insert at the playhead and collapse the row.
            MainComponent main(directory.getChildFile("TempoCommands"));
            require(main.session.seek(4).wasOk(), "Playhead at beat 4");
            main.commands.invoke(command::insertTempoPoint);
            require(main.session.tempoPoints().size() == 2 && main.session.tempoPoints()[1].beat == 4,
                    "Insert tempo point adds a point at the playhead");
            require(main.session.undo() && main.session.tempoPoints().size() == 1, "One undo removes it");
            main.commands.invoke(command::collapseTempoTrack);
            require(main.session.tempoTrackCollapsed(), "Collapse tempo track collapses the row");
            main.commands.invoke(command::collapseTempoTrack);
            require(!main.session.tempoTrackCollapsed(), "and expands it again");
        }
        {
            MainComponent main(directory.getChildFile("CommandApp"));
            const auto ids = main.commands.search("");
            // D29 appends Toggle master mono, D30 the metronome, D31 MIDI state chase, D28 the four
            // controller-lane actions, F03 the two play-start modes and D43 the time signature;
            // existing IDs are never renumbered. D39 appends the six grid actions, D42 the four tempo-track actions,
            // D45 the twenty-four marker actions.
            require(ids.size() == 671, "All principal actions are registered (D11 Extend Track Selection Up and Down; D155 Toggle note preview; the fifteen D154 Orchestra actions; D153 Show visibility panel; the four D151 linked track actions; the three D150 output channel actions; the three D149 track icon actions; D148 Import from Clef Session; D146 Separate Stems; D145 the interface scale: four values, increase, decrease; D143 Continuous scrolling, Deselect all parts, Glue tool and Glue notes in the editor; Toggle out-of-chord notes, Focus note inspector, Track Height: Huge and the two D131 model download actions retired), including the D139 Adjust Transcription action, the D138 Check for Updates action, the two D137 recording latency actions, the two D135 audio diagnostics actions, the four D132 Assistant effort actions, the D127 mono merge, track input sources and resample, the D134 Measure Levels action, the two D132 classify actions, the four D131 and D139 transcription actions, the two D128 library actions, the seven D129 articulation actions, the eight D127 articulation library actions, the two D125 About and Licenses actions, the D125 Status Info toggle, the Rescan AU & VST3 action, the three UI16 appearance theme actions, the five D123 track ARA actions, the two D121 MIDI | AUDIO actions, the three D120 printed score actions, the D119 MIDI import into the project, the ten D86 score actions, the eight D112 range actions, the twelve D111 project tab actions, the two D85 DAWproject actions, the six D110 template and track preset actions, the D109 second strip destination, the seven D89 assistant actions, the three D108 recovery actions, the three D83 disable actions, the two D82 bounce actions, the six D81 freeze actions, the three D80 render actions, the two D79 glue actions, the ten D78 transposition actions, the four D77 gain curve actions, the five D76 audio take actions, the fourteen D75 stretch mode actions, the eight D73 audio quantise actions, the D106 Mute Part, the three D87 ARA actions, the eight D05 audio actions, the four D05 waveform zoom actions, the fifteen D70 fade actions, the D71 Reset Stretch, the four D72 audio processing actions, the D100 New Audio Track, the twelve D102 MIDI function actions, the thirteen D103 step input actions, the D68 split, the D69 pitch quantise, the two D101 track-band actions, the seven D06.1, five D06.2 and five D06.3 chord actions, the D67 automatic monitoring mode, the four D88 quarantine actions, Settings, the D98 recent-session actions, the D99 Close, New take, count-in and General toggles, random colours, D63 lanes, sixteen per-row Advance, colour and reset actions, D28 curvature, D65 Capture MIDI and the D66 takes");
            // D66: record modes and take actions are searchable, assignable, and act as their menus do.
            for (const auto id : { command::recordModeMerge, command::recordModeReplace, command::recordModeNewTake,
                                   command::trackRecordModeGlobal, command::trackRecordModeMerge, command::trackRecordModeReplace,
                                   command::trackRecordModeNewTake, command::takeLanes, command::takeUseWhole, command::takeDelete,
                                   command::takeFlatten, command::takeToNewTrack, command::takeRename, command::takeEdit })
                require(std::find(ids.begin(), ids.end(), id) != ids.end(), "D66 every takes action is in Commands search");
            require(main.commands.find(command::recordModeNewTake)->category == "Transport" && main.commands.find(command::takeUseWhole)->category == "Track",
                    "D66 categories");
            require(!main.commands.enabled(command::takeUseWhole) && !main.commands.enabled(command::takeLanes)
                    && !main.commands.enabled(command::takeRename) && !main.commands.enabled(command::takeEdit), "D66 take actions wait for takes and a pressed lane");
            // D76: the audio take actions are searchable, unassigned, and wait for an audio take lane, a link or a cut.
            for (const auto id : { command::takeSolo, command::takeResetGain, command::takeUnlink, command::compCrossfadeEqualPower, command::compCrossfadeEqualGain })
                require(std::find(ids.begin(), ids.end(), id) != ids.end() && main.commands.shortcut(id).isEmpty() && !main.commands.enabled(id),
                        "D76 every audio take action is in Commands search, unassigned and unavailable without takes");
            require(main.commands.find(command::takeSolo)->category == "Track" && main.commands.find(command::compCrossfadeEqualGain)->category == "Arrangement",
                    "D76 categories");
            {
                const juce::KeyPress soloKey('S', juce::ModifierKeys::shiftModifier | juce::ModifierKeys::altModifier | juce::ModifierKeys::commandModifier, 0);
                main.commands.manager.getKeyMappings()->addKeyPress(command::takeSolo, soloKey);
                require(main.commands.shortcut(command::takeSolo).isNotEmpty(), "D76 Solo Take takes an assigned key");
                main.commands.manager.getKeyMappings()->removeKeyPress(command::takeSolo, 0);
            }
            require(main.commands.enabled(command::recordModeNewTake) && main.recordModeButton.mode == takes::Mode::merge
                    && main.recordModeButton.getTitle() == "Record mode: Merge", "D66 the transport chip shows the global mode");
            {
                const juce::KeyPress modeKey('N', juce::ModifierKeys::shiftModifier | juce::ModifierKeys::altModifier, 0);
                main.commands.manager.getKeyMappings()->addKeyPress(command::recordModeMerge, modeKey);
                require(main.commands.shortcut(command::recordModeMerge).isNotEmpty(), "D66 a record mode takes an assigned key");
                main.commands.manager.getKeyMappings()->removeKeyPress(modeKey);
            }
            // D65: Capture MIDI is searchable, unassigned by default, assignable, and its glyph shows the live binding.
            require(std::find(ids.begin(), ids.end(), command::captureMidi) != ids.end()
                    && main.commands.find(command::captureMidi)->category == "Transport", "D65 Capture MIDI is in Commands search under Transport");
            require(!main.commands.enabled(command::captureMidi) && !main.captureButton.isEnabled() && !main.captureButton.getToggleState(),
                    "D65 nothing buffered: command and glyph unavailable, glyph unlit");
            {
                const juce::KeyPress captureKey('R', juce::ModifierKeys::shiftModifier | juce::ModifierKeys::altModifier, 0);
                main.commands.manager.getKeyMappings()->addKeyPress(command::captureMidi, captureKey);
                main.updateCommandHints();
                require(main.captureButton.getTooltip().contains(main.commands.shortcut(command::captureMidi))
                        && main.commands.shortcut(command::captureMidi).isNotEmpty(), "D65 the glyph tooltip shows the assigned key");
                main.commands.manager.getKeyMappings()->removeKeyPress(captureKey);
                main.updateCommandHints();
            }
            // D62: the mode actions are searchable and act on the selected channel; every chip shows the mode.
            for (const auto id : { command::automationModeRead, command::automationModeTouch, command::automationModeLatch, command::automationModeWrite,
                                   command::automationModeCycle, command::automationModeAllRead, command::automationSettings })
                require(std::find(ids.begin(), ids.end(), id) != ids.end(), "D62: every record-mode action is discoverable in Commands search");
            {
                // Its own window: setting a mode marks the document modified.
                MainComponent main(directory.getChildFile("RecordModeCommands"));
                const auto channel = main.session.selectedTrackIdentity();
                require(channel.isValid() && main.commands.enabled(command::automationModeTouch), "D62: the mode commands need a selected channel");
                main.commands.invoke(command::automationModeTouch);
                require(main.session.automationMode(channel) == tracktion::AutomationMode::touch, "D62: Automation mode: Touch sets the selected channel");
                main.refresh();
                main.arrangement.updateTrackControls();
                auto* header = main.arrangement.automationModeChip(channel);
                require(header == nullptr || !header->isVisible(), "D62: track headers omit the automation mode chip");
                const auto chipIn = [](juce::Component* root) -> juce::Component*
                {
                    if (root == nullptr) return nullptr;
                    std::function<juce::Component*(juce::Component&)> find = [&](juce::Component& c) -> juce::Component*
                    {
                        if (dynamic_cast<AutomationModeChip*>(&c) != nullptr && c.isVisible()) return &c;
                        for (auto* child : c.getChildren()) if (auto* found = find(*child)) return found;
                        return nullptr;
                    };
                    return find(*root);
                };
                auto* inspector = chipIn(&main.strip);
                require(inspector != nullptr && inspector->getTitle().contains("Touch"), "D62: the inspector's chip shows Touch");
                main.commands.invoke(command::automationModeCycle);
                require(main.session.automationMode(channel) == tracktion::AutomationMode::latch, "D62: cycle moves Touch to Latch");
                main.mixer.refresh();
                auto* strip = chipIn(main.mixer.stripFor(channel));
                require(strip != nullptr && strip->getTitle().contains("Latch"), "D62: the mixer strip's chip shows Latch");
                main.commands.invoke(command::automationModeAllRead);
                require(main.session.automationMode(channel) == tracktion::AutomationMode::read, "D62: all channels back to Read");
            }
            // D42: the tempo-track actions are searchable; editing needs the tempo row focused with a selection.
            for (const auto id : { command::insertTempoPoint, command::editTempoPoint, command::tempoPointRamp, command::collapseTempoTrack })
                require(std::find(ids.begin(), ids.end(), id) != ids.end(), "Every tempo-track action is discoverable in Commands search");
            require(!main.commands.enabled(command::tempoPointRamp) && !main.commands.enabled(command::editTempoPoint),
                    "Tempo point edits need the tempo row focused with a selection");
            // D40: the three tap actions are searchable; Tap tempo taps, the clear action needs a trigger.
            for (const auto id : { command::tapTempo, command::tapTempoLearn, command::tapTempoClear })
                require(std::find(ids.begin(), ids.end(), id) != ids.end(), "Every tap tempo action is discoverable in Commands search");
            require(main.commands.shortcut(command::tapTempo).isNotEmpty() && main.commands.shortcut(command::tapTempo).isNotEmpty()
                        && main.tapButton.getTooltip().contains(main.commands.shortcut(command::tapTempo)),
                    "Tap tempo has a default key shown in the TAP tooltip");
            require(!main.commands.enabled(command::tapTempoClear), "Clear MIDI trigger needs a trigger");
            main.commands.invoke(command::tapTempo);
            require(main.session.tapCount() >= 1 && main.tapButton.getToggleState(), "Tap tempo taps and flashes the TAP button");
            // D41: Conductor toggles the session and the COND button; its tooltip carries the live binding.
            require(std::find(ids.begin(), ids.end(), command::conductor) != ids.end()
                        && main.conductorButton.getTooltip().startsWith("Conductor"),
                    "Conductor is discoverable and its button names the action");
            main.commands.invoke(command::conductor);
            require(main.session.conductorEnabled() && main.conductorButton.getToggleState(), "Conductor turns on and lights COND");
            main.commands.invoke(command::conductor);
            require(!main.session.conductorEnabled() && !main.conductorButton.getToggleState(), "Conductor turns off");
            for (const auto id : { command::gridAuto, command::gridFiner, command::gridCoarser, command::gridTriplet, command::gridDotted, command::gridFree })
                require(std::find(ids.begin(), ids.end(), id) != ids.end(), "Every grid action is discoverable in Commands search");
            main.commands.invoke(command::gridAuto);
            require(main.session.gridSetting().mode == grid::Mode::automatic
                        && main.snapBox.getText().startsWith(juce::String::fromUTF8("Auto · ")),
                    "Grid: Auto shows the live value in the snap menu");
            main.commands.invoke(command::gridTriplet);
            require(main.session.gridSetting().feel == grid::Feel::triplet && main.feelBox.getSelectedId() == 2
                        && main.snapBox.getText().endsWith("T"), "Grid: triplet updates both menus");
            const auto resolved = main.roll.gridValue();
            main.commands.invoke(command::gridCoarser);
            require(main.session.gridSetting().mode == grid::Mode::fixed && main.session.gridSetting().value == resolved / 2,
                    "Grid: coarser leaves Auto at the next coarser value");
            main.commands.invoke(command::gridFree);
            require(main.session.gridSetting().mode == grid::Mode::free && main.snapBox.getSelectedId() == 1, "Grid: free");
            require(std::any_of(ids.begin(), ids.end(), [](int id) { return id == command::insertTimeSignature; }),
                    "The time signature action is discoverable in Commands search");
            for (int id : ids)
            {
                const auto* entry = main.commands.find(id);
                require(id >= command::trackMicro || !entry->defaults.isEmpty(), "Existing main actions keep default shortcuts");
                for (const auto& key : entry->defaults)
                    require(main.commands.manager.getKeyMappings()->containsMapping(id, key), "Defaults have no silent shortcut conflicts");
            }
            for (const auto id : {command::trackAudioInput, command::trackAudioMonitor, command::audioInputGroups,
                                  command::selectAllAudioInputs, command::selectAllAudioOutputs})
            {
                const bool audioOnly = id == command::trackAudioInput || id == command::trackAudioMonitor;
                require(main.commands.find(id) && main.commands.enabled(id) != audioOnly, "D24 actions registered; track audio input on audio tracks only (D100)");
                require(main.commands.find(id)->defaults.isEmpty(), "D24 actions do not steal existing keystrokes");
            }
            require(!main.commands.search("Audio Input").empty(), "D24 input actions discoverable in command search");
            for (const auto id : {command::addFxTrack, command::addBusTrack, command::trackBusOutput,
                                  command::trackSends, command::trackEffect})
            {
                require(main.commands.find(id) && main.commands.enabled(id), "D26 channel actions registered and available with a track");
                require(main.commands.find(id)->defaults.isEmpty(), "D26 channel actions do not steal existing keystrokes");
            }
            require(!main.commands.search("FX return").empty() && !main.commands.search("bus").empty(),
                "D26 channel actions discoverable in command search");
            for (const auto id : {command::lowLatencyToggle, command::lowLatencyManual, command::lowLatencyAutomatic,
                                  command::lowLatencyBuffer, command::trackTimeOffset})
                require(main.commands.find(id) && main.commands.find(id)->defaults.isEmpty(),
                    "D38 actions are searchable and assignable without stealing bindings");
            require(!main.commands.search("latency").empty(), "D38 latency actions are discoverable");
            require(main.commands.invoke(command::lowLatencyAutomatic) && main.session.lowLatencyAutomatic()
                && !main.commands.enabled(command::lowLatencyToggle), "Automatic mode owns activation through registry");
            require(main.commands.invoke(command::lowLatencyManual) && !main.session.lowLatencyAutomatic()
                && main.commands.enabled(command::lowLatencyToggle), "Manual mode restores assignable toggle");
            require(!main.session.isModified(), "D38 preferences preserve clean document");
            require(main.commands.find(command::chaseMidiState) && main.commands.enabled(command::chaseMidiState),
                "D31 chase toggle registered and available");
            require(main.commands.find(command::chaseMidiState)->defaults.isEmpty(),
                "D31 chase does not steal an existing keystroke");
            require(!main.commands.search("chase").empty(), "D31 chase discoverable in command search");
            require(main.session.midiChaseEnabled(), "D31 chase is on by default");
            require(main.commands.invoke(command::chaseMidiState) && !main.session.midiChaseEnabled(),
                "D31 chase command turns the setting off");
            require(main.commands.invoke(command::chaseMidiState) && main.session.midiChaseEnabled(),
                "D31 chase command turns the setting back on");
            require(!main.session.isModified(), "D31 chase never dirties the document");
            for (const auto id : {command::addControllerLane, command::removeControllerLane,
                                  command::collapseControllerLane, command::simplifyControllerLane,
                                  command::renameControllerLane})
            {
                require(main.commands.find(id) != nullptr, "D28 controller-lane actions are registered");
                require(main.commands.find(id)->defaults.isEmpty(), "D28 lane actions do not steal keystrokes");
            }
            require(!main.commands.search("controller").empty(), "D28 lane actions are discoverable in command search");
            require(main.commands.enabled(command::addControllerLane), "D28 a lane can be added whenever a part is selected");
            require(!main.commands.enabled(command::removeControllerLane), "D28 lane actions need a lane to act on");
            require(main.session.addControllerLane(main.session.selectedPart(), 1).wasOk(),
                "D28 add a modulation lane for the roll check");
            main.refresh();
            require(main.roll.controllerLaneType() == 1, "D28 the roll exposes the focused controller lane");
            for (const auto id : {command::removeControllerLane, command::collapseControllerLane,
                                  command::simplifyControllerLane, command::renameControllerLane})
                require(main.commands.enabled(id), "D28 lane actions are available once a lane is open");
            {
                // Layout: the lane sits above velocity, inside the editor, with its own header column.
                main.setSize(1240, 864);
                const auto& roll = main.roll;
                require(roll.lanes.size() == 1, "D28 the open lane is in the stack");
                // Velocity opens the stack; the controller lane follows it downwards.
                const auto velocity = roll.velocityLaneBounds();
                require(velocity.getY() == roll.getHeight() - roll.laneStackHeight(),
                    "D28 velocity opens the lane stack");
                const auto lane = roll.controllerLaneBounds(0);
                require(lane.getY() == velocity.getBottom() + style::roll::laneGutterHeight,
                    "D28 the controller lane follows velocity below its gutter");
                require(lane.getHeight() == style::roll::controllerLaneHeight, "D28 the lane uses its stored height");
                require(roll.noteAreaHeight() == roll.getHeight() - roll.noteTop() - roll.laneStackHeight(),
                    "D28 the note area gives the lane stack its space");
            }
            require(main.session.removeControllerLane(main.session.selectedPart(), 1).wasOk(), "D28 remove the lane again");
            main.refresh();
            require(main.roll.controllerLaneType() < 0 && !main.commands.enabled(command::collapseControllerLane),
                "D28 lane actions are unavailable when the part has no lane");
            main.commands.manager.getKeyMappings()->addKeyPress(command::trackSends, juce::KeyPress(juce::KeyPress::F10Key));
            require(main.commands.shortcut(command::trackSends).contains("F10"), "Sends support live assignable bindings");
            main.commands.manager.getKeyMappings()->removeKeyPress(juce::KeyPress(juce::KeyPress::F10Key));
            for (const auto id : {command::newFolder, command::moveFolderMembership})
            {
                require(main.commands.find(id) && main.commands.enabled(id), "D27 grouping actions are available with a selection");
                require(main.commands.find(id)->defaults.isEmpty(), "D27 folder actions do not steal existing keystrokes");
            }
            for (const auto id : {command::toggleFolder, command::folderToBus, command::folderToVisual,
                                  command::unfoldFolder, command::deleteFolder})
            {
                require(main.commands.find(id) && !main.commands.enabled(id),
                    "D27 folder actions need a folder target");
                require(main.commands.find(id)->defaults.isEmpty(), "D27 folder actions do not steal existing keystrokes");
            }
            require(!main.commands.search("folder").empty(), "D27 folder actions discoverable in command search");
            require(main.commands.invoke(command::newFolder) && main.session.folders().size() == 1
                && main.session.folderTracks(main.session.folders().front().id).empty(),
                "New folder command creates an empty visual folder even when a track is selected");
            const auto grouping = main.session.folders().front().id;
            require(main.session.selectedFolder() == grouping && main.commands.enabled(command::toggleFolder)
                && main.commands.enabled(command::folderToBus) && !main.commands.enabled(command::folderToVisual),
                "Folder actions follow the selected folder mode");
            require(main.session.removeFolder(grouping).wasOk() && main.session.folders().empty()
                && !main.session.trackNames().isEmpty(), "Remove folder keeps its channels");
            // A context action on one selected channel must keep the rest of the selection.
            require(main.session.addTrack().wasOk(), "Third channel for the multi-selection check");
            const auto multi = main.session.trackIdentity(0);
            require(main.session.selectTrack(0) && main.session.selectTrack(1, true)
                && main.session.selectedTrackIdentities().size() == 2, "Two channels selected");
            require(static_cast<bool>(main.arrangement.onTrackCommand), "Track commands are wired");
            main.arrangement.onTrackCommand(command::newFolder, multi);
            const auto grouped = main.session.folders();
            require(grouped.size() == 1 && main.session.folderTracks(grouped.front().id).size() == 2,
                "Grouping from one selected channel groups the whole selection");
            require(main.session.removeFolder(grouped.front().id).wasOk(), "Remove the multi-selection folder");
            // Creating a folder with no track selected still creates an empty visual folder.
            main.session.clearTrackSelection();
            main.refresh();
            require(main.commands.enabled(command::newFolder), "New folder command is enabled without a track selection");
            require(main.commands.invoke(command::newFolder) && main.session.folders().size() == 1
                && main.session.folderTracks(main.session.folders().front().id).empty(),
                "New folder command creates an empty folder when nothing is selected");
            require(main.session.removeFolder(main.session.folders().front().id).wasOk(), "Remove the empty folder");
            main.session.selectTrack(0);
            main.refresh();
            main.commands.manager.getKeyMappings()->addKeyPress(command::trackAudioMonitor, juce::KeyPress(juce::KeyPress::F9Key));
            require(main.commands.shortcut(command::trackAudioMonitor).contains("F9"), "Audio monitor supports live assignable binding");
            main.commands.manager.getKeyMappings()->removeKeyPress(juce::KeyPress(juce::KeyPress::F9Key));
            require(main.session.addAudioTrack().wasOk(), "D100: audio monitoring belongs to an audio track");
            auto audioMonitorTrack = main.session.selectedTrackIdentity();
            audioMonitorTrack.setProperty("composerAudioMonitor", true, nullptr);
            require(main.commands.invoke(command::trackAudioMonitor) && !main.session.audioMonitoring(audioMonitorTrack),
                "Registered audio monitor command disables immediately without an enable confirmation");
            const auto heightTrack = main.session.selectedTrackIdentity();
            for (int i = 0; i < 5; ++i)
            {
                const int id = command::trackMicro + i;
                require(main.commands.find(id) && !main.commands.search(trackHeight::names[i]).empty(),
                    "Height actions appear in command search");
                require(main.commands.invoke(id) && main.session.trackHeight(heightTrack) == trackHeight::presets[i],
                    "Registered preset applies to selected track");
                const auto menu = ArrangementChecks::heights(main.arrangement, heightTrack);
                int ticks = 0, items = 0;
                for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
                {
                    ++items;
                    if (it.getItem().isTicked)
                    {
                        ++ticks;
                        require(it.getItem().itemID == id, "Only exact preset is ticked");
                    }
                    require(it.getItem().shortcutKeyDescription == main.commands.shortcut(it.getItem().itemID),
                        "Height menu uses live binding hints");
                }
                require(items == 5 && ticks == 1, "Exactly five named height presets");
            }
            require(main.session.setTrackHeight(heightTrack, 83).wasOk(), "Intermediate custom height");
            const auto customMenu = ArrangementChecks::heights(main.arrangement, heightTrack);
            for (juce::PopupMenu::MenuItemIterator it(customMenu); it.next();)
                require(!it.getItem().isTicked, "Custom height does not falsely tick a preset");
            const auto heightKey = cmdKey('J', juce::ModifierKeys::altModifier);
            main.commands.manager.getKeyMappings()->addKeyPress(command::trackHeightIncrease, heightKey);
            require(main.commands.dispatch(heightKey) && main.session.trackHeight(heightTrack) == trackHeight::presets[3],
                "Remapped height command steps to the next preset");
            require(main.commands.invoke(command::trackHeightDecrease) && main.session.trackHeight(heightTrack) == trackHeight::presets[2],
                "Decrease steps to the previous preset");
            require(main.session.setTrackHeight(heightTrack, trackHeight::maximum).wasOk()
                && !main.commands.enabled(command::trackHeightIncrease), "Grow disabled at maximum");
            require(main.session.setTrackHeight(heightTrack, trackHeight::minimum).wasOk()
                && !main.commands.enabled(command::trackHeightDecrease), "Shrink disabled at minimum");
            {
                const juce::ScopedValueSetter<std::optional<MainComponent::CommandContext>> scope(
                    main.commandContextOverride, MainComponent::CommandContext::text);
                require(!main.commands.enabled(command::trackMicro), "Native text editing disables height commands");
            }
            require(main.session.setTrackHeight(heightTrack, trackHeight::normal).wasOk(), "Restore Normal for editing regressions");
            main.refresh();
            require(main.keyPressed(cmdKey('P', juce::ModifierKeys::shiftModifier))
                && main.commandPalette->isVisible(), "Platform Command/Control-Shift-P opens palette");
            main.commandPalette->searchField.setText("New MIDI Track", false);
            main.commandPalette->searchField.onTextChange();
            require(main.commandPalette->matches().front() == command::addTrack, "Exact command name ranks first");
            // A query with several matches, so Down has somewhere to go.
            main.commandPalette->searchField.setText("Track", false);
            main.commandPalette->searchField.onTextChange();
            require(main.commandPalette->matches().size() > 1, "A broad query lists several actions");
            const auto firstRow = main.commandPalette->results.getSelectedRow();
            require(main.commandPalette->keyPressed(juce::KeyPress(juce::KeyPress::downKey), &main.commandPalette->searchField)
                && main.commandPalette->results.getSelectedRow() == firstRow + 1, "Down selects the next search result");
            require(main.commandPalette->keyPressed(juce::KeyPress(juce::KeyPress::upKey), &main.commandPalette->searchField)
                && main.commandPalette->results.getSelectedRow() == firstRow, "Up selects the previous result");
            main.commandPalette->searchField.setText("New MIDI Track", false);
            main.commandPalette->searchField.onTextChange();
            const auto tracks = main.session.musicalTrackCount();
            main.commandPalette->chooseSelected();
            require(!main.commandPalette->isVisible() && main.session.musicalTrackCount() == tracks + 1,
                "Palette runs the selected action and closes");
            // D61.3: Automation: add parameter… offers the selected channel's parameters as results.
            require(main.keyPressed(cmdKey('P', juce::ModifierKeys::shiftModifier)), "Reopen the palette");
            main.commandPalette->searchField.setText("automation add pan", false);
            main.commandPalette->searchField.onTextChange();
            const auto& offers = main.commandPalette->offerMatches();
            const auto pan = std::find_if(offers.begin(), offers.end(), [](const auto& o) { return o.name == "Automation: add Pan"; });
            require(pan != offers.end(), "Commands search lists Automation: add Pan for the selected channel");
            main.commandPalette->results.selectRow(static_cast<int>(main.commandPalette->matches().size() + static_cast<size_t>(pan - offers.begin())));
            main.commandPalette->chooseSelected();
            const auto lanes = main.session.automationLanes(main.session.selectedTrackIdentity());
            require(!main.commandPalette->isVisible() && std::any_of(lanes.begin(), lanes.end(), [](const auto& l) { return l.key == "channel/pan"; }),
                "Choosing the result opens the Pan lane");
            main.arrangement.setTool(Arrangement::Tool::select); // the part keys target again, as V gives it
            // D61.3 review: the arrangement's grid boxes change the one project grid, and the editor's follow.
            const auto gridBefore = main.session.gridSetting();
            main.arrangement.gridBox.setSelectedId(3 + 3, juce::sendNotificationSync); // grid::values[3] = 1/4
            require(main.session.gridSetting().mode == grid::Mode::fixed && main.session.gridSetting().value == 4
                && main.snapBox.getSelectedId() == 6, "The arrangement's grid box sets the project grid; the editor's box follows");
            main.roll.setGrid(gridBefore);
            require(main.arrangement.gridBox.getSelectedId() == main.snapBox.getSelectedId(), "Both grid boxes show the restored grid");
            if (const auto folder = juce::SystemStats::getEnvironmentVariable("COMPOSER_NODE_SNAPSHOTS", {}); folder.isNotEmpty())
            {
                auto file = juce::File(folder).getChildFile("D61-ToolRow.png");
                file.deleteFile();
                juce::FileOutputStream stream(file);
                juce::PNGImageFormat().writeImageToStream(main.arrangement.createComponentSnapshot(main.arrangement.getLocalBounds().withHeight(40), true, 1.0f), stream);
            }
            require(main.session.addPart(1, 0).wasOk(), "Prepare keyboard part context");
            main.refresh();
            const auto replacement = cmdKey('D', juce::ModifierKeys::shiftModifier);
            auto& mappings = *main.commands.manager.getKeyMappings();
            mappings.clearAllKeyPresses(command::duplicate);
            mappings.addKeyPress(command::duplicate, replacement);
            const auto count = main.session.parts().size();
            juce::Component* timeline = nullptr;
            for (auto* child : main.arrangement.getChildren())
                if (auto* viewport = dynamic_cast<juce::Viewport*>(child)) timeline = viewport->getViewedComponent();
            require(timeline != nullptr, "Find integrated timeline keyboard target");
            require(!timeline->keyPressed(cmdKey('D')) && main.session.parts().size() == count,
                "Integrated arrangement no longer responds to remapped old key");
            require(timeline->keyPressed(replacement) && main.session.parts().size() == count + 1,
                "Integrated arrangement responds to replacement binding");
            const auto menu = ArrangementChecks::menu(main.arrangement, main.session.selectedPart());
            bool foundHint = false;
            for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
                if (it.getItem().itemID == 3) foundHint = it.getItem().shortcutKeyDescription == main.commands.shortcut(command::duplicate);
            require(foundHint, "Part menu hints use the live command mapping");
            mappings.dispatchPendingMessages();
            std::vector<juce::ValueTree> added;
            require(main.session.addNotes({{0, 1, 60, 90}}, added).wasOk(), "Prepare note command context");
            {
                // Add Multiple Tracks names each instrument's format: the same instrument is often installed as both.
                auto& known = tracktion::Engine::getEngines()[0]->getPluginManager().knownPluginList;
                juce::PluginDescription au;
                au.name = "Format Probe"; au.pluginFormatName = "AudioUnit"; au.fileOrIdentifier = "format-probe-au"; au.isInstrument = true;
                auto vst3 = au;
                vst3.pluginFormatName = "VST3"; vst3.fileOrIdentifier = "format-probe-vst3";
                known.addType(au); known.addType(vst3);
                main.showAddTracksDialog();
                juce::StringArray shown;
                for (auto* child : main.addTracksWindow->getContentComponent()->getChildren())
                    if (auto* box = dynamic_cast<juce::ComboBox*>(child); box && box->getTitle() == "Instrument")
                        for (int i = 0; i < box->getNumItems(); ++i) shown.add(box->getItemText(i));
                main.addTracksWindow.reset();
                known.removeType(au); known.removeType(vst3);
                require(shown.contains(juce::String::fromUTF8("Format Probe \xc2\xb7 AU")) && shown.contains(juce::String::fromUTF8("Format Probe \xc2\xb7 VST3")),
                    "Add Multiple Tracks shows AU or VST3 beside each instrument");
            }
            main.setEditorOpen(true);
            {
                // Select all goes to the notes unless a controller lane was the last thing pressed.
                const auto part = main.session.selectedPart();
                require(main.session.addControllerLane(part, 1).wasOk(), "Open a lane under the notes");
                main.refresh();
                const juce::ScopedValueSetter<std::optional<MainComponent::CommandContext>> scope(main.commandContextOverride, MainComponent::CommandContext::notes);
                main.commands.invoke(command::selectAll);
                require(main.roll.selectedNotes().size() == main.session.notes().size() && !main.session.notes().empty(),
                    "Select all takes every note when a lane is open but not focused");
                main.roll.focusControllerLane(0);
                main.roll.selection.clear();
                main.commands.invoke(command::selectAll);
                require(main.roll.selectedNotes().empty(), "Select all acts on the focused controller lane");
                main.roll.shownNotesPart = {};
                main.roll.refresh();
                require(!main.roll.controllerLaneFocused(), "Opening another part gives the edit keys back to the notes");
                require(main.session.removeControllerLane(part, 1).wasOk(), "Close the lane again");
                main.refresh();
            }
            main.roll.selectAll();
            require(!main.roll.handleKey(cmdKey('D')) && main.roll.handleKey(replacement)
                && main.session.notes().size() == 2 && main.session.parts().size() == count + 1,
                "Same remapped command duplicates notes rather than parts in piano roll");
            {
                const juce::ScopedValueSetter<std::optional<MainComponent::CommandContext>> scope(main.commandContextOverride, MainComponent::CommandContext::notes);
                main.showCommandPalette();
            }
            main.commandPalette->searchField.setText("Duplicate selection", false);
            main.commandPalette->searchField.onTextChange();
            main.commandPalette->chooseSelected();
            require(main.session.notes().size() == 3 && main.session.parts().size() == count + 1,
                "Palette preserves originating note context even after taking search focus");
            require(main.roll.handleKey(juce::KeyPress(juce::KeyPress::backspaceKey))
                && main.session.parts().size() == count + 1 && main.session.musicalTrackCount() == tracks + 1,
                "Registered note Delete preserves parts and tracks");
            require(!main.dispatchCommandKey(juce::KeyPress(juce::KeyPress::backspaceKey), MainComponent::CommandContext::text)
                && !main.dispatchCommandKey(replacement, MainComponent::CommandContext::text),
                "Text-editing context cannot trigger destructive project editing keys");
            {
                const juce::ScopedValueSetter<std::optional<MainComponent::CommandContext>> scope(main.commandContextOverride, MainComponent::CommandContext::notes);
                main.showCommandPalette();
            }
            main.commandPalette->searchField.setText("Copy part", false);
            main.commandPalette->searchField.onTextChange();
            main.commandPalette->chooseSelected();
            require(main.commandPalette->isVisible() && !main.session.canPastePart(), "Unavailable palette command remains non-executable");
            main.commandPalette->searchField.setText("nothing-matches-this", false);
            main.commandPalette->searchField.onTextChange();
            require(main.commandPalette->matches().empty(), "Palette shows no-match state");
            main.commandPalette->chooseSelected();
            require(main.commandPalette->isVisible(), "Return on empty results is safe");
            require(!main.keyPressed(replacement) && !main.roll.onCommandKey(replacement)
                && !main.arrangement.onCommandKey(replacement, true), "Project shortcuts do not leak through the search overlay");
            require(main.commandPalette->keyPressed(juce::KeyPress(juce::KeyPress::tabKey), &main.commandPalette->searchField),
                "Tab stays within command search instead of reaching underlying editing controls");
            require(main.commandPalette->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey), &main.commandPalette->searchField)
                && !main.commandPalette->isVisible(), "Escape closes the palette without running an action");
            main.showCommandPalette();
            main.commandPalette->searchField.setText("part", false);
            main.commandPalette->searchField.onTextChange();
            if (renders != juce::File())
            {
                require(renders.createDirectory().wasOk(), "Create command render directory");
                juce::Component host;
                host.setLookAndFeel(&main.look);
                juce::KeyMappingEditorComponent editor(mappings, true);
                editor.setColours(palette::surface, palette::text);
                host.addAndMakeVisible(editor);
                editor.setSize(720, 520);
                // TreeView lays out its native command rows asynchronously after attachment.
                juce::MessageManager::getInstance()->runDispatchLoopUntil(40);
                for (auto* child : editor.getChildren())
                    if (auto* tree = dynamic_cast<juce::TreeView*>(child))
                        require(tree->getNumRowsInTree() > 40, "Native shortcut editor contains all command rows");
                auto image = editor.createComponentSnapshot(editor.getLocalBounds());
                juce::MemoryOutputStream stream;
                require(juce::PNGImageFormat().writeImageToStream(image, stream)
                    && renders.getChildFile("keyboard.png").replaceWithData(stream.getData(), stream.getDataSize()),
                    "Render full native shortcut editor");
                host.setLookAndFeel(nullptr);
                for (const int width : {1040, 1440})
                {
                    main.setSize(width, 864);
                    auto image = main.createComponentSnapshot(main.getLocalBounds());
                    juce::MemoryOutputStream stream;
                    require(juce::PNGImageFormat().writeImageToStream(image, stream)
                        && renders.getChildFile("palette-" + juce::String(width) + ".png").replaceWithData(stream.getData(), stream.getDataSize()),
                        "Render command palette at supported desktop widths");
                }
            }
            main.dismissCommandPalette();
            require(main.commands.saveMappings().wasOk(), "Save integrated app keybindings");
            const auto beforeTracks = main.session.musicalTrackCount();
            const auto beforeParts = main.session.parts().size();
            require(main.commands.invoke(command::addTrack), "Create an empty track through registry");
            const juce::Point<float> header(20, static_cast<float>(24 + locator::bandHeight + main.session.tempoTrackHeight() + style::trackBandHeight + beforeTracks * 38 + 10));
            const auto time = juce::Time::getCurrentTime();
            timeline->mouseDown(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), header,
                juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 1.0f, 0, 0, 0, 0,
                timeline, timeline, time, header, time, 1, false));
            require(timeline->keyPressed(juce::KeyPress(juce::KeyPress::backspaceKey))
                && main.session.musicalTrackCount() == beforeTracks && main.session.parts().size() == beforeParts,
                "Registered Delete in track-header context removes the empty track, not a part");
        }
        {
            MainComponent restored(directory.getChildFile("CommandApp"));
            require(restored.commands.manager.getKeyMappings()->containsMapping(command::trackHeightIncrease,
                cmdKey('J', juce::ModifierKeys::altModifier)), "Height mapping survives app restart");
            const auto replacement = cmdKey('D', juce::ModifierKeys::shiftModifier);
            require(restored.commands.manager.getKeyMappings()->containsMapping(command::duplicate, replacement)
                && !restored.commands.manager.getKeyMappings()->containsMapping(command::duplicate, cmdKey('D')),
                "App restart restores custom shortcut without reinstating the old default");
            require(restored.session.deleteTracks(restored.session.selectedTrackIdentities()).wasOk(), "Remove final height target");
            // D29: the master survives, so the disabled state is proved with no selected channel.
            restored.session.clearTrackSelection();
            restored.refresh();
            for (int id = command::trackMicro; id <= command::trackHeightDecrease; ++id)
                require(!restored.commands.enabled(id) && !restored.commands.invoke(id),
                    "Height actions unavailable without selected track");
        }
    }
};
}
