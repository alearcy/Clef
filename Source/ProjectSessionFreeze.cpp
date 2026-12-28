#include "ProjectSession.h"
#include "ProjectPackage.h"
#include "MorphRender.h"
#include "RenderSupport.h"
#include "RenderTapPlugin.h"
#include "LinkedTracks.h"

// D81 freeze. A frozen track plays one file in place of its parts and of every plugin before its freeze point
// (Source/FreezeNode.h puts the file into the playback and render graphs). The file is the track rendered in the
// live Edit with every plugin from the freeze point on switched off, from 0 to the end of its last part plus the
// tail. The frozen plugins are then unloaded through Tracktion's own `process` flag, which keeps their state in
// the document and is honoured when the document opens. The frozen state is a set of track properties written
// through the undo history, so Undo and Redo thaw and freeze by themselves; files are never overwritten (each
// freeze takes a new name) and the ones no track names are removed when a document opens.
// A stamp of what the file was made from (tempo, the transposition and chords the track follows, its parts) is
// kept with it: a different stamp now means the freeze is out of date.
// D150: an instrument with output channels is frozen with all of them, one file each, rendered in one pass; every
// function here takes any track of the group and acts on the whole.
// D151: the tracks linked to the instrument belong to the group too. Their notes are in its files; they have no file
// and are only locked.
// Message thread only.
namespace composer
{
namespace te = tracktion;
using renderSupport::pumpUntil;
using renderSupport::StateRestore;

std::vector<te::Plugin*> serialInserts(te::AudioTrack& track); // ProjectSession.cpp

namespace
{
const juce::Identifier frozenID { "composerFrozen" }, fileID { "composerFrozenFile" }, lastID { "composerFrozenLast" },
                       stampID { "composerFrozenStamp" }, pointID { "composerFreezePoint" };
constexpr const char* frozenFolder = projectPackage::frozenFolder;
constexpr const char* tailKey = "freezeTailSeconds";
constexpr double maximumTail = 30.0;

bool frozen(const te::AudioTrack& track) { return static_cast<bool>(track.state[frozenID]); }

int listIndex(te::AudioTrack& track, const te::Plugin* wanted)
{
    int index = 0;
    for (auto* plugin : track.pluginList)
    {
        if (plugin == wanted) return index;
        ++index;
    }
    return -1;
}

// The track that stands for its freeze group: the instrument of an output channel or a linked track, else the track itself.
te::AudioTrack* groupTrack(te::AudioTrack* track)
{
    auto* instrument = track != nullptr ? outputChannel::instrumentOf(*track) : nullptr;
    if (instrument == nullptr && track != nullptr) instrument = linkedTrack::trackOf(track->edit, linkedTrack::linkOf(*track));
    return instrument != nullptr ? instrument : track;
}

// The tracks a group is heard on: one file each.
std::vector<te::AudioTrack*> freezeGroup(te::AudioTrack& track)
{
    std::vector<te::AudioTrack*> group { &track };
    for (auto* channel : outputChannel::channelsOf(track)) group.push_back(channel);
    return group;
}

// The list index of the first live plugin when the track freezes: the insert the freeze point sits before, else
// the first plugin after everything that shapes the signal before the fader (Plugin slot, trim, inserts).
int boundaryFor(te::AudioTrack& track)
{
    const auto point = track.state[pointID].toString();
    if (point.isNotEmpty())
        for (auto* insert : serialInserts(track))
            if (insert->itemID.toString() == point) return listIndex(track, insert);
    auto* fader = track.getVolumePlugin();
    int boundary = 0, index = 0;
    for (auto* plugin : track.pluginList)
    {
        if (plugin == fader) break;
        if (dynamic_cast<te::AuxSendPlugin*>(plugin) == nullptr && dynamic_cast<te::LevelMeterPlugin*>(plugin) == nullptr) boundary = index + 1;
        ++index;
    }
    return boundary;
}

// The boundary a frozen track was frozen at (the index after its last frozen plugin), or -1.
int frozenBoundary(te::AudioTrack& track)
{
    const auto last = track.state[lastID].toString();
    if (last.isEmpty()) return 0;
    int index = 0;
    for (auto* plugin : track.pluginList)
    {
        if (plugin->itemID.toString() == last) return index + 1;
        ++index;
    }
    return -1;
}

}

// Shared with D83 disable (ProjectSessionDisable.cpp).
// Every hosted plugin a chain entry stands for: itself, or the plugins of its rack when no other channel uses
// that rack. An instrument's output channels play its rack too; the instrument track answers for it (D150).
std::vector<te::ExternalPlugin*> hostedIn(te::Plugin& plugin)
{
    std::vector<te::ExternalPlugin*> result;
    if (auto* external = dynamic_cast<te::ExternalPlugin*>(&plugin)) result.push_back(external);
    else if (auto* rack = dynamic_cast<te::RackInstance*>(&plugin); rack != nullptr && rack->type != nullptr && !rack->state[outputChannel::instanceID])
    {
        for (auto* instance : te::getRackInstancesInEditForType(*rack->type))
            if (instance != rack && !instance->state[outputChannel::instanceID]) return result;
        for (auto* inner : rack->type->getPlugins())
            if (auto* external = dynamic_cast<te::ExternalPlugin*>(inner)) result.push_back(external);
    }
    return result;
}

// Tracktion reacts to the `process` flag from a listener that can run before its own cached copy of the flag
// follows, and then does nothing. Once the write is done the copy is right: saying the property changed again
// makes it unload, or load, the instance.
void settleProcessing(te::ExternalPlugin& plugin)
{
    if (plugin.isProcessingEnabled() != (plugin.getAudioPluginInstance() != nullptr) && !plugin.isInitialisingAsync())
        plugin.state.sendPropertyChangeMessage(te::IDs::process);
    // Tracktion keeps "the instance is prepared" across the instance itself and clears it only when a graph is
    // initialised without one. An instance loaded again before that happened would never be prepared (it would
    // play at its own default rate, or worse): initialising the empty slot clears the mark now.
    if (plugin.getAudioPluginInstance() == nullptr && !plugin.isInitialisingAsync())
        plugin.initialise({ te::TimePosition(), 44100.0, 512 });
}

namespace
{
double endOfParts(te::AudioTrack& track)
{
    double end = 0;
    auto players = linkedTrack::tracksOf(track); // D151
    players.push_back(&track);
    for (auto* player : players)
        for (auto* clip : player->getClips()) end = std::max(end, clip->getPosition().getEnd().inSeconds());
    return end;
}

juce::String partsText(const te::AudioTrack& track)
{
    juce::String text;
    for (const auto& child : track.state)
        if (child.hasType(te::IDs::MIDICLIP) || child.hasType(te::IDs::AUDIOCLIP)) text << child.toXmlString();
    return text;
}

juce::String hashOf(const juce::ValueTree& tree) { return tree.isValid() ? juce::String::toHexString(tree.toXmlString().hashCode64()) : juce::String("-"); }
}

bool ProjectSession::trackFrozen(const juce::ValueTree& identity) const
{
    auto* track = channelOf(identity);
    return track != nullptr && frozen(*track);
}

bool ProjectSession::partFrozen(const juce::ValueTree& part) const { return part.isValid() && static_cast<bool>(part.getParent()[frozenID]); }

bool ProjectSession::takesInput(te::AudioTrack& track) const
{
    // AudioTrack::getInputTracks() follows every track's output chain, resolving each destination by a walk of the
    // edit: quadratic per track, and a header refresh asks it for every track (F08). A chain that reaches this track
    // ends with a track routed straight into it, so the direct destinations, compared by ID, give the same answer.
    // They are read live: Tracktion can resolve a destination again without a change to the edit's state.
    // One visit of the edit, without a list: a header refresh calls this for every track.
    bool fed = false;
    edit->visitAllTracksRecursive([&](te::Track& source)
    {
        te::TrackOutput* output = nullptr;
        if (auto* audio = dynamic_cast<te::AudioTrack*>(&source)) output = &audio->getOutput();
        else if (auto* folder = dynamic_cast<te::FolderTrack*>(&source)) output = folder->getOutput();
        fed = &source != &track && output != nullptr && output->outputsToDestTrack(track) && !source.isPartOfSubmix();
        if (auto* audio = fed ? dynamic_cast<te::AudioTrack*>(&source) : nullptr; audio != nullptr && linkedTrack::linkOf(*audio)) fed = false; // D151
        return !fed;
    });
    return fed;
}

juce::String ProjectSession::freezeRefusal(const juce::ValueTree& identity) const
{
    if (const auto link = trackLink(identity); link && link->problem.isNotEmpty()) return link->problem;
    auto* track = groupTrack(channelOf(identity));
    if (track == nullptr) return "Track no longer exists.";
    const auto name = track->getName();
    if (trackRole::read(track->state) != TrackRole::hybrid) return "Only tracks that hold parts can be frozen.";
    if (isRecording()) return "Stop recording before freezing.";
    if (trackDisabled(track->state)) return name + " is disabled. Enable it to freeze."; // D83
    const auto linked = linkedTrack::tracksOf(*track);
    if (track->getClips().isEmpty() && std::all_of(linked.begin(), linked.end(), [](auto* t) { return t->getClips().isEmpty(); })) return name + " has no parts to freeze.";
    if (takesInput(*track)) return name + " takes other tracks' output and cannot be frozen.";
    if (slotQuarantine(-1, track->state).isNotEmpty()) return name + ": its plugin is quarantined.";
    for (auto* member : freezeGroup(*track))
    {
        const auto boundary = frozen(*member) ? frozenBoundary(*member) : boundaryFor(*member);
        int index = 0;
        for (auto* plugin : member->pluginList)
        {
            if (index++ >= boundary) break;
            if (dynamic_cast<te::AuxSendPlugin*>(plugin) != nullptr) return member->getName() + " sends from before its freeze point; move the freeze point or the send.";
            if (auto* rack = dynamic_cast<te::RackInstance*>(plugin); rack != nullptr && rack->type != nullptr)
                for (auto* instance : te::getRackInstancesInEditForType(*rack->type))
                    if (instance->getOwnerTrack() != member && !instance->state[outputChannel::instanceID] && !rack->state[outputChannel::instanceID])
                        return name + ": its plugin feeds other channels, so it cannot be frozen.";
        }
    }
    return {};
}

juce::String ProjectSession::freezeStamp(te::AudioTrack& track) const
{
    if (auto* instrument = groupTrack(&track); instrument != &track) return freezeStamp(*instrument); // D150, D151: made from its parts
    const auto id = track.itemID.getRawID();
    const auto generation = editGeneration();
    if (const auto found = freezeStamps.find(id); found != freezeStamps.end() && found->second.first == generation) return found->second.second;
    auto parts = partsText(track);
    bool transposed = followsTransposition(track.state), chords = chordPlayVia() == track.state;
    for (auto* linked : linkedTrack::tracksOf(track))
    {
        // What the file holds of a linked track: its notes, on its channel, unless it is silent.
        const bool silent = linked->isMuted(true) || linkedTrack::mutedBy(*linked) != nullptr || trackDisabled(linked->state);
        parts << linked->itemID.toString() << ":" << linkedTrack::linkOf(*linked).channel << (silent ? "-" : "+")
              << (followsTransposition(linked->state) ? "t" : "") << partsText(*linked);
        transposed = transposed || followsTransposition(linked->state);
        chords = chords || chordPlayVia() == linked->state;
    }
    const auto stamp = hashOf(edit->state.getChildWithName(te::IDs::TEMPOSEQUENCE))
        + ":" + (transposed ? hashOf(edit->state.getChildWithName("COMPOSERTRANSPOSE")) : juce::String("-"))
        + ":" + (chords ? hashOf(edit->state.getChildWithName("COMPOSERCHORDS")) : juce::String("-"))
        + ":" + juce::String::toHexString(parts.hashCode64());
    freezeStamps[id] = { generation, stamp };
    return stamp;
}

bool ProjectSession::freezeStale(const juce::ValueTree& identity) const
{
    auto* track = channelOf(identity);
    return track != nullptr && frozen(*track) && track->state[stampID].toString() != freezeStamp(*track);
}

juce::String ProjectSession::freezeStaleCause(const std::vector<juce::ValueTree>& identities) const
{
    bool tempo = false, transposition = false, chords = false, parts = false;
    for (const auto& identity : identities)
        if (auto* track = channelOf(identity); track != nullptr && frozen(*track))
        {
            const auto was = juce::StringArray::fromTokens(track->state[stampID].toString(), ":", {});
            const auto now = juce::StringArray::fromTokens(freezeStamp(*track), ":", {});
            if (was.size() != 4 || now.size() != 4) { parts = true; continue; }
            tempo = tempo || was[0] != now[0];
            transposition = transposition || was[1] != now[1];
            chords = chords || was[2] != now[2];
            parts = parts || was[3] != now[3];
        }
    if (tempo) return "The tempo changed.";
    if (transposition) return "The global transposition changed.";
    if (chords) return "The chords changed.";
    return parts ? "The parts changed." : juce::String();
}

std::vector<juce::ValueTree> ProjectSession::frozenTracks(bool staleOnly) const
{
    std::vector<juce::ValueTree> result;
    if (!edit) return result;
    for (auto* track : channelTracks(*edit))
        if (frozen(*track) && groupTrack(track) == track && (!staleOnly || freezeStale(track->state))) result.push_back(track->state);
    return result;
}

std::vector<juce::ValueTree> ProjectSession::takeNewlyStaleFreezes()
{
    std::vector<juce::ValueTree> result;
    if (!edit) return result;
    for (auto* track : channelTracks(*edit))
    {
        if (groupTrack(track) != track) continue; // its instrument asks for the group
        const auto id = track->itemID.getRawID();
        if (!frozen(*track)) { freezeAsked.erase(id); continue; }
        const auto stamp = freezeStamp(*track);
        if (stamp == track->state[stampID].toString()) { freezeAsked.erase(id); continue; }
        if (const auto asked = freezeAsked.find(id); asked != freezeAsked.end() && asked->second == stamp) continue;
        freezeAsked[id] = stamp;
        result.push_back(track->state);
    }
    return result;
}

int ProjectSession::freezePoint(const juce::ValueTree& identity) const
{
    auto* track = channelOf(identity);
    if (track == nullptr) return 0;
    const auto boundary = frozen(*track) ? frozenBoundary(*track) : boundaryFor(*track);
    int count = 0;
    for (auto* insert : serialInserts(*track))
        if (listIndex(*track, insert) < boundary) ++count;
    return count;
}

juce::Result ProjectSession::setFreezePoint(const juce::ValueTree& identity, int insertsFrozen)
{
    auto* track = channelOf(identity);
    if (track == nullptr) return juce::Result::fail("Track no longer exists.");
    if (frozen(*track)) return juce::Result::fail(frozenMessage);
    const auto inserts = serialInserts(*track);
    const auto count = juce::jlimit(0, static_cast<int>(inserts.size()), insertsFrozen);
    if (count == freezePoint(identity)) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Move freeze point");
    if (count >= static_cast<int>(inserts.size())) track->state.removeProperty(pointID, &history);
    else track->state.setProperty(pointID, inserts[static_cast<size_t>(count)]->itemID.toString(), &history);
    modified = true;
    return juce::Result::ok();
}

bool ProjectSession::insertFrozen(const juce::ValueTree& identity, int slot) const
{
    auto* track = channelOf(identity);
    if (track == nullptr || !frozen(*track)) return false;
    const auto boundary = frozenBoundary(*track);
    if (slot < 0)
    {
        auto* plugin = instrumentSlot(track);
        return plugin != nullptr && listIndex(*track, plugin) < boundary;
    }
    const auto inserts = serialInserts(*track);
    return slot < static_cast<int>(inserts.size()) && listIndex(*track, inserts[static_cast<size_t>(slot)]) < boundary;
}

double ProjectSession::freezeTailSeconds() const { return juce::jlimit(0.0, maximumTail, applicationSettings().getDoubleValue(tailKey, 2.0)); }
void ProjectSession::setFreezeTailSeconds(double seconds)
{
    applicationSettings().setValue(tailKey, juce::jlimit(0.0, maximumTail, seconds));
    applicationSettings().saveIfNeeded();
}

// One track renders straight into its file. A group renders as one mix, thrown away, while a tap at each channel's
// freeze point writes that channel: the instrument plays once and the files are aligned.
juce::Result ProjectSession::renderFreeze(const std::vector<FreezeFile>& files, const std::function<bool(float)>& progress)
{
    auto& track = *files.front().track;
    const bool group = files.size() > 1;
    const auto target = group ? files.front().file.getSiblingFile(files.front().file.getFileNameWithoutExtension() + "-mix.wav") : files.front().file;
    te::RenderSpecification spec;
    juce::Array<te::AudioTrack*> members;
    for (const auto& entry : files) { spec.tracks.add(entry.track->itemID); members.add(entry.track); }
    spec.includeSourceTracks = true; // sidechain sources play muted
    spec.time = te::TimeRange(te::TimePosition(), te::TimePosition::fromSeconds(endOfParts(track) + freezeTailSeconds()));
    spec.includeTails = false;
    spec.destination = target;
    spec.format = te::RenderFormat::wav;
    spec.sampleRate = engineSampleRate();
    spec.bitDepth = 32;
    spec.channelLayout = "stereo";
    spec.useMasterPlugins = false;
    auto planned = te::createRenderJob(*edit, spec);
    if (!planned) return juce::Result::fail("Could not prepare " + track.getName() + ".");
    renderSupport::playLinkedTracks(*edit, *planned);
    planned->params.checkNodesForAudio = false; // a silent track freezes to a silent file

    juce::Result result = juce::Result::ok();
    std::vector<std::unique_ptr<renderTap::Target>> taps;
    if (group)
        for (const auto& entry : files)
        {
            auto tap = std::make_unique<renderTap::Target>();
            tap->sampleRate = spec.sampleRate;
            tap->targetSamples = std::llround(spec.time->getLength().inSeconds() * spec.sampleRate);
            tap->direct = true;
            tap->armed = true;
            std::unique_ptr<juce::OutputStream> stream(entry.file.createOutputStream());
            if (stream != nullptr)
                tap->writer = juce::WavAudioFormat().createWriterFor(stream, juce::AudioFormatWriterOptions{}.withSampleRate(spec.sampleRate).withNumChannels(2)
                    .withBitsPerSample(32).withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
            if (tap->writer == nullptr) result = juce::Result::fail("Could not write " + entry.file.getFileName() + ".");
            taps.push_back(std::move(tap));
        }
    if (result.wasOk())
    {
        const AraGraphRelease release(*this);
        settleTrackOutputs();
        StateRestore restore;
        for (auto* other : channelTracks(*edit))
        {
            if (other->state.getProperty(te::IDs::solo)) restore.set(other->state, te::IDs::solo, false);
            if (other->state.getProperty(te::IDs::soloIsolate)) restore.set(other->state, te::IDs::soloIsolate, false);
        }
        // The track by itself, as it sounds at its freeze point: everything from there on is off, and Tracktion
        // leaves a plugin that is off out of a render.
        renderSupport::playOutputsAlone(*edit, restore, members);
        renderSupport::placeSources(*edit, restore, *planned, renderSupport::heardThrough(members), te::DeviceManager::getDefaultAudioOutDeviceName(false));
        for (const auto& entry : files)
        {
            restore.set(entry.track->state, te::IDs::mute, false);
            restore.set(entry.track->state.getChildWithName(te::IDs::OUTPUTDEVICES).getChildWithName(te::IDs::DEVICE), te::IDs::name,
                        te::DeviceManager::getDefaultAudioOutDeviceName(false));
            int index = 0;
            for (auto* plugin : entry.track->pluginList)
                if (index++ >= entry.boundary && plugin->isEnabled()) restore.set(plugin->state, te::IDs::enabled, false);
        }
        // The taps are written into the state without undo and taken out again before the scope ends.
        struct Tapped { te::AudioTrack* track; juce::ValueTree state; };
        std::vector<Tapped> tapped;
        for (size_t i = 0; i < taps.size(); ++i)
        {
            auto& channel = *files[i].track;
            const auto* before = channel.pluginList[files[i].boundary - 1]; // a group's channels start with their rack
            const auto state = te::createValueTree(te::IDs::PLUGIN, te::IDs::type, renderTap::xmlTypeName);
            channel.pluginList.state.addChild(state, before != nullptr ? channel.pluginList.state.indexOf(before->state) + 1 : 0, nullptr);
            tapped.push_back({ &channel, state });
            renderTap::RenderTapPlugin* plugin = nullptr;
            for (auto* candidate : channel.pluginList)
                if (candidate->state == state) plugin = dynamic_cast<renderTap::RenderTapPlugin*>(candidate);
            if (plugin != nullptr) plugin->setTarget(taps[i].get());
            else result = juce::Result::fail("Could not prepare " + channel.getName() + ".");
        }
        const juce::ScopeGuard untap { [&]
        {
            for (auto& [channel, state] : tapped)
            {
                for (auto* candidate : channel->pluginList)
                    if (candidate->state == state) if (auto* plugin = dynamic_cast<renderTap::RenderTapPlugin*>(candidate)) plugin->setTarget(nullptr);
                channel->pluginList.state.removeChild(state, nullptr);
            }
        } };
        const MorphRender morphs(*this, *edit, *spec.time);
        edit->dispatchPendingUpdatesSynchronously();
        const te::ScopedTrackMuter muter(*edit, planned->tracksToMute);
        edit->dispatchPendingUpdatesSynchronously();
        std::atomic<bool> finished { false }, ok { false };
        juce::String error;
        if (result.failed()) return result;
        auto handle = te::EditRenderer::render(planned->params, [&](auto outcome)
        {
            ok = outcome.has_value();
            if (!outcome.has_value()) error = juce::String(outcome.error());
            finished = true;
        });
        bool cancelled = false;
        const bool inTime = pumpUntil([&]
        {
            if (!cancelled && progress && !progress(handle != nullptr ? handle->getProgress() : 0.0f)) { cancelled = true; if (handle) handle->cancel(); }
            return finished.load();
        }, 7200.0);
        handle.reset();
        if (cancelled) result = juce::Result::fail("Freeze cancelled.");
        else if (!inTime || !ok || !target.existsAsFile())
            result = juce::Result::fail("Could not freeze " + track.getName() + (error.isNotEmpty() ? ": " + error : juce::String(".")));
    }
    edit->dispatchPendingUpdatesSynchronously();
    if (group) target.deleteFile();
    for (size_t i = 0; i < taps.size() && result.wasOk(); ++i)
    {
        // The render may stop a fraction of a block short of the rounded length: silence, after the tail.
        const auto missing = taps[i]->targetSamples - taps[i]->capturedSamples;
        if (taps[i]->writeFailed || missing > 1024) result = juce::Result::fail("Could not freeze " + files[i].track->getName() + ".");
        else if (missing > 0)
        {
            juce::AudioBuffer<float> silence(2, static_cast<int>(missing));
            silence.clear();
            if (!taps[i]->writer->writeFromAudioSampleBuffer(silence, 0, silence.getNumSamples())) result = juce::Result::fail("Could not freeze " + files[i].track->getName() + ".");
        }
    }
    taps.clear(); // closes the files
    if (result.failed()) for (const auto& entry : files) entry.file.deleteFile();
    return result;
}

void ProjectSession::applyFreeze(te::AudioTrack& track, const juce::String& reference, int boundary, juce::UndoManager* history)
{
    te::Plugin* last = nullptr;
    std::vector<te::ExternalPlugin*> unload;
    int index = 0;
    for (auto* plugin : track.pluginList)
    {
        if (index++ >= boundary) break;
        last = plugin;
        for (auto* external : hostedIn(*plugin)) unload.push_back(external);
    }
    track.state.setProperty(fileID, reference, history);
    track.state.setProperty(lastID, last != nullptr ? last->itemID.toString() : juce::String(), history);
    track.state.setProperty(stampID, freezeStamp(track), history);
    if (static_cast<bool>(track.state["composerRecordArm"])) track.state.setProperty("composerRecordArm", false, history);
    track.state.setProperty(frozenID, true, history);
    // The state goes into the document first: the instance is deleted with the flag.
    for (auto* plugin : unload)
    {
        plugin->flushPluginStateToValueTree();
        if (plugin->windowState != nullptr) plugin->windowState->closeWindowExplicitly();
        plugin->state.setProperty(te::IDs::process, false, history);
        settleProcessing(*plugin);
        freezeUnloaded.insert(plugin->itemID.getRawID());
    }
}

void ProjectSession::thawTrack(te::AudioTrack& track, juce::UndoManager* history)
{
    for (auto* plugin : track.pluginList)
        for (auto* external : hostedIn(*plugin))
            if (!external->isProcessingEnabled())
            {
                external->state.setProperty(te::IDs::process, true, history);
                settleProcessing(*external);
                freezeUnloaded.erase(external->itemID.getRawID());
            }
    track.state.removeProperty(frozenID, history);
    track.state.removeProperty(fileID, history);
    track.state.removeProperty(lastID, history);
    track.state.removeProperty(stampID, history);
    // Instances may be created asynchronously; a plugin that creates none is handled as any failed load (D88).
    pumpUntil([&]
    {
        for (auto* plugin : track.pluginList)
            for (auto* external : hostedIn(*plugin))
                if (external->isInitialisingAsync()) return false;
        return true;
    }, 120.0);
    settlePluginLoads();
}

juce::Result ProjectSession::freezeTracks(const std::vector<juce::ValueTree>& identities, const std::function<bool(const FreezeProgress&)>& progress, int* done)
{
    if (done != nullptr) *done = 0;
    if (!edit) return juce::Result::fail("No project.");
    std::vector<te::AudioTrack*> tracks;
    juce::String refusal;
    for (const auto& identity : identities)
    {
        const auto reason = freezeRefusal(identity);
        if (reason.isEmpty()) { if (auto* track = groupTrack(channelOf(identity)); std::find(tracks.begin(), tracks.end(), track) == tracks.end()) tracks.push_back(track); }
        else if (refusal.isEmpty()) refusal = reason;
    }
    if (tracks.empty()) return juce::Result::fail(refusal.isNotEmpty() ? refusal : juce::String("Select a track to freeze."));
    stop();
    FreezeProgress report;
    report.tracks = static_cast<int>(tracks.size());
    const auto tell = [&] { return !progress || progress(report); };

    // As a render: gain curves reach their stages and every stretched or warped part has its prepared audio.
    syncGainStages();
    report.preparing = true;
    report.name = "Preparing audio";
    bool stopped = false;
    const auto ready = [this] {
        for (const auto& part : parts())
            if (part.audio)
                if (const auto view = audioPart(part.identity); view && (view->preparing || view->warpPending)) return false;
        return true;
    };
    if (!pumpUntil([&] { if (!tell()) { stopped = true; return true; } return ready(); }, 600.0))
        return juce::Result::fail("Some audio could not be prepared in time.");
    if (stopped) return juce::Result::fail("Freeze cancelled.");
    report.preparing = false;

    const auto folder = mediaRoot().getChildFile(frozenFolder);
    if (!folder.createDirectory()) return juce::Result::fail("Could not create the project's Frozen folder.");
    const bool wasModified = modified;
    auto& history = edit->getUndoManager();
    // The renders free and rebuild the graph, which makes Tracktion write plugin state through the history: those
    // writes go into a transaction of their own, taken back before the freeze is written (RenderWrites).
    renderSupport::RenderWrites renderWrites(*edit);

    std::vector<std::vector<FreezeFile>> made;
    juce::Result result = juce::Result::ok();
    for (size_t i = 0; i < tracks.size() && result.wasOk(); ++i)
    {
        auto& track = *tracks[i];
        report.track = static_cast<int>(i);
        report.trackProgress = 0;
        report.name = track.getName();
        if (!tell()) { result = juce::Result::fail("Freeze cancelled."); break; }
        // A track that is frozen already is frozen again: its plugins come back first, outside the history (the
        // history still holds the earlier freeze, whose file stays on disk).
        struct Earlier { juce::String file, stamp; };
        std::vector<Earlier> earlier;
        const bool again = frozen(track);
        std::vector<FreezeFile> files;
        for (auto* member : freezeGroup(track))
        {
            earlier.push_back({ member->state[fileID].toString(), member->state[stampID].toString() });
            juce::File file;
            for (int n = 1;; ++n)
                if (file = folder.getChildFile(member->itemID.toString() + "-" + juce::String(n) + ".wav"); !file.exists()) break;
            files.push_back({ member, again ? frozenBoundary(*member) : boundaryFor(*member), file });
        }
        if (again)
        {
            for (const auto& entry : files) thawTrack(*entry.track, nullptr);
            for (auto* linked : linkedTrack::tracksOf(track)) thawTrack(*linked, nullptr);
            edit->restartPlayback();
        }
        result = renderFreeze(files, [&](float p)
        {
            report.trackProgress = p;
            report.total = (static_cast<float>(i) + p) / static_cast<float>(tracks.size());
            return tell();
        });
        if (result.wasOk()) made.push_back(files);
        else if (again)
        {
            // Back to the freeze it had.
            for (auto* linked : linkedTrack::tracksOf(track))
            {
                applyFreeze(*linked, {}, boundaryFor(*linked), nullptr);
                linked->state.setProperty(stampID, earlier.front().stamp, nullptr);
            }
            for (size_t f = 0; f < files.size(); ++f)
            {
                applyFreeze(*files[f].track, earlier[f].file, files[f].boundary, nullptr);
                files[f].track->state.setProperty(stampID, earlier[f].stamp, nullptr);
            }
        }
    }
    renderWrites.drop();
    if (!made.empty())
    {
        history.beginNewTransaction(made.size() == 1 ? "Freeze track" : "Freeze tracks");
        for (const auto& files : made)
        {
            for (const auto& entry : files) applyFreeze(*entry.track, juce::String(frozenFolder) + "/" + entry.file.getFileName(), entry.boundary, &history);
            for (auto* linked : linkedTrack::tracksOf(*files.front().track)) applyFreeze(*linked, {}, boundaryFor(*linked), &history);
        }
        modified = true;
        restoreSelection(); // frozen parts leave the selection and the editor
    }
    else modified = wasModified;
    edit->restartPlayback();
    updateMidiInputs();
    updateAudioInputs();
    if (done != nullptr) *done = static_cast<int>(made.size());
    return result;
}

juce::Result ProjectSession::unfreezeTracks(const std::vector<juce::ValueTree>& identities)
{
    if (!edit) return juce::Result::fail("No project.");
    if (isRecording()) return juce::Result::fail("Stop recording before unfreezing.");
    std::vector<te::AudioTrack*> tracks;
    for (const auto& identity : identities)
        if (auto* track = groupTrack(channelOf(identity)); track != nullptr && frozen(*track) && std::find(tracks.begin(), tracks.end(), track) == tracks.end())
            tracks.push_back(track);
    if (tracks.empty()) return juce::Result::fail("Select a frozen track.");
    stop();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction(tracks.size() == 1 ? "Unfreeze track" : "Unfreeze tracks");
    for (auto* track : tracks)
    {
        for (auto* member : freezeGroup(*track)) thawTrack(*member, &history);
        for (auto* linked : linkedTrack::tracksOf(*track)) thawTrack(*linked, &history);
    }
    reconcileDisabled(); // D83: a track in a disabled folder keeps its plugins unloaded
    edit->restartPlayback();
    modified = true;
    return juce::Result::ok();
}

std::vector<ProjectSession::MissingFreeze> ProjectSession::takeMissingFreezes() { return std::exchange(missingFreezes, {}); }

void ProjectSession::reconcileFreezes(bool removeOrphans)
{
    if (!edit) return;
    // Undo, redo and a document that opens write the `process` flag without this file: the instances follow here.
    // Only plugins a freeze unloaded are loaded again, so a plugin that is simply not installed is left alone.
    for (auto* track : channelTracks(*edit))
        for (auto* plugin : track->pluginList)
            for (auto* external : hostedIn(*plugin))
            {
                const auto id = external->itemID.getRawID();
                if (!external->isProcessingEnabled()) { freezeUnloaded.insert(id); settleProcessing(*external); }
                else if (freezeUnloaded.erase(id) > 0) settleProcessing(*external);
            }
    juce::StringArray named;
    for (auto* track : channelTracks(*edit))
    {
        if (groupTrack(track) != track || linkedTrack::linkOf(*track)) continue; // with its instrument
        const auto group = freezeGroup(*track);
        if (std::none_of(group.begin(), group.end(), [](auto* member) { return frozen(*member); })) continue;
        juce::StringArray files;
        juce::String missing;
        for (auto* member : group)
        {
            const auto file = projectPackage::resolve(mediaRoot(), member->state[fileID].toString());
            files.add(file.getFileName());
            if (missing.isEmpty() && (!frozen(*member) || !file.existsAsFile() || frozenBoundary(*member) < 0)) missing = file.getFileName().isNotEmpty() ? file.getFileName() : member->getName();
        }
        if (missing.isEmpty()) { named.addArray(files); continue; }
        // Nothing to play: the track plays live again, and says so once.
        missingFreezes.push_back({ track->getName(), missing });
        for (auto* member : group) thawTrack(*member, nullptr);
    }
    // D151: a linked track is locked only with its instrument.
    for (auto* track : channelTracks(*edit))
        if (frozen(*track) && linkedTrack::linkOf(*track))
            if (auto* instrument = groupTrack(track); instrument == track || !frozen(*instrument)) thawTrack(*track, nullptr);
    if (removeOrphans)
        if (const auto folder = mediaRoot().getChildFile(frozenFolder); folder.isDirectory())
            for (const auto& entry : juce::RangedDirectoryIterator(folder, false, "*.wav", juce::File::findFiles))
                if (!named.contains(entry.getFile().getFileName())) entry.getFile().deleteFile();
}
}
