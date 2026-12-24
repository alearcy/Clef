#pragma once
#include "AudioEditingUIChecks.h"

namespace composer
{
// With several tracks selected, a move, a fade or a cut on a part of one of them acts on the lined-up parts of
// all of them, as one undo step, and the tracks stay selected for the next gesture. Real window gestures.
struct SelectedTracksUIChecks
{
    using UI = AudioEditingUIChecks;
    static juce::ModifierKeys mods(int flags = 0) { return juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | flags); }

    static void run(const juce::File& directory)
    {
        using Shape = tracktion::AudioFadeCurve::Type;
        const auto sources = directory.getChildFile("SelectedTracksSources");
        sources.createDirectory();
        const auto wave = AudioEditingChecks::writeWave(sources.getChildFile("Close mic.wav"), 48000, 1, 6.0, 0.5f);

        MainComponent main(directory.getChildFile("SelectedTracksUI"));
        main.setSize(1400, 900);
        auto& session = main.session;
        auto& timeline = main.arrangement.timelineView();
        require(session.newComposition().wasOk(), "Selected tracks: fixture");
        std::vector<juce::ValueTree> tracks, parts;
        for (const auto* name : { "Kick", "Snare", "Room" })
        {
            require(session.addAudioTrack().wasOk() && session.renameTrack(session.selectedTrackIdentity(), name).wasOk(), "Selected tracks: a track");
            tracks.push_back(session.selectedTrackIdentity());
            main.importAudioFiles({ wave }, tracks.back(), 0);
            UI::settle(main);
            parts.push_back(UI::audioOn(session, tracks.back()).front().identity);
        }
        // A later part on the second track, which lines up with nothing.
        main.importAudioFiles({ wave }, tracks[1], 32);
        UI::settle(main);
        const auto late = UI::audioOn(session, tracks[1]).back().identity;
        const auto midiA = (require(session.addTrack().wasOk(), "Selected tracks: MIDI"), session.selectedTrackIdentity());
        require(session.addTrack().wasOk(), "Selected tracks: MIDI");
        const auto midiB = session.selectedTrackIdentity();
        const auto indexOf = [&](const juce::ValueTree& track)
        {
            for (int i = 0; i < session.trackNames().size(); ++i) if (session.trackIdentity(i) == track) return i;
            return -1;
        };
        require(session.addPart(indexOf(midiA), 0).wasOk() && session.addPart(indexOf(midiB), 0).wasOk(), "Selected tracks: MIDI parts");
        main.refresh();

        const auto find = [&](const juce::ValueTree& identity)
        {
            for (const auto& p : session.parts()) if (p.identity == identity) return p;
            return PartInfo {};
        };
        const auto startOf = [&](const juce::ValueTree& identity) { return find(identity).start; };
        const auto rectOf = [&](const juce::ValueTree& identity) { return main.arrangement.partBounds(find(identity)); };
        const auto audio = [&](size_t i) { return *session.audioPart(parts[i]); };
        const auto near = [](double a, double b) { return std::abs(a - b) < 1.0e-6; };
        const auto gesture = [&](juce::Point<float> from, juce::Point<float> by, int flags = 0)
        {
            timeline.mouseDown(UI::event(timeline, from, mods(flags)));
            if (by != juce::Point<float>()) timeline.mouseDrag(UI::event(timeline, from + by, mods(flags)));
            timeline.mouseUp(UI::event(timeline, from + by, {}));
            main.refresh();
        };
        const auto selectPair = [&](const juce::ValueTree& first, const juce::ValueTree& last)
        {
            require(session.selectTrack(indexOf(first)) && session.selectTrack(indexOf(last), true), "Selected tracks: select two");
            main.refresh();
        };
        const auto pairSelected = [&] { return session.selectedTrackIdentities().size() == 2; };
        const auto body = [&](const juce::ValueTree& identity) { const auto r = rectOf(identity); return juce::Point<float>(r.getX() + 60.0f, r.getBottom() - 6.0f); };
        const auto corner = [&](const juce::ValueTree& identity, bool in)
        { const auto r = rectOf(identity); return juce::Point<float>(in ? r.getX() + 4.0f : r.getRight() - 4.0f, r.getY() + 4.0f); };
        const auto scale = static_cast<float>(main.arrangement.timelineScale());

        // ---- Move ----
        selectPair(tracks[0], tracks[1]);
        gesture(body(parts[0]), { 4.0f * scale, 0 });
        const auto moved = startOf(parts[0]);
        require(moved > 1.0 && near(startOf(parts[1]), moved), "Selected tracks: a move takes the lined-up part of the other selected track");
        require(near(startOf(parts[2]), 0) && near(startOf(late), 32), "Selected tracks: other tracks and parts elsewhere stay");
        require(pairSelected(), "Selected tracks: the tracks stay selected after a move");
        require(session.undo() && near(startOf(parts[0]), 0) && near(startOf(parts[1]), 0), "Selected tracks: the move is one undo step");
        main.refresh();

        // ---- Fades ----
        selectPair(tracks[0], tracks[1]);
        gesture(corner(parts[0], true), { 2.0f * scale, 0 });
        require(audio(0).fadeInSeconds > 0.3 && near(audio(1).fadeInSeconds, audio(0).fadeInSeconds) && audio(2).fadeInSeconds == 0
                && session.audioPart(late)->fadeInSeconds == 0, "Selected tracks: a fade in reaches the lined-up part of the other selected track");
        gesture(corner(parts[0], false), { -3.0f * scale, 0 });
        require(pairSelected() && audio(0).fadeOutSeconds > 0.3 && near(audio(1).fadeOutSeconds, audio(0).fadeOutSeconds) && audio(2).fadeOutSeconds == 0,
                "Selected tracks: the fade out follows without selecting the tracks again");
        {
            const auto rect = rectOf(parts[0]);
            const auto width = static_cast<float>(session.beatAtSeconds(audio(0).fadeInSeconds)) * scale;
            gesture({ rect.getX() + width / 2, rect.getBottom() - tracktion::AudioFadeCurve::alphaToGainForType(Shape::convex, 0.5f) * rect.getHeight() },
                    { 0, -13.0f }, juce::ModifierKeys::altModifier);
            require(audio(0).fadeInShape == Shape::concave && audio(1).fadeInShape == Shape::concave, "Selected tracks: Option-drag shapes both fades");
        }
        require(session.undo() && session.undo() && audio(0).fadeOutSeconds == 0 && audio(1).fadeOutSeconds == 0 && audio(1).fadeInSeconds > 0.3
                && session.undo() && audio(0).fadeInSeconds == 0 && audio(1).fadeInSeconds == 0, "Selected tracks: each fade gesture is one undo step");
        main.refresh();

        // ---- Fade commands at the playhead ----
        selectPair(tracks[0], tracks[1]);
        require(session.seek(session.beatAtSeconds(2.0)).wasOk() && main.commands.invoke(command::fadeInToPlayhead)
                && std::abs(audio(0).fadeInSeconds - 2.0) < 1.0e-3 && std::abs(audio(1).fadeInSeconds - 2.0) < 1.0e-3 && audio(2).fadeInSeconds == 0,
                "Selected tracks: Fade In to Playhead acts on every selected track");
        require(session.undo() && audio(0).fadeInSeconds == 0 && audio(1).fadeInSeconds == 0, "Selected tracks: the command is one undo step");
        main.refresh();

        // ---- Scissors ----
        selectPair(tracks[0], tracks[1]);
        main.arrangement.setTool(Arrangement::Tool::cut);
        const auto count = [&](size_t i) { return UI::audioOn(session, tracks[i]).size(); };
        gesture({ rectOf(parts[0]).getCentreX(), rectOf(parts[0]).getBottom() - 6.0f }, {});
        require(count(0) == 2 && count(1) == 3 && count(2) == 1, ("Selected tracks: the scissors cut every selected track under the line: "
                + juce::String(count(0)) + " " + juce::String(count(1)) + " " + juce::String(count(2))).toRawUTF8());
        require(pairSelected(), "Selected tracks: the tracks stay selected after a cut");
        require(session.undo() && count(0) == 1 && count(1) == 2 && pairSelected(), "Selected tracks: the cut is one undo step, which keeps the tracks selected");
        main.arrangement.setTool(Arrangement::Tool::select);
        main.refresh();

        // ---- MIDI parts move together too ----
        selectPair(midiA, midiB);
        const auto midiPart = [&](const juce::ValueTree& track)
        {
            for (const auto& p : session.parts()) if (session.trackIdentity(p.track) == track) return p.identity;
            return juce::ValueTree();
        };
        gesture(body(midiPart(midiA)), { 4.0f * scale, 0 });
        require(startOf(midiPart(midiA)) > 1.0 && near(startOf(midiPart(midiA)), startOf(midiPart(midiB))) && pairSelected(), "Selected tracks: MIDI parts move together");

        // ---- A click selects one part and its track; then a gesture is that part's alone ----
        selectPair(tracks[0], tracks[1]);
        gesture(body(parts[0]), {});
        require(session.selectedTrackIdentities().size() == 1 && session.selectedArrangementParts() == std::vector<juce::ValueTree> { parts[0] },
                "Selected tracks: a click still selects one part and its track");
        gesture(body(parts[0]), { 4.0f * scale, 0 });
        require(startOf(parts[0]) > 1.0 && near(startOf(parts[1]), 0), "Selected tracks: one selected track moves alone");
        require(session.undo(), "Selected tracks: undo");
        main.refresh();
        // A part on a track outside the selection is alone too.
        selectPair(tracks[0], tracks[1]);
        gesture(body(parts[2]), { 4.0f * scale, 0 });
        require(startOf(parts[2]) > 1.0 && near(startOf(parts[0]), 0) && near(startOf(parts[1]), 0), "Selected tracks: a part of another track moves alone");
        require(session.undo(), "Selected tracks: undo");
        main.refresh();

        // ---- Several selected parts fade together, as they already move and cut together ----
        require(session.selectParts({ parts[0], parts[2] }, parts[0]), "Selected tracks: two parts");
        main.refresh();
        gesture(corner(parts[0], true), { 2.0f * scale, 0 });
        require(audio(0).fadeInSeconds > 0.3 && near(audio(2).fadeInSeconds, audio(0).fadeInSeconds) && audio(1).fadeInSeconds == 0,
                "Selected tracks: a fade on one of several selected parts reaches them all");
        std::cout << "Selected tracks: move, fades, fade commands and scissors act on every selected track PASS\n";
    }
};
}
