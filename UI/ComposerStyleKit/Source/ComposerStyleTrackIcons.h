#pragma once
#include "ComposerStyle.h"
#include <vector>

// D149: the monochrome icons a track or folder can carry: 137 drawings, 88 of them also as an ensemble. An icon is a
// stable text identifier ("violin", "violin.ensemble") that projects store; never rename one. Message thread only.
namespace composer::style
{
namespace trackIcon
{
struct Item
{
    juce::String id, name, family; // "violin.ensemble", "Violin Ensemble", "Strings"
    juce::String words;            // lower case: everything the picker's search looks in
};
// Every icon in the picker's order, each instrument followed by its ensemble.
const std::vector<Item>& all();
juce::StringArray families();
// Null for an identifier this version does not know.
const Item* find(const juce::String& id);
// The search: every word of the query, in English or Italian, singular or plural. An empty query matches all.
bool matches(const Item&, const juce::String& query);
// The icon a track name asks for, or an empty string. The longest instrument name wins; a plural, a range ("1-4") or a
// word such as "section" gives the ensemble, "solo" the single instrument.
juce::String fromName(const juce::String& trackName);
}
// Draws the icon in the largest square centred in `area`; false (and nothing drawn) for an unknown identifier.
bool drawTrackIcon(juce::Graphics&, const juce::String& id, juce::Rectangle<float> area, juce::Colour);
}
