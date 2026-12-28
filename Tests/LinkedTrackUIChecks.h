#pragma once
// D151 in the real window: the commands and menus, the call-out that links a track and changes its channel, the dialog
// that adds linked tracks, the headers, the strip with the instrument's strip beside it, the rack, freeze, bounce and
// audio refusals, a lost instrument, and the snapshots compared with the approved mockup.
#include "InstrumentOutputUIChecks.h"
#include "LinkedTrackViews.h"

namespace composer
{
struct LinkedTrackUIChecks
{
    using UI = AudioEditingUIChecks;
    using Outputs = InstrumentOutputUIChecks;

    static void run(const juce::File& directory, const juce::File& renders)
    {
        directory.createDirectory();
        style::LookAndFeel look;
        juce::LookAndFeel::setDefaultLookAndFeel(&look);
        struct Reset { ~Reset() { style::setTheme(style::Theme::dark); juce::LookAndFeel::setDefaultLookAndFeel(nullptr); } } reset;
        MainComponent main(directory.getChildFile("Linked"));
        main.setSize(1500, 1000);
        auto& s = main.session;
        auto& a = main.arrangement;
        auto& engine = *tracktion::Engine::getEngines()[0];
        engine.getPluginManager().createPluginInstance = [](const juce::PluginDescription& d, double, int, juce::String&) { return Outputs::make(d.uniqueId); };
        juce::PluginDescription kontakt, sine;
        Outputs::make(Outputs::kontaktID)->fillInPluginDescription(kontakt);
        Outputs::make(Outputs::sineID)->fillInPluginDescription(sine);
        require(s.newComposition().wasOk(), "D151 UI: a composition");
        while (s.trackNames().size() < 6) require(s.addTrack().wasOk(), "D151 UI: five tracks"); // the master too
        std::vector<juce::ValueTree> tracks;
        const char* names[] { "Strings", "Violins I", "Violins II", "Violas", "Harp" };
        for (int i = 0; i < 5; ++i)
        {
            tracks.push_back(s.trackIdentity(i));
            require(s.renameTrack(tracks.back(), names[i]).wasOk(), "D151 UI: named");
        }
        const auto strings = tracks[0], violins1 = tracks[1], violins2 = tracks[2], violas = tracks[3], harp = tracks[4];
        main.setInspectorVisible(true);
        const auto select = [&](const juce::ValueTree& track) { s.selectTrack(UI::indexOf(s, track)); main.refresh(); };
        const auto snapshot = [&](const juce::String& name, juce::Component& component, juce::Rectangle<int> area, bool still = false)
        {
            if (renders == juce::File()) return;
            renders.createDirectory();
            for (const auto theme : { style::Theme::dark, style::Theme::light, style::Theme::grey })
            {
                style::setTheme(theme);
                component.sendLookAndFeelChange();
                if (!still) { main.refresh(); UI::pump(20); }
                UI::write(component.createComponentSnapshot(area, true, 2.0f), renders.getChildFile("linked-tracks-" + name + "-" + style::themeKey(theme) + ".png"));
            }
            style::setTheme(style::Theme::dark);
            component.sendLookAndFeelChange();
            main.refresh();
        };
        const auto labels = [](const juce::PopupMenu& menu)
        {
            juce::StringArray result;
            for (juce::PopupMenu::MenuItemIterator it(menu, true); it.next();) result.add(it.getItem().text + (it.getItem().isEnabled ? "" : " (off)"));
            return result;
        };
        const auto dots = [](const char* text) { return juce::String(text) + juce::String::fromUTF8("\xe2\x80\xa6"); };
        const auto play = dots("Play Another Track's Instrument"), addLinked = dots("Add Linked MIDI Tracks"), setChannel = dots("Set Linked MIDI Channel");
        const auto invoke = [&](int id) { return main.commands.enabled(id) && main.commands.invoke(id); };

        // ---- Commands and their availability ----
        for (const int id : { command::linkInstrument, command::addLinkedTracks, command::linkedChannel, command::unlinkInstrument })
            require(main.commands.find(id) != nullptr && main.commands.shortcut(id).isEmpty(), "D151 UI: registered, unbound");
        require(main.commands.search("another track's instrument").size() >= 1 && main.commands.search("linked midi").size() >= 2 && main.commands.search("unlink instrument").size() >= 1, "D151 UI: Commands search finds them");
        select(strings);
        require(!main.commands.enabled(command::addLinkedTracks) && labels(a.trackMenu(strings)).contains(addLinked + " (Load an instrument first) (off)"), "D151 UI: no instrument: unavailable, and the menu says why");
        require(s.loadInstrument(kontakt).wasOk(), "D151 UI: an instrument on Strings");
        select(harp);
        require(s.loadInstrument(sine).wasOk(), "D151 UI: another on Harp");
        for (const auto& part : s.parts()) require(s.deleteParts({ part.identity }).wasOk(), "D151 UI: no part takes a channel");
        select(violas);
        require(main.commands.enabled(command::linkInstrument) && !main.commands.enabled(command::linkedChannel) && !main.commands.enabled(command::unlinkInstrument), "D151 UI: an ordinary track can be linked");
        const juce::KeyPress key('l', juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier | juce::ModifierKeys::shiftModifier, 0);
        main.commands.manager.getKeyMappings()->addKeyPress(command::linkInstrument, key);

        // ---- The call-out: nothing changes until Link, then one undo step ----
        const auto finish = [] { UI::pump(400); };
        require(main.commands.dispatch(key), "D151 UI: an assigned keystroke");
        auto* view = Outputs::openCallout<LinkInstrumentView>();
        require(view != nullptr && view->shown().joinIntoString("|") == "Strings, Kontakt 8|Harp, Sine" && view->chosenChannel() == 1, "D151 UI: the instruments of the other tracks, the first free channel");
        view->setSearch("kon");
        require(view->shown().size() == 1, "D151 UI: the search");
        view->setSearch("nothing");
        require(view->shown().isEmpty(), "D151 UI: a search without a match");
        view->setSearch({});
        require(view->handleKey(juce::KeyPress(juce::KeyPress::downKey)) && view->hint().endsWith("Use the same channel inside Sine.") && view->handleKey(juce::KeyPress(juce::KeyPress::upKey)), "D151 UI: arrows choose the instrument");
        view->channelCell(3).onClick();
        require(view->hint() == "Channel 3 is free. Use the same channel inside Kontakt 8." && !s.isLinkedTrack(violas), "D151 UI: nothing yet");
        view->linkButton().onClick();
        finish();
        require(s.trackLink(violas) && s.trackLink(violas)->channel == 3 && s.trackLink(violas)->track == strings, "D151 UI: Link links");
        require(s.undo() && !s.isLinkedTrack(violas) && s.redo() && s.isLinkedTrack(violas), "D151 UI: one undo step");
        for (const auto& [track, name] : { std::pair { violins1, "Violins I" }, std::pair { violins2, "Violins II" } })
        {
            select(track);
            require(invoke(command::linkInstrument) && (view = Outputs::openCallout<LinkInstrumentView>()) != nullptr && view->handleKey(juce::KeyPress(juce::KeyPress::returnKey)), name);
            finish();
        }
        require(s.trackLink(violins1)->channel == 1 && s.trackLink(violins2)->channel == 2, "D151 UI: each takes the first free channel");

        // ---- Another channel, shared with a second track ----
        select(violas);
        require(invoke(command::linkedChannel) && (view = Outputs::openCallout<LinkInstrumentView>()) != nullptr && view->chosenChannel() == 3, "D151 UI: the same call-out, on its channel");
        view->channelCell(2).onClick();
        require(view->hint() == "Channel 2 is also played by Violins II. Their notes and controllers add up."
                && view->channelCell(2).getTooltip() == "Channel 2, played by Violins II" && view->channelCell(5).getTooltip() == "Channel 5, free", "D151 UI: a shared channel says so");
        snapshot("callout", *view->getParentComponent(), view->getParentComponent()->getLocalBounds(), true);
        view->findParentComponentOfClass<juce::CallOutBox>()->dismiss();
        finish();
        require(s.trackLink(violas)->channel == 3, "D151 UI: closed without Link, nothing changes");

        // ---- Tracks added from the instrument's side ----
        select(strings);
        require(invoke(command::addLinkedTracks), "D151 UI: the dialog");
        auto* dialog = style::Dialog::frontmost();
        require(dialog != nullptr && dialog->button(1) != nullptr, "D151 UI: is open");
        auto* counter = dynamic_cast<LinkedCountView*>(dialog->options().content.get());
        require(counter != nullptr && counter->tracks() == 4 && counter->note() == "Channels 4 to 7. 13 channels are free." && dialog->button(1)->getButtonText() == juce::String::fromUTF8("Add 4 tracks \xe2\x86\xa9"), "D151 UI: four are proposed");
        snapshot("dialog", *dialog, dialog->box().expanded(16), true);
        counter->setTracks(99);
        require(counter->tracks() == 13, "D151 UI: no more than the free channels");
        counter->setTracks(1);
        require(counter->note() == "Channel 4. 13 channels are free." && dialog->button(1)->getButtonText() == juce::String::fromUTF8("Add 1 track \xe2\x86\xa9"), "D151 UI: one");
        const int before = s.trackNames().size();
        dialog->answer(1);
        UI::pump(50);
        require(s.trackNames().size() == before + 1 && s.linkedTracks(strings).size() == 4, "D151 UI: a linked track is added");
        juce::ValueTree cellos;
        for (const auto& track : s.linkedTracks(strings)) if (s.trackLink(track)->channel == 4) cellos = track;
        require(cellos.isValid() && s.renameTrack(cellos, "Cellos").wasOk(), "D151 UI: on the next channel");

        // ---- Menus ----
        select(violas);
        const auto menu = labels(a.trackMenu(violas));
        require(menu.contains(play) && menu.contains(setChannel) && menu.contains("Unlink Instrument") && !menu.joinIntoString("|").contains(addLinked), "D151 UI: a linked track's menu");
        for (const auto* absent : { "Audio Effects...", "Sends...", "Route to New Bus", "Send to New FX Track", "Audio Interface Output..." })
            require(!menu.contains(absent) && !menu.contains(juce::String(absent) + " (off)"), ("D151 UI: not on a linked track: " + juce::String(absent)).toRawUTF8());
        for (const int id : { command::trackEffect, command::trackSends, command::trackBusOutput, command::trackOutput, command::routeSelectionToNewBus, command::sendSelectionToNewFx,
                              command::newInstrumentRack, command::automationAddParameter, command::resampleSelected, command::instrumentOutputs, command::addLinkedTracks })
            require(!main.commands.enabled(id), ("D151 UI: unavailable on a linked track: " + main.commands.find(id)->name).toRawUTF8());
        require(main.commands.enabled(command::instrumentEditor), "D151 UI: its instrument's window opens from here");
        require(labels(a.trackMenu(strings)).contains(addLinked), "D151 UI: and the instrument track adds more");

        // ---- The arrangement ----
        std::vector<ProjectSession::PartSpec> places;
        for (const auto& [track, start, length] : { std::tuple { violins1, 0.0, 8.0 }, std::tuple { violins2, 4.0, 8.0 }, std::tuple { violas, 0.0, 12.0 }, std::tuple { cellos, 4.0, 8.0 } })
            places.push_back({ UI::indexOf(s, track), start, length });
        require(s.addParts(places).wasOk(), "D151 UI: parts");
        s.clearPartSelection();
        select(violas);
        auto& timeline = *a.timeline;
        const auto rowOf = [&](const juce::ValueTree& track)
        {
            for (int r = 0; r < static_cast<int>(timeline.rows.size()); ++r)
                if (const auto& row = timeline.rows[static_cast<size_t>(r)]; !row.isFolder && row.laneOf < 0 && s.trackIdentity(row.track) == track) return r;
            return -1;
        };
        a.setTrackColumnWidth(380);
        main.refresh();
        const auto view900 = [&] { return juce::Rectangle<int>(a.viewport.getViewPositionX(), 0, 900, timeline.top(rowOf(harp)) + timeline.height(rowOf(harp)) + 2); };
        const auto meterOf = [&](const juce::ValueTree& track) { for (auto& c : timeline.controls) if (c->target == track) return c->meter.isVisible(); return false; };
        require(meterOf(strings) && !meterOf(violas), "D151 UI: the level is shown where the sound is");
        snapshot("rows", timeline, view900());
        require(s.setTrackState({ strings }, false, true).wasOk() && s.trackLink(violas)->silence == "Strings muted" && !s.trackMuted(violas), "D151 UI: muted by its instrument, its own M stays off");
        main.refresh();
        snapshot("muted", timeline, view900());
        require(s.setTrackState({ strings }, false, false).wasOk() && s.setTrackState({ violas }, true, true).wasOk() && s.trackLink(cellos)->waiting && !s.trackLink(violas)->waiting, "D151 UI: a solo");
        main.refresh();
        snapshot("soloed", timeline, view900());
        require(s.setTrackState({ violas }, true, false).wasOk() && !s.trackLink(cellos)->waiting, "D151 UI: and out of it");

        // ---- The channel strip, with the instrument's beside it ----
        select(violas);
        UI::pump(50);
        require(Outputs::shown(main.strip, "Linked instrument: Kontakt 8 on Strings") != nullptr && Outputs::shown(main.strip, "Linked MIDI channel: 3") != nullptr
                && main.strip.sectionTitles().joinIntoString("|") == "Track|Input|Inserts|Output", "D151 UI: only what concerns MIDI");
        require(main.secondChannel() == strings && main.secondStrip.channel() == strings, "D151 UI: the instrument's track beside it");
        snapshot("strip", main.strip, main.strip.getLocalBounds());

        // ---- No strip in the mixer, whatever is selected ----
        s.setMixerShown(true);
        main.resized();
        select(violas);
        UI::pump(50);
        require(main.mixer.stripFor(strings) != nullptr && main.mixer.stripFor(harp) != nullptr && main.mixer.stripFor(violas) == nullptr && main.mixer.stripFor(cellos) == nullptr, "D151 UI: the mixer has the instruments only");
        s.setMixerShown(false);
        main.resized();

        // ---- The rack around the link ----
        main.showView(MainComponent::CentreView::racks);
        require(invoke(command::newRack), "D151 UI: a rack for its MIDI nodes");
        const auto rackID = s.instrumentRack(violas);
        require(rackID.isNotEmpty() && s.trackLink(violas)->channel == 3 && !main.rackEditor.canAddRack(), "D151 UI: around the link, and only one");
        require(s.addRackNode(rackID, rackNode::articulationType, { 0.3f, 0.4f }).wasOk(), "D151 UI: an articulation split");
        main.refresh();
        main.rackEditor.focusRack(rackID);
        UI::pump(50);
        const auto rack = s.rack(rackID);
        const auto node = std::find_if(rack->nodes.begin(), rack->nodes.end(), [](const auto& n) { return n.type == rackNode::linkType; });
        require(node != rack->nodes.end() && node->name == "Strings" && node->caption == "Kontakt 8" && rack->nodes.front().outputs[0].name.endsWith("Ch 3") && rack->nodes.back().caption == "No sound here", "D151 UI: the link's node");
        snapshot("rack", main.rackEditor, main.rackEditor.getLocalBounds());
        require(s.undo() && s.undo() && s.instrumentRack(violas).isEmpty() && s.isLinkedTrack(violas), "D151 UI: undone");
        main.showView(MainComponent::CentreView::sequencer);

        // ---- Bounce points to Render ----
        select(violas);
        main.openBounceDialog();
        auto* refusal = Outputs::openCallout<OutputsBounceView>();
        require(refusal != nullptr && refusal->getText() == "Violas plays the instrument of Strings. Its sound comes out of Strings. To print Violas alone, mute the other tracks that play Strings, then render its stems.", "D151 UI: the bounce call-out");
        snapshot("bounce", *refusal->getParentComponent(), refusal->getParentComponent()->getLocalBounds(), true);
        refusal->findParentComponentOfClass<juce::CallOutBox>()->dismiss();
        finish();

        // ---- Freeze from a linked track: the whole group ----
        require(main.freezeOwner(violas) == strings && main.freezeGroupText(strings) == "Strings and 4 linked tracks", "D151 UI: the freeze card names the group");
        {
            RenderStatusView card({ "Strings" }, "FREEZE " + juce::String::fromUTF8("\xc2\xb7") + " RENDERING", "Freezing", "Cancel leaves the instrument and everything it plays live.");
            card.setTogether(main.freezeGroupText(strings));
            card.setSize(520, 240);
            ProjectSession::RenderProgress progress;
            progress.files = 1; progress.fileProgress = progress.total = 0.62f;
            card.setProgress(progress);
            snapshot("freeze", card, card.getLocalBounds());
        }
        require(invoke(command::toggleFreeze) && s.trackFrozen(strings) && s.trackFrozen(violas) && s.trackFrozen(cellos), "D151 UI: the group is frozen");
        main.refresh();
        require(!main.commands.enabled(command::linkInstrument) && !main.commands.enabled(command::unlinkInstrument) && !main.commands.enabled(command::linkedChannel), "D151 UI: a frozen group keeps its links");
        snapshot("strip-frozen", main.strip, main.strip.getLocalBounds());
        require(invoke(command::toggleFreeze) && !s.trackFrozen(strings) && !s.trackFrozen(cellos), "D151 UI: unfrozen from it too");

        // ---- The instrument goes ----
        require(s.deleteTracks({ strings }).wasOk(), "D151 UI: its track is deleted");
        select(violas);
        const auto lost = s.trackLink(violas);
        require(lost && lost->problem == "Strings no longer exists. Choose another instrument." && lost->label() == juce::String::fromUTF8("No instrument \xc2\xb7 Ch 3") && !main.secondChannel().isValid(), "D151 UI: the link says so");
        require(!main.commands.enabled(command::toggleFreeze) && main.commands.enabled(command::unlinkInstrument) && labels(a.trackMenu(violas)).contains(play), "D151 UI: another can be chosen");
        snapshot("lost", timeline, view900());
        snapshot("strip-lost", main.strip, main.strip.getLocalBounds());
        require(s.undo() && s.trackLink(violas)->problem.isEmpty(), "D151 UI: undo brings it back");

        // ---- Unlink ----
        select(violas);
        require(invoke(command::unlinkInstrument) && !s.isLinkedTrack(violas) && main.commands.enabled(command::trackEffect), "D151 UI: unlinked, its audio path is back");
        require(Outputs::shown(main.strip, "FX 1: Choose instrument...") != nullptr && main.strip.sectionTitles().contains("Trim"), "D151 UI: and its strip");
        std::cout << "PASS: D151 linked tracks in the window\n";
    }
};
}
