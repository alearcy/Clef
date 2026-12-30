#pragma once
#include "StretchChecks.h"
#include "StretchUIChecks.h"

namespace composer
{
// D104 slip editing in the session model: an audio part's offset slides inside its file (stretched time, the
// file's edges as limits, a selection by one delta), a MIDI part's content moves in its own beats (notes,
// controllers, articulation directions, region automation, takes), the edges never move, one undo step.
struct SlipChecks
{
    using S = StretchChecks;
    static bool near(double a, double b, double tolerance = 1.0e-6) { return std::abs(a - b) <= tolerance; }

    static void run(const juce::File& directory)
    {
        directory.createDirectory();
        midi(directory);
        audio(directory);
        std::cout << "PASS: D104 slip editing (session)\n";
    }

    static void midi(const juce::File& directory)
    {
        ProjectSession session(directory.getChildFile("SlipMidi"));
        const auto track = session.trackIdentity(0);
        require(session.addInstrumentRack(track).wasOk(), "D104 a rack");
        const auto rack = session.instrumentRack(track);
        require(session.addRackNode(rack, rackNode::articulationType, {}).wasOk(), "D104 an articulation Split");
        auto node = *RackMidiChecks::node(*session.rack(rack), rackNode::articulationType);
        const auto part = session.selectedPart();
        require(session.resizePart(part, 8).wasOk() && session.movePart(part, 0, 4).wasOk() && session.setActivePart(part), "D104 an eight-beat part at beat 4");
        std::vector<juce::ValueTree> added;
        require(session.addNotes({ { 0, 1, 60, 80 }, { 2, 2, 62, 90 }, { 6, 2, 64, 100 } }, added).wasOk(), "D104 three notes");
        require(session.setControllerPoints(part, 1, { { 2, 64 }, { 6, 100 } }).wasOk(), "D104 two CC1 points");
        const auto make = [&](double beat, int row) { return directions::Direction { {}, beat, rack, node.id, node.outputs[static_cast<size_t>(row)].via }; };
        require(session.setArticulationDirection(part, make(0, 0)).wasOk() && session.setArticulationDirection(part, make(4, 1)).wasOk(), "D104 two directions");
        const juce::String volume { "channel/volume" };
        require(session.setRegionAutomationPoints(part, volume, { { 2, 0.5, 0 }, { 6, 0.8, 0 } }).wasOk(), "D104 two region points");

        auto limits = session.slipLimits({ part });
        require(limits.refusal.isEmpty() && near(limits.low, 0) && limits.high > 1000, "D104 MIDI slips later freely, earlier not before its first event");
        require(session.slipParts({ part }, -0.5).failed(), "D104 a note is never pushed before the part's start");
        require(session.slipParts({ part }, 1.0).wasOk(), "D104 slip one beat later");
        {
            const auto p = S::info(session, part);
            const auto n = S::notes(session, part);
            require(near(p.start, 4) && near(p.length, 8), "D104 the part's edges stay");
            require(n.size() == 3 && near(n[0].start, 1) && near(n[0].duration, 1) && near(n[1].start, 3) && n[1].velocity == 90
                    && near(n[2].start, 7) && near(n[2].duration, 2) && n[2].pitch == 64, "D104 every note moves one beat; pitch, length, velocity stay");
            const auto cc = session.controllerPoints(part, 1);
            require(cc.size() == 2 && near(cc[0].beat, 3) && near(cc[1].beat, 7) && cc[1].value == 100, "D104 controller points move");
            const auto d = session.articulationDirections(part);
            require(d.size() == 2 && near(d[0].beat, 1) && near(d[1].beat, 5), "D104 articulation directions move");
            const auto r = session.regionAutomationPoints(part, volume);
            require(r.size() == 2 && near(r[0].beat, 3) && near(r[1].beat, 7), "D104 region automation moves");
        }
        require(session.undo() && near(S::notes(session, part)[0].start, 0) && near(session.controllerPoints(part, 1)[0].beat, 2)
                && near(session.articulationDirections(part)[1].beat, 4) && near(session.regionAutomationPoints(part, volume)[0].beat, 2),
                "D104 the slip is one undo step");

        // A note slipped out of the part's end and back reappears unchanged; earlier stops at the first event.
        require(session.slipParts({ part }, 4.0).wasOk(), "D104 slip four beats later");
        require(near(S::notes(session, part)[2].start, 10) && near(S::info(session, part).length, 8), "D104 the last note is hidden past the part's end");
        {
            const auto file = directory.getChildFile("SlipHidden.composer");
            require(session.save(file).wasOk(), "D104 save with a hidden note");
            ProjectSession reopened(directory.getChildFile("SlipReopened"));
            const auto result = reopened.open(file);
            require(result.wasOk(), ("D104 a project with a hidden note opens again: " + result.getErrorMessage()).toRawUTF8());
            const auto n = S::notes(reopened, reopened.parts().front().identity);
            require(n.size() == 3 && near(n[2].start, 10) && near(n[2].duration, 2), "D104 the hidden note is still there");
        }
        limits = session.slipLimits({ part });
        require(near(limits.low, -4), "D104 now it can slip back four beats");
        require(session.slipParts({ part }, -4.0).wasOk(), "D104 slip back");
        {
            const auto n = S::notes(session, part);
            require(n.size() == 3 && near(n[2].start, 6) && near(n[2].duration, 2) && n[2].pitch == 64 && n[2].velocity == 100, "D104 the hidden note comes back");
        }

        // Takes move with the notes.
        require(session.addPart(0, 40, 8).wasOk(), "D104 a second part");
        juce::ValueTree takePart;
        for (const auto& p : session.parts()) if (!p.audio && near(p.start, 40)) takePart = p.identity;
        require(session.setActivePart(takePart) && session.addNotes({ { 0, 1, 60, 80 }, { 4, 1, 62, 80 } }, added).wasOk(), "D104 take 1 notes");
        auto* clip = session.findPart(takePart);
        juce::ValueTree note(te::IDs::NOTE);
        note.setProperty(te::IDs::p, 67, nullptr); note.setProperty(te::IDs::b, 1.0, nullptr); note.setProperty(te::IDs::l, 1.0, nullptr);
        note.setProperty(te::IDs::v, 90, nullptr); note.setProperty(te::IDs::c, 0, nullptr);
        takes::addTake(*clip, { note }, 0, 4, &session.edit->getUndoManager());
        require(session.slipParts({ takePart }, 1.0).wasOk(), "D104 slip a part with takes");
        const auto comp = takes::comp(clip->state);
        require(comp.size() == 3 && near(comp[2].start, 5), "D104 the comp boundary moves from beat 4 to 5");
        const auto parked = takes::park(clip->state, 0);
        require(parked.getNumChildren() == 1 && near(static_cast<double>(parked.getChild(0)[te::IDs::b]), 1), "D104 a parked note moves too");
    }

