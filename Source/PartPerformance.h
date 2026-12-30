#pragma once
// D132, D133: how a MIDI part is performed: the articulations its notes ask for on the track's Articulation Split, and
// its dynamics as velocity and controllers. Classify Articulations and Write Dynamics put them in a part as undo steps;
// the Orchestra (D154) derives them for its linked parts. Message thread only.
#include "ArticulationClassifier.h"
#include "ArticulationDirections.h"
#include "DynamicsWriting.h"

namespace composer
{
class ProjectSession;

namespace performance
{
// The track's Articulation Split, or null.
const directions::Target* splitOf(const std::vector<directions::Target>&, const juce::ValueTree& track);
// The library a split was loaded from: the project's own copy.
std::optional<articulationmap::Map> libraryOf(const ProjectSession&, const directions::Target&);
// What Classify Articulations writes on that split: each change on the row linked to its articulation, else on Sustain.
std::vector<directions::Direction> generated(const directions::Target&, const std::vector<classifier::Change>&);

// What Write Dynamics leaves in a part, as one fingerprint: it tells an edit by hand from its own values.
inline const juce::Identifier dynamicsWrittenID { "composerDynamicsWritten" };
juce::String dynamicsFingerprint(tracktion::MidiClip&);
}
}
