#pragma once
#include "RenderUIChecks.h"

namespace composer
{
// D81 in the real window: the six commands (registry, availability, Commands search), the freeze button of headers
// and mixer strips in its four states, the progress card, the locked parts and slots, the freeze point of the
// channel strip, the out-of-date question (Later, Refreeze now) and the missing-file notice on open.
struct FreezeUIChecks
{
    using UI = AudioEditingUIChecks;
    struct PassEffect : HeldNoteInstrument
    {
        explicit PassEffect(int id = 0xD813) : HeldNoteInstrument(true), uid(id) {}
        bool acceptsMidi() const override { return false; }
        void fillInPluginDescription(juce::PluginDescription& d) const override
        {
            HeldNoteInstrument::fillInPluginDescription(d);
            d.name = uid == 0xD813 ? "EQ" : uid == 0xD814 ? "Compressor" : "Hall reverb"; d.isInstrument = false; d.numInputChannels = 2;
            d.fileOrIdentifier = "/test/D81-" + juce::String::toHexString(uid) + ".vst3"; d.uniqueId = uid; d.deprecatedUid = uid;
        }
        const juce::String getName() const override { return uid == 0xD813 ? "EQ" : uid == 0xD814 ? "Compressor" : "Hall reverb"; }
        void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
        int uid;
    };
    static void collect(juce::Component& root, std::vector<style::FreezeButton*>& found)
    {
        for (auto* child : root.getChildren())
        {
            if (auto* button = dynamic_cast<style::FreezeButton*>(child)) found.push_back(button);
            collect(*child, found);
        }
    }
    static std::vector<style::FreezeButton*> shown(juce::Component& root)
    {
        std::vector<style::FreezeButton*> all, visible;
        collect(root, all);
        for (auto* b : all) if (b->isVisible() && b->getParentComponent()->isVisible() && !b->getBounds().isEmpty()) visible.push_back(b);
        return visible;
    }
    static int count(juce::Component& root, bool frozen, bool stale = false)
    {
        int n = 0;
        for (auto* b : shown(root)) if (b->getToggleState() == frozen && b->isStale() == stale && b->isEnabled()) ++n;
        return n;
    }
    static void run(const juce::File& directory, const juce::File& renders)
    {
        const auto sources = directory.getChildFile("FreezeUISources");
        sources.createDirectory();
        MainComponent main(directory.getChildFile("FreezeUI"));
        main.setSize(1400, 900);
        auto& session = main.session;
        auto& engine = *tracktion::Engine::getEngines()[0];
        engine.getPluginManager().createPluginInstance = [](const juce::PluginDescription& d, double, int, juce::String&)
            -> std::unique_ptr<juce::AudioPluginInstance> { return std::make_unique<PassEffect>(d.uniqueId); };
        require(session.newComposition().wasOk(), "D81 UI fixture");
        for (int id : { command::freezeTrack, command::unfreezeTrack, command::toggleFreeze, command::refreezeStale, command::freezePointEarlier, command::freezePointLater })
            require(main.commands.find(id) != nullptr && main.commands.shortcut(id).isEmpty(), "D81 UI: the freeze commands are registered, with no default key");
        require(main.commands.search("freeze").size() >= 5, "D81 UI: Commands search finds the freeze commands");

        const auto track = [&](const juce::String& name, juce::Colour colour) {
            require(session.addAudioTrack().wasOk() && session.renameTrack(session.selectedTrackIdentity(), name).wasOk()
                    && session.setTrackColour(session.selectedTrackIdentity(), colour).wasOk(), "D81 UI: a track");
            const auto t = session.selectedTrackIdentity();
            main.importAudioFiles({ AudioEditingChecks::writeWave(sources.getChildFile(name + ".wav"), 48000, 2, 3.0, 0.3f) }, t, 0);
            UI::settle(main);
            return t;
        };
        const auto violins = track("Violins I", juce::Colour(0xff2e7d6e)), violas = track("Violas", juce::Colour(0xff4a6ba8));
        const auto horns = track("Horns", juce::Colour(0xffa8703a)), cello = track("Solo Cello", juce::Colour(0xffb06a7c));
        require(session.routeToNewBus({ horns }).wasOk(), "D81 UI: Horns through a bus");
        juce::PluginDescription eq, comp, hall;
        PassEffect(0xD813).fillInPluginDescription(eq);
        PassEffect(0xD814).fillInPluginDescription(comp);
        PassEffect(0xD815).fillInPluginDescription(hall);
        require(session.loadEffect(eq, violas).wasOk() && session.loadEffect(comp, violas).wasOk() && session.loadEffect(hall, violas).wasOk(), "D81 UI: three inserts on Violas");
        const auto indexOf = [&](const juce::ValueTree& t) { for (int i = 0; i < session.trackNames().size(); ++i) if (session.trackIdentity(i) == t) return i; return -1; };
        const auto select = [&](std::initializer_list<juce::ValueTree> tracks)
        {
            bool first = true;
            for (const auto& t : tracks) { require(session.selectTrack(indexOf(t), !first), "D81 UI: select a track"); first = false; }
            main.refresh();
        };
        main.refresh();
        UI::pump(50);

        // Live: track headers omit freeze buttons; mixer strips carry them on every part track.
        require(shown(main.arrangement).empty(), "D81 UI: track headers omit freeze buttons");
        main.setMixerOpen(true);
        main.refresh();
        UI::pump(50);
        const int partTracks = count(main.mixer, false);
        require(partTracks >= 4 && count(main.mixer, true) == 0, ("D81 UI: a live freeze button on every part track in mixer: " + juce::String(partTracks)).toRawUTF8());
        // Freeze lines up with arm and monitor, and scrolls and clips with the sections like the EQ curve; without
        // the TRACK row it sits in the fixed bottom beside M.
        {
            const auto sectionsBefore = session.mixerSections();
            session.setMixerSections(ProjectSession::mixerSectionsAll);
            main.refresh();
            UI::pump(50);
            const auto child = [&](const juce::String& title) { return MixerChecks::find<juce::Component>(*main.mixer.stripFor(violins), title); };
            auto* arm = child("Arm");
            auto* freeze = child("Freeze");
            auto* curve = child("EQ curve");
            require(arm != nullptr && freeze != nullptr && curve != nullptr && freeze->getParentComponent() == arm->getParentComponent()
                    && freeze->getY() == arm->getY() && freeze->getHeight() == arm->getHeight(), "D81 UI: freeze lines up with arm and monitor");
            require(curve->getParentComponent() == arm->getParentComponent(), "D139 UI: the EQ curve is clipped with the scrolling sections");
            if (renders != juce::File())
            {
                renders.createDirectory();
                main.setSize(1400, 1300);
                const auto drag = [&](int delta) { main.editorDivider.onDrag(0); main.editorDivider.onDrag(delta); UI::pump(50); };
                drag(-350);
                UI::write(main.createComponentSnapshot(main.getLocalBounds()), renders.getChildFile("mixer-sections-all.png"));
                drag(210); // cuts through the Inserts section
                UI::write(main.createComponentSnapshot(main.getLocalBounds()), renders.getChildFile("mixer-sections-short.png"));
                drag(140);
                main.setSize(1400, 900);
            }
            session.setMixerSections(ProjectSession::mixerSectionsAll & ~ProjectSession::mixerRecord);
            main.refresh();
            UI::pump(50);
            freeze = child("Freeze");
            auto* muteButton = child("Mute");
            require(freeze != nullptr && muteButton != nullptr && freeze->isVisible() && freeze->getParentComponent() == muteButton->getParentComponent()
                    && freeze->getY() == muteButton->getY(), "D81 UI: without the TRACK row, freeze sits beside M");
            session.setMixerSections(sectionsBefore);
            main.refresh();
            UI::pump(50);
        }
        select({ violas });
        require(main.commands.enabled(command::freezeTrack) && main.commands.enabled(command::toggleFreeze) && !main.commands.enabled(command::unfreezeTrack)
                && !main.commands.enabled(command::refreezeStale), "D81 UI: a live track can be frozen, not unfrozen");
        // The freeze point: after the last insert, moved by its commands.
        require(session.freezePoint(violas) == 3 && main.commands.enabled(command::freezePointEarlier) && !main.commands.enabled(command::freezePointLater),
                "D81 UI: the freeze point starts after the last insert");
        const auto pointRow = [&]() -> juce::Component*
        {
            for (auto* child : main.strip.getChildren()) if (child->getTitle() == "Freeze point" && child->isVisible()) return child;
            return nullptr;
        };
        main.refresh();
        UI::pump(50);
        require(pointRow() != nullptr, "D81 UI: the channel strip shows the freeze point row");
        const int rowBefore = pointRow()->getY();
        require(main.commands.invoke(command::freezePointEarlier) && main.commands.invoke(command::freezePointEarlier) && session.freezePoint(violas) == 1,
                "D81 UI: Move Freeze Point Earlier, twice");
        main.refresh();
        UI::pump(50);
        require(pointRow() != nullptr && pointRow()->getY() < rowBefore, "D81 UI: the row moves up in the channel strip when the freeze point moves");
        // The drag itself: dropped below the last insert, the row goes back after it.
        {
            auto* row = pointRow();
            const auto down = juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), { 20.0f, 8.0f }, juce::ModifierKeys::leftButtonModifier, 0.0f,
                                               0.0f, 0.0f, 0.0f, 0.0f, row, row, juce::Time::getCurrentTime(), { 20.0f, 8.0f }, juce::Time::getCurrentTime(), 1, false);
            const auto far = down.withNewPosition(juce::Point<float>(20.0f, 400.0f));
            const auto dragged = juce::MouseEvent(far.source, far.position, far.mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, row, row, far.eventTime, down.position, down.eventTime, 1, true);
            row->mouseDown(down);
            row->mouseDrag(dragged);
            row->mouseUp(dragged);
            UI::pump(80);
            main.refresh();
            UI::pump(50);
            require(session.freezePoint(violas) == 3 && pointRow() != nullptr && pointRow()->getY() == rowBefore,
                    ("D81 UI: dragging the row below the last insert freezes all three: " + juce::String(session.freezePoint(violas))).toRawUTF8());
            require(session.setFreezePoint(violas, 1).wasOk(), "D81 UI: back to one insert");
            main.refresh();
            UI::pump(50);
        }
        if (renders != juce::File())
        {
            renders.createDirectory();
            UI::write(main.strip.createComponentSnapshot(main.strip.getLocalBounds()), renders.getChildFile("freeze-point-live.png"));
        }

