#pragma once
// Private to the rack files (ProjectSessionRacks.cpp, ProjectSessionMacros.cpp): helpers both use,
// defined in ProjectSessionRacks.cpp.
#include "ProjectSession.h"
#include "RackModulatorNodes.h"

namespace te = tracktion;

namespace composer
{
juce::Result validateArticulationBase(te::Edit& edit, te::AutomatableParameter& parameter, float value);
te::RackType::Ptr findRack(te::Edit& edit, const juce::String& id);
te::Plugin* findNode(te::RackType& rack, const juce::String& id);
// Takes a node out of its rack, its cables first. Left to Tracktion, the cables go from inside the node's own removal:
// undo then restores them in another order, and the steps before it, which work by position, undo the wrong items.
void deleteNode(te::RackType& rack, te::Plugin& node);
// D59.3a: a rack in the Plugin slot, where MIDI nodes and instruments belong.
bool isInstrumentRack(te::Edit& edit, te::RackType& rack);
rackNode::MorphNode* morphOf(te::RackType& rack);
te::RackInstance* instrumentRackOf(te::AudioTrack&); // ProjectSession.cpp
// Never drawn as nodes: a split's outlets and the D59.4 snapshot holder.
bool isHidden(const te::Plugin& plugin);
// A new rack: no cables (the user wires In and Out), with its macros.
// The whole tree is built first and added in one undoable step. Built piece by piece, Tracktion's
// constructors added children outside the history (the rack's window state and pins) or from
// inside another undo action (each macro's MODIFIERASSIGNMENTS list), so undo broke the tree and
// redo lost the macros. Every child they would create is here already, so they add nothing.
// D59.5: the same tree feeds the templates, which take their IDs from `nextID` and are remapped on load.
juce::ValueTree newRackTree(const juce::String& name, int macros, const std::function<te::EditItemID()>& nextID);
// The track's racks in chain order: the instrument rack first, then the inserts.
std::vector<te::RackInstance*> trackRacks(te::AudioTrack& track);
}
