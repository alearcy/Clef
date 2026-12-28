#pragma once
// D150 in the real window: the commands and menus, the outputs call-out, the mixer's group bar and strips, the
// arrangement's rows, a missing output, the frozen group, the bounce refusal, and the snapshots compared with the
// approved mockup.
#include "ArrangementTimeline.h"
#include "AudioEditingUIChecks.h"
#include "InstrumentOutputsView.h"
#include "MultiOutputInstrument.h"

namespace composer
{
struct InstrumentOutputUIChecks
{
    using UI = AudioEditingUIChecks;
    enum { kontaktID = 0xD153, sineID = 0xD154, smallID = 0xD155 };
    static std::unique_ptr<juce::AudioPluginInstance> make(int id)
    {
        if (id == sineID) return std::make_unique<MultiOutputInstrument>("Sine", id, std::vector<MultiOutputInstrument::Output> { { "Main" } });
        std::vector<MultiOutputInstrument::Output> outputs { { "Main" }, { "Close" }, { "Tree" }, { "Outriggers" } };
        if (id == smallID) return std::make_unique<MultiOutputInstrument>("Small Hall", id, outputs);
        for (const auto& more : std::vector<MultiOutputInstrument::Output> { { "Ambient" }, { "Spot", true }, { "Aux 1" }, { "Aux 2" } }) outputs.push_back(more);
        return std::make_unique<MultiOutputInstrument>("Kontakt 8", id, outputs);
    }
    template <typename Content>
    static Content* openCallout()
    {
        auto& modals = *juce::ModalComponentManager::getInstance();
        for (int i = 0; i < modals.getNumModalComponents(); ++i)
            if (auto* box = modals.getModalComponent(i))
                for (auto* child : box->getChildren()) if (auto* content = dynamic_cast<Content*>(child)) return content;
        return nullptr;
    }
    // A control of a strip by its title, when it is really there.
    static juce::Component* shown(juce::Component& root, const juce::String& title)
    {
        for (auto* child : root.getChildren())
        {
            if (!child->isVisible()) continue;
            if (child->getTitle() == title && !child->getBounds().isEmpty()) return child;
            if (auto* found = shown(*child, title)) return found;
        }
        return nullptr;
    }