        // Freeze two selected tracks from the command: both freeze behind the card, one undo step.
        select({ violas, horns }); // an extended selection is a range: two neighbours
        require(main.commands.invoke(command::toggleFreeze), "D81 UI: Toggle Freeze runs");
        for (int i = 0; i < 1500 && main.rendering; ++i) UI::pump(20);
        UI::pump(50);
        require(session.trackFrozen(violas) && session.trackFrozen(horns) && !session.trackFrozen(violins) && !session.trackFrozen(cello) && main.renderStatus == nullptr,
                "D81 UI: the two selected tracks are frozen and the card is gone");
        require(session.undoDescription() == "Freeze tracks", "D81 UI: one undo step");
        require(count(main.mixer, true) == 2, ("D81 UI: two lit freeze buttons in the mixer: " + juce::String(count(main.mixer, true))).toRawUTF8());
        require(session.insertFrozen(violas, 0) && !session.insertFrozen(violas, 1) && !session.insertFrozen(violas, 2), "D81 UI: one insert is frozen, two stay live");
        select({ violas });
        require(!main.commands.enabled(command::freezeTrack) && main.commands.enabled(command::unfreezeTrack) && !main.commands.enabled(command::freezePointEarlier),
                "D81 UI: a frozen track unfreezes; its freeze point does not move");
        // Locked: a frozen part is not selected, and a click on it changes nothing.
        juce::ValueTree violaPart;
        for (const auto& p : session.parts()) if (session.trackIdentity(p.track) == violas) violaPart = p.identity;
        require(violaPart.isValid() && session.partFrozen(violaPart) && !session.selectPart(violaPart), "D81 UI: a frozen part is not selected");
        require(session.deleteParts({ violaPart }).getErrorMessage() == ProjectSession::frozenMessage, "D81 UI: and says why");

