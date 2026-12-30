#include "ProjectSession.h"
#include "AudioMedia.h"
#include "AudioTakes.h"
#include "ProjectPackage.h"
#include "MorphRender.h"
#include "RenderSupport.h"
#include "Transposition.h"

// D79 glue. MIDI parts of a track become one part through joinParts (D66), which keeps notes, takes, directions
// and region automation. Audio parts, or MIDI with audio, are rendered in the live Edit: only the track, only the
// glued parts (and a take host's segments), with every plugin of the channel off except the Plugin slot when
// MIDI is rendered. The rendered file then replaces the parts as one audio part, in one undo step. The channel's
// state changes for the render are written outside the undo history and restored before anything else happens.
// D78: the file holds the written pitch. The glued part then follows the Transpose lane as every part does, so a
// transposition is heard once, and a later change of the lane still reaches it.
// Message thread only.
namespace composer
{
namespace te = tracktion;

namespace
{
constexpr double epsilon = 1.0e-6;
const juce::Identifier crossfadeInID { "composerCrossfadeIn" }, crossfadeOutID { "composerCrossfadeOut" }; // D70

double startOf(const te::Clip& clip) { return clip.getPosition().getStart().inSeconds(); }
double endOf(const te::Clip& clip) { return clip.getPosition().getEnd().inSeconds(); }

using renderSupport::pumpUntil;
using renderSupport::StateRestore;

}

ProjectSession::OuterFades ProjectSession::outerCrossfades(const std::vector<te::Clip*>& parts, double from, double to)
{
    OuterFades edges;
    for (auto* clip : parts)
        if (auto* wave = dynamic_cast<te::WaveAudioClip*>(clip))
        {
            if (std::abs(startOf(*wave) - from) < epsilon && wave->state.hasProperty(crossfadeInID) && wave->getFadeIn().inSeconds() > 0)
                edges.in = { wave, wave->getFadeIn().inSeconds(), static_cast<double>(wave->state[crossfadeInID]), wave->getFadeInType() };
            if (std::abs(endOf(*wave) - to) < epsilon && wave->state.hasProperty(crossfadeOutID) && wave->getFadeOut().inSeconds() > 0)
                edges.out = { wave, wave->getFadeOut().inSeconds(), static_cast<double>(wave->state[crossfadeOutID]), wave->getFadeOutType() };
        }
    return edges;
}

std::vector<ProjectSession::GlueGroup> ProjectSession::glueGroups(const std::vector<juce::ValueTree>& identities) const
{
    std::vector<GlueGroup> groups;
    if (!edit) return groups;
    for (auto* track : channelTracks(*edit))
    {
        std::vector<te::Clip*> found;
        for (const auto& identity : identities)
            if (auto* part = findAnyPart(identity); part != nullptr && part->getTrack() == track
                && !part->state.hasProperty(audioTakes::segmentOfID)
                && std::find(found.begin(), found.end(), part) == found.end())
                found.push_back(part);
        if (found.size() < 2) continue;
        std::stable_sort(found.begin(), found.end(), [](auto* a, auto* b) { return startOf(*a) < startOf(*b); });
        const bool anyAudio = std::any_of(found.begin(), found.end(), [](auto* c) { return dynamic_cast<te::WaveAudioClip*>(c) != nullptr; });
        const bool anyMidi = std::any_of(found.begin(), found.end(), [](auto* c) { return dynamic_cast<te::MidiClip*>(c) != nullptr; });
        GlueGroup group;
        group.track = track->state;
        group.trackName = track->getName();
        group.kind = anyAudio && anyMidi ? GlueKind::hybrid : anyAudio ? GlueKind::audio : GlueKind::midi;
        for (auto* part : found) group.parts.push_back(part->state);
        if (group.kind == GlueKind::hybrid)
            if (auto* slot = instrumentSlot(track)) group.instrument = slot->getName();
        groups.push_back(std::move(group));
    }
    return groups;
}

juce::String ProjectSession::glueRefusal(const std::vector<GlueGroup>& groups) const
{
    if (isRecording()) return "Glue: not while recording.";
    for (const auto& group : groups)
    {
        if (group.kind == GlueKind::midi) continue;
        // D83: audio is glued by rendering the track, which a disabled track does not play.
        if (trackDisabled(group.track)) return "Glue: " + group.trackName + " is disabled. Enable it to glue audio parts.";
        for (const auto& identity : group.parts)
        {
            auto* wave = findAudioPart(identity);
            if (wave == nullptr) continue;
            if (isAraPart(identity))
                return "Glue: " + wave->getName() + juce::String::fromUTF8(" is in ARA \xe2\x80\x94 Render ARA to Audio first.");
            if (mediaMissing(wave->state[te::IDs::source].toString()))
                return "Glue: " + projectPackage::resolve(mediaRoot(), wave->state[te::IDs::source].toString()).getFileName()
                       + juce::String::fromUTF8(" is missing \xe2\x80\x94 relink it first.");
        }
        if (group.kind != GlueKind::hybrid) continue;
        auto* track = dynamic_cast<te::AudioTrack*>(te::findTrackForState(*edit, group.track));
        if (track == nullptr || instrumentSlot(track) == nullptr)
            return "Glue: " + group.trackName + " has no instrument to render its MIDI parts.";
        if (slotQuarantine(-1, group.track).isNotEmpty()) return "Glue: " + group.instrument + " is quarantined.";
    }
    return {};
}

juce::Result ProjectSession::renderGlue(const GlueGroup& group, const juce::File& target, const std::function<bool(float)>& progress)
{
    auto* track = dynamic_cast<te::AudioTrack*>(te::findTrackForState(*edit, group.track));
    if (track == nullptr) return juce::Result::fail("Track no longer exists.");
    PartsRender request;
    request.track = track;
    request.verb = "Glue";
    request.mono = group.kind == GlueKind::audio;
    request.from = std::numeric_limits<double>::max();
    request.to = std::numeric_limits<double>::lowest();
    for (const auto& identity : group.parts)
    {
        auto* part = findAnyPart(identity);
        if (part == nullptr) return juce::Result::fail("Part no longer exists.");
        request.parts.push_back(part);
        request.from = std::min(request.from, startOf(*part));
        request.to = std::max(request.to, endOf(*part));
        if (auto* wave = dynamic_cast<te::WaveAudioClip*>(part); wave != nullptr && request.mono)
            request.mono = te::AudioFile(*engine, projectPackage::resolve(mediaRoot(), wave->state[te::IDs::source].toString())).getInfo().numChannels == 1;
    }
    // Only the Plugin slot plays, and only when MIDI is rendered: inserts, trim, fader, mute stage and sends are off.
    auto* slot = group.kind == GlueKind::hybrid ? instrumentSlot(track) : nullptr;
    request.plays = [slot](te::Plugin& plugin) { return &plugin == slot; };
    request.liftOuterCrossfades = true; // D70: a crossfade with a part outside the glue stays a fade on the new part
    return renderParts(request, target, progress);
}

// What the given parts of one track play from `from` to `to`, by themselves, through the plugins `plays` keeps on.
juce::Result ProjectSession::renderParts(const PartsRender& request, const juce::File& target, const std::function<bool(float)>& progress)
{
    auto* track = request.track;
    const auto& parts = request.parts;
    const auto from = request.from, to = request.to;
    const auto trackName = track->getName();
    juce::Array<te::Clip*> clips;
    for (auto* part : parts)
    {
        clips.add(part);
        // D76: a take host never plays; its comp's segments do.
        if (audioTakes::isHost(part->state))
            for (auto* other : track->getClips())
                if (other->state[audioTakes::segmentOfID].toString() == part->itemID.toString()) clips.add(other);
    }
    if (!(to > from)) return juce::Result::fail("Nothing to render.");

    // D78: the track plays as written while it renders: its MIDI passes the transposition node unchanged and its audio
    // parts play their copies without the shift, which are rendered (off the message thread) and waited for first.
    std::optional<StateRestore> written;
    std::vector<te::WaveAudioClip*> waves;
    for (auto* clip : clips)
        if (auto* wave = dynamic_cast<te::WaveAudioClip*>(clip); wave != nullptr && !audioTakes::isHost(wave->state)) waves.push_back(wave);
    const auto settleTransposition = [&]
    {
        for (auto* wave : waves) warpCache.erase(wave->itemID.toString());
        refreshTransposition();
    };
    if (followsTransposition(track->state) && transpose::anyNonZero(transpositions()))
    {
        written.emplace();
        written->set(track->state, transpose::excludedID, true);
        settleTransposition();
        const auto ready = [&]
        {
            for (auto* wave : waves)
            {
                const auto expected = expectedWarpReference(*wave);
                if (wave->state[te::IDs::source].toString() != expected || !projectPackage::resolve(mediaRoot(), expected).existsAsFile()) return false;
            }
            return true;
        };
        bool stopped = false;
        const bool inTime = pumpUntil([&]
        {
            if (progress && !progress(0.0f)) { stopped = true; return true; }
            return ready();
        }, 600.0);
        if (stopped || !inTime)
        {
            written.reset();
            settleTransposition();
            return juce::Result::fail(stopped ? request.verb + " cancelled." : "Could not prepare " + trackName + " at its written pitch.");
        }
    }

    juce::Result result = juce::Result::ok();
    {
        const AraGraphRelease release(*this); // no playback graph while the channel is changed for the render
        settleTrackOutputs(); // the output is rewritten and put back below
        StateRestore restore;
        // Tracktion leaves a plugin that is off out of a render.
        for (auto* plugin : track->pluginList)
            if (plugin->isEnabled() && !(request.plays && request.plays(*plugin))) restore.set(plugin->state, te::IDs::enabled, false);
        // The channel as heard by itself: not muted, not silenced by a solo elsewhere, straight to the device (a
        // bus or folder output would leave it out of a one-track render).
        restore.set(track->state, te::IDs::mute, false);
        restore.set(track->state, te::IDs::solo, false);
        restore.set(track->state, te::IDs::soloIsolate, true);
        restore.set(track->state.getChildWithName(te::IDs::OUTPUTDEVICES).getChildWithName(te::IDs::DEVICE), te::IDs::name,
                    te::DeviceManager::getDefaultAudioOutDeviceName(false));
        // D70: a crossfade with a part outside the glue stays a fade on the new part, so the file starts at full level.
        if (request.liftOuterCrossfades)
        {
            const auto edges = outerCrossfades(parts, from, to);
            if (edges.in.part) restore.set(edges.in.part->state, te::IDs::fadeIn, 0.0);
            if (edges.out.part) restore.set(edges.out.part->state, te::IDs::fadeOut, 0.0);
        }
        const MorphRender morphs(*this, *edit, { te::TimePosition::fromSeconds(from), te::TimePosition::fromSeconds(to) });
        edit->dispatchPendingUpdatesSynchronously();

        te::Renderer::Parameters parameters(*edit);
        parameters.destFile = target;
        parameters.tracksToDo = te::toBitSet(juce::Array<te::Track*> { track });
        parameters.allowedClips = clips;
        parameters.time = { te::TimePosition::fromSeconds(from), te::TimePosition::fromSeconds(to) };
        parameters.audioFormat = engine->getAudioFileFormatManager().getWavFormat();
        const auto rate = engine->getDeviceManager().getSampleRate();
        parameters.sampleRateForAudio = rate > 0 ? rate : 48000.0;
        parameters.bitDepth = 32; // float: a sum of parts may pass full scale
        parameters.mustRenderInMono = request.mono;
        parameters.canRenderInMono = request.mono;
        parameters.usePlugins = true;
        parameters.useMasterPlugins = false;
        parameters.checkNodesForAudio = false; // silent parts glue to a silent file
        std::atomic<bool> finished { false }, succeeded { false };
        juce::String error;
        auto render = te::EditRenderer::render(std::move(parameters), [&](auto outcome)
        {
            succeeded = outcome.has_value();
            if (!outcome.has_value()) error = juce::String(outcome.error());
            finished = true;
        });
        bool cancelled = false;
        const bool inTime = pumpUntil([&]
        {
            if (!cancelled && progress && !progress(render->getProgress())) { cancelled = true; render->cancel(); }
            return finished.load();
        }, 1800.0);
        render.reset();
        if (cancelled) result = juce::Result::fail(request.verb + " cancelled.");
        else if (!inTime || !succeeded || !target.existsAsFile())
            result = juce::Result::fail("Could not render " + trackName + (error.isNotEmpty() ? ": " + error : juce::String(".")));
    }
    edit->dispatchPendingUpdatesSynchronously();
    if (written)
    {
        written.reset();
        settleTransposition(); // the parts play their shifted copies again (still on disk)
    }
    if (result.failed()) target.deleteFile();
    return result;
}

juce::Result ProjectSession::glueParts(const std::vector<juce::ValueTree>& identities, const std::function<bool(float)>& progress)
{
    if (!edit) return juce::Result::fail("No project.");
    for (const auto& candidate : identities) if (auto locked = partLocked(candidate); locked.failed()) return locked; // D154
    const auto groups = glueGroups(identities);
    if (groups.empty()) return juce::Result::ok();
    if (const auto refusal = glueRefusal(groups); refusal.isNotEmpty()) return juce::Result::fail(refusal);
    stop();

    // Every file first: a failed or cancelled render leaves the project as it was. Freeing and rebuilding the graph
    // makes Tracktion write the plugins' own state through the Edit's undo manager; left there, those writes would
    // be an unnamed undo step. They go into a transaction of their own, taken back once the renders are done
    // (RenderWrites).
    auto& history = edit->getUndoManager();
    renderSupport::RenderWrites renderWrites(*edit);
    const auto folder = mediaRoot().getChildFile(projectPackage::audioFolder);
    std::vector<std::pair<size_t, juce::String>> files; // group index, reference
    const auto renders = static_cast<int>(std::count_if(groups.begin(), groups.end(), [](const auto& g) { return g.kind != GlueKind::midi; }));
    juce::StringArray taken;
    const auto removeFiles = [&] { for (const auto& [index, reference] : files) projectPackage::resolve(mediaRoot(), reference).deleteFile(); };
    for (size_t i = 0; i < groups.size(); ++i)
    {
        if (groups[i].kind == GlueKind::midi) continue;
        if (!folder.createDirectory()) { renderWrites.drop(); return juce::Result::fail("Could not create the project's Audio folder."); }
        auto* first = findAnyPart(groups[i].parts.front());
        const auto legal = juce::File::createLegalFileName(first != nullptr ? first->getName() : juce::String("Part"));
        const auto stem = legal.containsChar('.') ? legal.upToLastOccurrenceOf(".", false, false) : legal;
        const auto name = audioMedia::uniqueName(folder, (stem.isNotEmpty() ? stem : juce::String("Part")) + " Glue.wav", taken);
        taken.add(name);
        const auto done = static_cast<int>(files.size());
        const auto step = [&progress, done, renders](float p) { return !progress || progress((static_cast<float>(done) + p) / static_cast<float>(renders)); };
        if (auto result = renderGlue(groups[i], folder.getChildFile(name), step); result.failed())
        {
            renderWrites.drop();
            removeFiles();
            return result;
        }
        files.push_back({ i, projectPackage::reference(name) });
    }
    renderWrites.drop();
    mediaPresence.clear();

    history.beginNewTransaction("Glue");
    std::vector<juce::ValueTree> glued;
    bool anyAudio = false;
    for (size_t i = 0; i < groups.size(); ++i)
    {
        const auto& group = groups[i];
        std::vector<te::Clip*> parts;
        for (const auto& identity : group.parts) if (auto* part = findAnyPart(identity)) parts.push_back(part);
        if (parts.size() < 2) continue;
        if (group.kind == GlueKind::midi)
        {
            std::vector<te::MidiClip*> midi;
            for (auto* part : parts) midi.push_back(dynamic_cast<te::MidiClip*>(part));
            if (auto* joined = joinParts(midi)) glued.push_back(joined->state);
            continue;
        }
        anyAudio = true;
        auto* track = dynamic_cast<te::AudioTrack*>(parts.front()->getTrack());
        const auto reference = std::find_if(files.begin(), files.end(), [i](const auto& f) { return f.first == i; })->second;
        double from = std::numeric_limits<double>::max(), to = std::numeric_limits<double>::lowest();
        for (auto* part : parts) { from = std::min(from, startOf(*part)); to = std::max(to, endOf(*part)); }
        const auto edges = outerCrossfades(parts, from, to);
        const auto name = parts.front()->getName();
        const auto colour = parts.front()->getColour();
        const auto file = projectPackage::resolve(mediaRoot(), reference);
        auto wave = track->insertWaveClip(name, file, { { te::TimePosition::fromSeconds(from), te::TimePosition::fromSeconds(to) }, {} }, false);
        if (!wave)
        {
            history.undoCurrentTransactionOnly();
            removeFiles();
            return juce::Result::fail("Unable to add the glued part.");
        }
        wave->state.setProperty(te::IDs::source, reference, &history); // relative to the package, as imports are
        wave->sourceMediaChanged();
        wave->setColour(colour);
        if (edges.in.part)
        {
            wave->setFadeIn(te::TimeDuration::fromSeconds(edges.in.seconds));
            wave->setFadeInType(edges.in.type);
            wave->state.setProperty(crossfadeInID, edges.in.remembered, &history);
        }
        if (edges.out.part)
        {
            wave->setFadeOut(te::TimeDuration::fromSeconds(edges.out.seconds));
            wave->setFadeOutType(edges.out.type);
            wave->state.setProperty(crossfadeOutID, edges.out.remembered, &history);
        }
        for (auto* part : parts) part->removeFromParent();
        glued.push_back(wave->state);
    }
    if (anyAudio) reconcileCrossfades(); // D70; D76: a removed host's segments go with it
    clip = nullptr;
    partSelection = glued;
    restoreSelection();
    modified = true;
    return juce::Result::ok();
}
}
