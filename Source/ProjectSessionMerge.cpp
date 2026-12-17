#include "ProjectSession.h"
#include "AudioMedia.h"
#include "AudioTakes.h"
#include "ProjectPackage.h"
#include "RenderSupport.h"
#include "Transposition.h"

// D127 part 1: Merge Mono Tracks to Stereo. Each group of overlapping parts of the two tracks is rendered per side in
// mono (renderParts, as the glue: gain, fades, stretch and reverse printed, no plugins) and the two sides are written
// into one stereo file, a side with nothing there as silence. Message thread only.
namespace composer
{
namespace te = tracktion;

namespace
{
constexpr double epsilon = 1.0e-6;
const juce::Identifier mergeSwapID { "composerMergeSwap" };

double startOf(const te::Clip& clip) { return clip.getPosition().getStart().inSeconds(); }
double endOf(const te::Clip& clip) { return clip.getPosition().getEnd().inSeconds(); }

std::vector<te::Clip*> playingParts(te::AudioTrack& track)
{
    std::vector<te::Clip*> parts;
    for (auto* part : track.getClips())
        if (!part->isMuted() && !part->state.hasProperty(audioTakes::segmentOfID)) parts.push_back(part);
    return parts;
}

// Overlapping parts of either side, one file each.
struct Cluster
{
    double from = 0, to = 0;
    std::array<std::vector<te::Clip*>, 2> sides;
    bool aligned() const
    {
        for (const auto& side : sides)
        {
            if (side.empty()) return false;
            double start = endOf(*side.front()), end = 0;
            for (auto* part : side) { start = std::min(start, startOf(*part)); end = std::max(end, endOf(*part)); }
            if (std::abs(start - from) > epsilon || std::abs(end - to) > epsilon) return false;
        }
        return true;
    }
};
std::vector<Cluster> clustersOf(te::AudioTrack& upper, te::AudioTrack& lower)
{
    std::vector<std::pair<te::Clip*, int>> all;
    for (auto* part : playingParts(upper)) all.push_back({ part, 0 });
    for (auto* part : playingParts(lower)) all.push_back({ part, 1 });
    std::stable_sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return startOf(*a.first) < startOf(*b.first); });
    std::vector<Cluster> clusters;
    for (const auto& [part, side] : all)
    {
        if (clusters.empty() || startOf(*part) >= clusters.back().to - epsilon) clusters.push_back({ startOf(*part), endOf(*part), {} });
        clusters.back().to = std::max(clusters.back().to, endOf(*part));
        clusters.back().sides[static_cast<size_t>(side)].push_back(part);
    }
    return clusters;
}

// One stereo float file from two mono ones; an absent side is silent.
juce::Result interleave(const std::array<juce::File, 2>& sides, const juce::File& target)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::array<std::unique_ptr<juce::AudioFormatReader>, 2> readers;
    juce::int64 length = 0;
    double rate = 0;
    for (size_t side = 0; side < 2; ++side)
    {
        if (sides[side] == juce::File()) continue;
        readers[side].reset(formats.createReaderFor(sides[side]));
        if (readers[side] == nullptr) return juce::Result::fail("Could not read a rendered side.");
        length = std::max(length, readers[side]->lengthInSamples);
        rate = readers[side]->sampleRate;
    }
    std::unique_ptr<juce::OutputStream> stream = target.createOutputStream();
    if (stream == nullptr) return juce::Result::fail("Could not write " + target.getFileName() + ".");
    auto writer = juce::WavAudioFormat().createWriterFor(stream, juce::AudioFormatWriterOptions().withSampleRate(rate)
                      .withNumChannels(2).withBitsPerSample(32).withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
    if (writer == nullptr) return juce::Result::fail("Could not write " + target.getFileName() + ".");
    constexpr int block = 32768;
    juce::AudioBuffer<float> stereo(2, block), mono(1, block);
    for (juce::int64 at = 0; at < length; at += block)
    {
        const auto count = static_cast<int>(std::min<juce::int64>(block, length - at));
        stereo.clear();
        for (int side = 0; side < 2; ++side)
        {
            auto& reader = readers[static_cast<size_t>(side)];
            if (reader == nullptr) continue;
            mono.clear();
            reader->read(&mono, 0, count, at, true, false);
            stereo.copyFrom(side, 0, mono, 0, 0, count);
        }
        if (!writer->writeFromAudioSampleBuffer(stereo, 0, count)) return juce::Result::fail("Could not write " + target.getFileName() + ".");
    }
    return juce::Result::ok();
}
}

