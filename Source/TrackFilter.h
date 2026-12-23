#pragma once
#include <juce_core/juce_core.h>
#include <vector>

namespace composer::trackFilter
{
// D101: the track search's matching, shared by the arrangement and the mixer. A query is trimmed and
// case-folded once; a name matches when it contains the query. View state only: never saved or undone.
inline juce::String normalised(const juce::String& query) { return query.trim().toLowerCase(); }
// Where a normalised query starts in `name`, or -1 (an empty query matches nothing).
inline int find(const juce::String& name, const juce::String& query)
{
    return query.isEmpty() ? -1 : name.toLowerCase().indexOf(query);
}
inline bool matches(const juce::String& name, const juce::String& query) { return find(name, query) >= 0; }
// D144: what a match washes in the `shown` lines of a shortened name: the match where a line still holds it,
// otherwise every line, whole. One span per line; a length of 0 washes nothing.
struct Span { int start = 0, length = 0; };
inline std::vector<Span> spans(const juce::String& name, const juce::StringArray& shown, const juce::String& query)
{
    std::vector<Span> result(static_cast<size_t>(shown.size()));
    if (!matches(name, query)) return result;
    for (int i = 0; i < shown.size(); ++i)
        if (const int start = find(shown[i], query); start >= 0)
        {
            result[static_cast<size_t>(i)] = { start, query.length() };
            return result;
        }
    for (int i = 0; i < shown.size(); ++i) result[static_cast<size_t>(i)] = { 0, shown[i].length() };
    return result;
}
}
