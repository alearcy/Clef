#pragma once
#include "Orchestra.h"
// D154 — the orchestration in the project: voices given to players, linked parts that follow their source, what is in
// the undo history, moving, cutting and deleting, writing and linking again, new players, save and reopen. The voice
// finding and what a player plays are covered by Tests/VoiceLineTests.cpp.

namespace composer
{
struct OrchestraChecks
{
    static bool near(double a, double b) { return std::abs(a - b) < 1.0e-4; }
    static std::vector<juce::ValueTree> clips(const ProjectSession& s, const juce::ValueTree& track)
    {
        std::vector<juce::ValueTree> result;
        for (auto* clip : s.channelOf(track)->getClips()) result.push_back(clip->state);
        return result;
    }
    static std::vector<int> pitches(const ProjectSession& s, const juce::ValueTree& track)
    {
        std::vector<int> result;
        const auto all = clips(s, track);
        if (all.size() != 1) return { -static_cast<int>(all.size()) };
        for (const auto& note : s.notes(all.front())) result.push_back(note.value.pitch);
        return result;
    }
    struct Set
    {
        ProjectSession s;
        Orchestra o { s };
        juce::ValueTree source, sourceTrack, violins, cellos;
        explicit Set(const juce::File& directory, const char* name) : s(directory.getChildFile(name))
        {
            require(s.addTrack().wasOk() && s.addTrack().wasOk(), "Two more tracks");
            const auto tracks = channelTracks(*s.edit);
            sourceTrack = tracks[0]->state; violins = tracks[1]->state; cellos = tracks[2]->state;
            tracks[1]->setName("Violins I"); tracks[2]->setName("Cellos");
            for (auto* c : tracks[0]->getClips()) if (auto* midi = dynamic_cast<te::MidiClip*>(c)) source = midi->state;
            if (!source.isValid())
            {
                require(s.addPart(0, 0, 8).wasOk(), "A source part");
                source = clips(s, sourceTrack).front();
            }
            require(s.selectPart(source), "The source is selected");
            for (const auto& note : s.notes()) require(s.deleteNotes({ note.identity }).wasOk(), "An empty source");
            std::vector<juce::ValueTree> added;
            require(s.addNotes({ { 0, 2, 76, 100 }, { 0, 2, 67, 80 }, { 0, 2, 60, 80 }, { 0, 2, 43, 90 }, { 2, 2, 74, 100 }, { 2, 2, 41, 90 } }, added).wasOk(), "Four voices");
        }
    };

