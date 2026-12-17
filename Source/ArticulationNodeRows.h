#pragma once
// D128: turns a validated D126 library into the rows of an Articulation Split node. Pure: no JUCE GUI, no Tracktion.
// The node owns the result as its own data; the library file is never written from here.
#include "ArticulationMap.h"
#include <cmath>

namespace composer::articulationmap
{
inline constexpr int nodeMaximumRows = 16;       // ArticulationSplitNode::maximumRows
inline constexpr double nodeMaximumAdvanceMs = 500.0; // ArticulationSplitNode::maximumAdvanceMs
inline constexpr int nodeMaximumZones = 8;       // velocity zones kept per row

struct NodeZone
{
    int low = 0, high = 127;
    double advanceMs = 0.0;
    bool operator==(const NodeZone& o) const { return low == o.low && high == o.high && advanceMs == o.advanceMs; }
};

struct NodeRow
{
    juce::String name;
    juce::String sends;                 // the node's Sends grammar: "C0", "C0,V30", "C#0,CC64:127", "PC 5"
    double advanceMs = 0.0;             // positive: how much earlier the note is sent
    bool skipFirst = false;
    std::vector<NodeZone> zones;        // velocity-zone advances; empty = use advanceMs
    std::optional<double> firstNoteMs;  // advance of the first note after a gap; empty = use the normal one
    juce::String abstract;              // D129: the articulation the row is linked to; not part of "edited"
    bool operator==(const NodeRow& o) const
    { return name == o.name && sends == o.sends && advanceMs == o.advanceMs && skipFirst == o.skipFirst && zones == o.zones && firstNoteMs == o.firstNoteMs; }
};

struct NodeRows
{
    std::vector<NodeRow> rows;
    juce::StringArray warnings;         // things the node cannot express; the row is still created
    bool operator==(const NodeRows& o) const { return rows == o.rows; }
};

inline juce::String titleCase(const juce::String& word)
{ return word.substring(0, 1).toUpperCase() + word.substring(1); }

// One send token for a trigger; empty when the node's Sends grammar has no way to say it.
inline juce::String sendsToken(const Trigger& t)
{
    switch (t.type)
    {
        case Trigger::Type::keyswitch: return noteNameOf(t.note);
        case Trigger::Type::cc: return "CC" + juce::String(t.cc) + ":" + juce::String(t.value);
        case Trigger::Type::programChange: return "PC " + juce::String(t.program);
        case Trigger::Type::channel: return {};
    }
    return {};
}

// A positive advance within the node's range; an unmeasured (null) delay is 0.
inline double advanceFrom(const std::optional<double>& ms)
{ return ms ? juce::jlimit(0.0, nodeMaximumAdvanceMs, std::abs(*ms)) : 0.0; }

// The text a row keeps its velocity zones in: "0-50:333, 51-100:200" (low-high:advance ms), at most 8, ascending, no overlap.
inline juce::String formatZones(const std::vector<NodeZone>& zones)
{
    juce::StringArray parts;
    for (const auto& z : zones) parts.add(juce::String(z.low) + "-" + juce::String(z.high) + ":" + juce::String(z.advanceMs, 0));
    return parts.joinIntoString(", ");
}
inline std::optional<std::vector<NodeZone>> parseZones(const juce::String& raw)
{
    std::vector<NodeZone> zones;
    if (raw.length() > 512) return std::nullopt;
    const auto text = raw.trim();
    if (text.isEmpty()) return zones;
    const auto number = [](const juce::String& s, int maximum) -> std::optional<int>
    {
        const auto t = s.trim();
        if (t.isEmpty() || t.length() > 3 || !t.containsOnly("0123456789")) return std::nullopt;
        const auto n = t.getIntValue();
        return n <= maximum ? std::optional<int>(n) : std::nullopt;
    };
    int previousHigh = -1;
    for (const auto& part : juce::StringArray::fromTokens(text, ",", {}))
    {
        const auto colon = part.indexOfChar(':'), dash = part.indexOfChar('-');
        if (colon < 0 || dash < 0 || dash > colon) return std::nullopt;
        const auto low = number(part.substring(0, dash), 127), high = number(part.substring(dash + 1, colon), 127);
        const auto ms = number(part.substring(colon + 1), static_cast<int>(nodeMaximumAdvanceMs));
        if (!low || !high || !ms || *low > *high || *low <= previousHigh || static_cast<int>(zones.size()) == nodeMaximumZones) return std::nullopt;
        zones.push_back({ *low, *high, static_cast<double>(*ms) });
        previousHigh = *high;
    }
    return zones;
}

inline NodeRows buildRows(const Map& map)
{
    NodeRows result;
    for (const auto& slot : map.articulations)
    {
        if (!slot) continue;
        if (static_cast<int>(result.rows.size()) == nodeMaximumRows)
        { result.warnings.add("An Articulation Split has 16 rows; the rest of the library was left out."); break; }
        const auto& def = *slot;
        NodeRow row;
        row.name = titleCase(nameOf(def.articulation));
        row.abstract = nameOf(def.articulation);
        juce::StringArray parts;
        if (const auto token = sendsToken(def.trigger); token.isNotEmpty()) parts.add(token);
        else result.warnings.add(row.name + ": switching by channel alone is not supported by the node yet; its Sends is empty.");
        if (def.requires_)
        {
            if (const auto token = sendsToken(*def.requires_); token.isNotEmpty()) parts.add(token);
        }
        if (def.trigger.type == Trigger::Type::keyswitch && def.trigger.velocity && *def.trigger.velocity != 100 && !parts.isEmpty())
            parts.add("V" + juce::String(*def.trigger.velocity));
        row.sends = parts.joinIntoString(",");
        row.skipFirst = def.delay.skipFirstNote;
        if (def.delay.mode == Delay::Mode::velocityZones)
        {
            for (const auto& zone : def.delay.zones)
            {
                if (static_cast<int>(row.zones.size()) == nodeMaximumZones) { result.warnings.add(row.name + ": only the first 8 velocity zones are kept."); break; }
                row.zones.push_back({ zone.lowVelocity, zone.highVelocity, advanceFrom(zone.ms) });
            }
        }
        else row.advanceMs = advanceFrom(def.delay.ms);
        if (def.delay.firstNoteOfPhraseMs) row.firstNoteMs = advanceFrom(def.delay.firstNoteOfPhraseMs);
        result.rows.push_back(std::move(row));
    }
    return result;
}

// True when `rows` are exactly what loading `map` would give: the node asks before replacing anything else.
inline bool matchesLibrary(const std::vector<NodeRow>& rows, const Map& map)
{ return rows == buildRows(map).rows; }
}
