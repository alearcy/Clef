#include "ProjectSession.h"
#include "LinkedTracks.h"
#include "ArticulationDirections.h"
#include "BuiltinFx.h"
#include "ProjectPackage.h"
#include "TrackPresetIds.h"

namespace te = tracktion;

// D148: tracks of another project come in as D94 track presets built from its document, read as data: no
// plugin of the source is loaded and the source is never written.
namespace composer
{
namespace
{
using namespace trackPresetIds;

const juce::String folderRow { "folder:" };

struct SourceDocument
{
    explicit SourceDocument(const juce::ValueTree& document) : state(document)
    {
        int number = 0;
        for (const auto& child : state)
        {
            if (!child.hasType(te::IDs::TRACK)) continue;
            ++number;
            if (sidechain::tagged(child) || trackRole::read(child) == trackRole::Role::master) continue;
            tracks.push_back(child);
            // Tracktion's own default name, so a send or output finds an unnamed channel.
            const auto name = child[te::IDs::name].toString();
            names[id(child)] = name.isNotEmpty() ? name : "Track " + juce::String(number);
        }
        for (const auto& definition : state.getChildWithName(trackFolder::list))
            if (definition.hasType(trackFolder::folder)) folders[definition[trackFolder::id].toString()] = definition;
    }

    static juce::String id(const juce::ValueTree& track) { return track[te::IDs::id].toString(); }
    // The folder a bus channel stands for, else the folder the channel is in.
    juce::String folderOf(const juce::ValueTree& track) const
    {
        for (const auto& [folderID, definition] : folders)
            if (definition[trackFolder::bus].toString() == id(track)) return folderID;
        const auto member = track[trackFolder::trackProperty].toString();
        return folders.count(member) ? member : juce::String();
    }
    bool isFolderBus(const juce::ValueTree& track) const
    {
        return std::any_of(folders.begin(), folders.end(), [&track](const auto& entry)
                           { return entry.second[trackFolder::bus].toString() == id(track); });
    }
    // The folder and its ancestors, outermost first.
    std::vector<juce::String> chain(juce::String folderID) const
    {
        std::vector<juce::String> result;
        while (folders.count(folderID) && std::find(result.begin(), result.end(), folderID) == result.end())
        {
            result.insert(result.begin(), folderID);
            folderID = folders.at(folderID)[trackFolder::parent].toString();
        }
        return result;
    }
    juce::ValueTree track(const juce::String& wanted) const
    {
        for (const auto& candidate : tracks) if (id(candidate) == wanted) return candidate;
        return {};
    }
    // The channel whose aux return takes this bus number.
    juce::ValueTree returnFor(int bus) const
    {
        for (const auto& candidate : tracks)
            for (const auto& plugin : candidate)
                if (plugin.hasType(te::IDs::PLUGIN) && plugin[te::IDs::type].toString() == te::AuxReturnPlugin::xmlTypeName
                    && static_cast<int>(plugin[te::IDs::busNum]) == bus) return candidate;
        return {};
    }