    static void follow(const juce::File& directory)
    {
        Set t(directory, "Follow");
        auto& [s, o, source, sourceTrack, violins, cellos] = t;
        require(!o.any() && o.openRefusal({}).isNotEmpty() && o.openRefusal(source).isEmpty(), "A MIDI part can be orchestrated");
        require(o.open(source).wasOk() && o.any() && o.picture().voices.roles.size() == 4 && !o.picture().sourcePlays, "Four voices found");
        require(s.edit->getUndoManager().getUndoDescription() == "Orchestrate", "One named step");
        require(o.picture().player(sourceTrack) == nullptr && o.picture().player(violins) != nullptr && o.picture().player(violins)->instrument == "Violin"
                    && o.picture().player(cellos)->playing.low == 36, "Players are the other MIDI tracks, with the range of their name");

        require(o.setRoles(violins, 1u).wasOk() && o.setRoles(cellos, 1u << orchestra::bassRole).wasOk(), "Two players");
        require(pitches(s, violins) == std::vector<int>({ 76, 74 }) && pitches(s, cellos) == std::vector<int>({ 43, 41 }), "Each plays its voice");
        require(s.partMuted(source) && o.picture().linked == 2 && !o.picture().sourcePlays, "The source is muted once its voices play");
        const auto linked = clips(s, violins).front();
        require(s.notes(linked).front().value.velocity == 100, "Velocities stay");

        // The source is edited: the parts follow, and the edit is the only step.
        require(s.selectPart(source), "Back to the source");
        auto note = s.notes().front();
        for (const auto& candidate : s.notes()) if (candidate.value.pitch == 76) note = candidate;
        auto value = note.value; value.pitch = 79;
        require(s.editNotes({ { note.identity, value } }).wasOk(), "The melody changes");
        o.sync();
        require(pitches(s, violins) == std::vector<int>({ 79, 74 }), "and the violins with it");
        require(s.undo(), "One undo"); o.sync();
        require(pitches(s, violins) == std::vector<int>({ 76, 74 }), "takes both back");
        require(s.redo(), "One redo"); o.sync();
        require(pitches(s, violins) == std::vector<int>({ 79, 74 }), "brings both again");
        require(s.undo(), "Back"); o.sync();
        require(s.undo() && clips(s, cellos).empty() && s.undo() && clips(s, violins).empty() && !s.partMuted(source), "Undo is never trapped by a derived note");
        o.sync();
        require(s.redo() && s.redo(), "Redo gives the voices again"); o.sync();
        require(pitches(s, violins) == std::vector<int>({ 76, 74 }) && pitches(s, cellos) == std::vector<int>({ 43, 41 }) && s.partMuted(source), "with their notes");

        // Octave, doubling, range.
        require(o.setOctave(violins, 1).wasOk() && pitches(s, violins) == std::vector<int>({ 88, 86 }), "Octave");
        require(o.setOctave(violins, 0).wasOk() && o.setDoubling(cellos, 1).wasOk() && pitches(s, cellos).size() == 4, "Doubling");
        require(o.setDoubling(cellos, 0).wasOk() && o.setInstrument(cellos, "Violin").wasOk() && pitches(s, cellos) == std::vector<int>({ 55, 65 })
                    && o.picture().player(cellos)->moved == 2, "Another instrument moves what it cannot play");
        require(o.setInstrument(cellos, {}).wasOk() && o.picture().player(cellos)->moved == 0, "By its name again");

        // Corrections.
        require(s.selectPart(source), "Source");
        juce::ValueTree low;
        for (const auto& n : s.notes()) if (n.value.pitch == 41) low = n.identity;
        require(o.setNoteRole({ low }, 0).wasOk() && pitches(s, violins) == std::vector<int>({ 76, 74, 65 }), "A corrected note goes to the violins, inside their range");
        require(pitches(s, cellos) == std::vector<int>({ 43 }) && o.picture().voices.byHand == 1, "and leaves the cellos");
        require(o.clearCorrections().wasOk() && pitches(s, violins) == std::vector<int>({ 76, 74 }), "Corrections cleared");

        // Moving a voice; a player without one has no part.
        require(o.moveRole(violins, cellos, 0).wasOk() && clips(s, violins).empty() && pitches(s, cellos).size() == 4, "A voice moves");
        require(s.undo(), "in one step"); o.sync();
        require(pitches(s, violins) == std::vector<int>({ 76, 74 }), "Taken back");
        require(o.setSourcePlays(true).wasOk() && !s.partMuted(source) && o.setSourcePlays(false).wasOk() && s.partMuted(source), "The source may play too");
        require(o.setRoles(violins, 0).wasOk() && o.setRoles(cellos, 0).wasOk() && !s.partMuted(source), "With no player the source sounds again");
    }

