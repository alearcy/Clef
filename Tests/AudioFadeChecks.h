#pragma once
#include "AudioEditingChecks.h"

namespace composer
{
// D70: fades and crossfades in the session model: lengths, limits and shapes, the playhead commands, Remove
// Fades, automatic crossfades through moves, trims, splits and deletes, Crossfade Selected Parts, save and
// reopen, a document from before D70, and the anti-click setting. The rendered checks are
// TransportTests --audio-fades.
struct AudioFadeChecks
{
    static bool near(double a, double b, double tolerance = 1.0e-6) { return std::abs(a - b) <= tolerance; }
    static ProjectSession::AudioPartView view(ProjectSession& session, const juce::ValueTree& part) { return *session.audioPart(part); }
    static std::vector<PartInfo> audioParts(ProjectSession& session) { return AudioEditingChecks::audioParts(session); }

    static void run(const juce::File& directory)
    {
        using Shape = tracktion::AudioFadeCurve::Type;
        using Edge = ProjectSession::FadeEdge;
        directory.createDirectory();
        const auto sources = directory.getChildFile("Sources");
        sources.createDirectory();
        const auto wave = AudioEditingChecks::writeWave(sources.getChildFile("Cue.wav"), 48000, 2, 8.0);
        ProjectSession session(directory.getChildFile("Fades"));
        require(session.newComposition().wasOk() && session.addAudioTrack().wasOk(), "D70 fixture");
        const auto track = session.selectedTrackIdentity();
        require(session.importAudio({ wave }, track, 0.0).wasOk(), "D70 import");
        AudioEditingChecks::finish(session);
        auto parts = audioParts(session);
        require(parts.size() == 1, "D70 one audio part");
        const auto beatsPerSecond = session.beatAtSeconds(1.0);
        // Four seconds of an eight-second file, starting at 0, offset 0.
        require(session.resizePart(parts[0].identity, 4.0 * beatsPerSecond).wasOk() && near(view(session, parts[0].identity).lengthSeconds, 4.0, 1.0e-6),
                "D70 a four-second part");
        const auto part = parts[0].identity;

        // ---- Fade lengths, limits and shapes ----
        require(view(session, part).fadeInSeconds == 0 && view(session, part).fadeOutSeconds == 0, "D70 a part starts with no fades");
        require(session.setAudioFade(part, true, 0.5).wasOk() && near(view(session, part).fadeInSeconds, 0.5)
                && view(session, part).fadeInShape == Shape::convex, "D70 a fade in of 0.5 s, Convex");
        require(session.setAudioFade(part, false, 9.0).wasOk() && near(view(session, part).fadeOutSeconds, 3.5),
                "D70 a fade out stops at the fade in: fade in + fade out never exceed the part");
        require(session.undo() && view(session, part).fadeOutSeconds == 0 && near(view(session, part).fadeInSeconds, 0.5)
                && session.redo() && near(view(session, part).fadeOutSeconds, 3.5), "D70 each fade is one undo step");
        require(session.setAudioFade(part, false, 1.0).wasOk() && near(view(session, part).fadeOutSeconds, 1.0), "D70 a fade out of 1 s");
        require(session.setAudioFadeShape({ part }, Edge::in, Shape::sCurve).wasOk() && view(session, part).fadeInShape == Shape::sCurve
                && view(session, part).fadeOutShape == Shape::convex, "D70 the fade in becomes an S-curve; the fade out keeps its shape");
        require(session.audioFadeShape({ part }, Edge::in) == Shape::sCurve && session.audioFadeShape({ part }, Edge::out) == Shape::convex
                && !session.audioFadeShape({ part }, Edge::crossfade), "D70 the menu reads the shared shape of each edge");
        require(session.setAudioFadeShape({ part }, Edge::crossfade, Shape::linear).failed(), "D70 no crossfade to shape");
        require(session.setAudioFadeShape({ part }, Edge::crossfade, Shape::concave).failed(), "D70 a crossfade is Equal power or Equal gain only");
        require(session.undo() && view(session, part).fadeInShape == Shape::convex && session.redo(), "D70 a shape change is one undo step");
        require(session.setAudioFade(part, true, -1.0).wasOk() && view(session, part).fadeInSeconds == 0, "D70 a fade dragged back to the edge is gone");
        require(session.undo() && near(view(session, part).fadeInSeconds, 0.5), "D70 undo brings it back");

        // ---- The playhead commands ----
        require(session.selectPart(part), "D70 select the part");
        require(session.seek(session.beatAtSeconds(3.5)).wasOk() && session.canFadeToPlayhead(true) && session.canFadeToPlayhead(false), "D70 the playhead inside the part");
        require(session.fadeToPlayhead(true).wasOk() && near(view(session, part).fadeInSeconds, 3.5, 1.0e-4) && near(view(session, part).fadeOutSeconds, 0.5, 1.0e-4),
                "D70 Fade In to Playhead runs from the start to the playhead; the fade out shortens");
        require(session.undo() && session.seek(session.beatAtSeconds(1.0)).wasOk() && session.fadeToPlayhead(false).wasOk()
                && near(view(session, part).fadeOutSeconds, 3.0, 1.0e-4) && near(view(session, part).fadeInSeconds, 0.5, 1.0e-4),
                "D70 Fade Out from Playhead runs from the playhead to the end");
        require(session.seek(session.beatAtSeconds(6.0)).wasOk() && !session.canFadeToPlayhead(true)
                && session.fadeToPlayhead(true).failed(), "D70 a playhead outside every selected part is refused");

        // ---- Remove Fades ----
        require(session.canRemoveAudioFades({ part }) && session.removeAudioFades({ part }).wasOk()
                && view(session, part).fadeInSeconds == 0 && view(session, part).fadeOutSeconds == 0, "D70 Remove Fades takes both fades away");
        require(!session.canRemoveAudioFades({ part }) && session.removeAudioFades({ part }).failed(), "D70 nothing left to remove is refused");
        require(session.undo() && view(session, part).fadeOutSeconds > 0, "D70 Remove Fades is one undo step");

        // ---- Split: each piece keeps its outer fade; the cut edges get none ----
        require(session.setAudioFade(part, true, 0.5).wasOk() && session.setAudioFade(part, false, 0.5).wasOk(), "D70 fades on both edges");
        require(session.splitParts({ part }, { session.beatAtSeconds(2.0) }, false).wasOk(), "D70 split at 2 s");
        parts = audioParts(session);
        require(parts.size() == 2, "D70 two pieces");
        const auto left = parts[0].identity, right = parts[1].identity;
        require(near(view(session, left).fadeInSeconds, 0.5) && view(session, left).fadeOutSeconds == 0
                && view(session, right).fadeInSeconds == 0 && near(view(session, right).fadeOutSeconds, 0.5)
                && view(session, left).overlapOutSeconds == 0 && view(session, right).overlapInSeconds == 0,
                "D70 the left piece keeps the fade in, the right piece the fade out; touching pieces do not crossfade");

        // ---- Crossfade Selected Parts on touching pieces of one file: 10 ms over each other each way ----
        require(session.crossfadeAudioParts({ left, right }).wasOk(), "D70 crossfade the two pieces");
        {
            const auto a = view(session, left), b = view(session, right);
            require(near(a.startSeconds + a.lengthSeconds, 2.01, 1.0e-6) && near(b.startSeconds, 1.99, 1.0e-6) && near(b.offsetSeconds, 1.99, 1.0e-6),
                    "D70 the left piece grows 10 ms and the right piece starts 10 ms earlier in its file");
            require(near(a.overlapOutSeconds, 0.02) && near(b.overlapInSeconds, 0.02) && near(a.fadeOutSeconds, 0.02) && near(b.fadeInSeconds, 0.02)
                    && a.fadeOutShape == Shape::convex && b.fadeInShape == Shape::convex, "D70 a 20 ms Equal power crossfade");
            require(near(a.fadeInSeconds, 0.5) && near(b.fadeOutSeconds, 0.5), "D70 the outer fades are untouched");
            require(session.setAudioFade(right, true, 0.3).failed(), "D70 a crossfaded edge has no fade of its own");
        }
        require(session.undo() && view(session, right).overlapInSeconds == 0 && near(view(session, right).startSeconds, 2.0), "D70 the crossfade command is one undo step");
        require(session.redo(), "D70 redo the crossfade");

        // ---- Moves keep the crossfade on the overlap; Remove Fades sums it; a changed overlap crossfades again ----
        require(session.moveParts({ right }, 0, -0.25 * beatsPerSecond).wasOk(), "D70 move the right piece 0.25 s earlier");
        require(near(view(session, right).overlapInSeconds, 0.27, 1.0e-6) && near(view(session, right).fadeInSeconds, 0.27, 1.0e-6)
                && near(view(session, left).fadeOutSeconds, 0.27, 1.0e-6), "D70 the crossfade follows the new overlap");
        require(session.setCrossfadeShape(right, Shape::linear).wasOk() && view(session, right).fadeInShape == Shape::linear
                && view(session, left).fadeOutShape == Shape::linear && session.audioFadeShape({ left }, Edge::crossfade) == Shape::linear,
                "D70 Equal gain on both sides of the crossfade");
        require(session.removeAudioFades({ right }).wasOk() && view(session, right).fadeInSeconds == 0 && view(session, left).fadeOutSeconds == 0
                && near(view(session, right).overlapInSeconds, 0.27, 1.0e-6) && near(view(session, right).fadeOutSeconds, 0.0),
                "D70 a removed crossfade leaves the overlap summing");
        require(session.resizePart(right, (view(session, right).lengthSeconds - 0.5) * beatsPerSecond).wasOk()
                && view(session, right).fadeInSeconds == 0, "D70 an edit that keeps the overlap keeps it summing");
        require(session.moveParts({ right }, 0, 0.1 * beatsPerSecond).wasOk() && near(view(session, right).fadeInSeconds, 0.17, 1.0e-6)
                && near(view(session, left).fadeOutSeconds, 0.17, 1.0e-6) && view(session, right).fadeInShape == Shape::linear,
                "D70 an edit that changes the overlap crossfades again, at the shape it had");
        require(session.crossfadeAudioParts({ left, right }).wasOk() && near(view(session, right).fadeInSeconds, 0.17, 1.0e-6),
                "D70 Crossfade Selected Parts on an overlap keeps its length");
        require(session.moveParts({ right }, 0, 1.0 * beatsPerSecond).wasOk() && view(session, right).overlapInSeconds == 0
                && view(session, right).fadeInSeconds == 0 && view(session, left).fadeOutSeconds == 0, "D70 moved apart, the crossfade is gone from both");
        require(session.undo() && near(view(session, right).fadeInSeconds, 0.17, 1.0e-6), "D70 undo brings the crossfade back");
        require(session.crossfadeAudioParts({ left }).failed(), "D70 one part cannot crossfade");
        require(session.moveParts({ right }, 0, 1.0 * beatsPerSecond).wasOk() && session.crossfadeAudioParts({ left, right }).getErrorMessage() == "The parts do not touch.",
                "D70 a gap is refused");
        require(session.undo(), "D70 back together");
        // Moving the left part rightwards into the right part also forms a crossfade across their overlap.
        require(session.moveParts({ right }, 0, 1.0 * beatsPerSecond).wasOk()
                && view(session, right).overlapInSeconds == 0, "D70 separate parts again");
        require(session.moveParts({ left }, 0, 1.0 * beatsPerSecond).wasOk()
                && near(view(session, right).overlapInSeconds, 0.17, 1.0e-6)
                && near(view(session, right).fadeInSeconds, 0.17, 1.0e-6)
                && near(view(session, left).fadeOutSeconds, 0.17, 1.0e-6),
                "D70 moving the left part rightwards onto the right part generates a crossfade");
        require(session.undo() && session.undo(), "D70 restore before trim/delete checks");

        // ---- A trim that changes the overlap, and a delete that ends it ----
        require(session.trimPartStart(right, session.beatAtSeconds(view(session, right).startSeconds + 0.07)).wasOk()
                && near(view(session, right).fadeInSeconds, 0.10, 1.0e-6) && near(view(session, left).fadeOutSeconds, 0.10, 1.0e-6),
                "D70 a left trim of the later part shortens the crossfade");
        require(session.deletePart(right).wasOk() && view(session, left).fadeOutSeconds == 0 && view(session, left).overlapOutSeconds == 0,
                "D70 deleting a part ends its crossfade");
        require(session.undo() && near(view(session, left).fadeOutSeconds, 0.10, 1.0e-6), "D70 undo restores both");

        // ---- A part lying inside another does not crossfade ----
        {
            require(session.copyPart(left).wasOk(), "D70 copy");
            const auto before = audioParts(session).size();
            require(session.pastePart(AudioEditingChecks::indexOf(session, track), session.beatAtSeconds(10.0)).wasOk() && audioParts(session).size() == before + 1,
                    "D70 paste far away");
            const auto pasted = session.selectedArrangementParts().front();
            require(near(view(session, pasted).fadeInSeconds, 0.5) && view(session, pasted).fadeOutSeconds == 0 && view(session, pasted).overlapInSeconds == 0,
                    "D70 a pasted part carries its fades; the side of a crossfade does not come along");
            require(session.resizePart(pasted, 0.5 * beatsPerSecond).wasOk() && session.moveParts({ pasted }, 0, session.beatAtSeconds(0.5) - session.beatAtSeconds(10.0)).wasOk()
                    && view(session, pasted).overlapInSeconds == 0 && view(session, pasted).overlapOutSeconds == 0,
                    "D70 a short part inside the left piece gets no crossfade");
            require(session.deletePart(pasted).wasOk(), "D70 remove it");
        }

        // ---- Save and reopen ----
        require(session.setCrossfadeShape(right, Shape::convex).wasOk(), "D70 back to Equal power");
        const auto song = directory.getChildFile("Fades.composer");
        require(session.save(song).wasOk(), "D70 save");
        {
            ProjectSession reopened(directory.getChildFile("Reopen"));
            require(reopened.open(song).wasOk(), "D70 reopen");
            const auto again = audioParts(reopened);
            require(again.size() == 2, "D70 both pieces reopen");
            const auto a = view(reopened, again[0].identity), b = view(reopened, again[1].identity);
            require(near(a.fadeInSeconds, 0.5) && near(a.fadeOutSeconds, 0.10, 1.0e-6) && near(b.fadeInSeconds, 0.10, 1.0e-6) && b.fadeOutSeconds == 0
                    && b.fadeInShape == Shape::convex && a.fadeOutShape == Shape::convex && near(b.overlapInSeconds, 0.10, 1.0e-6) && !reopened.isModified(),
                    ("D70 every fade, shape and crossfade survives save and reopen; opening is no edit: " + juce::String(a.fadeInSeconds) + " " + juce::String(a.fadeOutSeconds)
                     + " " + juce::String(b.fadeInSeconds) + " " + juce::String(b.fadeOutSeconds) + " " + juce::String((int) b.fadeInShape) + juce::String((int) a.fadeOutShape)
                     + " " + juce::String(b.overlapInSeconds) + " " + juce::String((int) reopened.isModified())).toRawUTF8());
        }

        // ---- A document from before D70: its overlaps keep summing until an edit changes them ----
        {
            auto xml = juce::parseXML(song.getChildFile("Project.xml"));
            require(xml != nullptr, "D70 read the saved document");
            int clips = 0;
            std::function<void(juce::XmlElement&)> strip = [&](juce::XmlElement& e)
            {
                if (e.hasTagName("AUDIOCLIP"))
                {
                    ++clips;
                    for (const auto* name : { "fadeIn", "fadeOut", "fadeInType", "fadeOutType", "composerCrossfadeIn", "composerCrossfadeOut" }) e.removeAttribute(name);
                }
                for (auto* child : e.getChildIterator()) strip(*child);
            };
            strip(*xml);
            require(clips == 2, "D70 two audio clips in the document");
            const auto older = directory.getChildFile("Older.composer");
            older.getChildFile("Audio").createDirectory();
            require(song.getChildFile("Audio").copyDirectoryTo(older.getChildFile("Audio")) && xml->writeTo(older.getChildFile("Project.xml")), "D70 an older document");
            ProjectSession reopened(directory.getChildFile("Older"));
            require(reopened.open(older).wasOk(), "D70 open the older document");
            const auto again = audioParts(reopened);
            require(again.size() == 2 && near(view(reopened, again[1].identity).overlapInSeconds, 0.10, 1.0e-6)
                    && view(reopened, again[1].identity).fadeInSeconds == 0 && view(reopened, again[0].identity).fadeOutSeconds == 0 && !reopened.isModified(),
                    "D70 an overlap saved before D70 opens summed, and opening it changes nothing");
            require(reopened.moveParts({ again[1].identity }, 0, 0.02 * reopened.beatAtSeconds(1.0)).wasOk()
                    && near(view(reopened, again[1].identity).fadeInSeconds, 0.08, 1.0e-6), "D70 an edit that changes that overlap crossfades it");
        }

        // ---- The anti-click setting: an application preference, never in the document ----
        {
            const bool couldUndo = session.canUndo(), wasModified = session.isModified();
            require(!session.antiClickFades() && session.setAntiClickFades(true).wasOk() && session.antiClickFades(), "D70 anti-click on");
            require(session.canUndo() == couldUndo && session.isModified() == wasModified, "D70 the setting is no undo step and does not modify the document");
            require(session.setAntiClickFades(false).wasOk() && !session.antiClickFades(), "D70 anti-click off");
        }
        std::cout << "D70 fades and crossfades session checks PASS\n";
    }
};
}
