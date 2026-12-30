#pragma once
#include "OrchestraChecks.h"
// D154, step 4 — the expression of the linked parts: libraries, articulations, dynamics and levels, derived like their
// notes and equal to what Classify Articulations and Write Dynamics (D132, D133) put in the written part.

namespace composer
{
struct OrchestraExpressionChecks
{
    static void run(const juce::File& directory)
    {
        using A = articulationmap::Articulation;
        OrchestraChecks::Set set(directory, "Expression");
        auto& s = set.s;
        auto& o = set.o;
        const auto step = [&] { return s.undoDescription(); };
        const auto part = [&] { return o.picture().player(set.violins)->part; };
        const auto changes = [&] { std::vector<std::pair<double, juce::String>> all; for (const auto& d : s.articulationDirections(part())) all.push_back({ d.beat, d.abstract }); return all; };
        const auto count = [&](A a) { return o.picture().player(set.violins)->articulations[static_cast<size_t>(a)]; };
        using Changes = std::vector<std::pair<double, juce::String>>;
        require(o.open(set.source).wasOk() && o.setRoles(set.violins, 1u).wasOk() && o.setRoles(set.cellos, 1u << orchestra::bassRole).wasOk(), "Two players");
        require(o.picture().expression == orchestra::Expression {} && o.picture().libraries.size() == 2 && o.picture().libraries[0].name == "Violins I" && o.picture().libraries[0].library.isEmpty()
                    && !o.picture().player(set.violins)->split && changes().empty() && s.controllerPoints(part(), 1).empty() && o.picture().marks.empty(), "Without a library and marks: the notes only");

        // A library: the split is added, and the notes are classified outside the history.
        auto library = articulationmap::newTemplate("Expression");
        library.gain.present = true;
        library.gain.offsetsDb[static_cast<size_t>(A::staccato)] = 6.0;
        require(o.setLibrary({ set.violins }, &library).wasOk() && step() == "Articulation library" && o.picture().libraries[0].library == "Expression" && o.picture().player(set.violins)->mapped
                    && o.picture().levelsDiffer && o.picture().libraries[1].library.isEmpty(), "A library for one player");
        require(changes() == Changes { { 0, "sustain" } } && count(A::sustain) == 2, "Two held notes are sustain");
        for (const auto& d : s.articulationDirections(part())) require(d.available && d.generated && !d.substituted, "on the row of the split");
        require(s.undo(), "Undo"); o.sync();
        require(s.instrumentRack(set.violins).isEmpty() && s.articulationDirections(part()).empty() && !o.picture().player(set.violins)->split && s.redo(), "One step, the split included"); o.sync();
        require(changes() == Changes { { 0, "sustain" } }, "Redo");

        // The articulations follow the notes, and the notation dynamics of the source drive the controllers.
        require(s.selectPart(set.source), "The source");
        std::vector<juce::ValueTree> added;
        require(s.addNotes({ { 4, 0.3, 72, 90 }, { 5, 0.3, 74, 90 }, { 6, 0.3, 76, 90 } }, added).wasOk(), "Three short notes on top"); o.sync();
        require(changes() == Changes { { 0, "sustain" }, { 4, "staccato" } } && count(A::staccato) == 3 && step() != "Articulation library", "They are staccato");
        require(s.setScoreDynamics(set.source, { { 0, 0, 2 }, { 4, 0, 6 } }, "Dynamics").wasOk(), "p, then ff"); o.sync();
        const auto velocities = [&] { std::vector<int> all; for (const auto& n : s.notes(part())) all.push_back(n.value.velocity); return all; };
        require(o.picture().marks.size() == 2 && dynamics::read(part()).size() == 2 && velocities() == std::vector { 100, 100, 112, 112, 112 }, "Velocity for staccato, the source's own for sustain");
        const auto cc1 = s.controllerPoints(part(), 1), cc7 = s.controllerPoints(part(), 7);
        require(cc1.front().value == 48 && cc1.back().value == 112 && cc7.size() == 3 && cc7.front().value == 100 && cc7.back().beat == 4 && cc7.back().value == 71, "CC1 follows the level, CC7 the articulations");
        const auto cellos = o.picture().player(set.cellos)->part;
        require(s.controllerPoints(cellos, 1) == cc1 && s.controllerPoints(cellos, 7).empty() && s.articulationDirections(cellos).empty(), "A player without a library has CC1 only");
        require(o.setExpression({ true, true, false }, "Level match").wasOk() && step() == "Level match" && s.controllerPoints(part(), 7).empty() && s.controllerPoints(part(), 1) == cc1, "No level match, no CC7");
        require(o.setExpression({ false, true, false }, "Classify").wasOk() && changes().empty() && velocities().back() == 90, "Notes only: every note is sustain, so CC1 alone");
        require(o.setExpression({ true, false, true }, "Dynamics").wasOk() && s.controllerPoints(part(), 1).empty() && dynamics::read(part()).empty() && velocities().back() == 90 && changes().size() == 2, "No dynamics: the source's velocities");
        require(s.undo() && s.undo() && s.undo(), "Undo"); o.sync();
        require(s.controllerPoints(part(), 7) == cc7 && s.controllerPoints(part(), 1) == cc1 && changes().size() == 2, "All back");

        // A part that was there and has its own articulations keeps them; the linked one goes without.
        require(o.setNoteRole({}, 0).failed() && s.addPart(1, 0, 8).wasOk(), "Another part in the same bars");
        juce::ValueTree other;
        for (const auto& clip : OrchestraChecks::clips(s, set.violins)) if (clip != part()) other = clip;
        require(s.selectPart(other), "It is selected");
        require(s.addNotes({ { 0, 4, 60, 90 } }, added).wasOk() && s.applyArticulation(other, { s.notes(other).front().identity }, "legato").wasOk(), "with a legato drawn"); o.sync();
        require(changes().empty() && o.picture().player(set.violins)->clash && s.articulationDirections(other).size() == 1 && s.validateArticulationPlayback().wasOk(), "No conflict is made");
        require(s.deletePart(other).wasOk(), "It goes"); o.sync();
        require(changes().size() == 2 && !o.picture().player(set.violins)->clash, "The linked part has its articulations again");

        // No map leaves the split alone; the same library again does not load it twice.
        require(o.setLibrary({ set.violins }, nullptr).wasOk() && step() == "No articulation map" && changes().empty() && o.picture().player(set.violins)->split && o.picture().libraries[0].library.isEmpty()
                    && s.instrumentRack(set.violins).isNotEmpty() && s.controllerPoints(part(), 7).empty(), "No map");
        require(o.setLibrary({ set.violins }, &library).wasOk() && changes().size() == 2 && o.editedRows({ set.violins, set.cellos }) == 0, "and back");
        const auto rack = s.instrumentRack(set.violins);
        require(s.setRackNodeText(rack, RackMidiChecks::node(*s.rack(rack), rackNode::articulationType)->id, "name1", "Mine").wasOk() && o.editedRows({ set.violins, set.cellos }) == 1 && s.undo(), "Rows by hand are noticed"); o.sync();

        const auto file = directory.getChildFile("Expression.clef");
        require(s.save(file).wasOk(), "Saved");
        {
            ProjectSession again(directory.getChildFile("ExpressionAgain"));
            Orchestra reopened(again);
            require(again.open(file).wasOk(), "Reopened"); reopened.sync();
            const auto& p = reopened.picture();
            require(!again.canUndo() && p.linked == 2 && p.libraries[0].library == "Expression" && again.articulationDirections(p.players[0].part).size() == 2 && again.controllerPoints(p.players[0].part, 7).size() == 3,
                    "The same after reopening");
        }

        // Written: the commands of D132 give the same part, and find nothing edited by hand.
        const auto drawn = changes();
        require(o.write().wasOk() && o.picture().written == 2 && o.editedParts() == 0 && changes() == drawn && s.dynamicsEditedParts({ part() }) == 0, "Written as it was");
        require(s.classifyArticulations({ part() }, nullptr).wasOk() && s.writeDynamics({ part() }).wasOk(), "Classify and Write Dynamics");
        require(changes() == drawn && s.controllerPoints(part(), 1) == cc1 && s.controllerPoints(part(), 7) == cc7 && o.editedParts() == 0, "They change nothing");
        require(s.removeControllerLane(part(), 1).wasOk() && o.editedParts() == 0, "A closed lane is no edit");
        auto drawnByHand = s.articulationDirections(part()).back();
        drawnByHand.id.clear();
        drawnByHand.beat = 6;
        require(s.setArticulationDirection(part(), drawnByHand).wasOk() && o.editedParts() == 1, "An articulation by hand is");
        require(o.linkAgain(false).wasOk() && o.picture().linked == 2 && changes() == drawn, "Linked again");
    }
};
}