    static void editing(const juce::File& directory)
    {
        Set t(directory, "Editing");
        auto& [s, o, source, sourceTrack, violins, cellos] = t;
        require(o.open(source).wasOk() && o.setRoles(violins, 1u).wasOk() && o.setRoles(cellos, 1u << 7).wasOk(), "Two players");
        const auto part = clips(s, violins).front();
        const auto start = [&s](const juce::ValueTree& p) { return s.partStartInBeats(*s.findPart(p)); };

        // A linked part is read only on its own.
        require(s.movePart(part, 1, 4).failed() && s.resizePart(part, 2).failed() && s.trimPartStart(part, 1).failed() && s.splitParts({ part }, { 1 }, false).failed(),
                "A linked part does not move, trim or split alone");
        require(s.selectPart(part), "It can be looked at");
        const auto first = s.notes().front();
        std::vector<juce::ValueTree> added;
        require(s.editNotes({ { first.identity, { 0, 1, 80, 80 } } }).failed() && s.deleteNotes({ first.identity }).failed() && s.addNotes({ { 0, 1, 60, 80 } }, added).failed(),
                "but its notes are not edited");
        require(s.splitParts({ source }, { 1 }, false).failed(), "Nor is the source cut away from its players");

        // The source takes its parts along, in one step.
        require(s.movePart(source, 0, 4).wasOk() && near(start(source), 4) && near(start(part), 4) && near(start(clips(s, cellos).front()), 4), "Moved together");
        o.sync();
        require(s.undo() && near(start(source), 0) && near(start(part), 0), "One undo for all"); o.sync();
        require(s.moveParts({ source, part }, 0, 2).wasOk() && near(start(part), 2) && s.undo(), "Both selected: moved once"); o.sync();
        const auto length = [&s](const juce::ValueTree& p) { for (const auto& each : s.parts()) if (each.identity == p) return each.length; return -1.0; };
        const auto before = length(source);
        require(s.resizePart(source, 24).wasOk() && near(length(part), 24), "The source gets longer, and its parts with it"); o.sync();
        require(s.undo() && near(length(part), before), "One undo"); o.sync();
        require(s.selectPart(source) && s.addNotes({ { before, 2, 72, 80 } }, added).wasOk() && length(source) > before, "A note after the end grows the source"); o.sync();
        require(near(length(part), length(source)) && pitches(s, violins) == std::vector<int>({ 76, 74, 72 }), "and its parts");
        require(s.undo(), "One undo"); o.sync();
        require(near(length(part), before) && pitches(s, violins) == std::vector<int>({ 76, 74 }), "takes the growth back");

        // A copy is an ordinary part.
        require(s.duplicatePart(part).wasOk() && clips(s, violins).size() == 2, "Duplicated");
        for (const auto& c : clips(s, violins)) if (c != part) require(s.partLocked(c).wasOk(), "A copy can be edited");
        require(s.undo(), "Copy away"); o.sync();

        // Deleting a linked part rests its player.
        require(s.deletePart(part).wasOk(), "Deleted"); o.sync();
        require(o.picture().player(violins)->playing.roles == 0 && clips(s, violins).empty(), "The violins rest");
        require(s.undo(), "One undo"); o.sync();
        require(o.picture().player(violins)->playing.roles == 1 && pitches(s, violins) == std::vector<int>({ 76, 74 }), "gives their voice back");

        // Deleting the source keeps what it wrote.
        require(s.deletePart(source).wasOk(), "The source goes"); o.sync();
        require(!o.any() && pitches(s, violins) == std::vector<int>({ 76, 74 }) && s.partLocked(clips(s, violins).front()).wasOk(), "its parts stay as ordinary ones");
        require(s.undo(), "One undo"); o.sync();
        require(o.any() && o.picture().linked == 2 && pitches(s, violins) == std::vector<int>({ 76, 74 }) && s.partLocked(clips(s, violins).front()).failed(), "links them again");
        require(s.deleteTracks({ cellos }).wasOk(), "A player's track goes"); o.sync();
        require(o.picture().linked == 1 && s.undo(), "with its part"); o.sync();
        require(o.picture().linked == 2, "and is back");
    }

