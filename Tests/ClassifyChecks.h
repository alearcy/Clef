#pragma once
// D132: the articulation rules, and Classify Articulations on a part, with and without an Articulation Split.
#include "../Source/ArticulationClassifier.h"
#include "../Source/ArticulationLibraries.h"
#include "../Source/DynamicsWriting.h"

namespace composer::classifyChecks
{
using articulationmap::Articulation;
using classifier::Change;

inline std::vector<Articulation> kinds(const std::vector<Change>& changes)
{
    std::vector<Articulation> result;
    for (const auto& change : changes) result.push_back(change.articulation);
    return result;
}

inline void checkRules()
{
    using A = Articulation;
    // Overlapping notes are legato, both ends of each overlap.
    require(kinds(classifier::classify({ { 0, 1.1, 60 }, { 1, 1.1, 62 }, { 2, 1, 64 } })) == std::vector { A::legato },
            "D132 overlapping notes are legato");
    // Four sixteenths in a row are spiccato; three are not.
    require(kinds(classifier::classify({ { 0, 2, 60 }, { 2, 0.2, 60 }, { 2.25, 0.2, 62 }, { 2.5, 0.2, 64 }, { 2.75, 0.2, 65 }, { 3, 2, 67 } }))
                == std::vector { A::sustain, A::spiccato, A::sustain }, "D132 four short notes in a row are spiccato");
    require(kinds(classifier::classify({ { 0, 2, 60 }, { 2, 0.2, 60 }, { 2.25, 0.2, 62 }, { 2.5, 0.2, 64 }, { 3, 2, 67 } }))
                == std::vector { A::sustain }, "D132 three short notes are not spiccato");
    // Eighths followed by rests are staccato; held eighths without a rest are sustain.
    require(kinds(classifier::classify({ { 0, 0.3, 60 }, { 1, 0.3, 62 }, { 2, 0.3, 64 } })) == std::vector { A::staccato },
            "D132 short notes followed by a rest are staccato");
    require(kinds(classifier::classify({ { 0, 0.45, 60 }, { 0.5, 0.45, 62 }, { 1, 0.45, 64 }, { 1.5, 1, 65 } })) == std::vector { A::sustain },
            "D132 eighths without a rest are sustain");
    // Chords: the highest voice decides; the lower long note does not make the attack legato.
    require(kinds(classifier::classify({ { 0, 4, 48 }, { 0, 0.3, 72 }, { 1, 0.3, 74 }, { 2, 0.3, 76 } })) == std::vector { A::staccato },
            "D132 the highest voice decides");
    // No flicker: one staccato note among long notes takes its neighbour's articulation.
    const auto smoothed = classifier::classify({ { 0, 1, 60 }, { 1, 1, 62 }, { 2, 0.3, 64 }, { 2.5, 1, 65 }, { 3.5, 1, 67 } });
    require(kinds(smoothed) == std::vector { A::sustain } && smoothed.front().notes == 5, "D132 a single short note takes its neighbour's articulation");
    require(classifier::classify({}).empty(), "D132 no notes, no articulation");
}

inline void checkLevels()
{
    using dynamicsWrite::hairpinShape;
    require(hairpinShape(0, true) == 0 && hairpinShape(1, true) == 1 && hairpinShape(0.5, true) < 0.4
            && hairpinShape(0, false) == 0 && hairpinShape(1, false) == 1 && hairpinShape(0.5, false) > 0.6,
            "D132 a crescendo opens late, a diminuendo drops early");
    const std::vector<dynamics::Mark> marks { { 0, 0, 2 }, { 1, 2, 0 }, { 3, 0, 5 }, { 5, 1, 1 } };
    require(dynamicsWrite::levelAt(marks, 0.5) == 48 && dynamicsWrite::levelAt(marks, 3.5) == 96
            && dynamicsWrite::levelAt(marks, 2) > 48 && dynamicsWrite::levelAt(marks, 2) < 72 && dynamicsWrite::levelAt(marks, 7) == 80
            && dynamicsWrite::levelAt({}, 1) == 80, "D132 levels from marks and hairpins; a hairpin with no mark after moves one level");
    const auto points = dynamicsWrite::curve(marks, 8);
    require(points.front().beat == 0 && points.front().value == 48 && points.back().value == 80 && points.size() < 40
            && std::is_sorted(points.begin(), points.end(), [](const auto& a, const auto& b) { return a.beat < b.beat; }),
            "D132 a thinned controller curve");
}

inline void checkLevelMatching()
{
    auto map = articulationmap::newTemplate("Match");
    require(!dynamicsWrite::levelsDiffer(map), "D133 no offsets, nothing to match");
    map.gain.present = true;
    map.gain.offsetsDb[static_cast<size_t>(Articulation::legato)] = -6.0;
    map.gain.offsetsDb[static_cast<size_t>(Articulation::staccato)] = 6.0;
    require(dynamicsWrite::levelsDiffer(map) && dynamicsWrite::levelValue(map, Articulation::sustain) == 100
            && dynamicsWrite::levelValue(map, Articulation::legato) == 127 && dynamicsWrite::levelValue(map, Articulation::staccato) == 71,
            "D133 the reference at 100; 6 dB is a factor of 10^(6/40) on the MIDI volume curve, raised up to 127");
    map.gain.offsetsDb[static_cast<size_t>(Articulation::sustain)] = 12.0; // the reference is always 0
    require(dynamicsWrite::offsetOf(map, Articulation::sustain) == 0.0, "D133 the reference ignores its offset");
}

inline void checkSession(const juce::File& directory)
{
    ProjectSession session(directory.getChildFile("D132Classify"));
    const auto track = session.trackIdentity(0);
    const auto part = session.selectedPart();
    require(session.resizePart(part, 8).wasOk(), "D132 part length");
    std::vector<juce::ValueTree> added;
    require(session.addNotes({ { 0, 1.1, 60, 90 }, { 1, 1, 62, 90 }, { 4, 0.2, 60, 90 }, { 4.25, 0.2, 62, 90 }, { 4.5, 0.2, 64, 90 },
                               { 4.75, 0.2, 65, 90 }, { 5, 0.2, 67, 90 } }, added).wasOk(), "D132 notes");
    auto plan = session.classifyPlan({ part });
    require(plan.midiParts == 1 && plan.needSplit.size() == 1 && plan.handMadeParts == 0, "D132 the track needs an Articulation Split");
    const auto history = session.undoDescription();
    require(session.classifyArticulations({ part }, nullptr).failed() && session.instrumentRack(track).isEmpty()
            && session.undoDescription() == history, "D132 without a library nothing changes");

    const auto library = articulationmap::newTemplate("Classify");
    std::array<int, articulationmap::articulationCount> counts {};
    require(session.classifyArticulations({ part }, &library, &counts).wasOk(), "D132 classify with a library");
    require(session.instrumentRack(track).isNotEmpty() && session.classifyPlan({ part }).needSplit.empty(), "D132 the split was added");
    const auto made = session.articulationDirections(part);
    require(made.size() == 2 && made[0].beat == 0 && made[0].abstract == "legato" && made[1].beat == 4 && made[1].abstract == "spiccato"
            && made[0].generated && made[1].generated && made[0].available, "D132 generated legato, then spiccato");
    require(counts[static_cast<size_t>(Articulation::legato)] == 2 && counts[static_cast<size_t>(Articulation::spiccato)] == 5, "D132 counts");
    require(session.undoDescription() == "Classify Articulations" && session.undo() && session.instrumentRack(track).isEmpty() && session.articulationDirections(part).empty() && session.redo(),
            "D132 one undo step, the split included");

    // A direction set by hand makes the part ask before classifying again; classifying replaces it.
    auto mine = made[1];
    mine.id.clear();
    mine.beat = 6;
    require(session.setArticulationDirection(part, mine).wasOk() && session.classifyPlan({ part }).handMadeParts == 1, "D132 a hand-made direction");
    require(session.classifyArticulations({ part }, nullptr).wasOk() && session.articulationDirections(part).size() == 2
            && session.classifyPlan({ part }).handMadeParts == 0, "D132 classify replaces all directions with generated ones");
    require(session.classifyArticulations({}, nullptr).failed(), "D132 needs MIDI parts");

    // Write Dynamics: legato is CC1 (notes keep their velocity), spiccato is velocity.
    require(session.setScoreDynamics(part, { { 0, 0, 2 }, { 4, 0, 6 } }, "Dynamics").wasOk(), "D132 dynamics marks");
    require(session.dynamicsEditedParts({ part }) == 0 && session.writeDynamics({ part }).wasOk()
            && session.undoDescription() == "Write Dynamics", "D132 write dynamics, one undo step");
    const auto velocities = [&]
    {
        std::vector<int> result;
        for (const auto& note : session.notes(part)) result.push_back(note.value.velocity);
        return result;
    };
    const auto written = velocities();
    require(written.size() == 7 && written[0] == 90 && written[1] == 90 && written[2] == 112 && written[6] == 112,
            "D132 velocity for spiccato only");
    const auto cc1 = session.controllerPoints(part, 1);
    require(!cc1.empty() && cc1.front().value == 48 && cc1.back().value == 112 && session.controllerPoints(part, 11).empty(),
            "D132 a CC1 curve over the whole part, no CC11");
    auto changed = session.notes(part)[2];
    changed.value.velocity = 70;
    require(session.editNotes({ changed }).wasOk() && session.dynamicsEditedParts({ part }) == 1, "D132 a hand edit is noticed");
    require(session.writeDynamics({ part }).wasOk() && velocities()[2] == 112 && session.dynamicsEditedParts({ part }) == 0,
            "D132 writing again replaces the edit");

    // D133: level matching on CC7. Without offsets nothing is written; with legato 0 and spiccato +6 dB it steps 100 -> 71.
    require(session.controllerPoints(part, 7).empty(), "D133 no offsets, no CC7");
    {
        const auto trackRack = session.instrumentRack(track);
        const auto splitId = RackMidiChecks::node(*session.rack(trackRack), rackNode::articulationType)->id;
        auto matched = library;
        matched.gain.present = true;
        matched.gain.offsetsDb[static_cast<size_t>(Articulation::spiccato)] = 6.0;
        require(session.loadArticulationLibrary(trackRack, splitId, matched).wasOk() && session.writeDynamics({ part }).wasOk(), "D133 write with offsets");
        const auto cc7 = session.controllerPoints(part, 7);
        require(cc7.size() == 3 && cc7[0].beat == 0 && cc7[0].value == 100 && cc7[1].value == 100 && cc7[1].beat > 3.9 && cc7[1].beat < 4
                && cc7[2].beat == 4 && cc7[2].value == 71, "D133 CC7 steps with the articulation");
        require(session.undoDescription() == "Write Dynamics" && session.undo() && session.controllerPoints(part, 7).empty() && session.redo(), "D133 one undo step");
        require(session.dynamicsEditedParts({ part }) == 0, "D133 the CC7 is part of the written fingerprint");
    }

    // On a rack where MIDI In feeds a node, the split goes between them.
    require(session.addTrack().wasOk(), "D132 second track");
    const auto second = session.selectedTrackIdentity();
    require(session.addInstrumentRack(second).wasOk(), "D132 second rack");
    const auto rack = session.instrumentRack(second);
    require(session.addRackNode(rack, rackNode::transposeType, {}).wasOk(), "D132 a MIDI node");
    const auto transpose = RackMidiChecks::node(*session.rack(rack), rackNode::transposeType)->id;
    require(session.connectRack(rack, { ProjectSession::rackInput, 0, transpose, 0 }).wasOk(), "D132 In feeds the node");
    require(session.addArticulationSplit(second, library).wasOk(), "D132 split added on a cabled rack");
    const auto model = *session.rack(rack);
    const auto split = RackMidiChecks::node(model, rackNode::articulationType)->id;
    const auto cabled = [&](const juce::String& from, const juce::String& to)
    { return std::any_of(model.cables.begin(), model.cables.end(), [&](const auto& c) { return c.source == from && c.dest == to && c.sourcePin == 0; }); };
    require(cabled(ProjectSession::rackInput, split) && cabled(split, transpose) && !cabled(ProjectSession::rackInput, transpose),
            "D132 MIDI In -> split -> what In fed");
    require(session.articulationRowLink(rack, split, 0) == "sustain", "D132 the split is loaded with the library");
}
}

namespace composer
{
inline void checkClassify(const juce::File& directory)
{
    classifyChecks::checkRules();
    classifyChecks::checkLevels();
    classifyChecks::checkLevelMatching();
    classifyChecks::checkSession(directory);
}
}
