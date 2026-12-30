#include "ProjectSession.h"
#include "RackPerformanceNodes.h"

namespace composer
{
int ProjectSession::rackConfiguredArticulation(const juce::String& rackID, const juce::String& node) const
{
    if (edit) for (auto* plugin : tracktion::getAllPlugins(*edit, false))
        if (plugin->itemID.toString() == node)
            if (auto* split = dynamic_cast<rackNode::ArticulationSplitNode*>(plugin))
                for (const auto& target : directions::targets(*edit))
                    if (target.rack == rackID && target.node == node)
                        return juce::roundToInt(split->active.parameter->getCurrentBaseValue());
    return 0;
}
juce::String ProjectSession::takeArticulationPlaybackError()
{
    if (!edit) return {};
    if (midi::opaqueMidiEncountered.exchange(false))
    { stop(); return directions::unsupportedPathMessage; }
    for (auto* plugin : tracktion::getAllPlugins(*edit, false))
    {
        bool capacity = false;
        if (auto* native = dynamic_cast<rackNode::MidiNode*>(plugin)) capacity = native->routingOverflow.exchange(false);
        if (auto* split = dynamic_cast<rackNode::ArticulationSplitNode*>(plugin))
        {
            if (split->invalidSends.exchange(false)) { stop(); return rackNode::invalidSendsError; }
            capacity = split->directionOverflow.exchange(false) || capacity;
            if (split->unavailableDirection.exchange(false) && unavailableArticulationsReported.insert(plugin->itemID.toString()).second)
                return "An articulation target is unavailable. Its notes were not rerouted.";
        }
        if (auto* arp = dynamic_cast<rackNode::ArpeggiatorNode*>(plugin)) capacity = arp->contextOverflow.exchange(false) || capacity;
        if (capacity)
        {
            stop();
            return "Articulation playback capacity exceeded. Playback stopped and owned notes were released.";
        }
    }
    return {};
}

juce::Result ProjectSession::validateArticulationPlayback() const
{
    if (!edit) return juce::Result::ok();
    for (auto* plugin : tracktion::getAllPlugins(*edit, false))
        if (auto* split = dynamic_cast<rackNode::ArticulationSplitNode*>(plugin); split != nullptr && !split->validSends())
            return juce::Result::fail(rackNode::invalidSendsError);
    const auto parts = directions::parts(*edit);
    for (const auto& target : directions::targets(*edit))
    {
        const bool used = std::any_of(parts.begin(), parts.end(), [&](const auto& part)
        {
            return part.track == target.track && std::any_of(part.changes.begin(), part.changes.end(), [&](const auto& d)
            { return directions::resolve(d, target).has_value(); });
        });
        if (used) for (auto* track : tracktion::getAudioTracks(*edit))
            if (track->state == target.track && directions::unsupportedMidiPath(*track, target.node))
                return juce::Result::fail(directions::unsupportedPathMessage);
    }
    return juce::Result::ok();
}

std::vector<directions::Direction> ProjectSession::articulationDirections(const juce::ValueTree& identity) const
{
    auto* part = findPart(identity);
    if (part == nullptr) return {};
    auto result = directions::describe(*part).changes;
    const auto targets = directions::targets(*edit);
    for (auto& d : result)
    {
        d.playsRow = d.row;
        for (const auto& target : targets)
            if (target.track == part->getTrack()->state)
                if (const auto plays = directions::resolve(d, target))
                { d.playsRow = plays->row; d.available = plays->available; d.substituted = plays->substituted; }
    }
    return result;
}

juce::Result ProjectSession::compiledArticulationSpans(std::vector<directions::Span>& spans) const
{
    return directions::compile(directions::parts(*edit), directions::targets(*edit), edit->tempoSequence, spans);
}

std::optional<directions::Part> ProjectSession::articulationPart(const juce::ValueTree& identity) const
{
    if (auto* part = findPart(identity)) return directions::describe(*part);
    return {};
}
double ProjectSession::articulationSourceOrigin(const juce::ValueTree& identity) const
{
    if (auto part = articulationPart(identity)) return directions::origin(*part, edit->tempoSequence);
    return 0;
}
juce::Result ProjectSession::setArticulationDirection(const juce::ValueTree& identity, directions::Direction changed, juce::String* writtenID)
{
    juce::StringArray written;
    changed.generated = false; // D132: a direction set by hand is the composer's
    auto result = editArticulationDirections(identity, { std::move(changed) }, {}, &written);
    if (result.wasOk() && writtenID && !written.isEmpty()) *writtenID = written[0];
    return result;
}

juce::Result ProjectSession::editArticulationDirections(const juce::ValueTree& identity, std::vector<directions::Direction> changes,
                                                        const std::vector<juce::String>& removed, juce::StringArray* written)
{
    auto* part = findPart(identity);
    if (part == nullptr) return juce::Result::fail("Part no longer exists.");
    if (auto locked = partLocked(part->state); locked.failed()) return locked; // D154
    auto proposal = directions::describe(*part);
    const auto base = directions::origin(proposal, edit->tempoSequence);
    const auto from = proposal.loopLength > 0 ? proposal.loopStart : std::max(0.0, proposal.start - base);
    const auto end = proposal.loopLength > 0 ? proposal.loopStart + proposal.loopLength : proposal.end - base;
    auto targets = directions::targets(*edit);
    struct TokenWrite { juce::ValueTree state; juce::Identifier key; juce::String value; };
    std::vector<TokenWrite> tokenWrites;
    const auto ownerState = [&](const juce::String& id)
    {
        for (auto* plugin : tracktion::getAllPlugins(*edit, false)) if (plugin->itemID.toString() == id) return plugin->state;
        return juce::ValueTree();
    };
    for (const auto& id : removed)
        if (std::none_of(proposal.changes.begin(), proposal.changes.end(), [&](const auto& d) { return d.id == id; }))
            return juce::Result::fail("The articulation direction no longer exists.");
    std::erase_if(proposal.changes, [&](const auto& d) { return std::find(removed.begin(), removed.end(), d.id) != removed.end(); });
    const auto original = proposal.changes;
    std::set<juce::String> moving;
    for (const auto& change : changes) if (change.id.isNotEmpty())
    {
        if (!moving.insert(change.id).second || std::none_of(original.begin(), original.end(), [&](const auto& d) { return d.id == change.id; }))
            return juce::Result::fail("The articulation direction no longer exists.");
    }
    std::erase_if(proposal.changes, [&](const auto& d) { return moving.count(d.id) != 0; });
    juce::StringArray ids;
    for (auto& changed : changes)
    {
        if (!std::isfinite(changed.beat) || changed.beat < from - directions::epsilon || changed.beat >= end - directions::epsilon)
            return juce::Result::fail("The articulation direction is outside the part.");
        // D129: a direction that keeps its row (moved in time, or carried from another split) stays as it was made.
        const auto onTrack = [&](const auto& target) { return target.track == proposal.track; };
        const bool keeps = changed.rowToken.isNotEmpty()
            && (std::any_of(original.begin(), original.end(), [&](const auto& d)
                    { return d.rack == changed.rack && d.node == changed.node && d.row == changed.row
                             && d.rowToken == changed.rowToken && d.abstract == changed.abstract; })
                || (changed.abstract.isNotEmpty() && std::none_of(targets.begin(), targets.end(), [&](const auto& target)
                        { return onTrack(target) && directions::nativeTarget(changed, target); })));
        bool available = keeps && std::any_of(targets.begin(), targets.end(), [&](const auto& target)
            { return onTrack(target) && directions::resolve(changed, target); });
        for (auto& target : targets)
        {
            if (available || target.track != proposal.track || target.rack != changed.rack || target.node != changed.node) continue;
            if (target.nodeToken.isEmpty())
            {
                target.nodeToken = juce::Uuid().toString();
                tokenWrites.push_back({ ownerState(target.node), directions::nodeTokenKey, target.nodeToken });
            }
            for (const auto& row : target.rows)
                if (target.rowTokens[row].isEmpty())
                {
                    target.rowTokens[row] = juce::Uuid().toString();
                    tokenWrites.push_back({ ownerState(row), directions::rowTokenKey, target.rowTokens[row] });
                }
            if (changed.nodeToken.isEmpty()) changed.nodeToken = target.nodeToken;
            if (changed.rowToken.isEmpty() && target.rowTokens.count(changed.row))
            {
                changed.rowToken = target.rowTokens.at(changed.row);
                if (changed.abstract.isEmpty())
                    for (const auto& [name, row] : target.links) if (row == changed.row) changed.abstract = name;
            }
            available = changed.nodeToken == target.nodeToken && target.rowTokens.count(changed.row)
                && changed.rowToken == target.rowTokens.at(changed.row);
        }
        if (!available) return juce::Result::fail("That articulation target is unavailable on this part's track.");
        const auto destination = std::find_if(proposal.changes.begin(), proposal.changes.end(), [&](const auto& d)
            { return directions::sameTarget(d, changed) && std::abs(d.beat - changed.beat) < directions::epsilon; });
        if (changed.id.isEmpty()) changed.id = destination != proposal.changes.end() ? destination->id : juce::Uuid().toString();
        proposal.changes.erase(std::remove_if(proposal.changes.begin(), proposal.changes.end(), [&](const auto& d)
            { return d.id == changed.id || (directions::sameTarget(d, changed) && std::abs(d.beat - changed.beat) < directions::epsilon); }), proposal.changes.end());
        proposal.changes.push_back(changed);
        ids.add(changed.id);
    }
    std::vector<directions::Direction> canonical;
    juce::ValueTree holder("CLIP");
    holder.appendChild(directions::tree(proposal.changes), nullptr);
    if (auto result = directions::read(holder, canonical); result.failed()) return result;
    proposal.changes = std::move(canonical);
    if (auto result = directions::preflight(*edit, { proposal }, {}, &targets); result.failed()) return result;
    if (directions::tree(proposal.changes).isEquivalentTo(part->state.getChildWithName(directions::listType)))
    { if (written) *written = ids; return juce::Result::ok(); }
    auto& undo = edit->getUndoManager();
    beginTransaction("Edit articulation directions");
    for (auto& write : tokenWrites) write.state.setProperty(write.key, write.value, &undo);
    directions::write(part->state, proposal.changes, &undo);
    endTransaction();
    modified = true;
    if (written) *written = ids;
    return juce::Result::ok();
}

juce::Result ProjectSession::applyArticulation(const juce::ValueTree& identity, const std::vector<juce::ValueTree>& selection, const juce::String& abstract)
{
    auto* part = findPart(identity);
    if (part == nullptr) return juce::Result::fail("Part no longer exists.");
    if (!articulationmap::articulationFromName(abstract)) return juce::Result::fail("Unknown articulation.");
    const auto proposal = directions::describe(*part);
    const auto targets = directions::targets(*edit);
    const auto target = std::find_if(targets.begin(), targets.end(), [&](const auto& t) { return t.track == proposal.track && !t.rows.empty(); });
    if (target == targets.end()) return juce::Result::fail("No Articulation Split on this track.");
    if (target->links.empty()) return juce::Result::fail("No row of the Articulation Split is linked to an articulation.");
    const auto base = directions::origin(proposal, edit->tempoSequence);
    const auto from = proposal.loopLength > 0 ? proposal.loopStart : std::max(0.0, proposal.start - base);
    const auto end = proposal.loopLength > 0 ? proposal.loopStart + proposal.loopLength : proposal.end - base;
    // One articulation at a time: an attack is selected when any note on it is.
    const auto lead = proposal.start - base;
    std::map<double, bool> attacks;
    for (const auto& note : notes(identity))
    {
        const auto beat = note.value.start + lead;
        if (beat < from - directions::epsilon || beat >= end - directions::epsilon) continue;
        attacks[beat] = attacks[beat]
            || std::find(selection.begin(), selection.end(), note.identity) != selection.end();
    }
    const auto linked = target->links.count(abstract) ? target->links.at(abstract)
        : target->links.count("sustain") ? target->links.at("sustain") : target->initialRow;
    std::vector<directions::Direction> changes;
    std::vector<juce::String> removed;
    for (auto attack = attacks.begin(); attack != attacks.end();)
    {
        if (!attack->second) { ++attack; continue; }
        const double start = attack->first;
        double last = start;
        for (; attack != attacks.end() && attack->second; ++attack) last = attack->first;
        const bool restores = attack != attacks.end();
        const double until = restores ? attack->first : last + directions::epsilon * 2;
        const directions::Direction* previous = nullptr;
        bool present = false;
        for (const auto& d : proposal.changes)
        {
            if (!directions::resolve(d, *target)) continue;
            if (d.beat >= start - directions::epsilon && d.beat < until - directions::epsilon) removed.push_back(d.id);
            if (restores && std::abs(d.beat - until) < directions::epsilon) present = true;
            if (d.beat <= until + directions::epsilon
                && (previous == nullptr || d.beat > previous->beat || directions::nativeTarget(d, *target))) previous = &d;
        }
        changes.push_back({ {}, start, target->rack, target->node, linked });
        changes.back().abstract = abstract;
        if (restores && !present)
        {
            directions::Direction restored { {}, until, target->rack, target->node, target->initialRow };
            if (previous != nullptr) { restored = *previous; restored.id.clear(); restored.beat = until; restored.generated = false; }
            changes.push_back(std::move(restored));
        }
    }
    if (changes.empty()) return juce::Result::fail("Select the notes of this part first.");
    return editArticulationDirections(identity, std::move(changes), removed);
}

juce::String ProjectSession::articulationRowLink(const juce::String& rackID, const juce::String& node, int row) const
{
    if (!edit) return {};
    for (const auto& target : directions::targets(*edit))
        if (target.rack == rackID && target.node == node && juce::isPositiveAndBelow(row, static_cast<int>(target.rows.size())))
            for (const auto& [name, id] : target.links)
                if (id == target.rows[static_cast<size_t>(row)]) return name;
    return {};
}

juce::Result ProjectSession::setArticulationRowLink(const juce::String& rackID, const juce::String& node, int row, const juce::String& abstract)
{
    if (!edit) return juce::Result::fail("No project is open.");
    if (abstract.isNotEmpty() && !articulationmap::articulationFromName(abstract)) return juce::Result::fail("Unknown articulation.");
    if (articulationRowLink(rackID, node, row) == abstract) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Link articulation row");
    if (const auto result = writeArticulationRowLink(rackID, node, row, abstract); result.failed())
    { history.undoCurrentTransactionOnly(); return result; }
    std::vector<directions::Span> spans;
    if (const auto result = compiledArticulationSpans(spans); result.failed())
    { history.undoCurrentTransactionOnly(); return result; }
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}

// Inside the caller's undo transaction. An articulation is linked to one row, so linking it moves it.
juce::Result ProjectSession::writeArticulationRowLink(const juce::String& rackID, const juce::String& node, int row, const juce::String& abstract)
{
    for (const auto& target : directions::targets(*edit))
    {
        if (target.rack != rackID || target.node != node) continue;
        if (!juce::isPositiveAndBelow(row, static_cast<int>(target.rows.size()))) break;
        for (auto* plugin : tracktion::getAllPlugins(*edit, false))
        {
            const auto id = plugin->itemID.toString();
            if (std::find(target.rows.begin(), target.rows.end(), id) == target.rows.end()) continue;
            auto& undo = edit->getUndoManager();
            if (id == target.rows[static_cast<size_t>(row)])
            {
                if (abstract.isEmpty()) plugin->state.removeProperty(directions::abstractKey, &undo);
                else plugin->state.setProperty(directions::abstractKey, abstract, &undo);
            }
            else if (abstract.isNotEmpty() && plugin->state[directions::abstractKey].toString() == abstract)
                plugin->state.removeProperty(directions::abstractKey, &undo);
        }
        return juce::Result::ok();
    }
    return juce::Result::fail("The articulation row is not on a track.");
}

juce::Result ProjectSession::deleteArticulationDirections(const juce::ValueTree& identity, const std::vector<juce::String>& ids)
{
    auto* part = findPart(identity);
    if (part == nullptr) return juce::Result::fail("Part no longer exists.");
    if (ids.empty()) return juce::Result::ok();
    auto proposal = directions::describe(*part);
    for (const auto& id : ids)
        if (std::none_of(proposal.changes.begin(), proposal.changes.end(), [&](const auto& d) { return d.id == id; }))
            return juce::Result::fail("The articulation direction no longer exists.");
    proposal.changes.erase(std::remove_if(proposal.changes.begin(), proposal.changes.end(), [&](const auto& d)
        { return std::find(ids.begin(), ids.end(), d.id) != ids.end(); }), proposal.changes.end());
    if (auto result = directions::preflight(*edit, { proposal }); result.failed()) return result;
    auto& undo = edit->getUndoManager();
    undo.beginNewTransaction("Delete articulation directions");
    directions::write(part->state, proposal.changes, &undo);
    undo.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}
}
