#pragma once
#include "MainComponent.h"
#include <iostream>

namespace composer
{
// D56: the mixer bank. Model checks (layout, gang, view state) and the bank in the real window.
// GUI gestures by hand, listening and hardware stay manual evidence.
struct MixerChecks
{
    template <typename Type>
    static Type* find(juce::Component& root, const juce::String& title)
    {
        for (auto* child : root.getChildren())
        {
            if (auto* typed = dynamic_cast<Type*>(child); typed != nullptr && child->getTitle() == title) return typed;
            if (auto* nested = find<Type>(*child, title)) return nested;
        }
        return nullptr;
    }

    // The colour picker of strips and headers: a favourite is previewed exactly, whatever colour was shown.
    static void colourFavourites()
    {
        const juce::Colour teal(0xff2f7d6e), yellow(0xffb3d12f), blue(0xff4a6ba8);
        ColourPicker picker("Tracks", teal, { yellow, blue });
        for (int i : { 0, 1, 0 })
        {
            picker.chooseFavourite(i);
            require(picker.currentColour() == (i == 0 ? yellow : blue), "A favourite colour is selected exactly");
        }
        juce::Colour applied;
        picker.onApply = [&applied](juce::Colour c) { applied = c; };
        find<juce::TextButton>(picker, "Apply tracks colour")->onClick();
        require(applied == yellow, "OK applies the favourite");
    }

    static void layoutAndGang(const juce::File& directory)
    {
        ProjectSession session(directory.getChildFile("MixerLayout"));
        require(session.newComposition().wasOk(), "Mixer fixture");
        for (int i = 0; i < 4; ++i) require(session.addTrack().wasOk(), "Mixer fixture tracks");
        require(session.addFxTrack().wasOk() && session.addBusTrack().wasOk(), "Mixer fixture return and bus");
        const auto a = session.trackIdentity(0), b = session.trackIdentity(1), c = session.trackIdentity(2),
                   d = session.trackIdentity(3), e = session.trackIdentity(4);
        require(session.createFolder("Strings", { b, c }).wasOk() && session.createFolder("Brass", { d }).wasOk(), "Two folders");
        const auto strings = session.trackFolder(b), brass = session.trackFolder(d);
        require(session.convertFolderToBus(brass).wasOk(), "Brass becomes a bus folder");

        auto layout = session.mixerLayout();
        const auto brassBus = session.folder(brass).bus;
        require(layout.bank.size() == 6, "Every musical channel and the bus folder's bus have a bank column");
        require(layout.bank[0].track == a && layout.bank[0].folders.isEmpty(), "A root track has no folder");
        require(layout.bank[1].folders == juce::StringArray { strings } && layout.bank[2].folders == juce::StringArray { strings },
                "Folder members carry their folder");
        require(layout.bank[3].track == brassBus && layout.bank[3].folders == juce::StringArray { brass } && layout.bank[4].track == d,
                "A bus folder's bus leads its members under the folder bar");
        require(!channelColour(session, brassBus).has_value(), "An uncoloured bus folder keeps the bus accent");
        require(session.setFolderColour(brass, juce::Colour(0xffa8703a)).wasOk()
                && channelColour(session, brassBus) == juce::Colour(0xffa8703a), "A bus folder's bus strip takes the folder colour");
        require(channelColour(session, a) == defaultTrackColour, "A default track's strip takes the default track colour");
        require(layout.dock.size() == 3, "Dock: FX return, bus, master");
        require(session.role(layout.dock[0]) == ProjectSession::TrackRole::fx
                && session.role(layout.dock[1]) == ProjectSession::TrackRole::bus
                && layout.dock[2] == session.masterTrackIdentity(), "The dock reads FX returns, buses, master");

        require(session.setTracksHidden({ e }, true).wasOk(), "Hide a channel");
        session.setFolderCollapsed(strings, true);
        require(session.mixerLayout().bank.size() == 5, "The arrangement's collapse never folds the mixer");
        session.setFolderCollapsed(strings, false);
        session.setMixerFolderCollapsed(strings, true);
        session.setMixerFolderCollapsed(brass, true);
        layout = session.mixerLayout();
        require(layout.bank.size() == 3 && !layout.bank[1].track.isValid() && layout.bank[1].folders[0] == strings
                && layout.bank[2].track == brassBus, "A collapsed folder is one placeholder, a collapsed bus folder its bus");
        require(!session.folderCollapsed(strings), "The mixer's collapse never folds the arrangement");
        session.setMixerFolderCollapsed(brass, false);

        // Gang: same offset from each channel's own origin, clamped per channel, one undo step.
        require(session.setTrackGainDb(a, -6.0).wasOk() && session.setTrackGainDb(b, 2.0).wasOk(), "Gang fixture gains");
        session.beginChannelGesture("Gang test");
        const std::vector<std::pair<juce::ValueTree, double>> origins { { a, -6.0 }, { b, 2.0 } };
        require(session.offsetChannels(ProjectSession::ChannelParameter::gain, origins, 3.0).wasOk(), "Gang move up");
        require(session.offsetChannels(ProjectSession::ChannelParameter::gain, origins, 6.0).wasOk(), "Gang move further");
        require(std::abs(session.trackGainDb(a) - 0.0) < 0.01 && std::abs(session.trackGainDb(b) - 6.0) < 0.01,
                "Each fader moves by the same dB, the top one clamps");
        require(session.offsetChannels(ProjectSession::ChannelParameter::gain, origins, 1.0).wasOk(), "Gang back down");
        require(std::abs(session.trackGainDb(b) - 3.0) < 0.01, "A clamped channel keeps its offset within the gesture");
        session.endChannelGesture();
        require(session.undo() && std::abs(session.trackGainDb(a) + 6.0) < 0.01 && std::abs(session.trackGainDb(b) - 2.0) < 0.01,
                "One undo reverts the whole gang gesture");
        require(session.offsetChannels(ProjectSession::ChannelParameter::pan, { { a, 0.9 }, { b, -0.2 } }, 0.3).wasOk()
                && std::abs(session.trackPan(a) - 1.0) < 0.01 && std::abs(session.trackPan(b) - 0.1) < 0.01, "Relative pan clamps");

        // View state: saved with the document, never dirty and never an undo step.
        const auto file = directory.getChildFile("MixerLayout.composer");
        require(session.save(file).wasOk(), "Save the mixer fixture");
        const int sections = ProjectSession::mixerSends | ProjectSession::mixerRecord;
        session.setMixerShown(true);
        session.setMixerSections(sections);
        require(!session.isModified(), "Mixer view state never dirties the document");
        require(session.save(file).wasOk() && session.newComposition().wasOk() && !session.mixerShown()
                && session.mixerSections() == ProjectSession::mixerSectionsDefault, "A new composition starts on the defaults");
        require(session.open(file).wasOk() && session.mixerShown() && session.mixerSections() == sections
                && session.mixerFolderCollapsed(strings) && !session.mixerFolderCollapsed(brass),
                "The mixer tab, its sections and its folder disclosure reopen with the document");
        std::cout << "D56 mixer layout, gang and view state PASS\n";
    }