    static void audio(const juce::File& directory)
    {
        const auto sources = directory.getChildFile("SlipSources");
        sources.createDirectory();
        const auto wave = AudioEditingChecks::writeWave(sources.getChildFile("Cue.wav"), 48000, 2, 8.0);
        ProjectSession session(directory.getChildFile("SlipAudio"));
        require(session.newComposition().wasOk() && session.addAudioTrack().wasOk(), "D104 audio fixture");
        const auto track = session.selectedTrackIdentity();
        require(session.importAudio({ wave }, track, 0.0).wasOk(), "D104 import");
        AudioEditingChecks::finish(session);
        const auto part = AudioEditingChecks::audioParts(session).front().identity;
        const auto bps = session.beatAtSeconds(1.0);
        require(session.resizePart(part, 4.0 * bps).wasOk() && session.trimPartStart(part, bps).wasOk()
                && session.setAudioFade(part, true, 0.5).wasOk() && session.setAudioFade(part, false, 0.25).wasOk(),
                "D104 a part from 1 s to 4 s, 1 s into its file, with fades");
        const auto before = S::view(session, part);
        require(near(before.offsetSeconds, 1.0) && near(before.lengthSeconds, 3.0), "D104 the fixture");

        // The file's start and end are the limits: 1 s later, 4 s earlier.
        auto limits = session.slipLimits({ part });
        require(limits.refusal.isEmpty() && near(limits.high, 1.0 * bps) && near(limits.low, -4.0 * bps), "D104 the audio part slips as far as its file");
        require(session.slipParts({ part }, 1.5 * bps).failed() && session.slipParts({ part }, -4.5 * bps).failed(), "D104 past the file is refused");

        require(session.slipParts({ part }, 0.5 * bps).wasOk(), "D104 slip half a second later");
        {
            const auto v = S::view(session, part);
            require(near(v.offsetSeconds, 0.5) && near(v.startSeconds, before.startSeconds) && near(v.lengthSeconds, before.lengthSeconds)
                    && near(v.fadeInSeconds, 0.5) && near(v.fadeOutSeconds, 0.25), "D104 only the offset changes");
        }
        require(session.undo() && near(S::view(session, part).offsetSeconds, 1.0), "D104 one undo step");
        require(session.slipParts({ part }, -0.5 * bps).wasOk() && near(S::view(session, part).offsetSeconds, 1.5), "D104 slip half a second earlier");
        require(session.slipParts({ part }, -3.5 * bps).wasOk() && near(S::view(session, part).offsetSeconds, 5.0), "D104 exactly to the file's end");
        require(session.undo() && session.undo(), "D104 back to 1 s");

        // A selection slips by one delta; the tighter limit stops both.
        require(session.copyPart(part).wasOk() && session.pastePart(AudioEditingChecks::indexOf(session, track), 6.0 * bps).wasOk(), "D104 a second part at 6 s");
        const auto second = session.selectedArrangementParts().front();
        require(session.slipParts({ second }, 0.75 * bps).wasOk() && near(S::view(session, second).offsetSeconds, 0.25), "D104 the second part 0.25 s into its file");
        limits = session.slipLimits({ part, second });
        require(near(limits.high, 0.25 * bps) && near(limits.low, -4.0 * bps), "D104 the tighter limit bounds the selection");
        require(session.slipParts({ part, second }, 0.25 * bps).wasOk() && near(S::view(session, part).offsetSeconds, 0.75)
                && near(S::view(session, second).offsetSeconds, 0.0), "D104 both slip by the same delta");
        require(session.undo() && near(S::view(session, part).offsetSeconds, 1.0) && near(S::view(session, second).offsetSeconds, 0.25), "D104 one undo step for both");

        // A stretched part slips in its stretched time: the file moves by delta / 1.25.
        require(session.stretchParts({ part }, 1.25, false).wasOk(), "D104 the first part at 125 %");
        const auto stretched = S::view(session, part).offsetSeconds;
        require(session.slipParts({ part }, -0.5 * bps).wasOk(), "D104 slip a stretched part");
        {
            const auto v = S::view(session, part);
            require(near(v.offsetSeconds - stretched, 0.5) && near((v.offsetSeconds - stretched) / v.stretch, 0.4) && near(v.stretch, 1.25),
                    "D104 the file offset changes by 0.5 / 1.25 s; the stretch stays");
        }
    }
};

// D104 in the real window: Cmd + Option over a part's body (not its edges or fade handles), a click without
// moving (the Cmd toggle), a free MIDI slip with its readout and Escape, Shift on the grid, an audio slip to its
// limit, an unselected part slipping alone, and the real-component snapshots.
struct SlipUIChecks
{
    using UI = AudioEditingUIChecks;
    using S = StretchChecks;
    static constexpr int cmdAlt = juce::ModifierKeys::commandModifier | juce::ModifierKeys::altModifier;
    static juce::ModifierKeys mods(int flags) { return juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | flags); }

