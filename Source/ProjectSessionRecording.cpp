#include "ProjectSession.h"
#include "AudioRecordQueue.h"
#include "ProjectPackage.h"
#include "SessionRecovery.h"
#include "TrackRouting.h"

// D106 audio recording to disk. Tracktion records each armed audio track's input through its wave input
// instance; its blocks go through composer::recording::Queue (capture separate from disk writing, see
// Source/AudioRecordQueue.h). This file prepares a take, places its parts at Stop (package reference, name,
// punch, the last complete loop pass, muted covered pieces of older parts), shows its live waveform and
// turns a disk stop into a notice. Message thread only.
namespace composer
{
namespace te = tracktion;

namespace
{
constexpr double epsilon = 1.0e-6;

juce::String legalStem(const juce::String& name)
{
    auto stem = juce::File::createLegalFileName(name.replaceCharacters("/\\:", "---").trim());
    return stem.isEmpty() ? juce::String("Audio") : stem;
}
}

struct ProjectSession::RecoveryWorker
{
    std::thread thread;
    std::atomic<bool> busy { false };
    std::atomic<bool> cancel { false };
    std::mutex mutex;
    bool hasResult = false;
    juce::String error;

    ~RecoveryWorker()
    {
        cancel.store(true, std::memory_order_relaxed);
        if (thread.joinable()) thread.join();
    }