    static void bankInWindow(const juce::File& directory, const juce::File& renders)
    {
        MainComponent main(directory.getChildFile("MixerUI"));
        main.setSize(1400, 900);
        auto& session = main.session;
        for (int i = 0; i < 5; ++i) require(session.addTrack().wasOk(), "Window fixture tracks");
        require(session.addFxTrack().wasOk(), "Window FX return");
        const auto a = session.trackIdentity(1), b = session.trackIdentity(2), c = session.trackIdentity(3);
        require(session.createFolder("Strings", { a, b }).wasOk(), "Window folder");
        const auto strings = session.trackFolder(a);
        main.refresh();

        // The tab opens without a part and is a registry command.
        require(main.commands.find(command::showMixer) != nullptr && main.commands.shortcut(command::showMixer).isNotEmpty(),
                "Show mixer is registered with a live default binding");
        require(main.commands.invoke(command::showMixer) && main.mixer.isVisible() && !main.roll.isVisible()
                && main.mixerButton.getToggleState(), "The Mixer button's command opens the lower panel on the mixer");
        // The mixer can expand all the way up to the same top edge as Editor and FX Racks (below the timeline header).
        const int savedHeight = main.editorHeight;
        main.editorHeight = 10000;
        main.resized();
        require(main.lowerPanelHeight() == main.lowerMaximum()
                && main.mixer.getY() >= main.arrangement.getY() + main.arrangement.bodyTop(),
                "Mixer expands up to cover the sequencer below the timeline header");
        main.editorHeight = savedHeight;
        main.resized();
        {
            // D93/D100: double-click on empty bank space adds one MIDI track; strips and the dock add none.
            const auto click = [](juce::Component& target, juce::Point<float> point)
            {
                return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point,
                    juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 1.0f, 0, 0, 0, 0,
                    &target, &target, juce::Time::getCurrentTime(), point, juce::Time::getCurrentTime(), 2, false);
            };
            auto& mixer = main.mixer;
            const int before = session.musicalTrackCount();
            auto* last = mixer.stripFor(mixer.bankChannels().back());
            require(last != nullptr && last->getBounds().getRight() < mixer.bankView.getWidth() - 8,
                "The fixture bank leaves empty space to its right");
            mixer.mouseDoubleClick(click(mixer, { static_cast<float>(mixer.bankView.getRight() - 4), 4.0f }));
            require(session.musicalTrackCount() == before + 1
                && trackKind::isMidi(session.selectedTrackIdentity())
                && session.trackName(session.selectedTrackIdentity()).startsWith("Track "),
                "Empty mixer space creates one MIDI track");
            require(session.undo() && session.musicalTrackCount() == before, "The mixer creation undoes");
            main.refresh();
            mixer.mouseDoubleClick(click(*mixer.stripFor(mixer.bankChannels().front()), { 10.0f, 10.0f }));
            if (!mixer.dockChannels().empty()) mixer.mouseDoubleClick(click(*mixer.stripFor(mixer.dockChannels().front()), { 10.0f, 10.0f }));
            mixer.mouseDoubleClick(click(mixer, { static_cast<float>(mixer.getWidth() - 4), 4.0f }));
            require(session.musicalTrackCount() == before, "Strips and the FX/bus dock create nothing");
        }
        int hybrids = 0;
        for (int i = 0; i < session.trackNames().size(); ++i)
            if (session.role(session.trackIdentity(i)) == ProjectSession::TrackRole::hybrid) ++hybrids;
        require(static_cast<int>(main.mixer.bankChannels().size()) == hybrids,
                ("One bank strip per track " + juce::String(main.mixer.bankChannels().size()) + "/" + juce::String(hybrids)).toRawUTF8());
        const auto dock = main.mixer.dockChannels();
        require(dock.size() == 2 && dock.back() == session.masterTrackIdentity(), "The FX return and the master are docked");
        auto* first = main.mixer.stripFor(session.trackIdentity(0));
        auto* master = main.mixer.stripFor(session.masterTrackIdentity());
        require(first != nullptr && first->getWidth() == style::metrics::channelWidth, "Strips are 92 pixels wide");
        require(master->getRight() == main.mixer.getWidth(), "The dock ends at the right edge");
        require(main.mixer.stripFor(session.trackIdentity(5))->getRight() < master->getX(), "The bank never runs under the dock");