    static juce::ValueTree withoutIDs(const juce::ValueTree& clip)
    {
        auto copy = clip.createCopy();
        copy.removeProperty("id", nullptr);
        return copy;
    }
    static void writing(const juce::File& directory)
    {
        Set t(directory, "Writing");
        auto& [s, o, source, sourceTrack, violins, cellos] = t;
        require(o.write().failed() && o.open(source).wasOk() && o.write().failed(), "Nothing to write yet");
        require(o.setRoles(violins, 1u).wasOk() && o.setRoles(cellos, 1u << 7).wasOk(), "Two players");
        require(o.write(clips(s, violins).front()).wasOk() && o.picture().linked == 1 && o.picture().written == 1, "One part written");
        const auto linkedClip = withoutIDs(clips(s, cellos).front());
        require(o.write().wasOk() && o.picture().linked == 0 && o.picture().written == 2 && o.editedParts() == 0, "Then the rest");
        require(withoutIDs(clips(s, cellos).front()).isEquivalentTo(linkedClip), "A written part is the linked one with its own identity, so it plays, freezes and renders the same");
        const auto written = clips(s, violins).front();
        require(s.partLocked(written).wasOk() && s.selectPart(written), "A written part is ordinary");
        const auto first = s.notes().front();
        require(s.editNotes({ { first.identity, { 0, 1, 81, 80 } } }).wasOk() && o.editedParts() == 1, "Edited by hand");
        require(o.setRoles(violins, 3u).wasOk() && pitches(s, violins).front() == 81, "A written part is never rewritten");
        require(s.undo(), "Back"); o.sync();
        require(o.linkAgain(true).wasOk() && o.picture().linked == 1 && pitches(s, violins).front() == 81, "Link again keeps the edited one");
        require(s.undo(), "Back"); o.sync();
        require(o.linkAgain(false).wasOk() && o.picture().linked == 2 && pitches(s, violins) == std::vector<int>({ 76, 74 }), "or replaces it");
        require(s.undo(), "One undo"); o.sync();
        require(pitches(s, violins).front() == 81 && o.picture().written == 2, "returns the edited part");
        require(s.redo(), "Linked"); o.sync();
        require(o.remove().wasOk() && !o.any() && clips(s, violins).empty() && !s.partMuted(source), "Removed, with its linked parts; the source sounds");
        require(s.undo(), "One undo"); o.sync();
        require(o.picture().linked == 2 && s.partMuted(source), "brings it back");
    }

    static void newPlayers(const juce::File& directory)
    {
        Set t(directory, "Players");
        auto& [s, o, source, sourceTrack, violins, cellos] = t;
        require(o.open(source).wasOk(), "Open");
        const auto before = s.trackNames();
        require(o.addEnsemble(0).wasOk(), "A string section");
        const auto names = s.trackNames();
        require(names.size() == before.size() + 5 && names[1] == "Violins I 2" && names[5] == "Basses", "Five tracks below the source, with free names");
        const auto& players = o.picture().players;
        unsigned given = 0; int active = 0;
        for (const auto& p : players) { given |= p.playing.roles; active += p.active(); }
        require(active == 5 && given == (1u | 2u | 1u << 6 | 1u << 7) && players[4].playing.roles == 1u << 7 && players[4].instrument == "Double bass",
                "Four voices over five players, both ends covered");
        require(s.undo() && s.trackNames() == before, "One undo takes them all away"); o.sync();
        juce::ValueTree flute, horn;
        require(o.addTrack("Flute", flute).wasOk() && o.addTrack("Horn", horn).wasOk() && s.trackNames()[1] == "Flute" && s.trackNames()[2] == "Horn", "New players in order");
        require(o.picture().player(flute)->instrument == "Flute" && o.picture().player(horn)->silent, "Recognised, and without an instrument");

        const auto file = directory.getChildFile("Players.clef");
        require(o.setRoles(flute, 1u).wasOk() && s.save(file).wasOk(), "Saved");
        ProjectSession again(directory.getChildFile("Again"));
        Orchestra reopened(again);
        require(again.open(file).wasOk(), "Reopened");
        reopened.sync();
        require(reopened.any() && reopened.picture().linked == 1 && reopened.picture().players.front().playing.roles == 1u, "The orchestration is in the project");
        require(!again.canUndo() && reopened.picture().players.front().notes.size() == 2, "Following it writes no undo step");
    }

    static void run(const juce::File& directory)
    {
        follow(directory);
        editing(directory);
        writing(directory);
        newPlayers(directory);
    }
};
}
