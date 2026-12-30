#include "ProjectSession.h"
#include "ArticulationDirections.h"
#include "LinkedTracks.h"
#include "MidiTakes.h"
#include "ProjectPackage.h"
#include "AraSourceRate.h"

// D05 audio parts and media: the package's media root, audio part views and trims, the off-thread import
// and relink, and the real-time lock that keeps audio parts in place through tempo and meter edits.
// Message thread only; the import job's thread never touches Tracktion.
namespace composer
{
namespace te = tracktion;

namespace
{
te::TimePosition timeAt(te::Edit& edit, double beat) { return edit.tempoSequence.toTime(te::BeatPosition::fromBeats(beat)); }
double beatAt(te::Edit& edit, te::TimePosition time) { return edit.tempoSequence.toBeats(time).inBeats(); }
constexpr double minimumAudioSeconds = 0.01;
juce::String refusalFor(trackRole::Role role)
{
    return role == trackRole::Role::fx ? "FX tracks don't hold audio parts."
         : role == trackRole::Role::bus ? "Bus tracks don't hold audio parts."
         : "The master doesn't hold audio parts.";
}
}

//==============================================================================
// Waveform overviews
std::unique_ptr<juce::AudioThumbnailBase> ProjectSession::createWaveformThumbnail(const juce::File& file, juce::Component& repaintTarget)
{
    // No Edit: the engine's thumbnails folder outlives any one document, so a file shared by two projects is read once.
    return std::make_unique<tracktion::SmartThumbnail>(*engine, tracktion::AudioFile(*engine, file), repaintTarget, nullptr);
}

//==============================================================================
// Media root
juce::File ProjectSession::mediaRoot() const
{
    // Asked several times per audio part on every paint. Only a yes is kept, and for half a second: a document
    // that is not a package yet (a first save in progress) is asked again every time. Tracktion resolves media
    // paths from its own threads too: those ask the disk and touch nothing kept here.
    if (!juce::MessageManager::existsAndIsCurrentThread())
    {
        if (projectPackage::isPackage(documentFile)) return documentFile;
    }
    else
    {
        const auto now = juce::Time::getMillisecondCounterHiRes();
        if (documentFile != juce::File() && packageSeen == documentFile && now - packageSeenAt < 500.0) return documentFile;
        if (projectPackage::isPackage(documentFile))
        {
            packageSeen = documentFile;
            packageSeenAt = now;
            return documentFile;
        }
        packageSeen = juce::File();
    }
    if (untitledMedia == juce::File())
        untitledMedia = recoveryDirectory().getChildFile("Work-" + juce::Uuid().toString());
    return untitledMedia;
}
bool ProjectSession::mediaMissing(const juce::String& reference, double now) const
{
    if (now <= 0) now = juce::Time::getMillisecondCounterHiRes();
    auto& entry = mediaPresence[reference];
    if (entry.second <= 0 || now - entry.second > 500.0)
        entry = { !projectPackage::resolve(mediaRoot(), reference).existsAsFile(), now };
    return entry.first;
}
void ProjectSession::installMediaResolver(te::Edit& target)
{
    mediaPresence.clear();
    target.filePathResolver = [this](const juce::String& stored) { return projectPackage::resolve(mediaRoot(), stored); };
}
void ProjectSession::adoptMediaRoot(const juce::File& previousRoot)
{
    if (previousRoot == mediaRoot()) return;
    mediaPresence.clear();
    // Every stored "Audio/<file>" now resolves inside the new root; the clips read their file again.
    for (auto* track : channelTracks(*edit))
        for (auto* item : track->getClips())
            if (auto* wave = dynamic_cast<te::WaveAudioClip*>(item)) wave->sourceMediaChanged();
    if (!frozenTracks().empty()) edit->restartPlayback(); // D81: frozen files are read from the new root
    araSource::movedFolders[previousRoot.getFullPathName()] = mediaRoot(); // D124: ARA plugins still name it
    if (previousRoot == untitledMedia) forgetUntitledMedia();
}
void ProjectSession::forgetUntitledMedia()
{
    if (untitledMedia != juce::File() && untitledMedia != documentFile) untitledMedia.deleteRecursively();
    untitledMedia = juce::File();
}

//==============================================================================
// Audio parts
te::Clip* ProjectSession::findAnyPart(const juce::ValueTree& identity) const
{
    if (!identity.isValid()) return nullptr;
    const auto part = [](te::Clip* item) -> te::Clip* {
        return (dynamic_cast<te::MidiClip*>(item) || dynamic_cast<te::WaveAudioClip*>(item))
            && !item->state.hasProperty(audioTakes::segmentOfID) ? item : nullptr; // D76: segments are no parts
    };
    auto* item = findClip(identity);
    return item ? part(item) : nullptr;
}
te::WaveAudioClip* ProjectSession::findAudioPart(const juce::ValueTree& identity) const
{
    return dynamic_cast<te::WaveAudioClip*>(findAnyPart(identity));
}
std::optional<ProjectSession::AudioPartView> ProjectSession::audioPart(const juce::ValueTree& identity) const
{
    // Asked per part on every paint (a sliced drum kit shows hundreds): settled views are kept, see audioPartsRead.
    if (!edit || !juce::MessageManager::existsAndIsCurrentThread()) return readAudioPart(identity);
    const auto id = identity[te::IDs::id].toString();
    const auto generation = editGeneration();
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (const auto found = audioPartsRead.find(id); found != audioPartsRead.end() && found->second.generation == generation
        && found->second.presence == mediaPresence.epoch && now - found->second.when <= 500.0)
        return found->second.view;
    auto view = readAudioPart(identity);
    if (audioPartsRead.size() > 8192) audioPartsRead.clear();
    // A preparing view moves with its render, an ARA one with its plugin: neither is in the edit's state.
    if (view && id.isNotEmpty() && !view->preparing && !view->warpPending && view->araPlugin.isEmpty() && view->araRenderedFrom.isEmpty())
        audioPartsRead[id] = { generation, mediaPresence.epoch, now, *view };
    else audioPartsRead.erase(id);
    return view;
}
std::optional<ProjectSession::AudioPartView> ProjectSession::readAudioPart(const juce::ValueTree& identity) const
{
    auto* wave = findAudioPart(identity);
    if (!wave) return std::nullopt;
    AudioPartView view;
    view.reference = wave->state[te::IDs::source].toString();
    view.file = projectPackage::resolve(mediaRoot(), view.reference);
    const auto position = wave->getPosition();
    view.startSeconds = position.getStart().inSeconds();
    view.lengthSeconds = position.getLength().inSeconds();
    view.offsetSeconds = position.getOffset().inSeconds();
    view.missing = mediaMissing(view.reference);
    // D71: the file as the part plays it, in the part's stretched time (D75: the prepared copy's length).
    view.sourceSeconds = view.missing ? 0 : playedLength(*wave).inSeconds();
    view.stretch = stretchRatioOf(*wave);
    view.stretchMode = effectiveStretchMode(wave->state);
    view.stretchModeOwn = partStretchMode(wave->state).has_value();
    if (!view.missing && std::abs(view.stretch - 1.0) > 1.0e-6 && wave->usesTimeStretchedProxy())
    {
        // A dormant ARA part: Tracktion renders the stretched audio into a proxy; until it exists the part is silent.
        const auto playback = wave->getPlaybackFile();
        const auto& proxies = engine->getAudioFileManager().proxyGenerator;
        const auto rendering = proxies.isProxyBeingGenerated(playback);
        view.preparing = rendering || !playback.getFile().existsAsFile();
        // A render that has not started yet has done nothing.
        view.prepared = !view.preparing ? 1.0f : rendering ? juce::jlimit(0.0f, 1.0f, proxies.getProportionComplete(playback)) : 0.0f;
    }
    // D72: a reversed part plays Tracktion's reversed copy of its file; until that is rendered the part is silent.
    view.reversed = wave->getIsReversed();
    view.gainDb = wave->getGainDB();
    if (!view.missing && view.reversed && !view.preparing)
    {
        const auto reversedFile = wave->getAudioFile();
        if (!reversedFile.isValid())
        {
            view.preparing = true;
            const auto job = engine->getRenderManager().getRenderJobWithoutCreating(reversedFile);
            view.prepared = job != nullptr ? juce::jlimit(0.0f, 1.0f, job->getCurrentTaskProgress()) : 0.0f;
        }
    }
    // D73: a warped part plays its rendered copy; D75: so does a stretched one. While a new copy is rendered the
    // previous one plays (warpPending, with its progress); with none (a copy deleted outside the app) the part is
    // preparing and silent.
    view.warped = wave->state.getChildWithName("COMPOSER_WARP").isValid();
    ensureWarpRendered(*wave);
    const auto expected = expectedWarpReference(*wave);
    view.warpPending = expected != wave->state[te::IDs::source].toString();
    const auto original = originalReferenceOf(*wave);
    if (expected != original)
    {
        view.originalFile = audioOriginalFile(identity);
        view.originalSeconds = audioFileSeconds(identity);
        view.warpMarkers = warpMarkers(identity);
        view.missing = view.missing && mediaMissing(original); // a missing copy with its original is only preparing
    }
    if (expected != original && !view.missing)
    {
        // D73 feedback: preparing is silent (nothing to play); a pending copy plays the previous one meanwhile.
        if (mediaMissing(view.reference)) view.preparing = true;
        if (view.preparing || view.warpPending) view.prepared = warpRenderProgress(expected);
    }
    describeFades(view, *wave);
    describeAra(view, *wave);
    return view;
}
std::vector<juce::ValueTree> ProjectSession::selectedArrangementParts() const
{
    if (rangeSelection() || timelineSelection()) return {}; // D112, D113: the range is the arrangement selection
    // As selectedParts(): an active MIDI part outside the stored selection is the whole selection.
    if (clip && std::find(partSelection.begin(), partSelection.end(), clip->state) == partSelection.end()) return { clip->state };
    std::vector<juce::ValueTree> result;
    for (const auto& part : parts())
        if (std::find(partSelection.begin(), partSelection.end(), part.identity) != partSelection.end())
            result.push_back(part.identity);
    return result;
}
juce::ValueTree ProjectSession::activeArrangementPart() const
{
    if (rangeSelection() || timelineSelection()) return {};
    if (clip) return clip->state;
    const auto selection = selectedArrangementParts();
    if (std::find(selection.begin(), selection.end(), activeAudioPart) != selection.end()) return activeAudioPart;
    return selection.empty() ? juce::ValueTree() : selection.front();
}
juce::Result ProjectSession::trimPartStart(const juce::ValueTree& identity, double startBeat)
{
    if (auto locked = partLocked(identity); locked.failed()) return locked; // D81, D154
    if (!std::isfinite(startBeat)) return juce::Result::fail("Invalid part start.");
    if (auto* wave = findAudioPart(identity))
    {
        const auto position = wave->getPosition();
        const auto earliest = position.getStart() - position.getOffset();
        auto start = std::max(timeAt(*edit, std::max(0.0, startBeat)), earliest);
        start = std::min(start, position.getEnd() - te::TimeDuration::fromSeconds(minimumAudioSeconds));
        if (start < te::TimePosition()) return juce::Result::fail("Invalid part start.");
        if (std::abs((start - position.getStart()).inSeconds()) < 1.0e-9) return juce::Result::ok();
        edit->getUndoManager().beginNewTransaction("Trim audio part");
        wave->setPosition({ { start, position.getEnd() }, position.getOffset() + (start - position.getStart()) });
        reconcileCrossfades(); // D70
        modified = true;
        return juce::Result::ok();
    }
    auto* midi = findPart(identity);
    if (!midi) return juce::Result::fail("Part no longer exists.");
    if (midi->isLooping()) return juce::Result::fail("A looped MIDI part cannot be trimmed from the start.");
    constexpr double minimumMidiBeats = 1.0 / 960.0;
    const auto position = midi->getPosition();
    const auto oldStart = partStartInBeats(*midi);
    const auto oldEnd = beatAt(*edit, position.getEnd());
    const auto contentStart = midi->getContentStartBeat().inBeats();
    const auto newStart = std::clamp(startBeat, 0.0, std::max(0.0, oldEnd - minimumMidiBeats));
    if (newStart >= oldEnd - minimumMidiBeats * 0.5) return juce::Result::fail("Invalid part start.");
    if (std::abs(newStart - oldStart) < 1.0e-9) return juce::Result::ok();
    const auto newStartTime = timeAt(*edit, newStart);
    const bool withinContent = newStart >= contentStart - 1.0e-9;
    const auto newOffset = withinContent
        ? (std::abs(newStart - contentStart) < 1.0e-9 ? te::TimeDuration()
           : std::max(te::TimeDuration(), position.getOffset() + (newStartTime - position.getStart())))
        : te::TimeDuration();
    const double shift = withinContent ? 0.0 : contentStart - newStart;
    auto articulationTrim = directions::describe(*midi);
    articulationTrim.start = newStart;
    articulationTrim.offsetSeconds = newOffset.inSeconds();
    if (shift > 1.0e-9 && !articulationTrim.changes.empty())
        articulationTrim.changes = directions::shifted(articulationTrim.changes, shift, false, 0, 0);
    if (auto result = directions::preflight(*edit, { articulationTrim }); result.failed()) return result;
    const auto loopRange = loopRangeInBeats();
    const auto loopCoversPart = loopEnabled
        && std::abs(loopRange.startBeats - oldStart) < 1.0e-6
        && std::abs(loopRange.endBeats - oldEnd) < 1.0e-6;
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Trim MIDI part");
    midi->setPosition({ { newStartTime, position.getEnd() }, newOffset });
    if (shift > 1.0e-9)
    {
        midi->getSequence().moveAllBeatPositions(te::BeatDuration::fromBeats(shift), &history);
        takes::shift(midi->state, shift, &history);
        if (!articulationTrim.changes.empty()) directions::write(midi->state, articulationTrim.changes, &history);
        moveRegionAutomation(*midi, shift, false, history);
    }
    if (midi == clip.get()) setActiveTrack(midi->getTrack()->state);
    if (loopCoversPart) applyLoopRange();
    modified = true;
    return juce::Result::ok();
}

//==============================================================================
// Real-time lock
ProjectSession::AudioTimeLock::AudioTimeLock(te::Edit& e) : edit(e)
{
    for (auto* track : channelTracks(edit))
        for (auto* item : track->getClips())
            if (dynamic_cast<te::WaveAudioClip*>(item)) positions.emplace_back(item, item->getPosition());
}
ProjectSession::AudioTimeLock::~AudioTimeLock()
{
    // Tracktion's remap keeps every clip on its beats; audio parts return to their seconds and offsets.
    for (auto& [part, position] : positions)
    {
        const auto now = part->getPosition();
        if (now.time != position.time || now.offset != position.offset) part->setPosition(position);
    }
}

//==============================================================================
// Import
juce::Result ProjectSession::importAudio(const juce::Array<juce::File>& files, const juce::ValueTree& track, double startBeat)
{
    if (audioImportJob) return juce::Result::fail("An audio import is still running.");
    if (files.isEmpty()) return juce::Result::fail("Choose audio files to import.");
    if (!std::isfinite(startBeat) || startBeat < 0 || timeAt(*edit, startBeat) > te::Edit::getMaximumEditEnd())
        return juce::Result::fail("Invalid import position.");
    if (track.isValid())
    {
        auto* target = resolveTrack(track);
        if (!target) return juce::Result::fail("Track no longer exists.");
        if (trackFrozen(track)) return juce::Result::fail(frozenMessage); // D81
        if (!trackRole::acceptsClips(trackRole::read(target->state)))
            return juce::Result::fail(refusalFor(trackRole::read(target->state)));
        if (linkedTrack::linkOf(*target)) return juce::Result::fail(linkedAudioMessage); // D151
    }
    auto& formats = engine->getAudioFileFormatManager().readFormatManager;
    PendingImport plan;
    plan.track = track;
    plan.startBeat = startBeat;
    plan.startedMs = juce::Time::getMillisecondCounterHiRes();
    std::vector<juce::File> accepted;
    audioImportRefused.clear();
    for (const auto& file : files)
    {
        const auto probe = audioMedia::probe(formats, file);
        if (!probe.ok()) { audioImportRefused.emplace_back(file.getFileName(), probe.reason); continue; }
        plan.items.push_back({ file.getFileName(), probe.seconds, static_cast<int>(plan.items.size()) + (track.isValid() ? 0 : 1) });
        accepted.push_back(file);
    }
    if (accepted.empty())
    {
        const auto reason = audioImportRefused.size() == 1 ? audioImportRefused.front().second : juce::String("None of the files can be imported");
        audioImportRefused.clear();
        return juce::Result::fail(reason + ".");
    }
    audioImportPlan = std::move(plan);
    audioImportReplaces.clear();
    audioImportJob = std::make_unique<audioMedia::ImportJob>(formats, mediaRoot().getChildFile(projectPackage::audioFolder), std::move(accepted));
    audioImportJob->start();
    return juce::Result::ok();
}
std::optional<ProjectSession::PendingImport> ProjectSession::pendingImport() const
{
    if (!audioImportJob || !audioImportPlan) return std::nullopt;
    auto view = *audioImportPlan;
    for (size_t i = 0; i < view.items.size() && i < audioImportJob->size(); ++i)
    {
        view.items[i].stage = audioImportJob->stage(i);
        view.items[i].progress = audioImportJob->progress(i);
    }
    return view;
}
void ProjectSession::cancelAudioImport()
{
    if (!audioImportJob) return;
    audioImportJob->cancel();
    audioImportJob.reset();
    audioImportPlan.reset();
    audioImportRefused.clear();
}
std::optional<ProjectSession::ImportReport> ProjectSession::updateAudioImport()
{
    if (!audioImportJob || !audioImportJob->finished()) return std::nullopt;
    return completeAudioImport();
}
ProjectSession::ImportReport ProjectSession::completeAudioImport()
{
    JUCE_ASSERT_MESSAGE_THREAD
    mediaPresence.clear(); // new files, and a relink's replacements, exist now
    ImportReport report;
    auto job = std::move(audioImportJob);
    auto plan = std::move(*audioImportPlan);
    audioImportPlan.reset();
    report.refused = std::move(audioImportRefused);
    audioImportRefused.clear();
    report.relink = plan.relink;
    struct Done { size_t index; juce::File source; juce::String reference; };
    std::vector<Done> done;
    for (size_t i = 0; i < job->size(); ++i)
    {
        const auto& outcome = job->outcomes()[i];
        if (outcome.fileName.isEmpty())
            report.refused.emplace_back(job->source(i).getFileName(), outcome.error.isEmpty() ? juce::String("The file could not be imported") : outcome.error);
        else
            done.push_back({ i, job->source(i), projectPackage::reference(outcome.fileName) });
    }
    if (done.empty())
    {
        report.message = plan.relink ? "Nothing was relinked." : "Nothing was imported.";
        return report;
    }
    stop();
    auto& history = edit->getUndoManager();
    if (plan.relink)
    {
        // The first file answers to the reference the composer located; the others to their own names.
        history.beginNewTransaction("Relink audio");
        juce::StringArray shorter;
        int relinked = 0;
        for (const auto& [index, source, reference] : done)
        {
            // The reference was chosen when the relink started: the copied file may now answer to it too.
            const auto missing = index < audioImportReplaces.size() ? audioImportReplaces[index] : juce::String();
            if (missing.isEmpty()) continue;
            for (auto* track : channelTracks(*edit))
                for (auto* item : track->getClips())
                    if (auto* wave = dynamic_cast<te::WaveAudioClip*>(item); wave && wave->state[te::IDs::source].toString() == missing)
                    {
                        const auto position = wave->getPosition();
                        wave->state.setProperty(te::IDs::source, reference, &history);
                        wave->sourceMediaChanged();
                        wave->setPosition(position); // a shorter file keeps the part's length; the end plays silence
                        const auto available = playedLength(*wave) - position.getOffset(); // D71: in the part's stretched time
                        if (available < position.getLength() - te::TimeDuration::fromSeconds(1.0e-3))
                            shorter.addIfNotAlreadyThere(source.getFileName() + " is "
                                + juce::String((position.getLength() - available).inSeconds(), 1) + " s shorter than its part; the end plays silence.");
                    }
            ++relinked;
        }
        report.imported = relinked;
        report.message = "Relinked " + juce::String(relinked) + (relinked == 1 ? " file." : " files.");
        if (!shorter.isEmpty()) report.message << " " << shorter.joinIntoString(" ");
        modified = true;
        return report;
    }
    history.beginNewTransaction(done.size() == 1 ? "Import audio" : "Import audio files");
    auto* target = plan.track.isValid() ? resolveTrack(plan.track) : nullptr;
    te::AudioTrack* previous = target;
    const auto start = timeAt(*edit, plan.startBeat);
    te::Clip* last = nullptr;
    for (size_t i = 0; i < done.size(); ++i)
    {
        const auto& [index, source, reference] = done[i];
        te::AudioTrack* destination = i == 0 && target ? target : nullptr;
        if (!destination)
        {
            destination = insertChannel(source.getFileNameWithoutExtension(), TrackRole::hybrid, {}, TrackKind::audio);
            if (!destination) { history.undoCurrentTransactionOnly(); report.message = "Unable to create the track."; report.imported = 0; return report; }
            if (previous)
            {
                edit->moveTrack(destination, te::TrackInsertPoint(*previous, false));
                if (const auto folderID = previous->state[trackFolder::trackProperty].toString(); folderID.isNotEmpty())
                    destination->state.setProperty(trackFolder::trackProperty, folderID, &history);
            }
            reconcileRouting();
        }
        const auto file = projectPackage::resolve(mediaRoot(), reference);
        const auto length = te::TimeDuration::fromSeconds(std::max(minimumAudioSeconds, plan.items[index].seconds));
        auto wave = destination->insertWaveClip(source.getFileName(), file, { { start, start + length }, {} }, false);
        if (!wave) { history.undoCurrentTransactionOnly(); report.message = "Unable to add the audio part."; report.imported = 0; return report; }
        // Stored relative to the package, so the document keeps its media when it moves.
        wave->state.setProperty(te::IDs::source, reference, &history);
        wave->sourceMediaChanged();
        if (const auto measured = wave->getSourceLength(); measured > te::TimeDuration())
            wave->setPosition({ { start, start + measured }, {} });
        previous = destination;
        last = wave.get();
        ++report.imported;
    }
    reconcileCrossfades(); // D70: an import over a part crossfades with it
    reconcileAra(); // D87: a file carrying an ARA chunk comes in as an ARA part, which never uses a proxy
    if (last)
    {
        partSelection = { last->state };
        clip = nullptr;
        setActiveTrack(last->getTrack()->state);
    }
    report.message = report.imported == 1 ? "Imported " + done.front().source.getFileName() + "."
                                          : "Imported " + juce::String(report.imported) + " audio files.";
    if (!report.refused.empty())
        report.message << " " << juce::String(static_cast<int>(report.refused.size())) << (report.refused.size() == 1 ? " file was" : " files were") << " not imported.";
    modified = true;
    return report;
}

//==============================================================================
// Missing media and relink
std::vector<ProjectSession::MissingAudio> ProjectSession::missingAudio() const
{
    std::vector<MissingAudio> result;
    for (auto* track : channelTracks(*edit))
        for (auto* item : track->getClips())
            if (auto* wave = dynamic_cast<te::WaveAudioClip*>(item))
            {
                const auto reference = wave->state[te::IDs::source].toString();
                if (!mediaMissing(reference)) continue;
                auto found = std::find_if(result.begin(), result.end(), [&](const auto& m) { return m.reference == reference; });
                if (found == result.end())
                {
                    result.push_back({ reference, reference.fromLastOccurrenceOf("/", false, false) });
                    found = result.end() - 1;
                }
                ++found->parts;
                found->tracks.addIfNotAlreadyThere(track->getName());
            }
    return result;
}
juce::Result ProjectSession::relinkMissingAudio(const juce::String& reference, const juce::File& replacement)
{
    if (audioImportJob) return juce::Result::fail("An audio import is still running.");
    const auto missing = missingAudio();
    if (std::none_of(missing.begin(), missing.end(), [&](const auto& m) { return m.reference == reference; }))
        return juce::Result::fail("That audio file is no longer missing.");
    auto& formats = engine->getAudioFileFormatManager().readFormatManager;
    if (const auto probe = audioMedia::probe(formats, replacement); !probe.ok()) return juce::Result::fail(probe.reason + ".");
    std::vector<juce::File> files { replacement };
    std::vector<juce::String> replaces { reference };
    PendingImport plan;
    plan.relink = true;
    plan.startedMs = juce::Time::getMillisecondCounterHiRes();
    plan.items.push_back({ replacement.getFileName() });
    for (const auto& entry : missing)
    {
        if (entry.reference == reference) continue;
        const auto candidate = replacement.getParentDirectory().getChildFile(entry.fileName);
        if (candidate.existsAsFile() && audioMedia::probe(formats, candidate).ok())
        {
            files.push_back(candidate);
            replaces.push_back(entry.reference);
            plan.items.push_back({ candidate.getFileName() });
        }
    }
    audioImportRefused.clear();
    audioImportPlan = std::move(plan);
    audioImportReplaces = std::move(replaces);
    audioImportJob = std::make_unique<audioMedia::ImportJob>(formats, mediaRoot().getChildFile(projectPackage::audioFolder), std::move(files));
    audioImportJob->start();
    return juce::Result::ok();
}

//==============================================================================
// Browser folders
namespace
{
constexpr auto audioFoldersKey = "browserAudioFolders";
}
juce::Array<juce::File> ProjectSession::audioFolders() const
{
    juce::Array<juce::File> folders;
    for (const auto& path : juce::StringArray::fromLines(engine->getPropertyStorage().getPropertiesFile().getValue(audioFoldersKey)))
        if (juce::File::isAbsolutePath(path)) folders.addIfNotAlreadyThere(juce::File(path));
    return folders;
}
juce::Result ProjectSession::addAudioFolder(const juce::File& folder)
{
    if (!folder.isDirectory()) return juce::Result::fail("Choose a folder.");
    auto folders = audioFolders();
    if (folders.contains(folder)) return juce::Result::fail(folder.getFileName() + " is already in the Browser.");
    folders.add(folder);
    juce::StringArray paths;
    for (const auto& f : folders) paths.add(f.getFullPathName());
    auto& properties = engine->getPropertyStorage().getPropertiesFile();
    properties.setValue(audioFoldersKey, paths.joinIntoString("\n"));
    return properties.saveIfNeeded() ? juce::Result::ok() : juce::Result::fail("The Browser folders could not be saved.");
}
juce::Result ProjectSession::removeAudioFolder(const juce::File& folder)
{
    auto folders = audioFolders();
    if (!folders.contains(folder)) return juce::Result::fail("That folder is not in the Browser.");
    folders.removeFirstMatchingValue(folder);
    juce::StringArray paths;
    for (const auto& f : folders) paths.add(f.getFullPathName());
    auto& properties = engine->getPropertyStorage().getPropertiesFile();
    properties.setValue(audioFoldersKey, paths.joinIntoString("\n"));
    return properties.saveIfNeeded() ? juce::Result::ok() : juce::Result::fail("The Browser folders could not be saved.");
}
}