        // Sections are registry toggles shared by the whole bank.
        const auto before = session.mixerSections();
        require(main.commands.invoke(command::mixerSectionSends) && session.mixerSections() == (before ^ ProjectSession::mixerSends),
                "A section command toggles that section");
        require(main.commands.invoke(command::mixerSectionSends) && session.mixerSections() == before, "And back");
        session.setMixerSections(ProjectSession::mixerSectionsAll);
        main.refresh();
        main.setSize(1400, 700);
        require(main.mixer.sectionScrollRange() > 0, "A short panel scrolls the sections instead of the fader");
        // A section change rebuilds the strips, so look them up again.
        auto* fader = find<juce::Slider>(*main.mixer.stripFor(session.trackIdentity(0)), "Fader");
        require(fader != nullptr && fader->isVisible() && fader->getHeight() >= 90
                && fader->getParentComponent()->getHeight() >= fader->getBottom(), "The fader stays visible at the bottom");

        // Gang through the real fader: a selected strip moves every selected strip by the same dB.
        require(session.setTrackGainDb(a, -12.0).wasOk() && session.setTrackGainDb(b, -3.0).wasOk(), "Gang fixture");
        require(session.selectTrack(1) && session.selectTrack(2, true) && session.selectedTrackIdentities().size() == 2,
                "Select two strips");
        auto* gangFader = find<juce::Slider>(*main.mixer.stripFor(a), "Fader");
        gangFader->onDragStart();
        gangFader->setValue(-6.0, juce::sendNotificationSync);
        gangFader->onDragEnd();
        require(std::abs(session.trackGainDb(a) + 6.0) < 0.05 && std::abs(session.trackGainDb(b) - 3.0) < 0.05,
                "The other selected fader follows by the same offset");
        require(std::abs(session.trackGainDb(c)) < 0.05, "An unselected channel stays");
        require(session.undo() && std::abs(session.trackGainDb(a) + 12.0) < 0.05 && std::abs(session.trackGainDb(b) + 3.0) < 0.05,
                "The gang drag is one undo step");
        // Undo restores the edit's own selection, so the gang is selected again.
        require(session.selectTrack(1) && session.selectTrack(2, true), "Reselect two strips");
        auto* mute = find<juce::Button>(*main.mixer.stripFor(b), "Mute");
        mute->setToggleState(true, juce::dontSendNotification);
        mute->onClick();
        require(session.trackMuted(a) && session.trackMuted(b) && !session.trackMuted(c), "Mute applies to the selection");