    juce::ValueTree state;
    std::vector<juce::ValueTree> tracks;
    std::map<juce::String, juce::String> names;
    std::map<juce::String, juce::ValueTree> folders;
};

bool isAuxSend(const juce::ValueTree& plugin)
{
    return plugin.hasType(te::IDs::PLUGIN) && plugin[te::IDs::type].toString() == te::AuxSendPlugin::xmlTypeName;
}
// The same channels of the chain as the Inserts slots: effects and effect racks, never the instrument.
bool isInsert(const juce::ValueTree& plugin)
{
    if (!plugin.hasType(te::IDs::PLUGIN)) return false;
    const auto type = plugin[te::IDs::type].toString();
    return builtinFx::isType(type)
        || ((type == te::ExternalPlugin::xmlTypeName || type == te::RackInstance::xmlTypeName)
            && !static_cast<bool>(plugin["composerInstrument"]) && !static_cast<bool>(plugin[outputChannel::instanceID]));
}
void visitTree(juce::ValueTree tree, const std::function<void(juce::ValueTree&)>& visit)
{
    visit(tree);
    for (auto child : tree) visitTree(child, visit);
}
void removeAutomation(juce::ValueTree tree)
{
    for (int i = tree.getNumChildren(); --i >= 0;)
    {
        auto child = tree.getChild(i);
        if (child.hasType(te::IDs::AUTOMATIONCURVE) || child.hasType(te::IDs::AUTOMATIONCURVES)) tree.removeChild(i, nullptr);
        else removeAutomation(child);
    }
}

// Parts and automation points keep their bar and beat under the open project's tempo: seconds of the source
// are read as beats of the source and written as seconds here.
using Retime = std::function<double(double)>;

void retimeAutomation(juce::ValueTree tree, const Retime& retime)
{
    for (auto child : tree)
    {
        if (te::Clip::isClipState(child)) continue; // a part's own curves are in its beats
        if (child.hasType(te::IDs::AUTOMATIONCURVE))
            for (auto point : child)
                if (point.hasType(te::IDs::POINT)) point.setProperty(te::IDs::t, retime(point[te::IDs::t]), nullptr);
        retimeAutomation(child, retime);
    }
}
void retimePart(juce::ValueTree part, const Retime& retime)
{
    const double start = part[te::IDs::start], length = part[te::IDs::length], offset = part[te::IDs::offset];
    const double newStart = retime(start);
    part.setProperty(te::IDs::start, newStart, nullptr);
    // An audio part not following tempo keeps its length and offset in seconds.
    if (!part.hasType(te::IDs::MIDICLIP) && !static_cast<bool>(part[te::IDs::autoTempo])) return;
    part.setProperty(te::IDs::length, retime(start + length) - newStart, nullptr);
    part.setProperty(te::IDs::offset, newStart - retime(start - offset), nullptr);
}
// D87: a saved ARA part out of its plugin keeps its edits only in the source's ARA document; they come along.
void takeAraEdits(juce::ValueTree part, const juce::ValueTree& document)
{
    if (!part.hasProperty(te::IDs::araSourceID) || part.hasProperty(te::IDs::araArchive)) return;
    const auto plugin = juce::VariantConverter<juce::PluginDescription>::fromVar(part[te::IDs::araPluginDescription]);
    const auto stored = document.getChildWithName(te::IDs::ARADOCUMENT).getChildWithProperty(te::IDs::id, plugin.createIdentifierString());
    if (!stored.hasProperty("data")) return;
    part.setProperty(te::IDs::araArchive, stored["data"], nullptr);
    part.setProperty(te::IDs::araArchiveSourceID, part[te::IDs::araSourceID], nullptr);
    part.setProperty(te::IDs::araArchiveModID, part[te::IDs::araModID], nullptr);
    part.setProperty(te::IDs::araDocumentArchiveID, stored[te::IDs::araDocumentArchiveID], nullptr);
}
// Every "Audio/..." reference the tree names.
void visitMedia(juce::ValueTree tree, const std::function<void(juce::ValueTree&, const juce::Identifier&, const juce::String&)>& visit)
{
    for (int i = 0; i < tree.getNumProperties(); ++i)
    {
        const auto name = tree.getPropertyName(i);
        if (const auto value = tree[name].toString(); value.startsWith(juce::String(projectPackage::audioFolder) + "/"))
            visit(tree, name, value);
    }
    for (auto child : tree) visitMedia(child, visit);
}

struct Selection
{
    const SourceDocument& source;
    const ImportChoice& choice;
    std::set<juce::String> tracks; // source channel ids that come