        // Out of date: a tempo change asks once; Later keeps the freeze and marks the buttons.
        require(session.setTempo(session.tempo() + 9.0).wasOk(), "D81 UI: a tempo change");
        main.pollFreezes();
        require(main.freezeNotice != nullptr && main.freezeNotice->content().heading == "2 frozen tracks no longer match the project"
                && main.freezeNotice->content().body.contains("tempo") && main.freezeNotice->content().cancel == "Later"
                && main.freezeNotice->content().secondary == "Unfreeze" && main.freezeNotice->content().primary.startsWith("Refreeze now"),
                "D81 UI: the out-of-date question, Later / Unfreeze / Refreeze now");
        main.refresh();
        UI::pump(50);
        if (renders != juce::File())
        {
            UI::write(main.freezeNotice->createComponentSnapshot(main.freezeNotice->box()), renders.getChildFile("freeze-stale-question.png"));
            select({ violas });
            UI::pump(50);
            UI::write(main.arrangement.createComponentSnapshot(main.arrangement.getLocalBounds().withTrimmedTop(150).withHeight(250).withWidth(1000)), renders.getChildFile("freeze-headers.png"));
            UI::write(main.strip.createComponentSnapshot(main.strip.getLocalBounds()), renders.getChildFile("freeze-point-frozen.png"));
        }
        main.freezeNotice->cancelButton().triggerClick();
        for (int i = 0; i < 100 && main.freezeNotice != nullptr; ++i) UI::pump(20);
        main.pollFreezes();
        require(main.freezeNotice == nullptr && session.trackFrozen(violas) && session.freezeStale(violas), "D81 UI: Later keeps the freeze, asked once");
        main.refresh();
        UI::pump(50);
        require(count(main.mixer, true, true) == 2, "D81 UI: both mixer freeze buttons show the out-of-date mark");
        require(main.commands.enabled(command::refreezeStale) && main.commands.invoke(command::refreezeStale), "D81 UI: Refreeze Stale Tracks runs");
        for (int i = 0; i < 1500 && main.rendering; ++i) UI::pump(20);
        UI::pump(50);
        require(session.trackFrozen(violas) && !session.freezeStale(violas) && !session.freezeStale(horns) && !main.commands.enabled(command::refreezeStale),
                "D81 UI: the freezes are up to date again");

