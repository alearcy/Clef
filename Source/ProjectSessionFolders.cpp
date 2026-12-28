#include "ProjectSession.h"
#include "ProjectSessionHelpers.h"
#include <unordered_set>
#include "TrackDisable.h"
#include "AudioRecordQueue.h"
#include "SessionRecovery.h"
#include "TrackFilter.h"
#include "TrackIcons.h"
#include "ChordPlayback.h"
#include "ChordInput.h"
#include "RandomColours.h"
#include "ArticulationValidation.h"
#include "AudioInputRouting.h"
#include "InputTrimPlugin.h"
#include "MidiChaseState.h"
#include "CountIn.h"
#include "StereoWidthPlugin.h"
#include "PartGainPlugin.h"
#include "ChannelMutePlugin.h"
#include "ParameterAction.h"
#include "RackModulatorNodes.h"
#include <ComposerStyle.h>
#include "AudioInputPermission.h"
#include "PluginWindow.h"
#include "PluginQuarantine.h"
#include "DocumentXml.h"
#include "ProjectPackage.h"
#include "AudioFades.h"
#include <array>
#include <map>
#include <cmath>
#include <tuple>
#include <utility>
#include <stdexcept>
#include <unordered_set>
#include "ProjectSessionHelpers.h"

namespace te = tracktion;
namespace composer
{
// ---------------------------------------------------------------------------
// Visual folders and bus folders (D27)
//
// A folder is a named, coloured group of arrangement channels. Visual folders change
// presentation only: their members keep their own outputs. A folder becomes a bus folder
// only through an explicit conversion, which creates a subgroup bus and routes the members
// into it, saving each member's previous output so the conversion stays reversible.
// ---------------------------------------------------------------------------

juce::ValueTree ProjectSession::folderList(bool create)
{
    auto list = edit->state.getChildWithName(trackFolder::list);
    if (!list.isValid() && create)
        list = edit->state.getOrCreateChildWithName(trackFolder::list, &edit->getUndoManager());
    return list;
}
juce::ValueTree ProjectSession::findFolderTree(const juce::String& id) const
{
    auto list = edit->state.getChildWithName(trackFolder::list);
    if (!list.isValid()) return {};
    for (auto child : list)
        if (child.hasType(trackFolder::folder) && child[trackFolder::id].toString() == id)
            return child;
    return {};
}
juce::String ProjectSession::nextFolderId() const
{
    int highest = 0;
    for (const auto& existing : folders())
        highest = std::max(highest, existing.id.retainCharacters("0123456789").getIntValue());
    return "F" + juce::String(highest + 1);
}
std::vector<ProjectSession::FolderInfo> ProjectSession::folders() const
{
    std::vector<FolderInfo> result;
    auto list = edit->state.getChildWithName(trackFolder::list);
    if (!list.isValid()) return result;
    for (auto child : list)
    {
        if (!child.hasType(trackFolder::folder)) continue;
        FolderInfo info;
        info.id = child[trackFolder::id].toString();
        info.name = child[trackFolder::name].toString();
        info.parent = child[trackFolder::parent].toString();
        info.beforeTrack = child[trackFolder::beforeTrack].toString();
        info.icon = trackIcons::read(child);
        const auto argb = static_cast<juce::uint32>(static_cast<juce::int64>(child[trackFolder::colour]));
        if (argb != 0) info.colour = juce::Colour(argb);
        const auto busID = child[trackFolder::bus].toString();
        if (busID.isNotEmpty())
            for (auto* track : channelTracks(*edit))
                if (track->state[te::IDs::id].toString() == busID) info.bus = track->state;
        if (info.id.isNotEmpty()) result.push_back(info);
    }
    return result;
}
ProjectSession::FolderInfo ProjectSession::folder(const juce::String& id) const
{
    for (const auto& candidate : folders())
        if (candidate.id == id) return candidate;
    return {};
}
juce::String ProjectSession::trackFolder(const juce::ValueTree& identity) const
{
    if (auto* track = channelOf(identity)) return track->state[trackFolder::trackProperty].toString();
    return {};
}
std::vector<juce::ValueTree> ProjectSession::folderTracks(const juce::String& id) const
{
    std::vector<juce::ValueTree> result;
    if (id.isEmpty()) return result;
    for (auto* track : channelTracks(*edit))
        if (track->state[trackFolder::trackProperty].toString() == id) result.push_back(track->state);
    return result;
}
std::vector<juce::ValueTree> ProjectSession::folderTracksDeep(const juce::String& id) const
{
    std::vector<juce::ValueTree> result;
    if (id.isEmpty()) return result;
    for (auto* track : channelTracks(*edit))
    {
        // Folder channels are handled by their own conversion, never as members.
        if (trackRole::read(track->state) == TrackRole::bus) continue;
        for (auto current = track->state[trackFolder::trackProperty].toString();
             current.isNotEmpty(); current = folder(current).parent)
            if (current == id)
            {
                result.push_back(track->state);
                break;
            }
    }
    return result;
}
ProjectSession::MixerLayout ProjectSession::mixerLayout(const juce::String& filter) const
{
    MixerLayout layout;
    const auto all = folders();
    const auto path = [&](juce::String id)
    {
        juce::StringArray chain;
        for (; id.isNotEmpty() && !chain.contains(id); id = folder(id).parent) chain.insert(0, id);
        return chain;
    };
    const bool filtering = filter.isNotEmpty();
    // The mixer's own disclosure, never the arrangement's; a search shows every enclosing folder open.
    const auto collapsedAt = [&](const juce::StringArray& chain)
    {
        if (filtering) return -1;
        for (int i = 0; i < chain.size(); ++i)
            if (mixerFolderCollapsed(chain[i])) return i;
        return -1;
    };
    std::map<juce::String, juce::ValueTree> busOf;
    for (const auto& definition : all)
        if (definition.hasBus() && !trackHidden(definition.bus)) busOf[definition.id] = definition.bus;
    juce::StringArray placed;
    // Opens each folder of the chain once: a bus folder's bus leads its members.
    const auto open = [&](const juce::StringArray& chain)
    {
        for (int i = 0; i < chain.size(); ++i)
        {
            juce::StringArray prefix;
            for (int j = 0; j <= i; ++j) prefix.add(chain[j]);
            const auto key = prefix.joinIntoString("/");
            if (placed.contains(key)) continue;
            placed.add(key);
            const auto bus = busOf.find(chain[i]);
            if (bus != busOf.end()) layout.bank.push_back({ bus->second, prefix });
            // A collapsed visual folder (or one without visible members) stands as one placeholder.
            else if (i == chain.size() - 1 && collapsedAt(prefix) == i) layout.bank.push_back({ {}, prefix });
        }
    };
    std::vector<std::pair<int, juce::ValueTree>> dock;
    for (auto* track : channelTracks(*edit))
    {
        const auto identity = track->state;
        const auto role = trackRole::read(identity);
        if (linkedTrack::linkOf(*track)) continue; // D151: only its instrument's channels carry sound
        if (trackRole::isPinned(role) ? trackHidden(identity)
            : filtering ? !trackFilter::matches(trackName(identity), filter) : trackHidden(identity)) continue;
        if (trackRole::isPinned(role))
        {
            if (std::any_of(busOf.begin(), busOf.end(), [&](const auto& entry) { return entry.second == identity; })) continue;
            // FX returns, then buses, then the master: the reference order of the dock.
            dock.emplace_back(role == TrackRole::fx ? 0 : role == TrackRole::bus ? 1 : 2, identity);
            continue;
        }
        auto instrument = role == TrackRole::output ? outputInstrument(identity) : juce::ValueTree();
        if (instrument.isValid() && !filtering && outputsCollapsed(instrument, true)) continue;
        if (role == TrackRole::hybrid && !outputChannels(identity).empty()) instrument = identity;
        const auto chain = path(identity[trackFolder::trackProperty].toString());
        if (const auto collapsed = collapsedAt(chain); collapsed >= 0)
        {
            juce::StringArray shown;
            for (int i = 0; i <= collapsed; ++i) shown.add(chain[i]);
            open(shown);
            continue;
        }
        open(chain);
        layout.bank.push_back({ identity, chain, instrument });
    }
    // shortcut: an empty folder's column closes the bank instead of sitting beside its parent's
    // members; place it in arrangement order if nested empty folders become common.
    for (const auto& definition : all)
    {
        if (filtering) break; // a search shows only the folders that enclose a match
        const auto chain = path(definition.id);
        const auto collapsed = collapsedAt(chain);
        if (collapsed >= 0 && collapsed < chain.size() - 1) continue;
        bool present = false;
        for (const auto& column : layout.bank)
            if (column.folders.contains(definition.id)) present = true;
        if (present) continue;
        open(chain);
        if (!busOf.count(definition.id) && collapsed < 0) layout.bank.push_back({ {}, chain });
    }
    std::stable_sort(dock.begin(), dock.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (const auto& entry : dock) layout.dock.push_back(entry.second);
    return layout;
}
std::vector<juce::String> ProjectSession::childFolders(const juce::String& id) const
{
    std::vector<juce::String> result;
    for (const auto& candidate : folders())
        if (!id.isEmpty() && candidate.parent == id) result.push_back(candidate.id);
    return result;
}
bool ProjectSession::folderIsAncestor(const juce::String& candidate, const juce::String& id) const
{
    // Walks upwards from `id`: true when `candidate` is one of its parents.
    for (auto current = folder(id).parent; current.isNotEmpty(); current = folder(current).parent)
        if (current == candidate) return true;
    return false;
}
juce::Result ProjectSession::createFolder(const juce::String& name, const std::vector<juce::ValueTree>& requested)
{
    std::vector<juce::ValueTree> members;
    if (const auto refused = withoutOutputs(requested, members); refused.failed()) return refused;
    const auto trimmed = name.trim();
    if (trimmed.isEmpty()) return juce::Result::fail("Enter a folder name.");
    juce::Array<te::AudioTrack*> targets;
    for (const auto& identity : members)
    {
        auto* track = resolveTrack(identity);
        if (track == nullptr) return juce::Result::fail("A selected track no longer exists.");
        if (trackRole::read(track->state) == TrackRole::bus)
            return juce::Result::fail("A bus channel is already a folder channel and cannot be folded again.");
        if (trackRole::isPinned(trackRole::read(track->state)))
            return juce::Result::fail("The master and pinned channels live outside folders.");
        targets.addIfNotAlreadyThere(track);
    }
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("New folder");
    auto list = folderList(true);
    const auto folderID = nextFolderId();
    juce::ValueTree definition(trackFolder::folder);
    definition.setProperty(trackFolder::id, folderID, nullptr);
    definition.setProperty(trackFolder::name, trimmed, nullptr);
    list.addChild(definition, -1, &history);
    for (auto* track : targets)
        track->state.setProperty(trackFolder::trackProperty, folderID, &history);
    gatherOutputs(); // D150
    modified = true;
    selectedFolderID = folderID;
    return juce::Result::ok();
}
juce::Result ProjectSession::renameFolder(const juce::String& id, const juce::String& name)
{
    auto definition = findFolderTree(id);
    const auto trimmed = name.trim();
    if (!definition.isValid()) return juce::Result::fail("Folder no longer exists.");
    if (trimmed.isEmpty()) return juce::Result::fail("Enter a folder name.");
    if (definition[trackFolder::name].toString() == trimmed) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Rename folder");
    definition.setProperty(trackFolder::name, trimmed, &history);
    // A bus folder's bus channel carries the same name so the mixer stays readable.
    if (const auto info = folder(id); info.hasBus())
        if (auto* busTrack = resolveTrack(info.bus))
            busTrack->setName(trimmed);
    modified = true;
    return juce::Result::ok();
}
juce::Result ProjectSession::setFolderColour(const juce::String& id, juce::Colour colour)
{
    auto definition = findFolderTree(id);
    if (!definition.isValid()) return juce::Result::fail("Folder no longer exists.");
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Folder colour");
    definition.setProperty(trackFolder::colour, static_cast<juce::int64>(colour.getARGB()), &history);
    if (const auto info = folder(id); info.hasBus())
        if (auto* busTrack = resolveTrack(info.bus)) busTrack->setColour(colour);
    modified = true;
    return juce::Result::ok();
}
juce::Result ProjectSession::setFolderParent(const juce::String& id, const juce::String& parent)
{
    auto definition = findFolderTree(id);
    if (!definition.isValid()) return juce::Result::fail("Folder no longer exists.");
    if (!parent.isEmpty())
    {
        if (!findFolderTree(parent).isValid()) return juce::Result::fail("Target folder no longer exists.");
        if (parent == id || folderIsAncestor(id, parent))
            return juce::Result::fail("That nesting would create a folder cycle and was rejected.");
    }
    if (definition[trackFolder::parent].toString() == parent) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Nest folder");
    if (parent.isEmpty()) definition.removeProperty(trackFolder::parent, &history);
    else definition.setProperty(trackFolder::parent, parent, &history);
    modified = true;
    return juce::Result::ok();
}
juce::Result ProjectSession::placeTrack(const juce::ValueTree& identity, int beforeTrackIndex, const juce::String& folderID)
{
    auto* track = resolveTrack(identity);
    if (track == nullptr) return juce::Result::fail("Track no longer exists.");
    if (trackRole::read(track->state) == TrackRole::output) return juce::Result::fail(outputStaysMessage); // D150
    if (trackRole::read(track->state) == TrackRole::bus)
        return juce::Result::fail("A bus channel already stands for its folder and cannot be dragged.");
    if (trackRole::isPinned(trackRole::read(track->state)))
        return juce::Result::fail("Pinned channels keep their place at the bottom and cannot be moved into a folder.");
    FolderInfo destination;
    if (folderID.isNotEmpty())
    {
        destination = folder(folderID);
        if (destination.id.isEmpty()) return juce::Result::fail("Folder no longer exists.");
    }
    te::AudioTrack* destinationBus = destination.hasBus() ? resolveTrack(destination.bus) : nullptr;
    if (destination.hasBus() && destinationBus == nullptr)
        return juce::Result::fail("The folder bus channel is missing.");
    if (destinationBus != nullptr && routingWouldCycle(*track, *destinationBus))
        return juce::Result::fail("That would create a feedback loop and was rejected.");
    juce::Array<te::AudioTrack*> tracks = channelTracks(*edit);
    const int from = tracks.indexOf(track);
    if (from < 0) return juce::Result::fail("Track no longer exists.");
    juce::Array<te::AudioTrack*> without = tracks;
    without.remove(from);
    int masterInWithout = without.size();
    for (int i = 0; i < without.size(); ++i)
        if (trackRole::read(without[i]->state) == TrackRole::master) { masterInWithout = i; break; }
    const int insertAt = std::clamp(beforeTrackIndex > from ? beforeTrackIndex - 1 : beforeTrackIndex,
        0, masterInWithout);
    const auto currentFolder = track->state[trackFolder::trackProperty].toString();
    if (insertAt == from && currentFolder == folderID) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    beginTransaction("Move track in arrangement");
    // Membership (and, in a bus folder, routing) changes with the drop position.
    if (currentFolder != folderID)
    {
        if (folderID.isEmpty()) track->state.removeProperty(trackFolder::trackProperty, &history);
        else track->state.setProperty(trackFolder::trackProperty, folderID, &history);
        applyFolderRouting(*track, folderID, currentFolder);
    }
    if (insertAt != from)
    {
        if (insertAt == 0)
        {
            // Tracktion's insert point always names a preceding track, so moving to the very
            // top is a direct state move before the first TRACK child.
            auto parent = edit->state;
            const int current = parent.indexOf(track->state);
            int firstTrack = -1;
            for (int i = 0; i < parent.getNumChildren(); ++i)
                if (parent.getChild(i).hasType(te::IDs::TRACK)) { firstTrack = i; break; }
            if (current >= 0 && firstTrack >= 0) parent.moveChild(current, firstTrack, &history);
        }
        else edit->moveTrack(track, te::TrackInsertPoint(nullptr, without[insertAt - 1]));
    }
    // If leaving a folder emptied it, anchor the empty folder at its previous position so
    // dragging its last track after it keeps the track below the folder rather than above it.
    if (currentFolder.isNotEmpty() && currentFolder != folderID)
    {
        const auto postTracks = channelTracks(*edit);
        const int anchorStart = beforeTrackIndex > from ? from : from + 1;
        juce::String anchorID;
        for (int i = std::max(0, anchorStart); i < postTracks.size(); ++i)
        {
            if (trackRole::isPinned(trackRole::read(postTracks[i]->state))) continue;
            if (trackRole::read(postTracks[i]->state) == TrackRole::bus) continue;
            anchorID = postTracks[i]->state[te::IDs::id].toString();
            break;
        }
        for (auto f = currentFolder; f.isNotEmpty(); f = folder(f).parent)
        {
            if (!folderTracksDeep(f).empty()) break;
            if (auto def = findFolderTree(f); def.isValid())
            {
                if (anchorID.isEmpty()) def.removeProperty(trackFolder::beforeTrack, &history);
                else def.setProperty(trackFolder::beforeTrack, anchorID, &history);
            }
        }
    }
    // A folder that just gained a member no longer needs an empty-folder anchor.
    for (auto f = folderID; f.isNotEmpty(); f = folder(f).parent)
        if (auto def = findFolderTree(f); def.isValid() && def.hasProperty(trackFolder::beforeTrack))
            def.removeProperty(trackFolder::beforeTrack, &history);
    reconcileRouting();
    modified = true;
    return juce::Result::ok();
}
juce::Result ProjectSession::placeTracks(const std::vector<juce::ValueTree>& requested, int beforeTrackIndex, const juce::String& folderID)
{
    std::vector<juce::ValueTree> identities; // D150: output channels follow their instruments
    if (const auto refused = withoutOutputs(requested, identities); refused.failed()) return refused;
    if (identities.size() <= 1)
        return identities.empty() ? juce::Result::ok() : placeTrack(identities.front(), beforeTrackIndex, folderID);
    const auto tracks = channelTracks(*edit);
    std::vector<std::pair<int, juce::ValueTree>> moving;
    for (const auto& identity : identities)
        if (auto* track = resolveTrack(identity))
        {
            if (trackRole::read(track->state) == TrackRole::bus)
                return juce::Result::fail("A bus channel already stands for its folder and cannot be dragged.");
            if (trackRole::isPinned(trackRole::read(track->state)))
                return juce::Result::fail("Pinned channels keep their place at the bottom and cannot be moved into a folder.");
            moving.emplace_back(tracks.indexOf(track), identity);
        }
    if (moving.empty()) return juce::Result::fail("Track no longer exists.");
    std::sort(moving.begin(), moving.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    const auto moved = [&](te::AudioTrack* track)
    { return std::any_of(moving.begin(), moving.end(), [&](const auto& m) { return resolveTrack(m.second) == track; }); };
    // The first track at or after the drop that stays put; none: the end of the list.
    te::AudioTrack* anchor = nullptr;
    for (int i = std::max(0, beforeTrackIndex); i < tracks.size() && anchor == nullptr; ++i)
        if (!moved(tracks[i])) anchor = tracks[i];
    auto& history = edit->getUndoManager();
    const bool own = !transactionHeld;
    if (own) { history.beginNewTransaction("Move tracks in arrangement"); transactionHeld = true; }
    for (const auto& [index, identity] : moving)
    {
        const auto now = channelTracks(*edit);
        const int before = anchor != nullptr ? now.indexOf(anchor) : now.size();
        if (const auto result = placeTrack(identity, before, folderID); result.failed())
        {
            if (own) { transactionHeld = false; history.undoCurrentTransactionOnly(); }
            return result;
        }
    }
    if (own) { transactionHeld = false; history.beginNewTransaction(); }
    return juce::Result::ok();
}
juce::Result ProjectSession::placeFolder(const juce::String& folderID, int beforeTrackIndex,
                                         const juce::String& parentFolder, const juce::String& beforeFolder)
{
    auto definition = findFolderTree(folderID);
    if (!definition.isValid()) return juce::Result::fail("Folder no longer exists.");
    if (parentFolder.isNotEmpty())
    {
        if (!findFolderTree(parentFolder).isValid()) return juce::Result::fail("Target folder no longer exists.");
        if (parentFolder == folderID || folderIsAncestor(folderID, parentFolder))
            return juce::Result::fail("That nesting would create a folder cycle and was rejected.");
    }
    const auto tracks = channelTracks(*edit);
    const auto memberStates = folderTracksDeep(folderID);
    juce::Array<te::AudioTrack*> members;
    for (const auto& state : memberStates)
        if (auto* t = resolveTrack(state)) members.addIfNotAlreadyThere(t);
    juce::Array<te::AudioTrack*> without;
    for (auto* t : tracks)
        if (!members.contains(t)) without.add(t);

    // Find the first non-member track at or after beforeTrackIndex.
    te::AudioTrack* anchor = nullptr;
    for (int i = std::max(0, beforeTrackIndex); i < tracks.size(); ++i)
        if (!members.contains(tracks[i]) && !trackRole::isPinned(trackRole::read(tracks[i]->state)))
        {
            anchor = tracks[i];
            break;
        }
    const auto newBeforeTrack = members.isEmpty() && anchor != nullptr
        ? anchor->state[te::IDs::id].toString() : juce::String();
    const int insertAt = anchor != nullptr ? without.indexOf(anchor) : without.size();

    auto list = folderList(true);
    const int currentDefIndex = list.indexOf(definition);
    int targetDefIndex = currentDefIndex;
    if (beforeFolder.isNotEmpty() && beforeFolder != folderID)
    {
        if (auto targetDef = findFolderTree(beforeFolder); targetDef.isValid())
        {
            const int idx = list.indexOf(targetDef);
            if (idx >= 0) targetDefIndex = idx > currentDefIndex ? idx - 1 : idx;
        }
    }
    else if (members.isEmpty() && newBeforeTrack.isEmpty() && currentDefIndex >= 0)
    {
        targetDefIndex = list.getNumChildren() - 1;
    }

    const bool parentChanged = definition[trackFolder::parent].toString() != parentFolder;
    const bool anchorChanged = definition[trackFolder::beforeTrack].toString() != newBeforeTrack;
    const bool defMoved = currentDefIndex >= 0 && targetDefIndex >= 0 && currentDefIndex != targetDefIndex;
    bool tracksMoved = false;
    if (!members.isEmpty())
    {
        // Check if members are already contiguous at insertAt.
        int firstMemberInTracks = tracks.indexOf(members[0]);
        tracksMoved = firstMemberInTracks < 0;
        if (!tracksMoved)
        {
            int expectedBefore = 0;
            for (int i = 0; i < firstMemberInTracks; ++i)
                if (!members.contains(tracks[i])) ++expectedBefore;
            if (expectedBefore != insertAt) tracksMoved = true;
            for (int k = 1; !tracksMoved && k < members.size(); ++k)
                if (tracks.indexOf(members[k]) != firstMemberInTracks + k) tracksMoved = true;
        }
    }
    if (!parentChanged && !anchorChanged && !defMoved && !tracksMoved) return juce::Result::ok();

    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Move folder in arrangement");
    if (parentChanged)
    {
        if (parentFolder.isEmpty()) definition.removeProperty(trackFolder::parent, &history);
        else definition.setProperty(trackFolder::parent, parentFolder, &history);
    }
    if (anchorChanged)
    {
        if (newBeforeTrack.isEmpty()) definition.removeProperty(trackFolder::beforeTrack, &history);
        else definition.setProperty(trackFolder::beforeTrack, newBeforeTrack, &history);
    }
    if (defMoved)
        list.moveChild(currentDefIndex, targetDefIndex, &history);
    if (tracksMoved)
    {
        te::AudioTrack* previous = insertAt > 0 ? without[insertAt - 1] : nullptr;
        for (auto* member : members)
        {
            if (previous == nullptr)
            {
                auto parent = edit->state;
                const int current = parent.indexOf(member->state);
                int firstTrack = -1;
                for (int i = 0; i < parent.getNumChildren(); ++i)
                    if (parent.getChild(i).hasType(te::IDs::TRACK)) { firstTrack = i; break; }
                if (current >= 0 && firstTrack >= 0) parent.moveChild(current, firstTrack, &history);
            }
            else
            {
                edit->moveTrack(member, te::TrackInsertPoint(nullptr, previous));
            }
            previous = member;
        }
    }
    reconcileRouting();
    modified = true;
    return juce::Result::ok();
}
juce::String ProjectSession::savedOutput(const juce::ValueTree& trackState, const juce::String& folderID) const
{
    auto definition = findFolderTree(folderID);
    if (!definition.isValid()) return {};
    auto log = definition.getChildWithName(trackFolder::routes);
    if (!log.isValid()) return {};
    const auto key = trackState[te::IDs::id].toString();
    for (auto entry : log)
        if (entry.hasType(trackFolder::route) && entry[trackFolder::routeTrack].toString() == key)
            return entry[trackFolder::routeOutput].toString();
    return {};
}
juce::String ProjectSession::savedOutputForChain(const juce::ValueTree& trackState, const juce::String& folderID) const
{
    // A channel inside a nested folder may have been routed by an ancestor folder's bus.
    for (auto current = folderID; current.isNotEmpty(); current = folder(current).parent)
        if (const auto saved = savedOutput(trackState, current); saved.isNotEmpty()) return saved;
    return {};
}
bool ProjectSession::folderChainHasBus(const juce::String& folderID) const
{
    for (auto current = folderID; current.isNotEmpty(); current = folder(current).parent)
        if (folder(current).hasBus()) return true;
    return false;
}
// Records the output a channel had before it was routed into the folder bus. Nothing is
// recorded when the channel already feeds that bus, so the original route is never lost.
void ProjectSession::rememberOutputForFolder(const juce::ValueTree& trackState, const juce::String& folderID,
                                            te::AudioTrack& track, te::AudioTrack& busTrack)
{
    if (track.getOutput().getDestinationTrack() == &busTrack) return;
    auto definition = findFolderTree(folderID);
    if (!definition.isValid()) return;
    auto& history = edit->getUndoManager();
    auto log = definition.getOrCreateChildWithName(trackFolder::routes, &history);
    juce::ValueTree entry(trackFolder::route);
    entry.setProperty(trackFolder::routeTrack, trackState[te::IDs::id].toString(), nullptr);
    // A track route is stored by identity. Tracktion numbers a saved track output ("track N"),
    // and those numbers shift whenever a channel is inserted or removed, so the number alone
    // could resolve to a different channel after the folder conversion and later edits.
    if (auto* destination = track.getOutput().getDestinationTrack())
    {
        entry.setProperty(trackFolder::routeOutput, trackFolder::savedTrackPrefix + destination->state[te::IDs::id].toString(), nullptr);
    }
    else
    {
        entry.setProperty(trackFolder::routeOutput,
            track.getOutput().state.getChildWithName(te::IDs::DEVICE).getProperty(te::IDs::name).toString(), nullptr);
    }
    auto existing = log.getChildWithProperty(trackFolder::routeTrack, entry[trackFolder::routeTrack]);
    if (existing.isValid()) log.removeChild(existing, &history);
    log.addChild(entry, -1, &history);
}
// Applies the routing implied by a channel's folder membership. The innermost enclosing
// bus folder wins, so nesting sums upwards; with no bus folder the channel regains the
// output it had before it was ever routed into a folder.
void ProjectSession::applyFolderRouting(te::AudioTrack& track, const juce::String& newFolder,
                                        const juce::String& oldFolder)
{
    juce::String busOwner;
    te::AudioTrack* bus = nullptr;
    for (auto current = newFolder; current.isNotEmpty() && bus == nullptr; current = folder(current).parent)
        if (const auto info = folder(current); info.hasBus())
            if (auto* candidate = resolveTrack(info.bus))
            {
                bus = candidate;
                busOwner = current;
            }
    if (bus != nullptr)
    {
        rememberOutputForFolder(track.state, busOwner, track, *bus);
        track.getOutput().setOutputToTrack(bus);
        track.getOutput().updateOutput();
        rememberOutputTrack(track, bus);
        return;
    }
    if (oldFolder.isEmpty() || newFolder == oldFolder) return;
    if (savedOutputForChain(track.state, oldFolder).isNotEmpty() || folderChainHasBus(oldFolder))
        restoreSavedOutput(track, oldFolder);
}
void ProjectSession::restoreSavedOutput(te::AudioTrack& track, const juce::String& folderID)
{
    const auto saved = savedOutputForChain(track.state, folderID);
    // A saved channel route is restored by identity, so inserting, moving or deleting channels
    // between the conversion and the drag-out cannot redirect it to a different channel.
    if (saved.startsWith(trackFolder::savedTrackPrefix))
    {
        te::AudioTrack* destination = nullptr;
        const auto id = saved.fromFirstOccurrenceOf(trackFolder::savedTrackPrefix, false, false);
        for (auto* candidate : channelTracks(*edit))
            if (candidate->state[te::IDs::id].toString() == id) destination = candidate;
        if (destination != nullptr && destination != &track)
        {
            track.getOutput().setOutputToTrack(destination);
            track.getOutput().updateOutput();
            rememberOutputTrack(track, destination);
            return;
        }
    }
    else if (!saved.isEmpty())
    {
        track.getOutput().setOutputToDeviceID(saved);
        track.getOutput().updateOutput();
        return;
    }
    // No usable saved route (or its channel is gone): the main output is the master.
    routeToMainOutput(track);
}
juce::Result ProjectSession::moveTracksToFolder(const std::vector<juce::ValueTree>& requested, const juce::String& folderID)
{
    std::vector<juce::ValueTree> members;
    if (const auto refused = withoutOutputs(requested, members); refused.failed()) return refused;
    if (members.empty()) return juce::Result::fail("Select a track to move.");
    FolderInfo destination;
    if (folderID.isNotEmpty())
    {
        destination = folder(folderID);
        if (destination.id.isEmpty()) return juce::Result::fail("Folder no longer exists.");
    }
    juce::Array<te::AudioTrack*> targets;
    for (const auto& identity : members)
    {
        auto* track = resolveTrack(identity);
        if (track == nullptr) return juce::Result::fail("A selected track no longer exists.");
        if (trackRole::read(track->state) == TrackRole::bus)
            return juce::Result::fail("A bus channel is a folder channel and cannot be moved into a folder.");
        if (trackRole::isPinned(trackRole::read(track->state)))
            return juce::Result::fail("Pinned channels keep their place at the bottom and cannot be moved into a folder.");
        targets.addIfNotAlreadyThere(track);
    }
    // Validate every route change before mutating anything, so a rejected move is atomic.
    te::AudioTrack* destinationBus = nullptr;
    if (destination.hasBus()) destinationBus = resolveTrack(destination.bus);
    if (destination.hasBus() && destinationBus == nullptr)
        return juce::Result::fail("The folder bus channel is missing.");
    for (auto* track : targets)
        if (destinationBus != nullptr && routingWouldCycle(*track, *destinationBus))
            return juce::Result::fail("Moving \"" + track->getName()
                + "\" into this bus folder would create a feedback loop and was rejected.");
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Move tracks into folder");
    for (auto* track : targets)
    {
        const auto current = track->state[trackFolder::trackProperty].toString();
        if (current == folderID) continue;
        if (folderID.isEmpty()) track->state.removeProperty(trackFolder::trackProperty, &history);
        else track->state.setProperty(trackFolder::trackProperty, folderID, &history);
        applyFolderRouting(*track, folderID, current);
    }
    gatherOutputs(); // D150
    modified = true;
    return juce::Result::ok();
}
juce::String ProjectSession::folderOutputPreview(const juce::String& id) const
{
    const auto info = folder(id);
    if (info.id.isEmpty()) return "Folder no longer exists.";
    const auto members = folderTracksDeep(id);
    if (members.empty()) return "This folder has no member channels.";
    if (info.hasBus()) return "Already a bus folder: members feed \"" + trackName(info.bus) + "\".";
    juce::StringArray lines;
    for (const auto& identity : members)
        lines.add("  " + trackName(identity) + ": " + audioOutputName(identity) + " -> Bus \"" + info.name + "\"");
    return "These channel outputs will change:\n" + lines.joinIntoString("\n");
}
juce::Result ProjectSession::convertFolderToBus(const juce::String& id)
{
    auto info = folder(id);
    if (info.id.isEmpty()) return juce::Result::fail("Folder no longer exists.");
    if (info.hasBus()) return juce::Result::fail("This folder is already a bus folder.");
    const auto members = folderTracksDeep(id);
    if (members.empty()) return juce::Result::fail("Add channels to the folder before converting it to a bus.");
    // Reject the whole conversion before mutating anything when a member cannot be routed.
    for (const auto& identity : members)
        if (auto* track = resolveTrack(identity); track == nullptr)
            return juce::Result::fail("A folder member no longer exists.");
    stop();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Convert folder to bus");
    auto* busTrack = insertRoutingChannel(info.name, TrackRole::bus, info.colour);
    if (busTrack == nullptr) return juce::Result::fail("Unable to create the folder bus.");
    // Place the bus channel immediately before its first member so the header reads naturally.
    const auto allTracks = channelTracks(*edit);
    int firstIndex = allTracks.size();
    for (int i = 0; i < allTracks.size(); ++i)
        if (std::find(members.begin(), members.end(), allTracks[i]->state) != members.end())
        { firstIndex = std::min(firstIndex, i); break; }
    te::AudioTrack* preceding = firstIndex > 0 && firstIndex <= allTracks.size() ? allTracks[firstIndex - 1] : nullptr;
    edit->moveTrack(busTrack, te::TrackInsertPoint(nullptr, preceding));
    // Publish the bus first: every contained channel (including nested folder members)
    // then routes into it through the same membership rule used by drag and drop.
    auto definition = findFolderTree(id);
    definition.setProperty(trackFolder::bus, busTrack->state[te::IDs::id].toString(), &history);
    for (const auto& identity : members)
        if (auto* track = resolveTrack(identity))
            applyFolderRouting(*track, track->state[trackFolder::trackProperty].toString(), {});
    reconcileRouting();
    // A nested folder keeps summing upwards into its parent's bus.
    if (const auto parentFolder = folder(info.parent); parentFolder.hasBus())
        if (auto* parentBus = resolveTrack(parentFolder.bus))
        {
            busTrack->getOutput().setOutputToTrack(parentBus);
            busTrack->getOutput().updateOutput();
            rememberOutputTrack(*busTrack, parentBus);
        }
    modified = true;
    return juce::Result::ok();
}
juce::String ProjectSession::folderConversionConflicts(const juce::String& id) const
{
    const auto info = folder(id);
    if (info.id.isEmpty()) return "Folder no longer exists.";
    if (!info.hasBus()) return {};
    juce::StringArray conflicts;
    auto* busTrack = resolveTrack(info.bus);
    if (busTrack == nullptr) conflicts.add("Its bus channel is missing.");
    else
    {
        const auto members = folderTracksDeep(id);
        for (const auto& identity : members)
            if (auto* track = resolveTrack(identity); track != nullptr)
                if (track->getOutput().getDestinationTrack() != busTrack)
                    conflicts.add(track->getName() + " is now routed to " + audioOutputName(identity) + ".");
        // D93: a send into the bus would be lost with it, so it blocks the conversion like a route.
        if (auto* ret = findAuxReturn(*busTrack))
            for (auto* other : channelTracks(*edit))
                if (other != busTrack && findAuxSend(*other, auxBusOf(*ret)) != nullptr)
                    conflicts.add(other->getName() + " sends to the bus.");
        for (auto* plugin : busTrack->pluginList)
            if (dynamic_cast<te::VolumeAndPanPlugin*>(plugin) == nullptr
                && dynamic_cast<te::LevelMeterPlugin*>(plugin) == nullptr
                && dynamic_cast<te::VCAPlugin*>(plugin) == nullptr
                && dynamic_cast<te::TextPlugin*>(plugin) == nullptr
                // D93: every bus owns an aux return; it is routing, not a hosted effect.
                && dynamic_cast<te::AuxReturnPlugin*>(plugin) == nullptr)
            {
                conflicts.add("The bus channel hosts " + plugin->getName() + ".");
                break;
            }
        for (auto* other : channelTracks(*edit))
            if (other != busTrack && other->getOutput().getDestinationTrack() == busTrack
                && std::find(members.begin(), members.end(), other->state) == members.end())
                conflicts.add(other->getName() + " is also routed into the bus.");
    }
    for (const auto& child : childFolders(id))
        if (folder(child).hasBus()) conflicts.add("The nested folder \"" + folder(child).name + "\" has its own bus.");
    return conflicts.joinIntoString("\n");
}
juce::Result ProjectSession::convertFolderToVisual(const juce::String& id)
{
    auto info = folder(id);
    if (info.id.isEmpty()) return juce::Result::fail("Folder no longer exists.");
    if (!info.hasBus()) return juce::Result::fail("This folder has no bus to remove.");
    const auto conflicts = folderConversionConflicts(id);
    if (conflicts.isNotEmpty())
        return juce::Result::fail("Conversion back needs explicit handling:\n" + conflicts);
    auto* busTrack = resolveTrack(info.bus);
    if (busTrack == nullptr) return juce::Result::fail("Its bus channel is missing.");
    stop();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Convert bus folder to visual folder");
    const auto members = folderTracksDeep(id);
    // Withdraw the bus first, then every contained channel follows its remaining
    // membership: an enclosing bus folder, or the output it had before the conversion.
    auto definition = findFolderTree(id);
    definition.removeProperty(trackFolder::bus, &history);
    for (const auto& identity : members)
        if (auto* track = resolveTrack(identity))
        {
            const auto membership = track->state[trackFolder::trackProperty].toString();
            // A direct member keeps the same folder id, so it restores its saved output here.
            if (membership == id) restoreSavedOutput(*track, id);
            else applyFolderRouting(*track, membership, id);
        }
    auto log = definition.getChildWithName(trackFolder::routes);
    if (log.isValid()) definition.removeChild(log, &history);
    // Verified above: nothing else feeds this bus, so deleting it cuts no route silently.
    deleteTracksInTransaction({ info.bus }, false);
    modified = true;
    return juce::Result::ok();
}
juce::Result ProjectSession::removeFolder(const juce::String& id)
{
    auto info = folder(id);
    if (info.id.isEmpty()) return juce::Result::fail("Folder no longer exists.");
    if (info.hasBus())
    {
        const auto converted = convertFolderToVisual(id);
        if (converted.failed()) return converted;
        info = folder(id);
    }
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Remove folder");
    for (const auto& identity : folderTracks(id))
        if (auto* track = resolveTrack(identity))
        {
            if (info.parent.isEmpty()) track->state.removeProperty(trackFolder::trackProperty, &history);
            else track->state.setProperty(trackFolder::trackProperty, info.parent, &history);
        }
    for (const auto& child : childFolders(id))
        if (auto childTree = findFolderTree(child); childTree.isValid())
        {
            if (info.parent.isEmpty()) childTree.removeProperty(trackFolder::parent, &history);
            else childTree.setProperty(trackFolder::parent, info.parent, &history);
        }
    if (auto definition = findFolderTree(id); definition.isValid())
        edit->state.getChildWithName(trackFolder::list).removeChild(definition, &history);
    if (selectedFolderID == id) selectedFolderID.clear();
    collapsedFolders.erase(id);
    modified = true;
    return juce::Result::ok();
}
juce::Result ProjectSession::deleteFolderWithContents(const juce::String& id)
{
    auto info = folder(id);
    if (info.id.isEmpty()) return juce::Result::fail("Folder no longer exists.");
    // A bus folder would otherwise leave its bus channel behind: convert first, then delete.
    if (info.hasBus())
    {
        const auto converted = convertFolderToVisual(id);
        if (converted.failed()) return converted;
    }
    std::vector<juce::ValueTree> targets = folderTracks(id);
    for (const auto& child : childFolders(id))
        for (const auto& identity : folderTracks(child)) targets.push_back(identity);
    edit->getUndoManager().beginNewTransaction("Delete folder and contents");
    if (!targets.empty())
        if (auto result = deleteTracksInTransaction(targets, true); result.failed()) return result;
    if (auto definition = findFolderTree(id); definition.isValid())
        edit->state.getChildWithName(trackFolder::list).removeChild(definition, &edit->getUndoManager());
    for (const auto& child : childFolders(id))
        if (auto childTree = findFolderTree(child); childTree.isValid())
            edit->state.getChildWithName(trackFolder::list).removeChild(childTree, &edit->getUndoManager());
    if (selectedFolderID == id) selectedFolderID.clear();
    collapsedFolders.erase(id);
    restoreSelection();
    modified = true;
    return juce::Result::ok();
}
int ProjectSession::folderHeight(const juce::String& id) const
{
    // Same validation as a channel height; a new folder starts at the Normal preset.
    const auto value = findFolderTree(id)[trackHeight::property].toString().getIntValue();
    return value >= trackHeight::minimum && value <= trackHeight::maximum ? value : trackHeight::normal;
}
juce::Result ProjectSession::setFolderHeight(const juce::String& id, int height)
{
    auto definition = findFolderTree(id);
    if (!definition.isValid()) return juce::Result::fail("Folder no longer exists.");
    if (height < trackHeight::minimum || height > trackHeight::maximum)
        return juce::Result::fail("Track height is outside the supported range.");
    if (folderHeight(id) == height) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Resize folder");
    definition.setProperty(trackHeight::property, height, &history);
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}
bool ProjectSession::trackHidden(const juce::ValueTree& identity) const
{
    if (identity[trackFolder::trackHidden].toString().getIntValue() != 0) return true;
    const auto instrument = edit ? outputChannel::instrumentState(edit->state, identity) : juce::ValueTree(); // D150: hidden with its instrument
    return instrument.isValid() && instrument[trackFolder::trackHidden].toString().getIntValue() != 0;
}
juce::Result ProjectSession::setTracksHidden(const std::vector<juce::ValueTree>& tracks, bool hidden)
{
    std::vector<te::AudioTrack*> changes;
    for (const auto& identity : tracks)
    {
        auto* track = resolveTrack(identity);
        if (track == nullptr) return juce::Result::fail("Track no longer exists.");
        if (trackHidden(track->state) != hidden) changes.push_back(track);
    }
    if (changes.empty()) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction(hidden ? "Hide tracks" : "Show tracks");
    for (auto* track : changes)
    {
        if (hidden) track->state.setProperty(trackFolder::trackHidden, 1, &history);
        else track->state.removeProperty(trackFolder::trackHidden, &history);
    }
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}
juce::Result ProjectSession::setTrackVisibility(const std::vector<juce::ValueTree>& show, const std::vector<juce::ValueTree>& hide,
                                                const juce::String& undoName)
{
    std::vector<std::pair<te::AudioTrack*, bool>> changes;
    std::unordered_set<te::AudioTrack*> seen;
    const auto collect = [&](const std::vector<juce::ValueTree>& list, bool hidden) -> juce::Result
    {
        for (const auto& identity : list)
        {
            auto* track = resolveTrack(identity);
            if (track == nullptr) return juce::Result::fail("Track no longer exists.");
            if (seen.insert(track).second && trackHidden(track->state) != hidden) changes.emplace_back(track, hidden);
        }
        return juce::Result::ok();
    };
    if (const auto r = collect(show, false); r.failed()) return r;
    if (const auto r = collect(hide, true); r.failed()) return r;
    if (changes.empty()) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction(undoName);
    for (auto [track, hidden] : changes)
    {
        if (hidden) track->state.setProperty(trackFolder::trackHidden, 1, &history);
        else track->state.removeProperty(trackFolder::trackHidden, &history);
    }
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}
std::vector<ProjectSession::ViewPreset> ProjectSession::viewPresets() const
{
    std::vector<ViewPreset> result;
    for (const auto& child : edit->state.getChildWithName(trackFolder::presets))
    {
        const auto slot = child[trackFolder::slot].toString().getIntValue();
        if (child.hasType(trackFolder::preset) && slot >= 1 && slot <= viewPresetCount)
            result.push_back({ slot, child[trackFolder::name].toString() });
    }
    std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) { return a.slot < b.slot; });
    return result;
}
juce::Result ProjectSession::saveViewPreset(int slot, const juce::String& name)
{
    if (slot < 1 || slot > viewPresetCount) return juce::Result::fail("View presets are numbered 1 to 10.");
    const auto trimmed = name.trim();
    if (trimmed.isEmpty()) return juce::Result::fail("Enter a view preset name.");
    juce::StringArray hidden, collapsed;
    for (auto* track : channelTracks(*edit))
        if (trackHidden(track->state)) hidden.add(track->state[te::IDs::id].toString());
    for (const auto& id : collapsedFolders) collapsed.add(id);
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Save view preset");
    auto list = edit->state.getOrCreateChildWithName(trackFolder::presets, &history);
    for (const auto& child : list)
        if (child[trackFolder::slot].toString().getIntValue() == slot) { list.removeChild(child, &history); break; }
    juce::ValueTree preset(trackFolder::preset);
    preset.setProperty(trackFolder::slot, slot, nullptr);
    preset.setProperty(trackFolder::name, trimmed, nullptr);
    preset.setProperty(trackFolder::hidden, hidden.joinIntoString(" "), nullptr);
    preset.setProperty(trackFolder::collapsed, collapsed.joinIntoString(" "), nullptr);
    list.addChild(preset, -1, &history);
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}
juce::Result ProjectSession::renameViewPreset(int slot, const juce::String& name)
{
    if (slot < 1 || slot > viewPresetCount) return juce::Result::fail("View presets are numbered 1 to 10.");
    const auto trimmed = name.trim();
    if (trimmed.isEmpty()) return juce::Result::fail("Enter a view preset name.");
    auto list = edit->state.getChildWithName(trackFolder::presets);
    for (auto child : list)
        if (child.hasType(trackFolder::preset) && child[trackFolder::slot].toString().getIntValue() == slot)
        {
            if (child[trackFolder::name].toString() == trimmed) return juce::Result::ok();
            auto& history = edit->getUndoManager();
            history.beginNewTransaction("Rename view preset");
            child.setProperty(trackFolder::name, trimmed, &history);
            history.beginNewTransaction();
            modified = true;
            return juce::Result::ok();
        }
    return juce::Result::fail("View preset " + juce::String(slot) + " is empty.");
}
juce::Result ProjectSession::deleteViewPreset(int slot)
{
    if (slot < 1 || slot > viewPresetCount) return juce::Result::fail("View presets are numbered 1 to 10.");
    auto list = edit->state.getChildWithName(trackFolder::presets);
    for (const auto& child : list)
        if (child.hasType(trackFolder::preset) && child[trackFolder::slot].toString().getIntValue() == slot)
        {
            auto& history = edit->getUndoManager();
            history.beginNewTransaction("Delete view preset");
            list.removeChild(child, &history);
            history.beginNewTransaction();
            modified = true;
            return juce::Result::ok();
        }
    return juce::Result::fail("View preset " + juce::String(slot) + " is empty.");
}
bool ProjectSession::viewPresetMatchesCurrent(int slot) const
{
    if (!edit || slot < 1 || slot > viewPresetCount) return false;
    juce::ValueTree preset;
    for (const auto& child : edit->state.getChildWithName(trackFolder::presets))
        if (child.hasType(trackFolder::preset) && child[trackFolder::slot].toString().getIntValue() == slot) { preset = child; break; }
    if (!preset.isValid()) return false;
    const auto hidden = juce::StringArray::fromTokens(preset[trackFolder::hidden].toString(), " ", {});
    for (auto* track : channelTracks(*edit))
        if (trackHidden(track->state) != hidden.contains(track->state[te::IDs::id].toString())) return false;
    return true;
}
juce::Result ProjectSession::recallViewPreset(int slot)
{
    juce::ValueTree preset;
    for (const auto& child : edit->state.getChildWithName(trackFolder::presets))
        if (child[trackFolder::slot].toString().getIntValue() == slot) preset = child;
    if (!preset.isValid()) return juce::Result::fail("View preset " + juce::String(slot) + " is empty.");
    // Channels added after the preset was saved stay visible; ids that no longer exist are ignored.
    const auto hidden = juce::StringArray::fromTokens(preset[trackFolder::hidden].toString(), " ", {});
    std::vector<juce::ValueTree> hide, show;
    for (auto* track : channelTracks(*edit))
        (hidden.contains(track->state[te::IDs::id].toString()) ? hide : show).push_back(track->state);
    collapsedFolders.clear();
    for (const auto& id : juce::StringArray::fromTokens(preset[trackFolder::collapsed].toString(), " ", {}))
        if (findFolderTree(id).isValid()) collapsedFolders.insert(id);
    std::vector<te::AudioTrack*> changes;
    for (const auto& identity : hide) if (!trackHidden(identity)) changes.push_back(resolveTrack(identity));
    for (const auto& identity : show) if (trackHidden(identity)) changes.push_back(resolveTrack(identity));
    if (changes.empty()) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Recall view preset");
    for (auto* track : changes)
    {
        if (trackHidden(track->state)) track->state.removeProperty(trackFolder::trackHidden, &history);
        else track->state.setProperty(trackFolder::trackHidden, 1, &history);
    }
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}

void ProjectSession::loadViewPresetMidiTriggers()
{
    auto& properties = engine->getPropertyStorage().getPropertiesFile();
    for (int i = 0; i < viewPresetCount; ++i)
    {
        viewPresetTriggers[(size_t) i] = viewTrigger::Trigger::fromString(
            properties.getValue("viewPresetMidiTrigger" + juce::String(i + 1)));
        viewPresetLastCc[(size_t) i] = 0;
    }
}
void ProjectSession::refreshViewTriggerListeners()
{
    if (!isFront()) { viewTriggerHub.reset(); return; }
    if (!viewTriggerHub) viewTriggerHub = std::make_unique<ViewTriggerHub>(*this);
    viewTriggerHub->sync(viewPresetLearnSlot);
}
std::optional<viewTrigger::Trigger> ProjectSession::viewPresetMidiTrigger(int slot) const
{
    if (slot < 1 || slot > viewPresetCount) return std::nullopt;
    return viewPresetTriggers[(size_t) (slot - 1)];
}
void ProjectSession::setViewPresetMidiTrigger(int slot, std::optional<viewTrigger::Trigger> trigger)
{
    if (slot < 1 || slot > viewPresetCount) return;
    viewPresetTriggers[(size_t) (slot - 1)] = std::move(trigger);
    viewPresetLastCc[(size_t) (slot - 1)] = 0;
    engine->getPropertyStorage().getPropertiesFile().setValue(
        "viewPresetMidiTrigger" + juce::String(slot),
        viewPresetTriggers[(size_t) (slot - 1)] ? viewPresetTriggers[(size_t) (slot - 1)]->toString() : juce::String());
    refreshViewTriggerListeners();
}
void ProjectSession::learnViewPresetMidiTrigger(int slot)
{
    viewPresetLearnSlot = (slot >= 1 && slot <= viewPresetCount) ? slot : 0;
    refreshViewTriggerListeners();
}
int ProjectSession::learningViewPresetMidiTrigger() const { return viewPresetLearnSlot; }
void ProjectSession::handleViewPresetMidiMessage(const juce::String& deviceName, const juce::MidiMessage& m)
{
    if (viewPresetLearnSlot >= 1 && viewPresetLearnSlot <= viewPresetCount)
    {
        if (const auto captured = viewTrigger::Trigger::capture(deviceName, m))
        {
            const int slot = std::exchange(viewPresetLearnSlot, 0);
            setViewPresetMidiTrigger(slot, captured);
            if (onViewPresetMidiLearned) onViewPresetMidiLearned(slot, captured);
        }
        return;
    }
    for (int i = 0; i < viewPresetCount; ++i)
        if (const auto& trig = viewPresetTriggers[(size_t) i]; trig && trig->device == deviceName
            && viewTrigger::Trigger::matchesPacked(trig->pack(), m, viewPresetLastCc[(size_t) i]))
        {
            if (recallViewPreset(i + 1).wasOk() && onViewPresetMidiRecalled) onViewPresetMidiRecalled(i + 1);
            return;
        }
}
bool ProjectSession::pinnedTop(const juce::ValueTree& identity) const
{
    if (const auto instrument = edit ? outputChannel::instrumentState(edit->state, identity) : juce::ValueTree(); instrument.isValid()) return pinnedTop(instrument); // D150
    return identity[trackFolder::trackPinnedTop].toString().getIntValue() != 0
        && identity[trackFolder::trackProperty].toString().isEmpty() && !trackRole::isPinned(trackRole::read(identity));
}
bool ProjectSession::folderPinnedTop(const juce::String& id) const
{
    const auto definition = findFolderTree(id);
    return definition.isValid() && definition[trackFolder::parent].toString().isEmpty()
        && definition[trackFolder::pinnedTop].toString().getIntValue() != 0;
}
juce::Result ProjectSession::setPinnedTop(const std::vector<juce::ValueTree>& tracks, const std::vector<juce::String>& folderIDs, bool pinned)
{
    std::vector<juce::ValueTree> changes;
    for (const auto& identity : tracks)
    {
        auto* track = resolveTrack(identity);
        if (track == nullptr) return juce::Result::fail("Track no longer exists.");
        if (trackRole::read(track->state) == TrackRole::output) return juce::Result::fail(outputStaysMessage); // D150
        if (trackRole::isPinned(trackRole::read(track->state)))
            return juce::Result::fail("Buses, FX returns and the master stay in the bottom block.");
        if (track->state[trackFolder::trackProperty].toString().isNotEmpty())
            return juce::Result::fail("A folder member follows its folder: pin the folder instead.");
        if (pinnedTop(track->state) != pinned) changes.push_back(track->state);
    }
    for (const auto& id : folderIDs)
    {
        const auto definition = findFolderTree(id);
        if (!definition.isValid()) return juce::Result::fail("Folder no longer exists.");
        if (definition[trackFolder::parent].toString().isNotEmpty())
            return juce::Result::fail("A nested folder follows its parent: pin the outer folder instead.");
        if (folderPinnedTop(id) != pinned) changes.push_back(definition);
    }
    if (changes.empty()) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction(pinned ? "Pin to top" : "Unpin from top");
    for (auto tree : changes)
    {
        const auto& property = tree.hasType(trackFolder::folder) ? trackFolder::pinnedTop : trackFolder::trackPinnedTop;
        if (pinned) tree.setProperty(property, 1, &history);
        else tree.removeProperty(property, &history);
    }
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}
bool ProjectSession::folderCollapsed(const juce::String& id) const { return collapsedFolders.count(id) > 0; }
void ProjectSession::setFolderCollapsed(const juce::String& id, bool collapsed)
{
    // View state only: never dirties the document and never enters undo history.
    if (id.isEmpty()) return;
    if (collapsed) collapsedFolders.insert(id);
    else collapsedFolders.erase(id);
}
void ProjectSession::selectFolder(const juce::String& id)
{
    const auto before = selectedTrackIdentity();
    const bool folderBefore = selectedFolderID.isNotEmpty();
    selectedFolderID = id;
    refreshAutoMonitoringAfterSelection(before, folderBefore);
}
juce::String ProjectSession::folderTarget() const
{
    if (selectedFolderID.isNotEmpty() && folder(selectedFolderID).id.isNotEmpty()) return selectedFolderID;
    for (const auto& identity : trackSelection)
        if (const auto id = trackFolder(identity); id.isNotEmpty()) return id;
    if (const auto id = trackFolder(activeTrack); id.isNotEmpty()) return id;
    return {};
}
void ProjectSession::clearTrackSelection()
{
    trackSelection.clear();
    activeTrack = {};
    trackAnchor = {};
}
}