        // Hold and sweep: the mute pressed on c is painted onto the next strip the drag crosses.
        session.selectTrack(3);
        main.mixer.refresh();
        {
            auto* from = find<juce::Button>(*main.mixer.stripFor(c), "Mute");
            auto* to = find<juce::Button>(*main.mixer.stripFor(session.trackIdentity(4)), "Mute");
            const auto event = [&](juce::Point<float> local)
            {
                return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), local,
                    juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 1.0f, 0, 0, 0, 0, from, from,
                    juce::Time::getCurrentTime(), from->getLocalBounds().getCentre().toFloat(), juce::Time::getCurrentTime(), 1, false);
            };
            const bool before = session.trackMuted(c);
            static_cast<juce::Component*>(from)->mouseDown(event(from->getLocalBounds().getCentre().toFloat()));
            static_cast<juce::Component*>(from)->mouseDrag(event(from->getLocalPoint(to, to->getLocalBounds().getCentre()).toFloat()));
            static_cast<juce::Component*>(from)->mouseUp(event(from->getLocalPoint(to, to->getLocalBounds().getCentre()).toFloat()));
            require(session.trackMuted(c) == !before && session.trackMuted(session.trackIdentity(4)) == !before,
                    "Sweeping mute paints the same state across strips");
            require(session.undo() && session.trackMuted(c) == before, "The sweep is one undo step");
        }

        // Tab while renaming a strip commits it and edits the next strip's name; Shift-Tab goes back.
        {
            const auto label = [&](const juce::ValueTree& t) { return find<juce::Label>(*main.mixer.stripFor(t), "Channel name"); };
            const auto first = session.trackIdentity(0);
            label(first)->showEditor();
            label(first)->getCurrentTextEditor()->setText("Flutes");
            label(first)->hideEditor(false);
            main.mixer.renameNext(first, 1);
            require(session.trackName(first) == "Flutes", "Tab commits the rename");
            require(!label(first)->isBeingEdited() && label(a)->isBeingEdited(), "Tab edits the next strip's name");
            label(a)->hideEditor(false);
            main.mixer.renameNext(a, -1);
            require(label(first)->isBeingEdited() && !label(a)->isBeingEdited(), "Shift-Tab edits the previous strip's name");
            label(first)->hideEditor(true);
            main.mixer.renameNext(session.masterTrackIdentity(), 1);
            require(label(first)->isBeingEdited(), "Tab from the last strip wraps to the first");
            label(first)->hideEditor(true);
            require(session.undo() && session.trackName(first) != "Flutes", "The rename is undoable");
            main.mixer.refresh();
        }

        // Cables: a send hangs a red cable to its FX return, a bus output a blue one to the bus.
        const auto fx = session.fxBuses().front();
        require(session.setSend(c, fx.bus, true, -6.0, false).wasOk(), "A send for the cable");
        require(session.addBusTrack().wasOk(), "A bus for the output cable");
        juce::ValueTree bus;
        for (int i = 0; i < session.trackNames().size(); ++i)
            if (session.role(session.trackIdentity(i)) == ProjectSession::TrackRole::bus) bus = session.trackIdentity(i);
        require(session.setTrackOutput(session.trackIdentity(4), bus).wasOk(), "Route a track into the bus");
        main.mixer.refresh();
        {
            auto* tap = find<style::TapButton>(*main.mixer.stripFor(c), "Send to " + fx.name + " placement");
            require(tap != nullptr && !tap->getToggleState(), "A mixer send carries its post-fader glyph");
            tap->onClick();
            require(session.sends(c).front().preFader, "The glyph switches the send to pre-fader");
            main.mixer.refresh();
            auto* power = find<style::PowerButton>(*main.mixer.stripFor(c), "Send to " + fx.name + " power");
            require(power != nullptr && power->getToggleState(), "A mixer send carries its power glyph");
            power->onClick();
            require(!session.sends(c).front().enabled, "The power glyph bypasses the send");
            require(session.setSend(c, fx.bus, true, -6.0, true).wasOk(), "Send back on");
            main.mixer.refresh();
        }
        const auto cables = main.mixer.cables();
        require(cables.size() == 2, ("Two cables " + juce::String(cables.size())).toRawUTF8());
        require(std::count_if(cables.begin(), cables.end(), [](const auto& w) { return w.colour == roleColour(trackRole::Role::fx); }) == 1
                && std::count_if(cables.begin(), cables.end(), [](const auto& w) { return w.colour == roleColour(trackRole::Role::bus); }) == 1,
                "One send cable, one bus cable");
        session.selectTrack(3);
        main.mixer.refresh();
        const auto lit = main.mixer.cables();
        require(lit.back().active && !lit.front().active, "Only the selection's cables are lit, drawn on top");

        // The folder bar collapses the mixer's own folder state, never the arrangement's.
        main.mixer.refresh();
        const auto bar = main.mixer.folderBarBounds(strings);
        require(!bar.isEmpty(), "The folder has a bar above its members");
        juce::Component* content = main.mixer.stripFor(a)->getParentComponent();
        const auto point = bar.getCentre().toFloat();
        const auto press = juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point,
            juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 1.0f, 0, 0, 0, 0,
            content, content, juce::Time::getCurrentTime(), point, juce::Time::getCurrentTime(), 1, false);
        main.mixer.mouseDown(press);
        require(session.mixerFolderCollapsed(strings) && !session.folderCollapsed(strings) && main.mixer.stripFor(a) == nullptr,
                "Clicking the bar collapses the folder in the mixer only");
        session.setMixerFolderCollapsed(strings, false);
        // A collapsed bus folder shows its bus strip, not a placeholder.
        require(session.convertFolderToBus(strings).wasOk(), "Strings becomes a bus folder");
        main.mixer.refresh();
        main.mixer.mouseDown(press);
        require(session.mixerFolderCollapsed(strings) && main.mixer.stripFor(session.folder(strings).bus) != nullptr
                && main.mixer.bankChannels().size() == main.mixer.bank.size(), "A collapsed bus folder keeps its bus strip");
        session.setMixerFolderCollapsed(strings, false);
        require(session.undo(), "Back to a visual folder");
        main.mixer.refresh();
        main.mixer.refresh();

        // Drag to reorder: drop the last channel before the first, one undo step.
        const auto moved = session.trackIdentity(5);
        require(session.role(moved) == ProjectSession::TrackRole::hybrid, "The moved channel is a track");
        main.mixer.dropStrip(moved, content->localPointToGlobal(juce::Point<int> { 4, 100 }));
        require(session.trackIdentity(0) == moved && main.mixer.bankChannels().front() == moved, "Dropping reorders the tracks");
        require(session.undo() && session.trackIdentity(5) == moved, "Reorder is one undo step");

        if (renders != juce::File())
        {
            main.setSize(1400, 900);
            session.setMixerSections(ProjectSession::mixerSectionsDefault | ProjectSession::mixerSends);
            main.refresh();
            renders.createDirectory();
            juce::PNGImageFormat png;
            juce::FileOutputStream stream(renders.getChildFile("d56-mixer.png"));
            stream.setPosition(0); stream.truncate();
            require(png.writeImageToStream(main.createComponentSnapshot(main.getLocalBounds()), stream), "d56-mixer.png");
        }
        if (!session.selectedPart().isValid()) require(session.addPart(0, 0, 8).wasOk(), "A part for the piano-roll tab");
        // D121: the Editor takes the arrangement's area and the Mixer stays open below it.
        require(main.commands.invoke(command::showPianoRoll)
                && main.centreView() == MainComponent::CentreView::editor && main.mixer.isVisible() && session.mixerShown(),
                "The Editor opens above the open mixer");
        {
            // D121: a taller global lane moves the Editor down with the header (composer, 2026-12-12).
            session.setTempoTrackHeight(session.tempoTrackHeight() + 40);
            main.arrangement.refresh();
            juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
            const int under = main.arrangement.getY() + main.arrangement.bodyTop();
            require(main.roll.getY() == under, "D121: the Editor follows the header when a global lane grows");
        }
        {
            // D121: Editor and FX Racks are distinct views, so the switch between them is a view change: the
            // Sequencer's zoom comes back after Sequencer -> Editor -> FX Racks -> Sequencer.
            main.showView(MainComponent::CentreView::sequencer);
            main.arrangement.restoreView(37.0, 0.0);
            main.showView(MainComponent::CentreView::editor);
            const bool fitted = main.arrangement.viewScale() != 37.0;
            main.showView(MainComponent::CentreView::racks);
            main.showView(MainComponent::CentreView::sequencer);
            require(fitted && main.arrangement.viewScale() == 37.0, "D121: the Sequencer's zoom returns when the Editor is left through FX Racks");
        }
        std::cout << "D56 mixer bank in the window PASS\n";
    }

    static void run(const juce::File& directory, const juce::File& renders)
    {
        colourFavourites();
        layoutAndGang(directory);
        bankInWindow(directory, renders);
    }
};
}