        // Unfreeze from the command; then a save, a lost file and a reopen report the track once.
        select({ horns });
        require(main.commands.invoke(command::unfreezeTrack) && !session.trackFrozen(horns) && session.trackFrozen(violas), "D81 UI: Unfreeze Track");
        const auto document = directory.getChildFile("FreezeUI.composer");
        require(session.save(document).wasOk(), "D81 UI: save");
        for (const auto& f : document.getChildFile("Frozen").findChildFiles(juce::File::findFiles, false, "*.wav")) f.deleteFile();
        require(session.open(document).wasOk(), "D81 UI: reopen without the frozen file");
        main.refresh();
        main.pollFreezes();
        require(main.freezeNotice != nullptr && main.freezeNotice->content().heading == "1 frozen track was unfrozen"
                && main.freezeNotice->content().rows.size() == 1 && main.freezeNotice->content().rows[0][0] == "Violas", "D81 UI: the missing-file notice names the track");
        if (renders != juce::File()) UI::write(main.freezeNotice->createComponentSnapshot(main.freezeNotice->box()), renders.getChildFile("freeze-missing-notice.png"));
        main.freezeNotice->primaryButton().triggerClick();
        for (int i = 0; i < 100 && main.freezeNotice != nullptr; ++i) UI::pump(20);
        require(main.freezeNotice == nullptr, "D81 UI: OK closes it");
        engine.getPluginManager().createPluginInstance = {};
        std::cout << "D81 freeze in the window PASS\n";
    }
};
}