    static juce::Result writeCheckpointFiles(const juce::File& slot, const juce::File& original,
                                             const juce::File& mediaRoot, const juce::ValueTree& state,
                                             const std::vector<std::pair<juce::String, juce::String>>& captureInputs,
                                             juce::File& publishedOut,
                                             const std::atomic<bool>* cancelFlag = nullptr)
    {
        const auto cancelled = [&] { return cancelFlag != nullptr && cancelFlag->load(std::memory_order_relaxed); };
        const auto failed = juce::Result::fail("Could not write the session recovery copy. Any previous copy is still available.");
        if (cancelled()) return failed;
        if (ProjectSession::validateDocumentState(state).failed()) return failed;
        if (slot.createDirectory().failed()) return failed;
        const auto old = recovery::checkpoints(slot);
        const auto previous = old.empty() ? juce::File() : old.front().checkpoint;
        const auto previousNumber = previous.getFileNameWithoutExtension().fromFirstOccurrenceOf("Checkpoint-", false, false).getLargeIntValue();
        const auto stage = slot.getChildFile("Writing-" + juce::Uuid().toString());
        const auto published = slot.getChildFile("Checkpoint-" + juce::String(previousNumber + 1).paddedLeft('0', 12) + projectPackage::extension);
        if (stage.createDirectory().failed()) return failed;
        const auto rollback = [&] { stage.deleteRecursively(); return failed; };

        juce::XmlElement info("RECOVERY");
        info.setAttribute("original", original == juce::File() ? juce::String() : original.getFullPathName());
        for (const auto& [id, name] : captureInputs)
        {
            if (cancelled()) return rollback();
            juce::XmlElement input("INPUT");
            input.setAttribute("name", name);
            if (!input.writeTo(stage.getChildFile("Capture-" + id + ".xml"))) return rollback();
        }
        if (cancelled()) return rollback();
        juce::int64 xmlBytes = 0;
        if (!ProjectSession::writeXmlDirect(state, projectPackage::editFile(stage), &xmlBytes)
            || xmlBytes <= 0 || xmlBytes > documentXml::maximumProjectBytes
            || cancelled()
            || !recovery::carryMedia(mediaRoot, stage, previous)
            || cancelled()
            || !info.writeTo(stage.getChildFile("Recovery.xml"))
            || cancelled()
            || !stage.moveFileTo(published))
            return rollback();
        for (const auto& entry : old) entry.checkpoint.deleteRecursively();
        publishedOut = published;
        return juce::Result::ok();
    }
};

void ProjectSession::RecoveryWorkerDeleter::operator()(RecoveryWorker* worker) const
{
    delete worker;
}

void ProjectSession::waitForRecoveryWorker(bool cancel)
{
    if (!recoveryWorker) return;
    if (cancel) recoveryWorker->cancel.store(true, std::memory_order_relaxed);
    if (recoveryWorker->thread.joinable()) recoveryWorker->thread.join();
    recoveryWorker->cancel.store(false, std::memory_order_relaxed);
    recoveryWorker->busy.store(false);
    const std::scoped_lock hold(recoveryWorker->mutex);
    recoveryWorker->hasResult = false;
    recoveryWorker->error.clear();
}

juce::File ProjectSession::recoveryDirectory() const
{
    return engine->getPropertyStorage().getAppPrefsFolder().getChildFile("Session Recovery");
}

void ProjectSession::retireRecovery()
{
    waitForRecoveryWorker(true);
    if (recoverySlot != juce::File() && recoverySlot.isDirectory()
        && !recovery::retire(recoverySlot) && onRecoveryWarning)
        onRecoveryWarning("The recovery copy could not be retired.");
    recoverySlot = recoveryOriginal = captureCheckpoint = juce::File();
    recoveryDue = 0;
    recoveryAfterStop = recoveryFailed = false;
}

juce::String ProjectSession::pollRecovery()
{
    if (recoveryWorker && !recoveryWorker->busy.load())
    {
        juce::String finishedError;
        bool hadResult = false;
        {
            const std::scoped_lock hold(recoveryWorker->mutex);
            if (recoveryWorker->hasResult)
            {
                hadResult = true;
                finishedError = std::move(recoveryWorker->error);
                recoveryWorker->hasResult = false;
            }
        }
        if (hadResult)
        {
            if (finishedError.isEmpty()) recoveryFailed = false;
            else if (!std::exchange(recoveryFailed, true)) return finishedError;
        }
    }
    if (!edit || pendingOpen || isRecording() || audioImportJob || midiPreviewState || warpRendersHeld)
        return {};
    if (recoveryWorker && recoveryWorker->busy.load()) return {};
    const auto now = juce::Time::getMillisecondCounterHiRes();
    const double interval = recoveryIntervalMinutes() * 60000.0;
    if (recoveryDue == 0) recoveryDue = now + interval;
    if (!recoveryAfterStop && now < recoveryDue) return {};
    recoveryDue = now + interval;
    const bool immediate = std::exchange(recoveryAfterStop, false);
    bool flushedShown = false;
    if (!isModified())
    {
        synchronisePluginState();
        flushedShown = true;
    }
    if (!isModified()) return {};
    if (immediate)
    {
        auto result = writeRecoveryCheckpoint();
        if (result.wasOk()) recoveryFailed = false;
        else if (!std::exchange(recoveryFailed, true)) return result.getErrorMessage();
        return {};
    }
    // Periodic autosave: snapshot on the message thread without stalling on untouched external plugins,
    // then run XML serialisation, in-memory validation and media carry on a background thread.
    if (recoverySlot == juce::File())
    {
        recoverySlot = recoveryDirectory().getChildFile("Session-" + juce::Uuid().toString());
        recoveryOriginal = documentFile;
    }
    flushStateSelectively(flushedShown);
    auto state = edit->state.createCopy();
    writeDocumentViewState(state);
    clearHeldAutomationInSnapshot(state);
    if (!recoveryWorker) recoveryWorker.reset(new RecoveryWorker());
    if (recoveryWorker->thread.joinable()) recoveryWorker->thread.join();
    recoveryWorker->cancel.store(false, std::memory_order_relaxed);
    recoveryWorker->busy.store(true);
    auto* worker = recoveryWorker.get();
    const auto slot = recoverySlot, original = recoveryOriginal, media = mediaRoot();
    worker->thread = std::thread([worker, slot, original, media, state = std::move(state)]() mutable
    {
        juce::File published;
        const auto result = RecoveryWorker::writeCheckpointFiles(slot, original, media, state, {}, published, &worker->cancel);
        if (!worker->cancel.load(std::memory_order_relaxed))
        {
            const std::scoped_lock hold(worker->mutex);
            worker->error = result.wasOk() ? juce::String() : result.getErrorMessage();
            worker->hasResult = true;
        }
        worker->busy.store(false);
    });
    return {};
}

int ProjectSession::recoveryIntervalMinutes() const
{
    return juce::jlimit(minimumRecoveryMinutes, maximumRecoveryMinutes,
                        applicationSettings().getIntValue("recoveryIntervalMinutes", defaultRecoveryMinutes));
}

void ProjectSession::setRecoveryIntervalMinutes(int minutes)
{
    applicationSettings().setValue("recoveryIntervalMinutes", juce::jlimit(minimumRecoveryMinutes, maximumRecoveryMinutes, minutes));
    applicationSettings().saveIfNeeded();
    recoveryDue = 0; // the next checkpoint counts from now
}

juce::Result ProjectSession::writeRecoveryCheckpoint(const std::vector<juce::ValueTree>& inputs)
{
    JUCE_ASSERT_MESSAGE_THREAD
    waitForRecoveryWorker(true);
    if (recoverySlot == juce::File())
    {
        recoverySlot = recoveryDirectory().getChildFile("Session-" + juce::Uuid().toString());
        recoveryOriginal = documentFile;
    }
    flushStateSelectively();
    auto state = edit->state.createCopy();
    writeDocumentViewState(state);
    clearHeldAutomationInSnapshot(state);
    std::vector<std::pair<juce::String, juce::String>> captureInputs;
    for (const auto& target : inputs)
        if (auto* track = resolveTrack(target))
            captureInputs.emplace_back(track->itemID.toString(), track->getName());
    juce::File published;
    const auto result = RecoveryWorker::writeCheckpointFiles(recoverySlot, recoveryOriginal, mediaRoot(), state, captureInputs, published);
    if (result.failed()) return result;
    captureCheckpoint = inputs.empty() ? juce::File() : published;
    return juce::Result::ok();
}

void ProjectSession::registerRecoveryInput(const juce::String& id, const juce::File& file,
                                          double start, double rate, int channels)
{
    if (captureCheckpoint == juce::File()) return;
    const auto manifest = captureCheckpoint.getChildFile("Capture-" + id + ".xml");
    auto input = juce::XmlDocument::parse(manifest);
    if (!input) return;
    auto source = file;
#if JUCE_MAC
    const auto link = captureCheckpoint.getChildFile("Capture-" + id + ".wav");
    // Tracktion replaces the source when splitting a loop at Stop. Keep the original inode alive.
    if (::link(file.getFullPathName().toRawUTF8(), link.getFullPathName().toRawUTF8()) == 0) source = link;
#endif
    input->setAttribute("source", source.getFullPathName());
    input->setAttribute("start", start);
    input->setAttribute("rate", rate);
    input->setAttribute("channels", channels);
    const auto seconds = [this](double beat) { return edit->tempoSequence.toTime(te::BeatPosition::fromBeats(beat)).inSeconds(); };
    if (takePunch)
    {
        input->setAttribute("punchStart", seconds(takePunch->start));
        input->setAttribute("punchEnd", seconds(takePunch->end));
    }
    if (audioTakeLoop)
    {
        input->setAttribute("loopStart", seconds(audioTakeLoop->start));
        input->setAttribute("loopEnd", seconds(audioTakeLoop->end));
    }
    if (!recovery::writeXml(*input, manifest) && !std::exchange(recoveryFailed, true) && onRecoveryWarning)
        onRecoveryWarning("Could not checkpoint metadata for " + input->getStringAttribute("name") + ".");
}

juce::String ProjectSession::restoreInterruptedAudio(const juce::File& checkpoint)
{
    juce::StringArray missing;
    int partialCount = 0;
    std::vector<juce::ValueTree> recoveredTracks;
    std::vector<std::vector<juce::ValueTree>> previousClips;
    std::vector<std::pair<te::WaveAudioClip::Ptr, juce::String>> partialClips;
    std::optional<locator::Range> recoveredLoop;
    const auto audioFolder = mediaRoot().getChildFile(projectPackage::audioFolder);
    for (const auto& item : juce::RangedDirectoryIterator(checkpoint, false, "Capture-*.xml", juce::File::findFiles))
    {
        const auto manifest = item.getFile();
        const auto input = juce::XmlDocument::parse(manifest);
        if (!input) { missing.add("Unknown input"); continue; }
        const auto name = input->getStringAttribute("name", "Unknown input");
        const auto id = manifest.getFileNameWithoutExtension().fromFirstOccurrenceOf("Capture-", false, false);
        auto* track = dynamic_cast<te::AudioTrack*>(te::findTrackForID(*edit, te::EditItemID::fromString(id)));
        const auto path = input->getStringAttribute("source");
        if (!track || !juce::File::isAbsolutePath(path) || audioFolder.createDirectory().failed())
        { missing.add(name); continue; }
        const juce::File source(path);
        const auto rate = input->getDoubleAttribute("rate"), start = input->getDoubleAttribute("start");
        const int channels = input->getIntAttribute("channels");
        juce::WavAudioFormat wav;
        auto stream = source.createInputStream();
        const std::unique_ptr<juce::AudioFormatReader> reader(stream ? wav.createReaderFor(stream.release(), true) : nullptr);
        if (!reader || !std::isfinite(rate) || rate <= 0 || rate != reader->sampleRate || !std::isfinite(start) || start < 0
            || channels < 1 || channels > 2 || channels != static_cast<int>(reader->numChannels) || reader->bitsPerSample != 24)
        { missing.add(name); continue; }
        const auto available = std::min(reader->lengthInSamples, recording::recoverableFrames(source, 3 * channels));
        const auto loopStart = input->getDoubleAttribute("loopStart", start);
        const auto loopEnd = input->getDoubleAttribute("loopEnd", start);
        const bool loop = std::isfinite(loopEnd) && loopEnd > start && std::isfinite(loopStart) && loopStart >= 0 && loopEnd > loopStart;
        const auto punchStart = input->getDoubleAttribute("punchStart", 0);
        const auto punchEnd = input->getDoubleAttribute("punchEnd", te::Edit::getMaximumEditEnd().inSeconds());
        if (available <= 0 || !std::isfinite(punchStart) || !std::isfinite(punchEnd) || punchEnd <= punchStart
            || start >= te::Edit::getMaximumEditEnd().inSeconds() || (loop && loopEnd > te::Edit::getMaximumEditEnd().inSeconds()))
        { missing.add(name); continue; }

        const auto seconds = [](double value) { return te::TimePosition::fromSeconds(value); };
        const auto beats = [&](double value) { return edit->tempoSequence.toBeats(seconds(value)).inBeats(); };
        const auto frames = [rate](double value) { return static_cast<juce::int64>(std::llround(value * rate)); };
        const auto passLength = loop ? std::max<juce::int64>(1, frames(loopEnd - loopStart)) : available;
        auto passFrames = loop ? std::max<juce::int64>(1, frames(loopEnd - start)) : available;
        auto passStart = start;
        juce::int64 frame = 0;
        int pass = 0;
        std::vector<juce::ValueTree> before;
        for (auto* clip : track->getClips()) before.push_back(clip->state);
        std::vector<std::pair<te::WaveAudioClip::Ptr, juce::File>> complete;
        te::WaveAudioClip::Ptr partial;
        const auto keepSeparate = [&](te::WaveAudioClip& clip)
        {
            clip.state.setProperty(te::IDs::source, projectPackage::reference(clip.getSourceFileReference().getFile().getFileName()), nullptr);
            clip.sourceMediaChanged();
            clip.setMuted(true);
            before.push_back(clip.state);
        };
        while (frame < available)
        {
            const auto count = std::min(passFrames, available - frame);
            const bool isPartial = loop ? count < passFrames : passStart + count / rate < punchEnd;
            const auto from = std::max(passStart, punchStart);
            const auto to = std::min({ passStart + count / rate, punchEnd, te::Edit::getMaximumEditEnd().inSeconds() });
            if (to > from)
            {
                const auto label = name + " (recovered" + (loop ? " pass " + juce::String(pass + 1) : juce::String())
                                        + (isPartial ? ", partial)" : ")");
                const auto out = audioFolder.getChildFile(legalStem(label) + ".wav").getNonexistentSibling(false);
                if (te::AudioFileUtils::copySectionToNewFile(*engine, source, out, te::SampleRange(frame, frame + count)) != count)
                { out.deleteFile(); missing.addIfNotAlreadyThere(name); break; }

                auto clip = track->insertWaveClip(label, out,
                    { { seconds(from), seconds(to) }, te::TimeDuration::fromSeconds(from - passStart) }, false);
                if (!clip) { out.deleteFile(); missing.addIfNotAlreadyThere(name); break; }
                if (isPartial) { partial = clip; ++partialCount; }
                else complete.emplace_back(clip, out);
            }
            frame += count;
            passFrames = passLength;
            passStart = loopStart;
            ++pass;
        }
        if (complete.empty() && !partial) { missing.addIfNotAlreadyThere(name); continue; }
        if (partial)
        {
            partialClips.emplace_back(partial, name + (loop ? " (recovered partial pass)" : " (recovered partial recording)"));
            if (!complete.empty()) keepSeparate(*partial);
        }
        if (complete.size() > 1)
        {
            const auto position = complete.back().first->getPosition();
            const bool newTake = effectiveRecordMode(track->state) == takes::Mode::newTake;
            auto host = complete.end() - 1;
            for (auto it = complete.begin(); it != complete.end() - 1; ++it)
            {
                if (newTake && it->first->getPosition().time == position.time
                    && it->first->getPosition().getOffset() == position.getOffset())
                {
                    if (host == complete.end() - 1) host = it;
                    else { host->first->addTake(it->second); it->first->removeFromParent(); }
                }
                else keepSeparate(*it->first);
            }
            if (host != complete.end() - 1)
            {
                host->first->addTake(complete.back().second);
                complete.back().first->removeFromParent();
            }
        }
        recoveredTracks.push_back(track->state);
        previousClips.push_back(std::move(before));
        if (loop) recoveredLoop = locator::Range { beats(loopStart), beats(loopEnd) };
    }
    if (!recoveredTracks.empty())
    {
        recordingAudioTracks = std::move(recoveredTracks);
        audioClipsBeforeTake = std::move(previousClips);
        audioTakeLoop = recoveredLoop;
        finishAudioTake(true);
        for (const auto& [clip, name] : partialClips)
            if (clip->state.getParent().isValid()) clip->setName(name);
    }
    edit->getUndoManager().clearUndoHistory();
    juce::String notice;
    if (partialCount > 0) notice << " Partial audio takes: " << partialCount << ".";
    if (!missing.isEmpty()) notice << " Audio unavailable: " << missing.joinIntoString(", ") << ".";
    return notice;
}

bool ProjectSession::canRecord() const
{
    if (isRecording()) return false;
    if (chordLaneArmed() || !armedAudioTracks().empty()) return true;
    const auto target = recordingTarget();
    if (!target.isValid()) return false;
    if (trackKind::isAudio(target)) return true;
    const auto id = midiInputID(target);
    for (const auto& device : midiInputs()) if (device.identifier == id && id.isNotEmpty()) return true;
    return false;
}

juce::Result ProjectSession::checkAudioTargets(const std::vector<juce::ValueTree>& targets) const
{
    const auto available = targets.empty() ? std::vector<juce::MidiDeviceInfo>() : audioInputs();
    for (const auto& target : targets)
    {
        auto* track = resolveTrack(target);
        if (!track) return juce::Result::fail("A track to record no longer exists.");
        if (trackInputBus(*track) != nullptr) continue; // D127: its input is other tracks
        const auto id = track->state["composerAudioInput"].toString();
        if (id.isEmpty()) return juce::Result::fail(track->getName() + ": choose an audio input. Nothing was recorded.");
        if (std::none_of(available.begin(), available.end(), [&](const auto& d) { return d.identifier == id; }))
            return juce::Result::fail(track->getName() + ": input " + track->state["composerAudioInputName"].toString()
                + " unavailable. Choose an audio input or disarm the track. Nothing was recorded.");
    }
    return juce::Result::ok();
}

void ProjectSession::prepareAudioTake(const std::vector<juce::ValueTree>& targets)
{
    recordingAudioTracks = targets;
    audioClipsBeforeTake.clear();
    recordingThumbnails.clear();
    audioTakeLoop.reset();
    if (targets.empty()) return;
    for (const auto& target : targets)
    {
        std::vector<juce::ValueTree> before;
        if (auto* track = resolveTrack(target))
            for (auto* item : track->getClips()) before.push_back(item->state);
        audioClipsBeforeTake.push_back(std::move(before));
    }
    if (loopEnabled)
    {
        const auto loop = loopRangeInBeats();
        audioTakeLoop = locator::Range { loop.startBeats, loop.endBeats };
    }
    // WAV 24-bit, overlaying (Stop places the part over older ones): machine settings of each input device.
    auto& devices = engine->getDeviceManager();
    const auto wav = engine->getAudioFileFormatManager().getWavFormat()->getFormatName();
    for (int i = 0; i < devices.getNumWaveInDevices(); ++i)
        if (auto* wave = devices.getWaveInDevice(i))
        {
            if (wave->getOutputFormat() != wav) wave->setOutputFormat(wav);
            wave->setBitDepth(24);
            if (wave->getMergeMode() != te::WaveInputDevice::getMergeModes()[0]) wave->setMergeMode(te::WaveInputDevice::getMergeModes()[0]);
        }
    for (const auto& target : targets)
        if (auto* track = resolveTrack(target))
            if (auto* bus = trackInputBus(*track))
            {
                auto& device = bus->getWaveInputDevice();
                if (device.getOutputFormat() != wav) device.setOutputFormat(wav);
                device.setBitDepth(24);
                if (device.getMergeMode() != te::WaveInputDevice::getMergeModes()[0]) device.setMergeMode(te::WaveInputDevice::getMergeModes()[0]);
            }
    auto& queue = recording::Queue::instance();
    queue.reserve(static_cast<int>(targets.size()), devices.getSampleRate(), devices.getBlockSize());
    queue.beginTake();
    audioTakeDevice = deviceFingerprint();
}

ProjectSession::DeviceFormat ProjectSession::deviceFormat() const
{
    auto* device = engine != nullptr ? engine->getDeviceManager().deviceManager.getCurrentAudioDevice() : nullptr;
    if (!device || !device->isOpen()) return {};
    return { device->getCurrentSampleRate(), device->getCurrentBitDepth(), device->getCurrentBufferSizeSamples() };
}

juce::String ProjectSession::deviceFingerprint() const
{
    auto& manager = engine->getDeviceManager().deviceManager;
    auto* device = manager.getCurrentAudioDevice();
    if (!device || !device->isOpen()) return "closed";
    return manager.getCurrentAudioDeviceType() + "|" + device->getName() + "|" + juce::String(device->getCurrentSampleRate())
        + "|" + juce::String(device->getCurrentBufferSizeSamples()) + "|" + device->getActiveInputChannels().toString(2);
}

juce::File ProjectSession::newRecordingFile(te::Track& track, const juce::String& extension) const
{
    const auto folder = mediaRoot().getChildFile(projectPackage::audioFolder);
    if (!folder.createDirectory()) return {};
    const auto stem = legalStem(track.getName());
    for (int n = 1;; ++n)
        if (const auto file = folder.getChildFile(stem + " " + juce::String(n) + extension); !file.exists()) return file;
}

void ProjectSession::finishAudioTake(bool recovering)
{
    JUCE_ASSERT_MESSAGE_THREAD
    // Tracktion has detached every writer and drained its tickets. Recovery reuses placement
    // without owning the live queue. Online resampling reports its own error and rolls back.
    const auto reason = recovering ? recording::Stop::none : recording::Queue::instance().endTake();
    const bool report = reason != recording::Stop::none && !static_cast<bool>(edit->state["composerResampling"]);
    AudioRecordingStop notice;
    std::optional<te::TimePosition> lastEnd;
    auto& history = edit->getUndoManager();
    const auto audio = mediaRoot().getChildFile(projectPackage::audioFolder);
    const auto reference = [&](const juce::File& file)
    { return file.isAChildOf(audio) ? projectPackage::reference(file.getFileName()) : file.getFullPathName(); };
    const auto isSegment = [](const te::Clip* clip) { return clip->state.hasProperty(audioTakes::segmentOfID); };
    bool placed = false;
    std::vector<te::WaveAudioClip*> newTakeHosts; // D76: one per track that recorded a New take onto takes
    for (size_t i = 0; i < recordingAudioTracks.size(); ++i)
    {
        auto* track = resolveTrack(recordingAudioTracks[i]);
        if (!track) continue;
        const auto mode = effectiveRecordMode(track->state); // D76: the record modes apply to audio too
        const auto& before = i < audioClipsBeforeTake.size() ? audioClipsBeforeTake[i] : std::vector<juce::ValueTree>();
        std::vector<te::WaveAudioClip*> fresh;
        for (auto* item : track->getClips())
            if (auto* wave = dynamic_cast<te::WaveAudioClip*>(item); wave && !isSegment(wave)
                && std::find(before.begin(), before.end(), wave->state) == before.end()) fresh.push_back(wave);
        std::vector<std::pair<te::WaveAudioClip*, std::vector<juce::String>>> kept; // each part and its complete passes
        for (auto* wave : fresh)
        {
            auto file = wave->getSourceFileReference().getFile();
            std::vector<juce::File> complete { file };
            // A loop take: Tracktion cut each pass into its own file and listed them as takes. The part plays
            // the last complete pass; New take keeps every complete pass as a take (D76).
            if (const auto takesTree = wave->state.getChildWithName(te::IDs::TAKES); takesTree.isValid())
            {
                std::vector<juce::File> passes { file };
                for (auto take : takesTree)
                {
                    const auto pass = te::SourceFileReference(*edit, take, te::IDs::source).getFile();
                    if (pass != juce::File() && std::find(passes.begin(), passes.end(), pass) == passes.end()) passes.push_back(pass);
                }
                complete = passes;
                if (audioTakeLoop)
                {
                    const auto loopSeconds = (edit->tempoSequence.toTime(te::BeatPosition::fromBeats(audioTakeLoop->end))
                        - edit->tempoSequence.toTime(te::BeatPosition::fromBeats(audioTakeLoop->start))).inSeconds();
                    complete.clear();
                    for (const auto& pass : passes)
                    {
                        const te::AudioFile source(*engine, pass);
                        const auto rate = source.getSampleRate();
                        if (rate > 0 && source.getLengthInSamples() >= std::llround(loopSeconds * rate))
                        { file = pass; complete.push_back(pass); }
                    }
                    if (complete.empty()) complete.push_back(file);
                }
                wave->state.removeChild(takesTree, &history);
            }
            wave->state.setProperty(te::IDs::source, reference(file), &history);
            wave->sourceMediaChanged();
            wave->setName(file.getFileNameWithoutExtension());
            // D90: only the punch range is kept, as for a MIDI take.
            if (takePunch)
            {
                const auto from = edit->tempoSequence.toTime(te::BeatPosition::fromBeats(takePunch->start));
                const auto to = edit->tempoSequence.toTime(te::BeatPosition::fromBeats(takePunch->end));
                const auto range = wave->getPosition().time;
                const auto start = std::max(range.getStart(), from), end = std::min(range.getEnd(), to);
                if ((end - start).inSeconds() <= 1.0e-3) { wave->removeFromParent(); continue; }
                if (start > range.getStart()) wave->setStart(start, true, false);
                if (end < range.getEnd()) wave->setEnd(end, true);
            }
            // Capture the new material before a comp join can substitute an older, longer host.
            if (report)
            {
                const auto range = wave->getPosition().time;
                const auto rate = te::AudioFile(*engine, file).getSampleRate();
                const auto frames = std::llround(range.getLength().inSeconds() * rate);
                notice.rows.push_back({ track->getName(), file.getFileName(), "Partial: " + juce::String(frames) + " frames" });
                if (!lastEnd || range.getEnd() > *lastEnd) lastEnd = range.getEnd();
            }
            std::vector<juce::String> references;
            for (const auto& pass : complete) references.push_back(reference(pass));
            kept.emplace_back(wave, references);
        }
        if (report && kept.empty()) notice.rows.push_back({ track->getName(), {}, "No audio placed" });
        // The older unmuted parts a new one covers, read from the track each time (joins and splits change them).
        const auto overlapping = [&](const te::WaveAudioClip& wave)
        {
            std::vector<te::WaveAudioClip*> result;
            const auto range = wave.getPosition().time;
            for (auto* item : track->getClips())
                if (auto* old = dynamic_cast<te::WaveAudioClip*>(item); old && old != &wave && !isSegment(old) && !old->isMuted()
                    && std::none_of(kept.begin(), kept.end(), [old](const auto& k) { return k.first == old; })
                    && old->getPosition().getEnd().inSeconds() > range.getStart().inSeconds() + epsilon
                    && old->getPosition().getStart().inSeconds() < range.getEnd().inSeconds() - epsilon) result.push_back(old);
            return result;
        };
        if (mode == takes::Mode::newTake)
        {
            // D76: the touched parts join into one part with takes; each complete pass is a new take, the last one
            // playing over the recorded range. On empty space a single pass stays an ordinary part.
            for (auto& [wave, passes] : kept)
            {
                const auto touched = overlapping(*wave);
                if (touched.empty() && passes.size() < 2) { placed = true; continue; }
                const auto position = wave->getPosition();
                te::WaveAudioClip* host = nullptr;
                audioTakes::State state;
                if (touched.empty())
                {
                    host = wave;
                    for (const auto& pass : passes)
                        state.takes.push_back({ { { pass, position.getOffset().inSeconds(), position.getLength().inSeconds(), position.getOffset().inSeconds() } }, 0 });
                    state.comp = { { audioTakes::origin, static_cast<int>(state.takes.size()) - 1 } };
                    audioTakes::write(host->state, state, &history);
                }
                else
                {
                    host = joinAudioParts(touched);
                    if (!host) continue;
                    coverHostRange(*host, position.getStart().inSeconds(), position.getEnd().inSeconds());
                    state = audioTakes::read(host->state);
                    const double origin = contentOrigin(*host);
                    const double from = position.getStart().inSeconds() - origin, to = position.getEnd().inSeconds() - origin;
                    for (const auto& pass : passes)
                    {
                        state.takes.push_back({ { { pass, from, to - from, position.getOffset().inSeconds() } }, 0 });
                        state.comp = audioTakes::with(state.comp, from, to, static_cast<int>(state.takes.size()) - 1);
                    }
                    audioTakes::write(host->state, state, &history);
                    if (host != wave) wave->removeFromParent();
                }
                newTakeHosts.push_back(host);
                placed = true;
            }
            continue;
        }
        // The new part is on top: in the stretch of every older part it covers, the older part is split at the
        // new part's edges and the covered piece muted (Merge, kept in place) or removed (Replace, D76; its file
        // stays).
        for (auto& [wave, passes] : kept)
        {
            const auto range = wave->getPosition().time;
            for (auto* old : overlapping(*wave))
            {
                auto oldRange = old->getPosition().time;
                te::Clip* covered = old;
                if (oldRange.getStart().inSeconds() < range.getStart().inSeconds() - epsilon)
                    covered = track->splitClip(*old, range.getStart());
                if (covered && covered->getPosition().getEnd().inSeconds() > range.getEnd().inSeconds() + epsilon)
                    track->splitClip(*covered, range.getEnd());
                if (!covered) continue;
                if (mode == takes::Mode::replace) covered->removeFromParent();
                else covered->setMuted(true);
            }
            placed = true;
        }
    }
    // D76: tracks that recorded a New take together share their comp. A group whose every member recorded stays;
    // the tracks of a group that recorded without the others leave it.
    if (!newTakeHosts.empty())
    {
        std::set<juce::String> groups;
        for (auto* host : newTakeHosts)
            if (const auto group = host->state[audioTakes::groupID].toString(); group.isNotEmpty()) groups.insert(group);
        const auto recordedAll = [&](const juce::String& group)
        {
            for (auto* track : channelTracks(*edit))
                for (auto* other : audioHosts(*track))
                    if (other->state[audioTakes::groupID].toString() == group
                        && std::find(newTakeHosts.begin(), newTakeHosts.end(), other) == newTakeHosts.end()) return false;
            return true;
        };
        const bool keep = groups.size() == 1 && newTakeHosts.size() >= 2 && recordedAll(*groups.begin())
            && std::all_of(newTakeHosts.begin(), newTakeHosts.end(), [&](auto* h) { return h->state[audioTakes::groupID].toString() == *groups.begin(); });
        if (!keep)
        {
            juce::StringArray left;
            for (auto* host : newTakeHosts)
                if (const auto group = host->state[audioTakes::groupID].toString(); group.isNotEmpty())
                {
                    if (!recordedAll(group)) left.addIfNotAlreadyThere(host->getTrack()->getName());
                    host->state.removeProperty(audioTakes::groupID, &history);
                }
            if (!left.isEmpty())
                takeGroupNotice = left.joinIntoString(", ") + (left.size() == 1 ? ": unlinked from its take group" : ": unlinked from their take group")
                                + " (the other tracks did not record).";
            if (newTakeHosts.size() >= 2)
            {
                const auto group = juce::Uuid().toString();
                for (auto* host : newTakeHosts) host->state.setProperty(audioTakes::groupID, group, &history);
            }
        }
    }
    if (placed) reconcileCrossfades();
    if (report)
    {
        notice.heading = "Recording stopped";
        if (lastEnd) notice.heading << " at bar " << edit->tempoSequence.toBarsAndBeats(*lastEnd).bars + 1;
        notice.cause = reason == recording::Stop::diskFull ? "The disk is full."
                     : reason == recording::Stop::writeFailed ? "Writing to the disk failed."
                     : reason == recording::Stop::deviceChanged ? "The audio device changed or disconnected."
                     : "The disk could not keep up.";
        notice.cause += placed ? " Check the partial audio on each track." : " No audio was placed.";
        if (recordingTrack.isValid())
            notice.rows.push_back({ trackName(recordingTrack), "MIDI", "Check recorded notes" });
        recordingNotices.push_back(std::move(notice));
    }
    recordingAudioTracks.clear();
    audioClipsBeforeTake.clear();
    recordingThumbnails.clear();
    audioTakeLoop.reset();
}

std::vector<ProjectSession::AudioRecordingPreview> ProjectSession::audioRecordingPreviews() const
{
    std::vector<AudioRecordingPreview> result;
    if (recordingAudioTracks.empty() || !isRecording()) return result;
    const auto tracks = channelTracks(*edit);
    const auto now = positionInBeats();
    for (const auto& target : recordingAudioTracks)
    {
        const auto index = std::find_if(tracks.begin(), tracks.end(), [&](auto* t) { return t->state == target; });
        if (index == tracks.end()) continue;
        auto* track = *index;
        juce::File file;
        for (auto* input : edit->getAllInputDevices())
            if (dynamic_cast<te::WaveInputDevice*>(&input->owner) != nullptr)
                if (const auto recorded = input->getRecordingFile(track->itemID); recorded != juce::File()) file = recorded;
        if (file == juce::File()) continue;
        auto& thumbnail = recordingThumbnails[file.getFullPathName()];
        if (thumbnail == nullptr) thumbnail = engine->getRecordingThumbnailManager().getThumbnailFor(file);
        if (thumbnail == nullptr || thumbnail->thumb == nullptr) continue;
        const auto startBeat = edit->tempoSequence.toBeats(thumbnail->punchInTime).inBeats();
        // The file time at the pass's first beat comes from the transport, never from the file's written length,
        // which grows a disk block at a time: the waveform stays put while it grows. A loop take's file runs on
        // across passes; the pass is the one whose start best matches what has been written.
        auto passBeat = startBeat;
        double passFile = 0;
        if (audioTakeLoop && now >= audioTakeLoop->start)
        {
            const auto first = secondsAtBeat(audioTakeLoop->end) - secondsAtBeat(startBeat);
            const auto loop = secondsAtBeat(audioTakeLoop->end) - secondsAtBeat(audioTakeLoop->start);
            const auto written = thumbnail->thumb->getTotalLength();
            const auto inPass = secondsAtBeat(now) - secondsAtBeat(audioTakeLoop->start);
            // Pass 0 runs from the record start to the loop end; pass k >= 1 starts at first + (k - 1) * loop.
            const auto pass = loop > 0 && first > 0 ? std::round((written - inPass - first) / loop) + 1.0 : 0.0;
            if (pass >= 1.0)
            {
                passBeat = audioTakeLoop->start;
                passFile = first + (pass - 1.0) * loop;
            }
        }
        // D90: with punch on, only what the take keeps is drawn; the file still runs from the record start.
        auto from = passBeat, to = now;
        if (takePunch) { from = std::max(from, takePunch->start); to = std::min(to, takePunch->end); }
        if (to - from <= 0) continue; // the count-in or the lead-in before punch in
        AudioRecordingPreview preview;
        preview.part = { track->state, file.getFileNameWithoutExtension(), static_cast<int>(index - tracks.begin()), from, to - from, true };
        preview.fileStart = passFile + secondsAtBeat(from) - secondsAtBeat(passBeat);
        preview.thumbnail = thumbnail;
        preview.channels = std::max(1, thumbnail->thumb->getNumChannels());
        result.push_back(std::move(preview));
    }
    return result;
}

std::optional<ProjectSession::AudioRecordingStop> ProjectSession::checkAudioRecording()
{
    JUCE_ASSERT_MESSAGE_THREAD
    if (!recordingAudioTracks.empty()
        && (!isRecording() || recording::Queue::instance().stopReason() != recording::Stop::none
            || deviceFingerprint() != audioTakeDevice))
        stop();
    if (recordingNotices.empty()) return {};
    auto notice = std::move(recordingNotices.front());
    recordingNotices.erase(recordingNotices.begin());
    return notice;
}

bool ProjectSession::partMuted(const juce::ValueTree& identity) const
{
    auto* part = findAnyPart(identity);
    return part && part->isMuted();
}

juce::Result ProjectSession::setPartsMuted(const std::vector<juce::ValueTree>& identities, bool muted)
{
    if (isRecording()) return juce::Result::fail("Stop recording before muting parts.");
    std::vector<te::Clip*> parts;
    for (const auto& identity : identities)
        if (auto* part = findAnyPart(identity); part && part->isMuted() != muted) parts.push_back(part);
    if (parts.empty()) return juce::Result::ok();
    edit->getUndoManager().beginNewTransaction(muted ? "Mute parts" : "Unmute parts");
    for (auto* part : parts) part->setMuted(muted);
    reconcileCrossfades(); // an unmuted part overlaps again; a muted one no longer does
    modified = true;
    return juce::Result::ok();
}
}
