#pragma once
#include "ArticulationMap.h"
#include "ArticulationValidation.h"
#include "OrchestraLinks.h"
#include "RackMidiNodes.h"
#include <algorithm>
#include <cmath>
#include <charconv>
#include <functional>
#include <map>
#include <set>
#include <tuple>

namespace composer::directions
{
inline const juce::Identifier listType { "COMPOSERARTICULATIONS" }, itemType { "DIRECTION" },
    idKey { "directionID" }, beatKey { "beat" }, rackKey { "rackID" }, nodeKey { "nodeID" }, rowKey { "rowID" },
    nodeTokenKey { "composerArticulationTargetID" }, rowTokenKey { "composerArticulationRowID" },
    abstractKey { "composerArticulationAbstract" }, // D129: on a direction and on a row's outlet
    generatedKey { "composerArticulationGenerated" }; // D132: written by Classify Articulations, not by hand
inline constexpr double epsilon = 1.0e-9;
inline constexpr size_t maximumDirections = 4096, maximumSpans = 65536;
inline constexpr const char* conflictMessage = "Articulation directions conflict on this track.";

struct Direction
{
    juce::String id;
    double beat = 0;
    juce::String rack, node, row;
    bool available = false;
    juce::String nodeToken, rowToken;
    juce::String abstract;      // D129: "staccato"; empty for a direction made on an unlinked row
    bool generated = false;     // D132: written by Classify Articulations; an edit by hand clears it
    juce::String playsRow;      // view only: the row it resolves to on this track
    bool substituted = false;   // view only: the split has no such articulation
};
struct Part
{
    juce::ValueTree identity, track;
    double start = 0, end = 0, offsetSeconds = 0, loopStart = 0, loopLength = 0;
    bool proxy = true;
    std::vector<Direction> changes;
    bool gives = false; // D154: a linked part, whose directions give way to those of the other parts
};
struct Target
{
    juce::ValueTree track;
    juce::String rack, node, initialRow;
    std::vector<juce::String> rows;
    juce::String nodeToken;
    std::map<juce::String, juce::String> rowTokens;
    std::map<juce::String, juce::String> links; // D129: abstract articulation -> row
};
struct Span
{
    juce::ValueTree part, track;
    juce::String rack, node, row;
    double start = 0, end = 0;
    bool available = false;
    bool substituted = false;
    bool gives = false;
};
using TargetKey = std::tuple<juce::String, juce::String, juce::String>;
inline TargetKey targetKey(const Direction& d) { return { d.nodeToken, d.rack, d.node }; }
inline bool sameTarget(const Direction& a, const Direction& b)
{
    return targetKey(a) == targetKey(b);
}
inline bool validTargetID(const juce::String& id)
{
    const auto parsed = tracktion::EditItemID::fromString(id);
    return parsed.isValid() && parsed.toString() == id;
}
inline bool nativeTarget(const Direction& d, const Target& target)
{ return d.nodeToken == target.nodeToken && d.rack == target.rack && d.node == target.node; }
struct Resolved { juce::String row; bool available = false, substituted = false; };
// D129: the row a direction plays on this split. Its own row wins unless that row is now linked to something
// else while another is linked to the direction's articulation; then that one, Sustain, or the node's default.
inline std::optional<Resolved> resolve(const Direction& d, const Target& target)
{
    const bool own = nativeTarget(d, target);
    const bool ownRow = own && target.rowTokens.count(d.row) != 0 && target.rowTokens.at(d.row) == d.rowToken;
    if (d.abstract.isEmpty())
    {
        if (!own) return std::nullopt;
        return Resolved { d.row, ownRow, false };
    }
    const auto linked = target.links.find(d.abstract);
    if (ownRow)
    {
        const bool otherLink = std::any_of(target.links.begin(), target.links.end(),
            [&](const auto& l) { return l.second == d.row && l.first != d.abstract; });
        if (linked == target.links.end() ? !otherLink : linked->second == d.row) return Resolved { d.row, true, false };
    }
    if (linked != target.links.end()) return Resolved { linked->second, true, false };
    const auto sustain = target.links.find("sustain");
    const auto fallback = sustain != target.links.end() ? sustain->second : target.initialRow;
    if (fallback.isEmpty()) return std::nullopt;
    return Resolved { fallback, true, true };
}
inline bool finiteBeat(const juce::var& value, double& beat)
{
    if (value.isDouble() || value.isInt() || value.isInt64()) beat = static_cast<double>(value);
    else if (value.isString())
    {
        const auto text = value.toString();
        if (text.isEmpty()) return false;
        const auto* start = text.toRawUTF8();
        const auto* finish = start + text.getNumBytesAsUTF8();
        const auto parsed = std::from_chars(start, finish, beat, std::chars_format::general);
        if (parsed.ec != std::errc() || parsed.ptr != finish) return false;
    }
    else return false;
    return std::isfinite(beat);
}
inline juce::Result read(const juce::ValueTree& state, std::vector<Direction>& result)
{
    result.clear();
    int lists = 0;
    for (const auto& child : state) if (child.hasType(listType)) ++lists;
    if (lists > 1) return juce::Result::fail("Invalid articulation direction container.");
    const auto list = state.getChildWithName(listType);
    if (list.getNumChildren() > static_cast<int>(maximumDirections)) return juce::Result::fail("Too many articulation directions in a part.");
    std::set<juce::String> ids;
    std::set<std::pair<TargetKey, double>> positions;
    for (const auto& child : list)
    {
        const auto value = child[beatKey];
        double beat = 0;
        const auto validBeat = finiteBeat(value, beat);
        Direction d { child[idKey].toString(), beat, child[rackKey].toString(), child[nodeKey].toString(), child[rowKey].toString() };
        d.nodeToken = child[nodeTokenKey].toString(); d.rowToken = child[rowTokenKey].toString();
        d.abstract = child[abstractKey].toString();
        d.generated = child[generatedKey];
        if (!child.hasType(itemType) || child.getNumChildren() != 0
            || d.id.isEmpty() || juce::Uuid(d.id).isNull() || juce::Uuid(d.id).toString() != d.id || !ids.insert(d.id).second
            || !validBeat || d.beat < 0
            || !validTargetID(d.rack) || !validTargetID(d.node) || !validTargetID(d.row)
            || juce::Uuid(d.nodeToken).isNull() || juce::Uuid(d.rowToken).isNull()
            || (d.abstract.isNotEmpty() && !articulationmap::articulationFromName(d.abstract))
            || !positions.insert({ targetKey(d), d.beat }).second)
            return juce::Result::fail("Invalid articulation direction data.");
        result.push_back(std::move(d));
    }
    std::sort(result.begin(), result.end(), [](const Direction& a, const Direction& b) { return a.beat < b.beat; });
    return juce::Result::ok();
}
inline juce::ValueTree tree(const std::vector<Direction>& changes, bool newIDs = false)
{
    juce::ValueTree list(listType);
    for (const auto& d : changes)
    {
        juce::ValueTree item(itemType);
        item.setProperty(idKey, newIDs ? juce::Uuid().toString() : d.id, nullptr);
        item.setProperty(beatKey, d.beat, nullptr);
        item.setProperty(rackKey, d.rack, nullptr);
        item.setProperty(nodeKey, d.node, nullptr);
        item.setProperty(rowKey, d.row, nullptr);
        item.setProperty(nodeTokenKey, d.nodeToken, nullptr); item.setProperty(rowTokenKey, d.rowToken, nullptr);
        if (d.abstract.isNotEmpty()) item.setProperty(abstractKey, d.abstract, nullptr);
        if (d.generated) item.setProperty(generatedKey, true, nullptr);
        list.appendChild(item, nullptr);
    }
    return list;
}
inline void write(juce::ValueTree state, const std::vector<Direction>& changes, juce::UndoManager* undo, bool newIDs = false)
{
    if (auto old = state.getChildWithName(listType); old.isValid()) state.removeChild(old, undo);
    if (!changes.empty()) state.appendChild(tree(changes, newIDs), undo);
}
using OwnerTokens = std::map<juce::String, std::pair<juce::String, juce::String>>;
inline void renewOwnerTokens(juce::ValueTree state, OwnerTokens& tokens)
{
    if (state.hasType(tracktion::IDs::PLUGIN))
    {
        const auto type = state[tracktion::IDs::type].toString();
        if (type == articulation::splitType || (type == rackNode::outletType && state.hasProperty(rowTokenKey)))
        {
            const auto key = type == articulation::splitType ? nodeTokenKey : rowTokenKey;
            const auto fresh = juce::Uuid().toString();
            tokens[state[tracktion::IDs::id].toString()] = { state[key].toString(), fresh };
            state.setProperty(key, fresh, nullptr);
        }
    }
    for (auto child : state) renewOwnerTokens(child, tokens);
}
inline void remap(juce::ValueTree state, const tracktion::EditItemID::IDMap& map)
{
    OwnerTokens tokens;
    renewOwnerTokens(state, tokens);
    std::function<void(juce::ValueTree)> visit = [&](juce::ValueTree item)
    {
        if (item.hasType(itemType))
        {
            const auto rack = map.find(tracktion::EditItemID::fromString(item[rackKey].toString()));
            const auto node = map.find(tracktion::EditItemID::fromString(item[nodeKey].toString()));
            const auto row = map.find(tracktion::EditItemID::fromString(item[rowKey].toString()));
            if (rack != map.end() && node != map.end() && row != map.end()
                && tokens.count(node->second.toString()) && tokens.count(row->second.toString())
                && tokens.at(node->second.toString()).first == item[nodeTokenKey].toString()
                && tokens.at(row->second.toString()).first == item[rowTokenKey].toString())
            {
                item.setProperty(rackKey, rack->second.toString(), nullptr); item.setProperty(nodeKey, node->second.toString(), nullptr);
                item.setProperty(rowKey, row->second.toString(), nullptr);
                item.setProperty(nodeTokenKey, tokens.at(node->second.toString()).second, nullptr);
                item.setProperty(rowTokenKey, tokens.at(row->second.toString()).second, nullptr);
            }
            item.setProperty(idKey, juce::Uuid().toString(), nullptr);
        }
        for (auto child : item) visit(child);
    };
    visit(state);
}
inline void collectTargets(const juce::ValueTree& owner, const juce::ValueTree& definitions, const juce::ValueTree& track,
                           std::vector<Target>& result, std::set<juce::String>& visited)
{
    if (owner.hasType(tracktion::IDs::PLUGIN) && owner[tracktion::IDs::type].toString() == tracktion::RackInstance::xmlTypeName)
    {
        const auto id = owner[tracktion::IDs::rackType].toString();
        if (!visited.insert(id).second) return;
        const auto rack = articulation::findRack(definitions, id);
        std::vector<juce::ValueTree> plugins;
        std::function<void(const juce::ValueTree&)> collect = [&](const juce::ValueTree& tree)
        {
            if (tree.hasType(tracktion::IDs::PLUGIN)) plugins.push_back(tree);
            for (const auto& child : tree) collect(child);
        };
        collect(rack);
        for (const auto& plugin : plugins)
            if (plugin.hasType(tracktion::IDs::PLUGIN) && plugin[tracktion::IDs::type].toString() == articulation::splitType)
            {
                Target target { track, id, plugin[tracktion::IDs::id].toString(), {}, {} };
                target.nodeToken = plugin[nodeTokenKey].toString();
                std::vector<std::pair<int, juce::String>> rows;
                for (const auto& outlet : plugins)
                    if (outlet.hasType(tracktion::IDs::PLUGIN) && outlet[tracktion::IDs::type].toString() == rackNode::outletType
                        && outlet[rackNode::outletOfID].toString() == target.node)
                    {
                        const auto rowID = outlet[tracktion::IDs::id].toString();
                        rows.push_back({ static_cast<int>(outlet[rackNode::outletIndexID]), rowID });
                        target.rowTokens[rowID] = outlet[rowTokenKey].toString();
                        if (const auto link = outlet[abstractKey].toString(); link.isNotEmpty()) target.links[link] = rowID;
                    }
                std::sort(rows.begin(), rows.end());
                for (const auto& row : rows) target.rows.push_back(row.second);
                const int active = juce::roundToInt(static_cast<float>(plugin.getProperty("composerArticulation", 0.0f)));
                if (!target.rows.empty()) target.initialRow = target.rows[static_cast<size_t>(juce::jlimit(0, static_cast<int>(target.rows.size()) - 1, active))];
                result.push_back(std::move(target));
            }
        collectTargets(rack, definitions, track, result, visited);
        return;
    }
    for (const auto& child : owner)
        if (!child.hasType(tracktion::IDs::TRACK)) collectTargets(child, definitions, track, result, visited);
}
inline std::vector<Target> targets(tracktion::Edit& edit)
{
    std::vector<Target> result;
    for (auto* track : tracktion::getAudioTracks(edit))
    {
        std::set<juce::String> visited;
        collectTargets(track->state, edit.state, track->state, result, visited);
    }
    std::map<juce::String, float> bases;
    for (auto* plugin : tracktion::getAllPlugins(edit, false))
        if (auto parameter = plugin->getAutomatableParameterByID("articulation")) bases[plugin->itemID.toString()] = parameter->getCurrentBaseValue();
    for (auto& target : result)
        if (const auto base = bases.find(target.node); base != bases.end() && !target.rows.empty())
            target.initialRow = target.rows[static_cast<size_t>(juce::jlimit(0, static_cast<int>(target.rows.size()) - 1, juce::roundToInt(base->second)))];
    for (auto& target : result)
        if (auto rack = edit.getRackList().getRackTypeForID(tracktion::EditItemID::fromString(target.rack)))
            for (auto* plugin : rack->getPlugins())
                if (plugin->itemID.toString() == target.node && !target.rows.empty())
                    if (auto parameter = plugin->getAutomatableParameterByID("articulation"))
                        target.initialRow = target.rows[static_cast<size_t>(juce::jlimit(0, static_cast<int>(target.rows.size()) - 1,
                            juce::roundToInt(parameter->getCurrentBaseValue())))];
    return result;
}
inline constexpr const char* unsupportedPathMessage = "Articulation directions cannot play through an external MIDI plugin before the Split. Directions and routing were kept.";

// Inspect MIDI cables only. An external instrument after the Split is a supported destination.
inline bool unsupportedMidiPath(tracktion::AudioTrack& track, const juce::String& target)
{
    struct Path { bool input = false, opaque = false, found = false; };
    std::set<std::pair<tracktion::RackType*, juce::String>> visiting;
    std::function<Path(tracktion::RackType&, tracktion::EditItemID)> upstream;
    upstream = [&](tracktion::RackType& rack, tracktion::EditItemID destination) -> Path
    {
        const auto key = std::make_pair(&rack, destination.toString());
        if (!visiting.insert(key).second) return { false, true, false };
        Path result;
        for (const auto* cable : rack.getConnections())
        {
            if (cable->destID.get() != destination || cable->destPin.get() != 0 || cable->sourcePin.get() != 0) continue;
            const auto source = cable->sourceID.get();
            if (!source.isValid()) { result.input = true; continue; }
            for (auto* plugin : rack.getPlugins()) if (plugin->itemID == source)
            {
                auto before = upstream(rack, source);
                if (plugin->isEnabled())
                {
                    if (dynamic_cast<tracktion::ExternalPlugin*>(plugin)) before.opaque = true;
                    if (auto* nested = dynamic_cast<tracktion::RackInstance*>(plugin); nested && nested->type)
                    {
                        const auto inside = upstream(*nested->type, {});
                        before.opaque = inside.opaque || (inside.input && before.opaque);
                        before.input = inside.input && before.input;
                    }
                }
                result.input = result.input || before.input;
                result.opaque = result.opaque || before.opaque;
            }
        }
        visiting.erase(key);
        return result;
    };
    std::set<tracktion::RackType*> searching;
    std::function<Path(tracktion::RackType&)> locate = [&](tracktion::RackType& rack) -> Path
    {
        if (!searching.insert(&rack).second) return {};
        for (auto* plugin : rack.getPlugins())
        {
            if (plugin->itemID.toString() == target)
            { auto path = upstream(rack, plugin->itemID); path.found = true; searching.erase(&rack); return path; }
            if (auto* child = dynamic_cast<tracktion::RackInstance*>(plugin); child && child->type)
            {
                auto inside = locate(*child->type);
                if (inside.found)
                {
                    const auto before = upstream(rack, child->itemID);
                    inside.opaque = inside.opaque || (inside.input && before.opaque);
                    inside.input = inside.input && before.input;
                    searching.erase(&rack); return inside;
                }
            }
        }
        searching.erase(&rack); return {};
    };
    std::vector<tracktion::Plugin*> previous;
    for (auto* plugin : track.pluginList)
    {
        if (auto* rack = dynamic_cast<tracktion::RackInstance*>(plugin); rack && rack->type)
        {
            auto path = locate(*rack->type);
            if (path.found)
            {
                if (path.opaque) return true;
                if (!path.input) return false;
                for (auto at = previous.rbegin(); at != previous.rend(); ++at)
                {
                    if (!(*at)->isEnabled()) continue;
                    if (dynamic_cast<tracktion::ExternalPlugin*>(*at)) return true;
                    if (auto* before = dynamic_cast<tracktion::RackInstance*>(*at); before && before->type)
                    { const auto p = upstream(*before->type, {}); if (p.opaque) return true; if (!p.input) return false; }
                }
                return false;
            }
        }
        previous.push_back(plugin);
    }
    return false;
}
inline Part describe(tracktion::MidiClip& clip)
{
    auto& tempo = clip.edit.tempoSequence;
    Part p { clip.state, clip.getTrack()->state, tempo.toBeats(clip.getPosition().getStart()).inBeats(),
        tempo.toBeats(clip.getPosition().getEnd()).inBeats(), clip.getPosition().offset.inSeconds(),
        clip.getLoopStartBeats().inBeats(), clip.getLoopLengthBeats().inBeats(), clip.canUseProxy(), {} };
    read(clip.state, p.changes);
    p.gives = !p.changes.empty() && orchestra::isLinked(clip.edit.state, clip.itemID.toString());
    return p;
}
inline std::vector<Part> parts(tracktion::Edit& edit)
{
    std::vector<Part> result;
    for (auto* track : tracktion::getAudioTracks(edit))
        for (auto* clip : track->getClips()) if (auto* midi = dynamic_cast<tracktion::MidiClip*>(clip)) result.push_back(describe(*midi));
    return result;
}
inline double origin(const Part& p, const tracktion::TempoSequence& tempo)
{
    const auto startTime = tempo.toTime(tracktion::BeatPosition::fromBeats(p.start));
    return p.proxy ? tempo.toBeats(startTime - tracktion::TimeDuration::fromSeconds(p.offsetSeconds)).inBeats()
                   : p.start - p.offsetSeconds * tempo.getBeatsPerSecondAt(startTime);
}
inline juce::Result compile(const std::vector<Part>& parts, const std::vector<Target>& targets,
                            const tracktion::TempoSequence& tempo, std::vector<Span>& spans)
{
    spans.clear();
    for (const auto& part : parts)
    {
        if (!std::isfinite(part.start) || !std::isfinite(part.end) || part.end <= part.start
            || !std::isfinite(part.offsetSeconds) || part.offsetSeconds < 0
            || !std::isfinite(part.loopStart) || !std::isfinite(part.loopLength) || part.loopStart < 0 || part.loopLength < 0)
            return juce::Result::fail("Invalid articulation part mapping.");
        const auto base = origin(part, tempo);
        if (!std::isfinite(base)) return juce::Result::fail("Invalid articulation content origin.");
        const auto sourceEnd = part.loopLength > 0 ? part.loopStart + part.loopLength : part.end - base;
        for (const auto& d : part.changes)
            if (d.beat >= sourceEnd + epsilon) return juce::Result::fail("An articulation direction is outside its part content.");
        for (const auto& target : targets)
        {
            if (target.track != part.track) continue;
            struct Change { double beat; Resolved plays; bool own; };
            std::vector<Change> changes;
            for (const auto& d : part.changes)
                if (const auto plays = resolve(d, target)) changes.push_back({ d.beat, *plays, nativeTarget(d, target) });
            if (changes.empty()) continue;
            // A direction drawn on this split hides one carried from another split at the same beat.
            std::stable_sort(changes.begin(), changes.end(), [](const Change& a, const Change& b)
                { return a.beat == b.beat ? a.own > b.own : a.beat < b.beat; });
            changes.erase(std::unique(changes.begin(), changes.end(), [](const Change& a, const Change& b) { return a.beat == b.beat; }), changes.end());
            const auto append = [&](double from, double to, const Resolved& plays) -> bool
            {
                from = std::max(from, part.start); to = std::min(to, part.end);
                if (to <= from + epsilon) return true;
                if (spans.size() >= maximumSpans) return false;
                spans.push_back({ part.identity, part.track, target.rack, target.node, plays.row, from, to, plays.available, plays.substituted, part.gives });
                return true;
            };
            const auto length = part.loopLength > 0 ? part.loopLength : part.end - base;
            if (!(length > 0)) return juce::Result::fail("Invalid articulation part content.");
            const auto first = part.loopLength > 0 ? std::floor((part.start - base) / length) : 0.0;
            const auto last = part.loopLength > 0 ? std::ceil((part.end - base) / length) : 1.0;
            constexpr double maximumExactInteger = 9007199254740991.0;
            if (!std::isfinite(first) || !std::isfinite(last) || std::abs(first) > maximumExactInteger || std::abs(last) > maximumExactInteger
                || last < first || last - first > static_cast<double>(maximumSpans))
                return juce::Result::fail("Unrepresentable articulation loop mapping.");
            const auto repetitions = static_cast<size_t>(last - first);
            for (size_t index = 0; index < repetitions; ++index)
            {
                const auto repetition = first + static_cast<double>(index);
                const auto from = base + repetition * length;
                const auto loopStart = part.loopLength > 0 ? part.loopStart : 0.0;
                auto at = from;
                Resolved current { target.initialRow, target.rowTokens.count(target.initialRow) != 0, false };
                for (const auto& d : changes)
                    if (d.beat < loopStart - epsilon) current = d.plays;
                for (const auto& d : changes)
                {
                    if (d.beat < loopStart - epsilon || d.beat >= loopStart + length) continue;
                    const auto next = from + d.beat - loopStart;
                    if (!append(at, next, current)) return juce::Result::fail("Too many effective articulation spans.");
                    at = next; current = d.plays;
                }
                if (!append(at, from + length, current)) return juce::Result::fail("Too many effective articulation spans.");
            }
        }
    }
    std::sort(spans.begin(), spans.end(), [](const Span& a, const Span& b) { return a.start < b.start; });
    struct Boundary { double beat; juce::String row; int delta; };
    std::map<std::pair<juce::String, juce::String>, std::vector<Boundary>> boundaries;
    for (const auto& span : spans)
        if (span.available && !span.gives)
        {
            auto& group = boundaries[{ tracktion::EditItemID::fromID(span.track).toString(), span.node }];
            group.push_back({ span.start, span.row, 1 });
            group.push_back({ span.end - epsilon, span.row, -1 });
        }
    for (auto& [target, events] : boundaries)
    {
        std::sort(events.begin(), events.end(), [](const Boundary& a, const Boundary& b)
            { return a.beat == b.beat ? a.delta < b.delta : a.beat < b.beat; });
        std::map<juce::String, int> active;
        for (const auto& event : events)
        {
            auto& count = active[event.row];
            count += event.delta;
            if (count == 0) active.erase(event.row);
            if (active.size() > 1) return juce::Result::fail(conflictMessage);
        }
    }
    return juce::Result::ok();
}
inline juce::Result validate(tracktion::Edit& edit, const std::vector<Part>& proposal)
{
    std::vector<Span> spans;
    return compile(proposal, targets(edit), edit.tempoSequence, spans);
}
inline juce::Result preflight(tracktion::Edit& edit, const std::vector<Part>& replacements,
                              const std::vector<juce::ValueTree>& removed = {}, const std::vector<Target>* targetOverride = nullptr)
{
    auto proposal = parts(edit);
    proposal.erase(std::remove_if(proposal.begin(), proposal.end(), [&](const Part& part)
    {
        return std::find(removed.begin(), removed.end(), part.identity) != removed.end()
            || std::any_of(replacements.begin(), replacements.end(), [&](const Part& replacement)
               { return replacement.identity.isValid() && replacement.identity == part.identity; });
    }), proposal.end());
    proposal.insert(proposal.end(), replacements.begin(), replacements.end());
    std::vector<Span> spans;
    return compile(proposal, targetOverride != nullptr ? *targetOverride : targets(edit), edit.tempoSequence, spans);
}
inline std::vector<Direction> shifted(const std::vector<Direction>& original, double shift, bool trim,
                                      double from, double to)
{
    std::vector<Direction> result;
    std::map<TargetKey, Direction> carried;
    for (auto d : original)
    {
        d.beat += shift;
        if (trim && d.beat < from - epsilon) { carried[targetKey(d)] = d; continue; }
        if (trim && d.beat >= to - epsilon) continue;
        result.push_back(std::move(d));
    }
    for (auto& [key, d] : carried)
        if (std::none_of(result.begin(), result.end(), [&](const Direction& at)
            { return targetKey(at) == key && std::abs(at.beat - from) < epsilon; }))
        { d.beat = from; result.push_back(std::move(d)); }
    std::sort(result.begin(), result.end(), [](const Direction& a, const Direction& b) { return a.beat < b.beat; });
    return result;
}
inline void rebase(tracktion::MidiClip& clip, double previousOrigin, bool trim, juce::UndoManager& undo, bool newIDs = false)
{
    const auto p = describe(clip);
    if (p.changes.empty()) return;
    const auto base = origin(p, clip.edit.tempoSequence);
    const auto from = p.loopLength > 0 ? p.loopStart : std::max(0.0, p.start - base);
    const auto to = p.loopLength > 0 ? p.loopStart + p.loopLength : p.end - base;
    write(clip.state, shifted(p.changes, previousOrigin - base, trim, from, to), &undo, newIDs);
}
inline Part slice(Part part, double from, double to, const tracktion::TempoSequence& tempo)
{
    part.offsetSeconds += (tempo.toTime(tracktion::BeatPosition::fromBeats(from))
        - tempo.toTime(tracktion::BeatPosition::fromBeats(part.start))).inSeconds();
    part.start = from; part.end = to;
    if (part.loopLength == 0)
    {
        const auto base = origin(part, tempo);
        part.changes = shifted(part.changes, 0, true, std::max(0.0, from - base), to - base);
    }
    return part;
}
inline std::optional<Part> rescaled(tracktion::MidiClip& clip, tracktion::TimePosition pivot, double factor)
{
    if (!std::isfinite(factor) || factor <= 0 || !std::isfinite(pivot.inSeconds())) return {};
    auto p = describe(clip);
    auto position = clip.getPosition();
    auto boundsFactor = factor;
    const auto distance = (position.getStart() - pivot).inSeconds();
    if (pivot.inSeconds() + distance * factor < 0 && distance != 0) boundsFactor = -pivot.inSeconds() / distance;
    if (boundsFactor > 0.01 && boundsFactor != 1.0) position = position.rescaled(pivot, boundsFactor);
    p.start = clip.edit.tempoSequence.toBeats(position.getStart()).inBeats();
    p.end = clip.edit.tempoSequence.toBeats(position.getEnd()).inBeats();
    p.offsetSeconds = position.offset.inSeconds(); p.loopStart *= factor; p.loopLength *= factor;
    for (auto& d : p.changes) d.beat *= factor;
    return p;
}
inline juce::Result validateStored(tracktion::Edit& edit)
{
    for (auto* track : tracktion::getAudioTracks(edit))
        for (auto* clip : track->getClips())
            if (auto* midi = dynamic_cast<tracktion::MidiClip*>(clip))
            {
                std::vector<Direction> changes;
                if (auto result = read(midi->state, changes); result.failed()) return result;
            }
    return validate(edit, parts(edit));
}
inline juce::Result validateTree(const juce::ValueTree& state)
{
    if (state.hasType(listType) && !state.getParent().hasType(tracktion::IDs::MIDICLIP))
        return juce::Result::fail("Articulation directions must belong to a MIDI part.");
    if (state.hasType(tracktion::IDs::MIDICLIP))
    {
        std::vector<Direction> parsed;
        if (auto result = read(state, parsed); result.failed()) return result;
    }
    for (const auto& child : state)
        if (auto result = validateTree(child); result.failed()) return result;
    return juce::Result::ok();
}
inline juce::Result validateImport(const juce::ValueTree& state, const tracktion::TempoSequence& tempo)
{
    if (auto result = validateTree(state); result.failed()) return result;
    std::vector<Part> imported;
    std::vector<Target> importedTargets;
    std::function<void(const juce::ValueTree&)> visit = [&](const juce::ValueTree& tree)
    {
        if (tree.hasType(tracktion::IDs::TRACK))
        {
            std::set<juce::String> visited;
            collectTargets(tree, state, tree, importedTargets, visited);
            for (const auto& clip : tree)
                if (clip.hasType(tracktion::IDs::MIDICLIP))
                {
                    const double startSeconds = clip[tracktion::IDs::start];
                    Part p { clip, tree, tempo.toBeats(tracktion::TimePosition::fromSeconds(startSeconds)).inBeats(),
                        tempo.toBeats(tracktion::TimePosition::fromSeconds(startSeconds + static_cast<double>(clip[tracktion::IDs::length]))).inBeats(),
                        static_cast<double>(clip[tracktion::IDs::offset]), static_cast<double>(clip[tracktion::IDs::loopStartBeats]),
                        static_cast<double>(clip[tracktion::IDs::loopLengthBeats]), static_cast<bool>(clip.getProperty(tracktion::IDs::proxyAllowed, true)), {} };
                    read(clip, p.changes);
                    imported.push_back(std::move(p));
                }
        }
        for (const auto& child : tree) visit(child);
    };
    visit(state);
    std::vector<Span> spans;
    return compile(imported, importedTargets, tempo, spans);
}
inline bool canMergeRecording(tracktion::MidiClip& clip, const juce::MidiMessageSequence& recorded, tracktion::TimePosition startTime)
{
    if (clip.state.getChildWithName(listType).getNumChildren() == 0) return true;
    // Recording stop/application is message-thread-owned, upstream of the existing fallback clip.
    jassert(juce::MessageManager::getInstance()->isThisTheMessageThread());
    auto p = describe(clip);
    const auto recordedStart = startTime + tracktion::TimeDuration::fromSeconds(recorded.getStartTime());
    const auto recordedEnd = startTime + tracktion::TimeDuration::fromSeconds(recorded.getEndTime());
    if (clip.getPosition().getStart() > recordedStart)
    {
        const auto newStart = std::max(tracktion::TimePosition(), recordedStart - tracktion::TimeDuration::fromSeconds(0.1));
        const auto newBeat = clip.edit.tempoSequence.toBeats(newStart).inBeats();
        p.changes = shifted(p.changes, p.start - newBeat, false, 0, 0);
        p.start = newBeat;
    }
    if (clip.getPosition().getEnd() < recordedEnd)
        p.end = clip.edit.tempoSequence.toBeats(recordedEnd + tracktion::TimeDuration::fromSeconds(0.1)).inBeats();
    return preflight(clip.edit, { p }).wasOk();
}
}