    bool hasFolder(const juce::String& folderID) const { return choice.rows.count(folderRow + folderID) != 0; }
    // The nearest ticked folder at or above this one.
    juce::String keptFolder(const juce::String& folderID) const
    {
        const auto path = source.chain(folderID);
        for (auto it = path.rbegin(); it != path.rend(); ++it) if (hasFolder(*it)) return *it;
        return {};
    }
    // FX and bus channels outside the ticked folders: they join the pinned block.
    bool isRouting(const juce::ValueTree& track) const
    {
        const auto role = trackRole::read(track);
        return (role == trackRole::Role::fx || role == trackRole::Role::bus) && keptFolder(source.folderOf(track)).isEmpty();
    }
};

juce::ValueTree presetChannel(const Selection& selection, const juce::ValueTree& track, const std::set<juce::String>& group,
                              const Retime& retime)
{
    const auto& source = selection.source;
    const auto& choice = selection.choice;
    auto copy = track.createCopy();
    copy.setProperty(te::IDs::name, source.names.at(SourceDocument::id(track)), nullptr);
    for (const auto& property : { te::IDs::solo, te::IDs::soloIsolate, juce::Identifier("composerMonitor"),
                                  juce::Identifier("composerMonitorMode"), juce::Identifier("composerAudioMonitor"),
                                  juce::Identifier("composerRecordArm"), trackFolder::trackPinnedTop, trackFolder::trackHidden })
        copy.removeProperty(property, nullptr);
    if (const auto kept = selection.keptFolder(source.folderOf(track)); kept.isNotEmpty())
        copy.setProperty(trackFolder::trackProperty, kept, nullptr);
    else copy.removeProperty(trackFolder::trackProperty, nullptr);

    // The output: by ID inside the group, else by name and role; the master when the source names none.
    const auto output = source.track(track[outputTrack::property].toString());
    copy.removeProperty(outputTrack::property, nullptr);
    if (output.isValid() && group.count(SourceDocument::id(output)))
        copy.setProperty(outputTrack::property, SourceDocument::id(output), nullptr);
    else
    {
        copy.setProperty(outputNameID, output.isValid() ? source.names.at(SourceDocument::id(output)) : juce::String(), nullptr);
        copy.setProperty(outputRoleID, output.isValid() ? trackRole::toString(trackRole::read(output))
                                                        : juce::String(trackRole::masterValue), nullptr);
    }
    for (int i = copy.getNumChildren(); --i >= 0;)
    {
        auto child = copy.getChild(i);
        if (te::Clip::isClipState(child))
        {
            // D76: a take part's segments are rebuilt from the part after it arrives.
            if (!choice.parts || child.hasProperty(audioTakes::segmentOfID)) copy.removeChild(i, nullptr);
            else
            {
                takeAraEdits(child, source.state);
                retimePart(child, retime);
            }
        }
        else if (isAuxSend(child))
        {
            const auto destination = source.returnFor(child[te::IDs::busNum]);
            if (!choice.sends || sidechain::tagged(child) || !destination.isValid()) { copy.removeChild(i, nullptr); continue; }
            if (group.count(SourceDocument::id(destination))) child.setProperty(sendTrackID, SourceDocument::id(destination), nullptr);
            else
            {
                child.setProperty(sendNameID, source.names.at(SourceDocument::id(destination)), nullptr);
                child.setProperty(sendRoleID, trackRole::toString(trackRole::read(destination)), nullptr);
            }
        }
        else if (!choice.inserts && isInsert(child)) copy.removeChild(i, nullptr);
    }
    // D81: a frozen channel arrives live, its plugins processing again.
    if (static_cast<bool>(copy["composerFrozen"]))
    {
        for (const auto* property : { "composerFrozen", "composerFrozenFile", "composerFrozenLast", "composerFrozenStamp" })
            copy.removeProperty(property, nullptr);
        visitTree(copy, [](juce::ValueTree& tree) { if (tree.hasType(te::IDs::PLUGIN)) tree.removeProperty(te::IDs::process, nullptr); });
    }
    if (!choice.mixer)
    {
        copy.removeProperty(te::IDs::mute, nullptr);
        copy.removeProperty(te::IDs::colour, nullptr);
        for (auto plugin : copy)
            if (plugin.hasType(te::IDs::PLUGIN) && plugin[te::IDs::type].toString() == te::VolumeAndPanPlugin::xmlTypeName)
                for (const auto& property : { te::IDs::volume, te::IDs::pan }) plugin.removeProperty(property, nullptr);
    }
    if (!choice.automation) removeAutomation(copy);
    else retimeAutomation(copy, retime);
    return copy;
}

// One preset of these source channels, in source order; invalid when the group is empty.
juce::ValueTree buildPreset(const Selection& selection, const std::set<juce::String>& group, const juce::String& kind,
                            const Retime& retime)
{
    if (group.empty()) return {};
    const auto& source = selection.source;
    juce::ValueTree preset(ProjectSession::trackPresetType), racks(presetRacksID), folders(presetFoldersID);
    preset.setProperty(presetKindID, kind, nullptr);
    preset.setProperty(presetCountID, static_cast<int>(group.size()), nullptr);
    preset.setProperty(presetVersion, 1, nullptr);
    std::set<juce::String> usedFolders, usedRacks;
    // D151: a linked track without its instrument track says which one it played.
    const auto nameLink = [&](juce::ValueTree& plugin)
    {
        const auto id = plugin[rackNode::linkTrackID].toString();
        if (const auto name = source.names.find(id); name != source.names.end() && !group.count(id)) plugin.setProperty(rackNode::linkNameID, name->second, nullptr);
    };
    for (const auto& track : source.tracks)
    {
        if (!group.count(SourceDocument::id(track))) continue;
        auto copy = presetChannel(selection, track, group, retime);
        for (const auto& folderID : source.chain(source.folderOf(track)))
            if (selection.hasFolder(folderID)) usedFolders.insert(folderID);
        visitTree(copy, [&](juce::ValueTree& tree)
        {
            if (!tree.hasType(te::IDs::PLUGIN)) return;
            tree.removeProperty(te::IDs::sidechainSourceID, nullptr);
            nameLink(tree);
            if (tree[te::IDs::type].toString() == te::RackInstance::xmlTypeName) usedRacks.insert(tree[te::IDs::rackType].toString());
        });
        preset.appendChild(copy, nullptr);
    }
    const bool frozen = std::any_of(source.tracks.begin(), source.tracks.end(), [&group](const juce::ValueTree& track)
                                    { return group.count(SourceDocument::id(track)) && static_cast<bool>(track["composerFrozen"]); });
    for (const auto& rack : source.state.getChildWithName(te::IDs::RACKS))
    {
        if (!usedRacks.count(rack[te::IDs::id].toString())) continue;
        auto copy = rack.createCopy();
        visitTree(copy, [frozen, &nameLink](juce::ValueTree& tree)
        {
            if (!tree.hasType(te::IDs::PLUGIN)) return;
            nameLink(tree);
            tree.removeProperty(te::IDs::sidechainSourceID, nullptr);
            if (frozen) tree.removeProperty(te::IDs::process, nullptr);
        });
        if (!selection.choice.automation) removeAutomation(copy);
        else retimeAutomation(copy, retime);
        racks.appendChild(copy, nullptr);
    }
    preset.appendChild(racks, nullptr);
    for (const auto& folderID : usedFolders)
    {
        auto definition = source.folders.at(folderID).createCopy();
        definition.removeProperty(trackFolder::pinnedTop, nullptr);
        const auto parent = selection.keptFolder(definition[trackFolder::parent].toString());
        if (parent.isNotEmpty()) definition.setProperty(trackFolder::parent, parent, nullptr);
        else definition.removeProperty(trackFolder::parent, nullptr);
        auto routes = definition.getChildWithName(trackFolder::routes);
        for (int i = routes.getNumChildren(); --i >= 0;)
            if (!group.count(routes.getChild(i)[trackFolder::routeTrack].toString())) routes.removeChild(i, nullptr);
        folders.appendChild(definition, nullptr);
    }
    if (folders.getNumChildren() > 0) preset.appendChild(folders, nullptr);
    return preset;
}
}

juce::Result ProjectSession::readImportSource(const juce::File& file, std::vector<ImportRow>& rows)
{
    rows.clear();
    juce::ValueTree state;
    if (auto result = readDocument(file, state); result.failed()) return result;
    const SourceDocument source(state);
    const auto colourOf = [](const juce::ValueTree& tree, const juce::Identifier& property)
    { return tree.hasProperty(property) ? juce::Colour::fromString(tree[property].toString()) : defaultTrackColour; };
    std::set<juce::String> listed;
    for (const auto& track : source.tracks)
    {
        const auto path = source.chain(source.folderOf(track));
        int depth = 0;
        for (const auto& folderID : path)
        {
            if (listed.insert(folderID).second)
            {
                const auto& definition = source.folders.at(folderID);
                rows.push_back({ folderRow + folderID, definition[trackFolder::name].toString(), "Folder",
                                 colourOf(definition, trackFolder::colour), depth });
            }
            ++depth;
        }
        if (source.isFolderBus(track)) continue; // the folder's row stands for its bus
        if (trackRole::read(track) == trackRole::Role::output) continue; // D150: its instrument's row stands for it
        const auto role = trackRole::read(track);
        const juce::String kind = role == trackRole::Role::fx ? "FX" : role == trackRole::Role::bus ? "Bus"
                                : trackKind::label(trackKind::read(track));
        rows.push_back({ SourceDocument::id(track), source.names.at(SourceDocument::id(track)), kind,
                         colourOf(track, te::IDs::colour), depth });
    }
    return juce::Result::ok();
}

juce::Result ProjectSession::importFromSession(const juce::File& file, const ImportChoice& choice, int beforeTrackIndex,
                                               const juce::String& folderID, ImportOutcome* outcome)
{
    if (edit == nullptr) return juce::Result::fail("No document is open.");
    if (isRecording()) return juce::Result::fail("Stop recording before importing.");
    if (audioImportJob) return juce::Result::fail("Wait for the audio import to finish, or cancel it.");
    if (folderID.isNotEmpty() && folder(folderID).id.isEmpty()) return juce::Result::fail("Folder no longer exists.");
    juce::ValueTree state;
    if (auto result = readDocument(file, state); result.failed()) return result;
    const SourceDocument source(state);
    Selection selection { source, choice, {} };
    for (const auto& track : source.tracks)
        if (trackRole::read(track) == trackRole::Role::output ? choice.rows.count(track[outputChannel::instrumentID].toString()) != 0
            : source.isFolderBus(track) ? selection.hasFolder(source.folderOf(track)) : choice.rows.count(SourceDocument::id(track)) != 0)
            selection.tracks.insert(SourceDocument::id(track));
    if (selection.tracks.empty()) return juce::Result::fail("Choose at least one track.");

    // A send reuses the open project's channel of the same name and role; else its destination comes too.
    if (choice.sends)
    {
        const auto here = [this](const juce::String& name, const juce::String& role)
        {
            const auto channels = channelTracks(*edit);
            return std::any_of(channels.begin(), channels.end(), [&](te::AudioTrack* track)
                               { return track->getName() == name && trackRole::toString(trackRole::read(track->state)) == role; });
        };
        std::vector<juce::String> open(selection.tracks.begin(), selection.tracks.end());
        for (size_t i = 0; i < open.size(); ++i)
            for (const auto& plugin : source.track(open[i]))
                if (isAuxSend(plugin) && !sidechain::tagged(plugin))
                {
                    const auto destination = source.returnFor(plugin[te::IDs::busNum]);
                    const auto id = SourceDocument::id(destination);
                    if (destination.isValid() && !selection.tracks.count(id)
                        && !here(source.names.at(id), trackRole::toString(trackRole::read(destination))))
                    {
                        selection.tracks.insert(id);
                        open.push_back(id);
                    }
                }
    }

    // The source's tempo, in an Edit of its own that holds nothing else.
    juce::ValueTree bare(te::IDs::EDIT);
    if (const auto tempo = state.getChildWithName(te::IDs::TEMPOSEQUENCE); tempo.isValid())
        bare.appendChild(tempo.createCopy(), nullptr);
    te::Edit::Options options { *engine, bare, te::ProjectItemID::createNewID(te::ProjectID {}) };
    options.role = te::Edit::forExamining;
    const auto examined = te::Edit::createEdit(std::move(options));
    if (examined == nullptr) return juce::Result::fail("The project's tempo could not be read.");
    const Retime retime = [this, &examined](double seconds)
    {
        const auto beat = examined->tempoSequence.toBeats(te::TimePosition::fromSeconds(seconds));
        return edit->tempoSequence.toTime(beat).inSeconds();
    };

    std::set<juce::String> routing, channels;
    for (const auto& id : selection.tracks) (selection.isRouting(source.track(id)) ? routing : channels).insert(id);
    // FX and buses first, so the channels' sends and outputs find them by name.
    std::vector<juce::ValueTree> presets;
    for (const auto& preset : { buildPreset(selection, routing, "fx", retime), buildPreset(selection, channels, "track", retime) })
        if (preset.isValid()) presets.push_back(preset);
    for (const auto& preset : presets)
    {
        if (auto result = articulation::validate(preset, preset); result.failed()) return result;
        if (auto result = directions::validateImport(preset, edit->tempoSequence); result.failed()) return result;
    }

    // Audio files used by the parts come into this project, as an audio import copies them.
    ImportOutcome done;
    const auto sourceRoot = projectPackage::isPackage(file) ? file : juce::File();
    std::map<juce::String, juce::String> media;
    bool hasAra = false;
    for (auto& preset : presets)
    {
        juce::Result copied = juce::Result::ok();
        visitMedia(preset, [&](juce::ValueTree& tree, const juce::Identifier& property, const juce::String& reference)
        {
            if (copied.failed()) return;
            if (!media.count(reference))
            {
                auto adopted = reference;
                const auto original = projectPackage::resolve(sourceRoot, reference);
                if (original.existsAsFile()) copied = adoptMediaFile(original, adopted);
                else
                {
                    done.missing.addIfNotAlreadyThere(original.getFileName());
                    // It stays missing: never another file of this project under the same name.
                    const auto here = mediaRoot().getChildFile(projectPackage::audioFolder);
                    if (projectPackage::resolve(mediaRoot(), reference).existsAsFile())
                        adopted = projectPackage::reference(audioMedia::uniqueName(here, original.getFileName()));
                }
                media[reference] = adopted;
            }
            tree.setProperty(property, media[reference], nullptr);
        });
        if (copied.failed()) return copied;
        visitTree(preset, [&hasAra](juce::ValueTree& tree) { hasAra = hasAra || tree.hasProperty(te::IDs::araSourceID); });
    }

    beginTransaction("Import from session");
    for (const auto& preset : presets)
    {
        juce::StringArray lost;
        if (auto result = loadTrackPreset(preset, beforeTrackIndex, folderID, &lost, &done.created, false); result.failed())
        {
            rollBackTransaction();
            return result;
        }
        for (const auto& name : lost) done.lostRoutes.addIfNotAlreadyThere(name);
    }
    reconcileAudioTakes(&edit->getUndoManager());
    endTransaction();
    resumeWarpRenders();
    if (hasAra) reconcileAra();
    for (const auto& identity : done.created)
        if (auto* track = resolveTrack(identity))
            for (auto* plugin : track->pluginList)
                if (plugin->isMissing()) done.missing.addIfNotAlreadyThere(plugin->getName());
    modified = true;
    if (outcome != nullptr) *outcome = std::move(done);
    return juce::Result::ok();
}
}