bool ProjectSession::lastMergeSwap() const { return edit && static_cast<bool>(edit->state[mergeSwapID]); }
void ProjectSession::setLastMergeSwap(bool swap)
{
    if (!edit) return;
    const bool wasClean = !isModified();
    edit->state.setProperty(mergeSwapID, swap, nullptr);
    if (wasClean) edit->resetChangedStatus();
}

ProjectSession::MergePlan ProjectSession::mergePlan(const std::vector<juce::ValueTree>& tracks) const
{
    MergePlan plan;
    plan.refusal = "Select two mono audio tracks.";
    if (!edit || tracks.size() != 2) return plan;
    if (isRecording()) { plan.refusal = "Stop recording before merging."; return plan; }
    std::vector<te::AudioTrack*> found;
    for (auto* track : channelTracks(*edit))
        if (std::find(tracks.begin(), tracks.end(), track->state) != tracks.end() && trackKind::isAudio(track->state)) found.push_back(track);
    if (found.size() != 2) return plan;
    plan.upper = found[0]->state;
    plan.lower = found[1]->state;
    plan.upperName = found[0]->getName();
    plan.lowerName = found[1]->getName();
    for (auto* track : found)
    {
        const auto name = track->getName();
        if (static_cast<bool>(track->state["composerFrozen"])) { plan.refusal = name + " is frozen. Unfreeze to merge."; return plan; }
        if (trackDisabled(track->state)) { plan.refusal = name + " is disabled. Enable it to merge."; return plan; }
        const auto parts = playingParts(*track);
        if (parts.empty()) { plan.refusal = name + " has no audio part to merge."; return plan; }
        for (auto* part : parts)
        {
            auto* wave = dynamic_cast<te::WaveAudioClip*>(part);
            if (wave == nullptr) return plan;
            if (isAraPart(wave->state)) { plan.refusal = wave->getName() + juce::String::fromUTF8(" is in ARA \xe2\x80\x94 Render ARA to Audio first."); return plan; }
            const auto reference = wave->state[te::IDs::source].toString();
            if (mediaMissing(reference)) { plan.refusal = wave->getName() + juce::String::fromUTF8(": its file is missing \xe2\x80\x94 relink it first."); return plan; }
            if (te::AudioFile(*engine, projectPackage::resolve(mediaRoot(), reference)).getInfo().numChannels != 1)
            { plan.refusal = name + " is not mono."; return plan; }
        }
    }
    const auto clusters = clustersOf(*found[0], *found[1]);
    plan.aligned = std::all_of(clusters.begin(), clusters.end(), [](const auto& c) { return c.aligned(); });
    plan.refusal.clear();
    return plan;
}

te::AudioTrack* ProjectSession::insertAudioTrackBelow(te::AudioTrack& above, const juce::String& name, const juce::var& folder)
{
    juce::ValueTree state(te::IDs::TRACK);
    state.setProperty(te::IDs::name, name, nullptr);
    state.setProperty(trackKind::property, trackKind::toString(TrackKind::audio), nullptr);
    if (folder.toString().isNotEmpty()) state.setProperty(trackFolder::trackProperty, folder, nullptr);
    auto inserted = edit->insertTrack(te::TrackInsertPoint(above, false), state, nullptr);
    auto* track = dynamic_cast<te::AudioTrack*>(inserted.get());
    if (track == nullptr) return nullptr;
    track->pluginList.addDefaultTrackPlugins(false);
    routeToMainOutput(*track);
    reconcileRouting();
    return track;
}