    static void run(const juce::File& directory, const juce::File& renders)
    {
        directory.createDirectory();
        style::LookAndFeel look;
        juce::LookAndFeel::setDefaultLookAndFeel(&look);
        struct Reset { ~Reset() { style::setTheme(style::Theme::dark); juce::LookAndFeel::setDefaultLookAndFeel(nullptr); } } reset;
        MainComponent main(directory.getChildFile("Outputs"));
        main.setSize(1500, 1000);
        auto& s = main.session;
        auto& a = main.arrangement;
        auto& mixer = main.mixer;
        auto& engine = *tracktion::Engine::getEngines()[0];
        engine.getPluginManager().createPluginInstance = [](const juce::PluginDescription& d, double, int, juce::String&) { return make(d.uniqueId); };
        juce::PluginDescription kontakt, sine, small;
        make(kontaktID)->fillInPluginDescription(kontakt);
        make(sineID)->fillInPluginDescription(sine);
        make(smallID)->fillInPluginDescription(small);
        require(s.newComposition().wasOk(), "D150 UI: a composition");
        while (s.trackNames().size() < 3) require(s.addTrack().wasOk(), "D150 UI: two tracks"); // the master too
        const auto strings = s.trackIdentity(0), harp = s.trackIdentity(1);
        require(s.renameTrack(strings, "Strings").wasOk() && s.renameTrack(harp, "Harp").wasOk(), "D150 UI: named");
        s.setMixerShown(true);
        main.resized();
        const auto select = [&](const juce::ValueTree& track) { s.selectTrack(UI::indexOf(s, track)); main.refresh(); };
        // JUCE closes a call-out within 200 ms while the test is not the front application, so `still` runs no messages.
        const auto snapshot = [&](const juce::String& name, juce::Component& component, juce::Rectangle<int> area, bool still = false)
        {
            if (renders == juce::File()) return;
            renders.createDirectory();
            for (const auto theme : { style::Theme::dark, style::Theme::light, style::Theme::grey })
            {
                style::setTheme(theme);
                component.sendLookAndFeelChange();
                if (!still) { main.refresh(); UI::pump(20); }
                UI::write(component.createComponentSnapshot(area, true, 2.0f), renders.getChildFile("instrument-outputs-" + name + "-" + style::themeKey(theme) + ".png"));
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
        const auto outputsRow = juce::String::fromUTF8("Instrument Outputs\xe2\x80\xa6");

        // ---- Commands and their availability ----
        for (const int id : { command::instrumentOutputs, command::removeOutputChannel, command::toggleOutputChannels })
            require(main.commands.find(id) != nullptr && main.commands.shortcut(id).isEmpty() && !main.commands.enabled(id), "D150 UI: registered, unbound, unavailable without an instrument");
        require(main.commands.search("output channel").size() >= 2 && main.commands.search("instrument outputs").size() >= 1, "D150 UI: Commands search finds them");
        select(strings);
        require(s.loadInstrument(sine).wasOk(), "D150 UI: an instrument with one output");
        main.refresh();
        require(!main.commands.enabled(command::instrumentOutputs) && labels(a.trackMenu(strings)).contains(outputsRow + " (Sine has a single output) (off)"),
                "D150 UI: one output: unavailable, and the menu says why");
        require(s.loadInstrument(kontakt).wasOk(), "D150 UI: an instrument with eight");
        main.refresh();
        require(main.commands.enabled(command::instrumentOutputs) && !main.commands.enabled(command::toggleOutputChannels) && labels(a.trackMenu(strings)).contains(outputsRow), "D150 UI: available");
        const juce::KeyPress key('o', juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier | juce::ModifierKeys::shiftModifier, 0);
        main.commands.manager.getKeyMappings()->addKeyPress(command::instrumentOutputs, key);

        // ---- The call-out: nothing changes until it closes, then one undo step ----
        const auto close = [](InstrumentOutputsView* view) { view->findParentComponentOfClass<juce::CallOutBox>()->dismiss(); UI::pump(400); };
        require(main.commands.dispatch(key), "D150 UI: an assigned keystroke");
        auto* view = openCallout<InstrumentOutputsView>();
        require(view != nullptr && view->shownOutputs().joinIntoString("|") == "Main (this track)|Close|Tree|Outriggers|Ambient|Spot|Aux 1|Aux 2", "D150 UI: every declared output, in order");
        auto* mainRow = view->rowFor("Main (this track)");
        require(mainRow != nullptr && mainRow->getToggleState() && !mainRow->isEnabled() && mainRow->getTooltip() == "The main output is always the instrument track", "D150 UI: the main output is locked");
        view->setSearch("aux");
        require(view->shownOutputs().size() == 2, "D150 UI: the search");
        view->setSearch("nothing");
        require(view->shownOutputs().isEmpty(), "D150 UI: a search without a match");
        view->setSearch("clo");
        require(view->handleKey(juce::KeyPress(juce::KeyPress::downKey)) && view->handleKey(juce::KeyPress(juce::KeyPress::returnKey)) && view->rowFor("Close")->getToggleState(), "D150 UI: arrows and Return tick a row");
        view->setSearch({});
        for (const auto* name : { "Tree", "Ambient" }) view->rowFor(name)->onClick();
        require(view->chosen().size() == 3 && view->hint() == "3 of 7 extra outputs have a channel. An output without a channel is silent." && s.outputChannels(strings).empty(), "D150 UI: nothing yet");
        snapshot("list", *view->getParentComponent(), view->getParentComponent()->getLocalBounds(), true);
        close(view);
        auto channels = s.outputChannels(strings);
        require(channels.size() == 3 && s.trackName(channels[0]) == "Close" && s.trackName(channels[2]) == "Ambient", "D150 UI: closing makes the channels");
        require(s.undo() && s.outputChannels(strings).empty() && s.instrumentRack(strings).isEmpty() && s.redo() && s.outputChannels(strings).size() == 3, "D150 UI: one undo step, with the rack");
        channels = s.outputChannels(strings);
        select(channels[1]);
        require(main.commands.invoke(command::instrumentOutputs) && (view = openCallout<InstrumentOutputsView>()) != nullptr && view->chosen().size() == 3, "D150 UI: from an output channel too");
        const auto steps = s.canRedo();
        close(view);
        require(s.outputChannels(strings).size() == 3 && s.canRedo() == steps, "D150 UI: closed unchanged, no step");

        // ---- The mixer: bar, strips ----
        select(strings);
        UI::pump(50);
        require(mixer.bankChannels().size() == 5 && mixer.bankChannels()[1] == channels[0] && mixer.bankChannels()[4] == harp, "D150 UI: the channels stand right of their instrument");
        const auto bar = mixer.outputsBarBounds(strings);
        require(bar.getWidth() >= 4 * style::metrics::channelWidth && mixer.outputsBarBounds(harp).isEmpty(), "D150 UI: one bar over the group");
        auto* strip = mixer.stripFor(channels[0]);
        auto* first = mixer.stripFor(strings);
        require(strip != nullptr && shown(*strip, "Arm") == nullptr && shown(*strip, "Monitor") == nullptr && shown(*strip, "Disable") == nullptr
                && shown(*strip, "Freeze") != nullptr && shown(*strip, "Mute") != nullptr && shown(*strip, "Solo") != nullptr, "D150 UI: an output strip's controls");
        require(first != nullptr && shown(*first, "Disable") != nullptr, "D150 UI: the instrument keeps its own");
        snapshot("mixer-open", mixer, mixer.getLocalBounds().withWidth(600));
        select(channels[0]);
        snapshot("strip", main.strip, main.strip.getLocalBounds());
        select(strings);
        const auto clickBar = [&] { mixer.mouseDown(UI::event(mixer.bankContent, mixer.outputsBarBounds(strings).getCentre().toFloat(), juce::ModifierKeys::leftButtonModifier)); UI::pump(30); };
        clickBar();
        require(mixer.bankChannels().size() == 2 && s.outputsCollapsed(strings, true) && !s.outputsCollapsed(strings, false), "D150 UI: the bar closes the mixer's channels only");
        snapshot("mixer-closed", mixer, mixer.getLocalBounds().withWidth(360));
        mixer.setSearchText("tree");
        require(mixer.bankChannels().size() == 1 && mixer.bankChannels()[0] == channels[1], "D150 UI: a search finds a closed channel");
        mixer.setSearchText({});
        clickBar();
        require(mixer.bankChannels().size() == 5, "D150 UI: and opens them again");

        // ---- The arrangement: rows, arrow ----
        auto& timeline = *a.timeline;
        const auto rowOf = [&](const juce::ValueTree& track)
        {
            for (int r = 0; r < static_cast<int>(timeline.rows.size()); ++r)
                if (const auto& row = timeline.rows[static_cast<size_t>(r)]; !row.isFolder && row.laneOf < 0 && s.trackIdentity(row.track) == track) return r;
            return -1;
        };
        const auto header = [&] { return juce::Rectangle<int>(a.viewport.getViewPositionX(), 0, 460, timeline.top(rowOf(harp)) + timeline.height(rowOf(harp)) + 2); };
        const int row = rowOf(strings);
        require(rowOf(channels[0]) == row + 1 && rowOf(channels[2]) == row + 3 && timeline.rows[static_cast<size_t>(row + 1)].depth == timeline.rows[static_cast<size_t>(row)].depth + 1
                && timeline.rows[static_cast<size_t>(row)].outputs == 3 && timeline.outputArrowArea(rowOf(harp)).isEmpty(), "D150 UI: a row per channel, one step in");
        snapshot("rows-open", timeline, header());
        const auto clickArrow = [&]
        {
            const auto at = timeline.outputArrowArea(rowOf(strings)).getCentre();
            timeline.mouseDown(UI::event(timeline, at, juce::ModifierKeys::leftButtonModifier));
            timeline.mouseUp(UI::event(timeline, at, {}));
            main.refresh();
        };
        select(harp);
        clickArrow();
        require(rowOf(channels[0]) < 0 && rowOf(harp) == row + 1 && !s.outputsCollapsed(strings, true) && s.selectedTrackIdentity() == harp, "D150 UI: the arrow closes the arrangement's rows only, and selects nothing");
        snapshot("rows-closed", timeline, header());
        clickArrow();
        require(rowOf(channels[0]) == row + 1, "D150 UI: and opens them");
        select(channels[0]);
        require(main.commands.invoke(command::toggleOutputChannels) && rowOf(channels[0]) < 0 && mixer.bankChannels().size() == 2, "D150 UI: the command closes both");
        require(main.commands.invoke(command::toggleOutputChannels) && rowOf(channels[0]) == row + 1 && mixer.bankChannels().size() == 5, "D150 UI: and opens both");

        // ---- Menus: an output channel follows its instrument, so nothing that would part them ----
        const auto menu = labels(a.trackMenu(channels[0]));
        for (const auto* absent : { "Hide Track", "Pin to Top", "Group in New Folder", "Move to Folder...", "Delete Track", "Disable Track", "Record Enable" })
            require(!menu.contains(absent) && !menu.contains(juce::String(absent) + " (off)"), ("D150 UI: not on an output channel: " + juce::String(absent)).toRawUTF8());
        require(menu.contains("Rename Track") && menu.contains("Track Colour...") && menu.contains(outputsRow) && menu.contains("Hide Output Channels") && menu[menu.size() - 1] == "Remove Output Channel", "D150 UI: an output channel's menu");
        require(main.commands.enabled(command::removeOutputChannel) && main.commands.invoke(command::removeOutputChannel) && s.outputChannels(strings).size() == 2 && s.undo()
                && s.outputChannels(strings).size() == 3, "D150 UI: remove, one undo step");
        channels = s.outputChannels(strings);

        // ---- The rack: Rack Out has an input per channel ----
        select(strings);
        s.setMixerShown(false);
        main.resized();
        main.showView(MainComponent::CentreView::racks);
        main.rackEditor.focusRack(s.instrumentRack(strings));
        UI::pump(50);
        const auto rack = s.rack(s.instrumentRack(strings));
        require(rack.has_value() && rack->nodes.back().inputs.size() == 5 && rack->nodes.back().inputs[1].name == "Audio (Strings)" && rack->nodes.back().inputs[4].name == "Ambient", "D150 UI: Rack Out's inputs");
        snapshot("rack", main.rackEditor, main.rackEditor.getLocalBounds());
        main.showView(MainComponent::CentreView::sequencer);
        s.setMixerShown(true);
        main.resized();

        // ---- Bounce is refused, towards Render ----
        const double beats = 4;
        std::vector<juce::ValueTree> added;
        for (const auto& part : s.parts()) if (s.trackIdentity(part.track) == strings) require(s.deleteParts({ part.identity }).wasOk(), "D150 UI: a clean track");
        require(s.addParts({ { UI::indexOf(s, strings), 0, beats } }).wasOk(), "D150 UI: a part");
        select(strings);
        main.openBounceDialog();
        auto* refusal = openCallout<OutputsBounceView>();
        require(refusal != nullptr && refusal->getTitle().startsWith("Strings has 3 outputs") && main.bounceWindow == nullptr, "D150 UI: the bounce call-out");
        snapshot("bounce", *refusal->getParentComponent(), refusal->getParentComponent()->getLocalBounds(), true);
        bool asked = false;
        refusal->onRender = [&asked] { asked = true; };
        for (auto* child : refusal->getChildren()) if (auto* button = dynamic_cast<juce::TextButton*>(child)) button->onClick();
        UI::pump(400);
        require(asked && openCallout<OutputsBounceView>() == nullptr, "D150 UI: Render... closes it and leads there");

        // ---- Freeze from an output channel: the whole group ----
        {
            RenderStatusView card({ "Strings", "Close", "Tree", "Ambient" }, "FREEZE " + juce::String::fromUTF8("\xc2\xb7") + " RENDERING", "Freezing", "Cancel leaves the instrument and everything it plays live.");
            card.setTogether("Strings and 3 outputs");
            card.setSize(520, 300);
            ProjectSession::RenderProgress progress;
            progress.files = 1; progress.fileProgress = progress.total = 0.62f;
            card.setProgress(progress);
            snapshot("freeze", card, card.getLocalBounds());
        }
        select(channels[1]);
        require(main.commands.enabled(command::toggleFreeze) && main.commands.invoke(command::toggleFreeze), "D150 UI: freeze from an output channel");
        require(s.trackFrozen(strings) && std::all_of(channels.begin(), channels.end(), [&](const auto& c) { return s.trackFrozen(c); }), "D150 UI: the group is frozen");
        main.refresh();
        for (const auto& c : channels)
        {
            auto* button = dynamic_cast<juce::Button*>(shown(*mixer.stripFor(c), "Freeze"));
            require(button != nullptr && button->getToggleState() && button->isEnabled(), "D150 UI: lit on every strip");
        }
        require(!main.commands.enabled(command::instrumentOutputs), "D150 UI: a frozen group keeps its outputs");
        snapshot("mixer-frozen", mixer, mixer.getLocalBounds().withWidth(600));
        s.selectTrack(UI::indexOf(s, strings));
        for (const auto& c : channels) s.selectTrack(UI::indexOf(s, c), true);
        require(main.commands.invoke(command::toggleFreeze) && !s.trackFrozen(strings) && !s.trackFrozen(channels[2]), "D150 UI: unfrozen once, with all of them selected");

        // ---- Another instrument with fewer outputs ----
        select(strings);
        require(s.loadInstrument(small).wasOk(), "D150 UI: another instrument");
        main.refresh();
        require(s.missingOutput(channels[2]) == "No output 5" && s.missingOutput(channels[0]).isEmpty(), "D150 UI: Ambient has no output");
        snapshot("missing-mixer", mixer, mixer.getLocalBounds().withWidth(600));
        snapshot("missing-rows", timeline, header());
        require(main.commands.invoke(command::instrumentOutputs) && (view = openCallout<InstrumentOutputsView>()) != nullptr && view->rowFor("Ambient") != nullptr
                && view->rowFor("Ambient")->getToggleState() && view->rowFor("Ambient")->isEnabled(), "D150 UI: a missing output stays in the list, to remove it");
        view->rowFor("Ambient")->onClick();
        close(view);
        require(s.outputChannels(strings).size() == 2 && s.undo() && s.outputChannels(strings).size() == 3, "D150 UI: removed from the list");
        std::cout << "PASS: D150 instrument outputs in the window\n";
    }
};
}
