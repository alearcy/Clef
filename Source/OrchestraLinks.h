#pragma once
// D154: which parts Clef writes for an orchestration, read from the edit's state. Kept apart from Orchestra.h so that
// the articulation checks (ArticulationDirections.h) can tell a linked part: what it holds is derived, so it gives way.
#include <juce_data_structures/juce_data_structures.h>

namespace composer::orchestra
{
inline const juce::Identifier listID { "composerOrchestrations" }, linkedID { "linked" };
inline bool isLinked(const juce::ValueTree& edit, const juce::String& part)
{
    for (const auto& item : edit.getChildWithName(listID))
        for (const auto& player : item)
            if (player[linkedID].toString() == part) return true;
    return false;
}
}