juce::Result ProjectSession::mergeMonoTracks(const std::vector<juce::ValueTree>& tracks, bool swapSides, const std::function<bool(float)>& progress)
{
    if (!edit) return juce::Result::fail("No project.");
    const auto plan = mergePlan(tracks);
    if (plan.refusal.isNotEmpty()) return juce::Result::fail(plan.refusal);
    stop();
    auto* upper = channelOf(plan.upper);
    auto* lower = channelOf(plan.lower);
    if (upper == nullptr || lower == nullptr) return juce::Result::fail("Track no longer exists.");
    syncGainStages();
    const auto folder = mediaRoot().getChildFile(projectPackage::audioFolder);
    if (!folder.createDirectory()) return juce::Result::fail("Could not create the project's Audio folder.");
    const auto ready = [this] {
        for (const auto& part : parts())
            if (part.audio)
                if (const auto view = audioPart(part.identity); view && (view->preparing || view->warpPending)) return false;
        return true;
    };
    bool stopped = false;
    if (!renderSupport::pumpUntil([&] { if (progress && !progress(0.0f)) { stopped = true; return true; } return ready(); }, 600.0))
        return juce::Result::fail("Some audio could not be prepared in time.");
    if (stopped) return juce::Result::fail("Merge cancelled.");

    const auto name = plan.upperName + " + " + plan.lowerName;
    const auto clusters = clustersOf(*upper, *lower);
    const bool wasModified = modified;
    auto& history = edit->getUndoManager();
    renderSupport::RenderWrites renderWrites(*edit);
    std::vector<juce::String> references;
    juce::StringArray taken;
    const auto removeFiles = [&] { for (const auto& reference : references) projectPackage::resolve(mediaRoot(), reference).deleteFile(); };
    juce::Result result = juce::Result::ok();
    for (size_t i = 0; i < clusters.size() && result.wasOk(); ++i)
    {
        const auto& cluster = clusters[i];
        std::array<juce::File, 2> sides;
        std::vector<std::unique_ptr<juce::TemporaryFile>> temporaries;
        for (size_t side = 0; side < 2 && result.wasOk(); ++side)
        {
            if (cluster.sides[side].empty()) continue;
            temporaries.push_back(std::make_unique<juce::TemporaryFile>(".wav"));
            PartsRender request;
            request.track = side == 0 ? upper : lower;
            request.parts = cluster.sides[side];
            request.verb = "Merge";
            request.from = cluster.from;
            request.to = cluster.to;
            request.mono = true;
            request.plays = [](te::Plugin&) { return false; };
            const auto output = swapSides ? 1 - side : side;
            sides[output] = temporaries.back()->getFile();
            result = renderParts(request, sides[output], [&](float p)
            {
                return !progress || progress((static_cast<float>(i) + (static_cast<float>(side) + p) / 2.0f) / static_cast<float>(clusters.size()));
            });
        }
        if (result.failed()) break;
        const auto legal = juce::File::createLegalFileName(name);
        const auto file = audioMedia::uniqueName(folder, (legal.isNotEmpty() ? legal : juce::String("Merge")) + " Merge.wav", taken);
        taken.add(file);
        references.push_back(projectPackage::reference(file));
        result = interleave(sides, folder.getChildFile(file));
    }
    renderWrites.drop();
    if (result.failed())
    {
        removeFiles();
        modified = wasModified;
        return result;
    }
    mediaPresence.clear();

    history.beginNewTransaction("Merge Mono Tracks to Stereo");
    const auto fail = [&](const juce::String& message)
    {
        history.undoCurrentTransactionOnly();
        removeFiles();
        modified = wasModified;
        return juce::Result::fail(message);
    };
    // Below the lower source; below the upper one when the lower is in another folder, so the folder stays together.
    auto* above = upper->state[trackFolder::trackProperty] == lower->state[trackFolder::trackProperty] ? lower : upper;
    auto* track = insertAudioTrackBelow(*above, name, upper->state[trackFolder::trackProperty]);
    if (track == nullptr) return fail("Unable to create the merged track.");
    if (upper->state.hasProperty(transpose::excludedID)) track->state.setProperty(transpose::excludedID, upper->state[transpose::excludedID], &history);
    if (const auto colour = upper->getColour(); colour.getAlpha() > 0) track->setColour(colour);
    if (auto* destination = upper->getOutput().getDestinationTrack())
        if (auto* target = dynamic_cast<te::AudioTrack*>(destination)) routeOutputTo(*track, *target);

    std::vector<juce::ValueTree> merged;
    const auto colour = playingParts(*upper).front()->getColour();
    for (size_t i = 0; i < clusters.size(); ++i)
    {
        auto wave = track->insertWaveClip(name, projectPackage::resolve(mediaRoot(), references[i]),
                                          { { te::TimePosition::fromSeconds(clusters[i].from), te::TimePosition::fromSeconds(clusters[i].to) }, {} }, false);
        if (!wave) return fail("Unable to add the merged part.");
        wave->state.setProperty(te::IDs::source, references[i], &history);
        wave->sourceMediaChanged();
        wave->setColour(colour);
        merged.push_back(wave->state);
    }
    for (auto* source : { upper, lower })
    {
        auto sourceState = source->state;
        sourceState.setProperty(te::IDs::mute, true, &history);
    }
    setActiveTrack(track->state);
    clip = nullptr;
    partSelection = merged;
    restoreSelection();
    modified = true;
    edit->restartPlayback();
    return juce::Result::ok();
}
}
