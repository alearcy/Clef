#pragma once
#include "AudioQuantiseChecks.h"
#include "AudioEditorDrawer.h"
#include "StretchUIChecks.h"

namespace composer
{
// D73 in the real window: Open part and Toggle editor show the audio editor for a plain audio part; detection on
// first show; the transient band (click adds, Delete removes the selection); a double-click adds a warp marker;
// the drawer's preview, Cancel and Apply; a group with its guide; the part menu rows, Commands search and the
// default bindings; and the real-component snapshots compared with the approved D73 boards.
struct AudioQuantiseUIChecks
{
    using UI = AudioEditingUIChecks;
    // A button's click is posted: deliver it.
    static void click(juce::Button& button)
    {
        button.triggerClick();
        juce::MessageManager::getInstance()->runDispatchLoopUntil(30);
    }

    static void run(const juce::File& directory, const juce::File& renders)
    {
        const auto sources = directory.getChildFile("QuantiseUISources");
        sources.createDirectory();
        std::vector<double> hits;
        const std::vector<int> steps { 0, 3, 6, 8, 10, 12, 14, 16, 19, 22, 24, 26, 28, 30 };
        const std::vector<double> offsets { 0.0, 0.012, -0.009, 0.006, -0.014, 0.01, -0.005, 0.004, 0.013, -0.011, 0.007, -0.015, 0.005, -0.007 };
        for (size_t i = 0; i < steps.size(); ++i) hits.push_back(0.25 + steps[i] * 0.125 + offsets[i]);
        const auto taiko = AudioQuantiseChecks::writeBursts(sources.getChildFile("Taiko take 2.wav"), 4.5, hits);
        const auto room = AudioQuantiseChecks::writeBursts(sources.getChildFile("Room take 2.wav"), 4.5, hits);

        MainComponent main(directory.getChildFile("QuantiseUI"));
        main.setSize(1440, 900);
        auto& session = main.session;
        require(session.newComposition().wasOk() && session.setTempo(120).wasOk(), "D73 UI fixture");
        const auto add = [&](const juce::String& name, juce::Colour colour)
        {
            require(session.addAudioTrack().wasOk() && session.renameTrack(session.selectedTrackIdentity(), name).wasOk()
                    && session.setTrackColour(session.selectedTrackIdentity(), colour).wasOk(), "D73 UI: a track");
            return session.selectedTrackIdentity();
        };
        const auto taikoTrack = add("Taiko", juce::Colour(0xffa8703a));
        main.importAudioFiles({ taiko }, taikoTrack, 0);
        UI::settle(main);
        const auto part = AudioEditingChecks::audioParts(session).front().identity;

        // ---- Open part shows the audio editor ----
        require(session.selectPart(part), "D73 UI: select the audio part");
        main.refresh();
        require(main.commands.enabled(command::openPart) && main.commands.invoke(command::openPart) && main.audioEditorShown()
                && main.audioPanel.isVisible() && main.audioPanel.shownParts() == std::vector<juce::ValueTree> { part }, "D73 UI: Open part shows the audio editor");
        // Feedback 6: a part starts with no markers; Quantize waits for them; Find markers detects.
        require(!session.detectingTransients(part) && session.transients(part).empty() && !main.audioPanel.drawer->hasMarkers
                && !main.audioPanel.drawer->applyButton.isEnabled() && !main.commands.enabled(command::sliceAtAudioMarkers),
                "D73 UI: no markers before Find markers, Quantize dimmed");
        require(main.commands.enabled(command::findAudioMarkers), "D73 UI: Find markers is available");
        main.audioPanel.drawer->findButton.onClick();
        // The message loop collects the detection and has not run since the click, so it is still on: its sweep bar shows the moving light.
        {
            require(session.detectingTransients(part), "D73 UI: the detection runs");
            const auto foot = main.audioPanel.bandBounds().removeFromBottom(3);
            const auto lit = [&]
            {
                const auto shot = main.audioPanel.createComponentSnapshot(foot, true, 1.0f);
                int bright = 0; // the playhead and the lines of the ruler are a few pixels, the light is a wide band
                for (int x = 0; x < shot.getWidth(); ++x) bright += shot.getPixelAt(x, 1).getBrightness() > palette::field.getBrightness() + 0.2f;
                return bright > shot.getWidth() / 20;
            };
            bool seen = lit();
            for (int i = 0; i < 20 && !seen; ++i) { juce::Thread::sleep(80); seen = lit(); }
            require(seen, "D73 UI: the sweep bar moves while the markers are found");
        }
        AudioQuantiseChecks::pumpUntil([&] { return !session.detectingTransients(part); }, "D73 UI: Find markers detects the transients");
        main.refresh();
        require(session.transients(part).size() == hits.size() && main.audioPanel.lanes[0].points.size() == hits.size()
                && main.audioPanel.drawer->hasMarkers && main.audioPanel.drawer->applyButton.isEnabled(),
                "D73 UI: every attack is found, one marker each, Quantize enabled");
        {
            // Composer, 2026-11-16: a drawer taller than the panel scrolls, so Apply is always reachable.
            auto& d = *main.audioPanel.drawer;
            const auto bounds = d.getBounds();
            d.setBounds(bounds.withHeight(300));
            require(d.bar.isVisible() && d.applyButton.getBottom() > d.getHeight(), "D73 UI: a short drawer overflows, with a scroll bar");
            d.mouseWheelMove(UI::event(d, { 100.0f, 150.0f }, {}), juce::MouseWheelDetails { 0.0f, -2.0f, false, false, false });
            require(d.applyButton.getBottom() <= d.getHeight() && d.applyButton.getY() >= 0 && d.findButton.getBottom() < 0,
                    "D73 UI: the wheel scrolls the drawer down to Apply");
            d.setBounds(bounds);
            main.audioPanel.resized();
            // D75's Stretch section makes the drawer taller than this window's panel: the wheel goes back to the top.
            d.mouseWheelMove(UI::event(d, { 100.0f, 150.0f }, {}), juce::MouseWheelDetails { 0.0f, 4.0f, false, false, false });
            require(d.findButton.getY() > 0 || !d.bar.isVisible(), "D73 UI: tall again, the drawer scrolls back to Find");
        }
        require(main.commands.invoke(command::toggleEditor) && !main.audioEditorShown(), "D73 UI: Toggle editor hides it");
        require(main.commands.invoke(command::toggleEditor) && main.audioEditorShown(), "D73 UI: and shows it again");
        auto& panel = main.audioPanel;
        panel.resized();

        // ---- The transient band: a click adds, Delete removes the selection ----
        const auto band = panel.bandBounds().toFloat();
        const auto emptyX = panel.xOf(4.3);
        panel.mouseDown(UI::event(panel, { emptyX, band.getCentreY() }, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
        panel.mouseUp(UI::event(panel, { emptyX, band.getCentreY() }, {}));
        require(session.transients(part).size() == hits.size() + 1 && session.transients(part).back().hand, "D73 UI: a click in the band adds a hand transient");
        panel.mouseDown(UI::event(panel, { emptyX, band.getCentreY() }, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
        panel.mouseUp(UI::event(panel, { emptyX, band.getCentreY() }, {}));
        require(panel.hasSelection() && main.commands.enabled(command::deleteAudioMarkers), "D73 UI: a click on a tick selects it");
        require(panel.keyPressed(juce::KeyPress(juce::KeyPress::backspaceKey)) && session.transients(part).size() == hits.size(), "D73 UI: Delete removes it");

        // ---- A double-click in the waveform adds a marker (a transient) ----
        const auto lane = panel.laneBounds(0).toFloat();
        panel.mouseDoubleClick(UI::event(panel, { emptyX, lane.getCentreY() }, juce::ModifierKeys(juce::ModifierKeys::altModifier | juce::ModifierKeys::leftButtonModifier), 2));
        require(session.transients(part).size() == hits.size() + 1 && panel.lanes[0].points.size() == hits.size() + 1 && !session.isWarped(part),
                "D73 UI: a double-click adds a marker that pulls nothing");
        require(session.undo() && session.transients(part).size() == hits.size(), "D73 UI: one undo step");
        main.refresh();

        // ---- The drawer: a change previews, Cancel restores, Apply commits ----
        auto& drawer = *panel.drawer;
        drawer.gridBox.setSelectedId(4, juce::sendNotificationSync); // 1/8
        require(session.audioQuantisePreviewing() && session.isWarped(part) && drawer.previewing && drawer.cancelButton.isVisible(),
                "D73 UI: a grid change starts a Warp preview");
        if (renders != juce::File())
        {
            main.refresh();
            AudioQuantiseChecks::pumpUntil([&] { return panel.thumbnailsReady() && !session.audioPart(part)->warpPending; }, "D73 UI: waveform and warp ready");
            main.refresh();
            UI::write(panel.createComponentSnapshot(panel.getLocalBounds()), renders.getChildFile("audio-editor.png"));
        }
        click(drawer.cancelButton);
        UI::settle(main);
        require(!session.audioQuantisePreviewing() && !session.isWarped(part), "D73 UI: Cancel restores the part");
        drawer.strength.setValue(80, juce::sendNotificationSync);
        require(session.audioQuantisePreviewing(), "D73 UI: Strength previews");
        {
            // Composer, 2026-11-15: a transient moved during a preview keeps the preview (recomputed), and the
            // move is its own undo step, under the preview.
            const auto list = session.transients(part);
            const auto from = list[2].seconds;
            const auto x = panel.xOf(session.audioPart(part)->startSeconds + session.partSecondsOf(part, from));
            panel.mouseDown(UI::event(panel, { x, band.getCentreY() }, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
            panel.mouseDrag(UI::event(panel, { x + 12.0f, band.getCentreY() }, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
            panel.mouseUp(UI::event(panel, { x + 12.0f, band.getCentreY() }, {}));
            const auto moved = session.transients(part);
            require(session.audioQuantisePreviewing() && session.isWarped(part)
                    && std::none_of(moved.begin(), moved.end(), [from](const auto& t) { return std::abs(t.seconds - from) < 0.001; }),
                    "D73 UI: moving a transient during a preview moves it and keeps the preview");
        }
        // The rulers locate the playhead.
        {
            const auto rulerY = static_cast<float>(panel.timeline().getY() + 10);
            const auto x = panel.xOf(2.0);
            panel.mouseDown(UI::event(panel, { x, rulerY }, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
            panel.mouseUp(UI::event(panel, { x, rulerY }, {}));
            require(std::abs(session.secondsAtBeat(session.positionInBeats()) - 2.0) < 0.01, "D73 UI: a click on the rulers moves the playhead there");
        }
        require(main.commands.invoke(command::quantizeAudio) && !session.audioQuantisePreviewing() && session.isWarped(part),
                "D73 UI: Quantize audio applies the preview");
        require(session.undo() && !session.isWarped(part) && session.undo(), "D73 UI: the applied preview, then the transient move, undo apart");
        drawer.strength.setValue(100, juce::dontSendNotification);
        drawer.settings.strength = 1;

        // ---- A group: two parts, the guide in its lane, Slice ----
        const auto roomTrack = add("Room", juce::Colour(0xff6e9ab8));
        main.importAudioFiles({ room }, roomTrack, 0);
        UI::settle(main);
        const auto roomPart = AudioEditingChecks::audioParts(session).back().identity;
        {
            // D121: in the Editor, selecting an audio-only track opens its parts in the audio editor.
            const auto indexOf = [&](const juce::ValueTree& track)
            { for (int i = 0; i < session.musicalTrackCount(); ++i) if (session.trackIdentity(i) == track) return i; return -1; };
            for (const auto& [track, expected] : { std::pair(roomTrack, roomPart), std::pair(taikoTrack, part) })
            {
                require(session.selectTrack(indexOf(track)), "D121: select an audio track");
                main.followTrackSelection();
                main.refresh();
                require(main.audioEditorShown() && main.audioPanel.shownParts() == std::vector<juce::ValueTree> { expected },
                        "D121: the audio editor follows the selected track");
            }
            // D121: a hybrid track (MIDI and audio parts) opens its MIDI first; MIDI | AUDIO switches.
            require(session.addTrack().wasOk(), "D121: a MIDI track");
            const auto hybrid = session.selectedTrackIdentity();
            const int hybridIndex = indexOf(hybrid);
            require(session.addPart(hybridIndex, 12, 4).wasOk(), "D121: its MIDI part");
            main.importAudioFiles({ room }, hybrid, 0);
            UI::settle(main);
            juce::ValueTree hybridAudio;
            for (const auto& p : session.parts()) if (p.audio && session.trackIdentity(p.track) == hybrid) hybridAudio = p.identity;
            require(hybridAudio.isValid(), "D121: an audio part on the MIDI track makes it hybrid");
            require(session.selectTrack(hybridIndex), "D121: select the hybrid track");
            main.followTrackSelection(true);
            main.refresh();
            require(main.hybridTrack(hybrid) && main.hybridMidiButton.isVisible() && main.hybridMidiButton.getToggleState()
                    && session.selectedPart().isValid() && !main.audioEditorShown(), "D121: a hybrid track opens its MIDI, MIDI lit");
            require(main.commands.invoke(command::showAudioParts) && main.audioEditorShown() && main.hybridAudioButton.getToggleState()
                    && main.audioPanel.shownParts() == std::vector<juce::ValueTree> { hybridAudio } && session.editorShowsAudio(hybrid),
                    "D121: AUDIO opens the hybrid track's audio parts and is remembered");
            require(session.selectTrack(indexOf(taikoTrack)) && (main.followTrackSelection(), true) && session.selectTrack(hybridIndex)
                    && (main.followTrackSelection(), true) && (main.refresh(), main.audioEditorShown()),
                    "D121: coming back to the hybrid track keeps AUDIO");
            require(main.commands.invoke(command::showMidiParts) && session.selectedPart().isValid() && !session.editorShowsAudio(hybrid),
                    "D121: MIDI opens its MIDI parts again");
            require(session.deleteTrack(hybrid).wasOk(), "D121: remove the hybrid track");
            main.refresh();
        }
        require(session.selectParts({ part, roomPart }, part), "D73 UI: both parts selected");
        main.refresh();
        AudioQuantiseChecks::pumpUntil([&] { return !session.detectingTransients(roomPart); }, "D73 UI: the second part is detected");
        main.refresh();
        require(panel.shownParts().size() == 2 && panel.focus() == part && panel.guideButtons.size() >= 2 && panel.guideButtons[0]->isVisible()
                && panel.guideButtons[1]->isVisible() && !session.isGuidePart(part) && !session.isGuidePart(roomPart),
                "D73 UI: two lanes, each with its Guide toggle, none on");
        // Composer, 2026-11-16: a Guide toggle on every lane; the ones pressed are the guides.
        click(*panel.guideButtons[0]);
        click(*panel.guideButtons[1]);
        require(session.isGuidePart(part) && session.isGuidePart(roomPart) && panel.guideButtons[0]->getToggleState()
                && drawer.guides.size() == 2 && panel.sourceLanes().size() == 2, "D73 UI: both toggles pressed, both parts guide");
        click(*panel.guideButtons[1]);
        require(session.isGuidePart(part) && !session.isGuidePart(roomPart) && panel.sourceLanes() == std::vector<size_t> { 0 },
                "D73 UI: the room toggled off again");
        require(!panel.ownMarkers(1) && panel.lanes[1].points.size() == panel.marks().size()
                && std::all_of(panel.lanes[1].points.begin(), panel.lanes[1].points.end(), [](const audioQuantise::Marker& m) { return m.kind == audioQuantise::MarkerKind::guided; }),
                "D73 UI: a lane that follows the guide shows its pentagons at the guide's markers");
        {
            // The threshold pair on the guide lane: dragged towards the centre it lowers, out it raises; one undo step.
            const auto before = session.transientThreshold(part);
            const auto body = panel.laneBounds(0).withTrimmedTop(AudioEditorPanel::handleHeight).withTrimmedBottom(1);
            const auto lineY = body.getCentreY() - panel.thresholdOffset(0, before);
            const juce::Point<float> grab(static_cast<float>(body.getCentreX()), lineY);
            require(panel.thresholdAt(grab).has_value() && !panel.thresholdAt(grab.translated(0, -12)).has_value(), "D73 UI: the dashed line is grabbed");
            const juce::ModifierKeys left(juce::ModifierKeys::leftButtonModifier);
            panel.mouseDown(UI::event(panel, grab, left));
            const auto top = static_cast<float>(body.getY()) + 1.0f;
            panel.mouseDrag(UI::event(panel, { grab.x, top }, left));
            require(AudioQuantiseChecks::near(drawer.threshold.getValue(), session.transientThreshold(part)) && drawer.threshold.isEnabled(),
                    "D73 UI: the drawer's Threshold slider follows the dashed line");
            panel.mouseUp(UI::event(panel, { grab.x, top }, {}));
            require(session.transientThreshold(part) > before + 10.0 && session.transients(part).empty() && session.ignoredTransients(part).size() == hits.size(),
                    "D73 UI: dragged to the edge, the threshold is above every attack");
            require(session.undo() && AudioQuantiseChecks::near(session.transientThreshold(part), before) && session.transients(part).size() == hits.size(),
                    "D73 UI: the threshold drag is one undo step");
            main.refresh();
            require(AudioQuantiseChecks::near(drawer.threshold.getValue(), before), "D73 UI: the slider follows the undo");
            // The slider sets the guide lane's threshold (the same value as its pair), one undo step.
            drawer.threshold.setValue(0, juce::sendNotificationSync);
            require(AudioQuantiseChecks::near(session.transientThreshold(part), 0) && session.transients(part).empty()
                    && panel.thresholdOffset(0, session.transientThreshold(part)) > panel.thresholdOffset(0, before),
                    "D73 UI: the Threshold slider raises the guide lane's threshold and opens its pair");
            require(session.undo() && AudioQuantiseChecks::near(session.transientThreshold(part), before) && session.transients(part).size() == hits.size(),
                    "D73 UI: the slider change is one undo step");
            main.refresh();
            require(AudioQuantiseChecks::near(drawer.threshold.getValue(), before), "D73 UI: the slider shows the value after undo");
        }
        {
            // Composer, 2026-11-16: with every part selected, a double-click on one opens them all with it as guide.
            for (const auto& p : session.parts())
                if (p.identity == roomPart)
                {
                    auto& timeline = main.arrangement.timelineView();
                    const auto centre = main.arrangement.partBounds(p).getCentre();
                    timeline.mouseDoubleClick(UI::event(timeline, centre, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 2));
                }
            main.refresh();
            require(session.selectedArrangementParts().size() == 2 && panel.shownParts().size() == 2 && panel.focus() == roomPart
                    && session.isGuidePart(part) && !session.isGuidePart(roomPart),
                    "D73 UI: double-click in a selection keeps it and focuses that part; the guides stay");
            // The real gesture: two clicks (the first collapses the selection on release), then the double-click.
            require(session.selectParts({ part, roomPart }, part), "D73 UI: both selected again");
            main.setEditorOpen(false);
            for (const auto& p : session.parts())
                if (p.identity == roomPart)
                {
                    auto& timeline = main.arrangement.timelineView();
                    const auto centre = main.arrangement.partBounds(p).getCentre();
                    const juce::ModifierKeys left(juce::ModifierKeys::leftButtonModifier);
                    timeline.mouseDown(UI::event(timeline, centre, left));
                    timeline.mouseUp(UI::event(timeline, centre, {}));
                    timeline.mouseDown(UI::event(timeline, centre, left, 2));
                    timeline.mouseDoubleClick(UI::event(timeline, centre, left, 2));
                    timeline.mouseUp(UI::event(timeline, centre, {}, 2));
                }
            main.refresh();
            require(main.audioEditorShown() && session.selectedArrangementParts().size() == 2 && panel.shownParts().size() == 2 && panel.focus() == roomPart,
                    "D73 UI: with the editor closed, a double-click in the selection opens every part, that one focused");
            // Lanes past the height scroll.
            panel.setSize(panel.getWidth(), 260);
            require(panel.laneBar.isVisible(), "D73 UI: overflowing lanes show a vertical scroll bar");
            const auto top = panel.laneBounds(0).getY();
            panel.mouseWheelMove(UI::event(panel, panel.laneBounds(0).getCentre().toFloat(), {}), juce::MouseWheelDetails { 0.0f, -0.5f, false, false, false });
            require(panel.laneBounds(0).getY() < top, "D73 UI: the wheel scrolls the lanes");
            require(!panel.guideButtons[0]->isVisible() || panel.guideButtons[0]->getY() >= panel.lanesArea().getY(), "D73 UI: a scrolled toggle never covers the rulers");
            // Losing the selection or clicking a MIDI part never clears a guide (the flag is the part's).
            require(session.selectPart(roomPart), "D73 UI: one part alone");
            main.refresh();
            require(session.isGuidePart(part) && panel.shownParts().size() == 1, "D73 UI: the taiko is still a guide while not shown");
            main.resized();
            require(session.selectParts({ part, roomPart }, part), "D73 UI: back to the taiko as guide");
            main.refresh();
        }
        require(main.commands.enabled(command::setGuidePart), "D73 UI: Guide part is available for the selection");
        click(drawer.sliceButton);
        require(session.audioQuantisePreviewing() && AudioEditingChecks::audioParts(session).size() > 2, "D73 UI: a Slice preview cuts both parts");
        if (renders != juce::File())
        {
            main.refresh();
            AudioQuantiseChecks::pumpUntil([&] { main.refresh(); const auto all = AudioEditingChecks::audioParts(session);
                return panel.thumbnailsReady() && std::none_of(all.begin(), all.end(), [&](const auto& p) { return session.audioPart(p.identity)->warpPending; }); },
                "D73 UI: waveforms and pieces ready");
            main.refresh();
            UI::write(panel.createComponentSnapshot(panel.getLocalBounds()), renders.getChildFile("audio-editor-group.png"));
            UI::write(main.arrangement.createComponentSnapshot(UI::rowsArea(main, { taikoTrack, roomTrack }).expanded(0, 4)), renders.getChildFile("audio-slice-arrangement.png"));
        }
        click(drawer.cancelButton);
        UI::settle(main);
        require(AudioEditingChecks::audioParts(session).size() == 2, "D73 UI: Cancel joins the pieces again");
        click(drawer.warpButton);
        click(drawer.cancelButton);
        UI::settle(main);

        // ---- The part menu, Commands search and the bindings ----
        require(session.selectPart(part), "D73 UI: one part again");
        main.refresh();
        {
            std::map<juce::String, int> rows;
            const auto menu = main.arrangement.partMenu(part);
            for (juce::PopupMenu::MenuItemIterator it(menu); it.next();) rows[it.getItem().text] = it.getItem().itemID;
            require(rows[juce::String::fromUTF8("Quantize Audio…")] == command::quantizeAudio && rows["Reset Warp"] == command::resetWarp
                    && rows["Guide Part"] == command::setGuidePart, "D73 UI: the audio part menu lists the D73 rows");
            bool ticked = false;
            for (juce::PopupMenu::MenuItemIterator it(menu); it.next();) if (it.getItem().itemID == command::setGuidePart) ticked = it.getItem().isTicked;
            require(ticked == session.isGuidePart(part), "D73 UI: Guide Part is ticked while the part guides");
            require(main.commands.invoke(command::setGuidePart) && session.isGuidePart(part) != ticked && session.undo() && session.isGuidePart(part) == ticked,
                    "D73 UI: Guide Part toggles through the registry, one undo step");
        }
        const auto found = main.commands.search("warp");
        const auto markersFound = main.commands.search("markers");
        const auto has = [](const std::vector<int>& list, int id) { return std::find(list.begin(), list.end(), id) != list.end(); };
        require(has(found, command::resetWarp) && has(markersFound, command::findAudioMarkers) && has(markersFound, command::sliceAtAudioMarkers)
                && has(main.commands.search("audio marker"), command::addWarpMarkerAtPlayhead), "D73 UI: Commands search finds the warp and marker commands");
        require(main.commands.shortcut(command::quantizeAudio).isNotEmpty() && main.commands.shortcut(command::addWarpMarkerAtPlayhead).isNotEmpty()
                && main.commands.shortcut(command::addTransientAtPlayhead).isNotEmpty(), "D73 UI: the approved default bindings");
        require(session.moveTransport(session.beatAtSeconds(hits[5] + 0.05)).wasOk(), "D73 UI: the playhead inside the part");
        main.refresh();
        const auto markersBefore = session.transients(part).size();
        require(main.commands.enabled(command::addWarpMarkerAtPlayhead) && main.commands.invoke(command::addWarpMarkerAtPlayhead)
                && session.transients(part).size() == markersBefore + 1, "D73 UI: Add audio marker at playhead through the registry adds a transient");
        {
            // Feedback 6: the pentagon places its marker in time — a drag in the warp row stretches the audio.
            main.refresh();
            auto& p = main.audioPanel;
            p.resized();
            size_t index = 0;
            while (index < p.lanes.size() && p.lanes[index].part != part) ++index;
            require(index < p.lanes.size() && p.lanes[index].points.size() > 3, "D73 UI: the part's lane shows its markers");
            const auto& l = p.lanes[index];
            const auto point = l.points[3];
            const auto x = p.xOf(l.start + l.partOf(point.source));
            const auto y = static_cast<float>(p.laneBounds(index).getY()) + 5.0f;
            const auto before = session.partSecondsOf(part, point.source);
            const juce::ModifierKeys left(juce::ModifierKeys::leftButtonModifier);
            p.mouseDown(UI::event(p, { x, y }, left));
            p.mouseDrag(UI::event(p, { x + 12.0f, y }, left));
            p.mouseUp(UI::event(p, { x + 12.0f, y }, {}));
            require(session.isWarped(part) && session.partSecondsOf(part, point.source) > before + 0.5 * 12.0 / p.pixelsPerSecond,
                    "D73 UI: a pentagon drag stretches the audio to place its marker");
            main.refresh();
        }
        require(main.commands.enabled(command::resetWarp) && main.commands.invoke(command::resetWarp) && !session.isWarped(part),
                "D73 UI: Reset warp through the registry");
        std::cout << "PASS: D73 audio quantise (window)\n";
    }
};
}