    static void run(const juce::File& directory, const juce::File& renders)
    {
        const auto sources = directory.getChildFile("SlipSources");
        sources.createDirectory();
        const auto cello = AudioEditingChecks::writeWave(sources.getChildFile("Cello take 3.wav"), 48000, 1, 9.0, 0.7f);
        MainComponent main(directory.getChildFile("SlipUI"));
        main.setSize(1400, 900);
        auto& session = main.session;
        require(session.newComposition().wasOk(), "D104 UI fixture");
        const auto add = [&](bool audio, const juce::String& name, juce::Colour colour)
        {
            require((audio ? session.addAudioTrack() : session.addTrack()).wasOk() && session.renameTrack(session.selectedTrackIdentity(), name).wasOk()
                    && session.setTrackColour(session.selectedTrackIdentity(), colour).wasOk(), "D104 UI: a track");
            return session.selectedTrackIdentity();
        };
        const auto horns = add(false, "Horns", juce::Colour(0xffa8703a));
        const auto celloTrack = add(true, "Solo cello", juce::Colour(0xff5e8f62));
        const auto big = trackHeight::presets[3];
        require(session.setTrackHeights({ { horns, big }, { celloTrack, big } }).wasOk(), "D104 UI: Big rows");
        require(session.addPart(UI::indexOf(session, horns), 8, 8).wasOk(), "D104 UI: a MIDI part");
        juce::ValueTree hornPart;
        for (const auto& p : session.parts()) if (!p.audio && session.trackIdentity(p.track) == horns) hornPart = p.identity;
        std::vector<juce::ValueTree> added;
        require(session.setActivePart(hornPart) && session.addNotes({ { 0.3, 1, 60, 80 }, { 1.4, 1, 62, 80 }, { 2.6, 1.3, 65, 80 }, { 4, 0.6, 63, 80 },
                                                                     { 4.9, 2, 59, 80 }, { 7, 0.7, 57, 80 } }, added).wasOk(), "D104 UI: its notes");
        main.importAudioFiles({ cello }, celloTrack, 8);
        UI::settle(main);
        const auto celloPart = UI::audioOn(session, celloTrack).front().identity;
        const auto bps = session.beatAtSeconds(1.0);
        require(session.resizePart(celloPart, 5.0 * bps).wasOk() && session.trimPartStart(celloPart, 8 + 1.0 * bps).wasOk(), "D104 UI: the cello part 1 s into its file");
        main.refresh();
        const auto scale = static_cast<float>(main.arrangement.timelineScale());
        auto& timeline = main.arrangement.timelineView();
        const auto partInfo = [&](const juce::ValueTree& identity)
        {
            for (const auto& p : session.parts()) if (p.identity == identity) return p;
            require(false, "D104 UI: the part exists");
            return PartInfo();
        };
        const auto rectOf = [&](const juce::ValueTree& identity) { return main.arrangement.partBounds(partInfo(identity)); };

        // ---- The body is the target; edges and fade handles keep theirs ----
        const auto hornRect = rectOf(hornPart);
        const juce::Point<float> hornBody { hornRect.getX() + 3.0f * scale, hornRect.getCentreY() };
        require(main.arrangement.slipBodyAt(hornBody) && !main.arrangement.slipBodyAt({ hornRect.getRight() - 2.0f, hornRect.getCentreY() })
                && !main.arrangement.slipBodyAt({ hornRect.getX() + 2.0f, hornRect.getCentreY() }), "D104 UI: the body slips, the edge bands do not");
        const auto celloRect = rectOf(celloPart);
        require(!main.arrangement.slipBodyAt({ celloRect.getRight() - 3.0f, celloRect.getY() + 4.0f }), "D104 UI: a fade handle keeps its corner");
        timeline.mouseMove(UI::event(timeline, hornBody, juce::ModifierKeys(cmdAlt)));
        require(main.arrangement.slipHoverShown() && timeline.getMouseCursor() == juce::MouseCursor(juce::MouseCursor::DraggingHandCursor),
                "D104 UI: Cmd + Option over the body shows the slip cursor");
        timeline.mouseMove(UI::event(timeline, hornBody, juce::ModifierKeys(juce::ModifierKeys::commandModifier)));
        require(!main.arrangement.slipHoverShown(), "D104 UI: Cmd alone is not a slip");

        // ---- A click without moving toggles the part, as Cmd-click did ----
        require(session.selectPart(celloPart), "D104 UI: the cello part selected");
        timeline.mouseDown(UI::event(timeline, hornBody, mods(cmdAlt)));
        timeline.mouseUp(UI::event(timeline, hornBody, juce::ModifierKeys(cmdAlt)));
        require(session.isPartSelected(hornPart) && session.isPartSelected(celloPart) && std::abs(S::notes(session, hornPart)[0].start - 0.3) < 1.0e-9,
                "D104 UI: Cmd + Option-click adds the part to the selection and slips nothing");
        require(session.selectPart(hornPart), "D104 UI: the horn part alone");
        main.refresh();

        // ---- MIDI: free, the readout, Escape cancels ----
        timeline.mouseDown(UI::event(timeline, hornBody, mods(cmdAlt)));
        timeline.mouseDrag(UI::event(timeline, hornBody.translated(1.3f * scale, 0), mods(cmdAlt)));
        require(main.arrangement.slipPreview() && std::abs(*main.arrangement.slipPreview() - 1.3) < 1.0 / scale,
                ("D104 UI: the content follows the pointer: " + main.arrangement.slipReadout()).toRawUTF8());
        require(main.arrangement.slipReadout().startsWith("Slip +0.1.") && !main.arrangement.slipReadout().contains("grid"),
                ("D104 UI: the MIDI readout: " + main.arrangement.slipReadout()).toRawUTF8());
        if (renders != juce::File())
        {
            renders.createDirectory();
            UI::write(main.arrangement.createComponentSnapshot(UI::rowsArea(main, { horns }).expanded(0, 4).withTrimmedTop(-22)), renders.getChildFile("slip-midi.png"));
        }
        timeline.mouseDrag(UI::event(timeline, hornBody.translated(-1.3f * scale, 0), mods(cmdAlt)));
        require(main.arrangement.slipPreview() && std::abs(*main.arrangement.slipPreview() + 0.3) < 1.0e-9 && main.arrangement.slipReadout().contains("limit"),
                ("D104 UI: earlier stops when the first note reaches the start: " + main.arrangement.slipReadout()).toRawUTF8());
        require(timeline.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)) && !main.arrangement.slipPreview(), "D104 UI: Escape cancels");
        timeline.mouseUp(UI::event(timeline, hornBody.translated(1.3f * scale, 0), {}));
        require(std::abs(S::notes(session, hornPart)[0].start - 0.3) < 1.0e-9, "D104 UI: nothing slipped");

        // ---- Shift puts the grabbed point on the grid; the release slips one undo step ----
        main.refresh();
        timeline.mouseDown(UI::event(timeline, hornBody, mods(cmdAlt)));
        timeline.mouseDrag(UI::event(timeline, hornBody.translated(0.8f * scale, 0), mods(cmdAlt | juce::ModifierKeys::shiftModifier)));
        const auto grab = 8.0 + 3.0;
        require(main.arrangement.slipPreview() && main.arrangement.slipReadout().endsWith("grid")
                && std::abs(session.snapToGrid(grab + *main.arrangement.slipPreview(), scale) - (grab + *main.arrangement.slipPreview())) < 1.0e-9,
                ("D104 UI: Shift snaps the grabbed point: " + main.arrangement.slipReadout()).toRawUTF8());
        const auto delta = *main.arrangement.slipPreview();
        timeline.mouseUp(UI::event(timeline, hornBody.translated(0.8f * scale, 0), {}));
        require(std::abs(S::notes(session, hornPart)[0].start - (0.3 + delta)) < 1.0e-9 && std::abs(partInfo(hornPart).start - 8) < 1.0e-9,
                "D104 UI: the release slips the notes; the part stays");
        require(session.undo() && std::abs(S::notes(session, hornPart)[0].start - 0.3) < 1.0e-9, "D104 UI: one undo step");

        // ---- Audio: an unselected part slips alone and stops at its file's start ----
        main.refresh();
        const juce::Point<float> celloBody { celloRect.getCentreX(), celloRect.getCentreY() };
        timeline.mouseDown(UI::event(timeline, celloBody, mods(cmdAlt)));
        timeline.mouseDrag(UI::event(timeline, celloBody.translated(3.0f * static_cast<float>(bps) * scale, 0), mods(cmdAlt)));
        require(main.arrangement.slipPreview() && std::abs(*main.arrangement.slipPreview() - 1.0 * bps) < 1.0e-9
                && main.arrangement.slipReadout().contains("1.000 s") && main.arrangement.slipReadout().contains("limit"),
                ("D104 UI: the audio slip stops at the file's start: " + main.arrangement.slipReadout()).toRawUTF8());
        if (renders != juce::File())
        {
            UI::loadWaveforms(main);
            UI::write(main.arrangement.createComponentSnapshot(UI::rowsArea(main, { celloTrack }).expanded(0, 4).withTrimmedTop(-22)), renders.getChildFile("slip-audio-limit.png"));
        }
        timeline.mouseDrag(UI::event(timeline, celloBody.translated(-1.5f * static_cast<float>(bps) * scale, 0), mods(cmdAlt)));
        if (renders != juce::File())
        {
            UI::loadWaveforms(main);
            UI::write(main.arrangement.createComponentSnapshot(UI::rowsArea(main, { celloTrack }).expanded(0, 4).withTrimmedTop(-22)), renders.getChildFile("slip-audio.png"));
        }
        timeline.mouseUp(UI::event(timeline, celloBody.translated(-1.5f * static_cast<float>(bps) * scale, 0), {}));
        {
            const auto v = *session.audioPart(celloPart);
            require(std::abs(v.offsetSeconds - 2.5) < 2.0 / scale / bps && std::abs(v.startSeconds - session.secondsAtBeat(8 + bps)) < 1.0e-6,
                    "D104 UI: the release slips the audio 1.5 s earlier; the part stays");
            require(session.isPartSelected(hornPart) && !session.isPartSelected(celloPart), "D104 UI: the selection is unchanged");
        }
        std::cout << "PASS: D104 slip editing (window)\n";
    }
};
}
