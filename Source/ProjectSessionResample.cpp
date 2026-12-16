#include "ProjectSession.h"
#include "AudioMedia.h"
#include "AudioRecordQueue.h"
#include "ProjectPackage.h"
#include "RenderSupport.h"

// D127 part 2: Resample Selected Tracks. Offline renders each source as a D80 stem; online records new tracks fed by
// the sources through their track inputs, then takes that scaffolding back through the history, so both end in the
// same single undo step that puts the files on new tracks. Message thread only.
namespace composer
{
namespace te = tracktion;

namespace
{
const juce::Identifier resampleID { "composerResample" }, sumID { "sum" }, onlineID { "online" }, tailID { "tail" };
constexpr auto scaffold = "Resample scaffolding";

// The sum of float files of one rate, as long as the longest.
juce::Result sumFiles(const std::vector<juce::File>& sources, const juce::File& target)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::vector<std::unique_ptr<juce::AudioFormatReader>> readers;
    juce::int64 length = 0;
    for (const auto& file : sources)
    {
        readers.emplace_back(formats.createReaderFor(file));
        if (readers.back() == nullptr) return juce::Result::fail("Could not read a stem.");
        length = std::max(length, readers.back()->lengthInSamples);
    }
    std::unique_ptr<juce::OutputStream> stream = target.createOutputStream();
    if (stream == nullptr) return juce::Result::fail("Could not write " + target.getFileName() + ".");
    auto writer = juce::WavAudioFormat().createWriterFor(stream, juce::AudioFormatWriterOptions().withSampleRate(readers.front()->sampleRate)
                      .withNumChannels(2).withBitsPerSample(32).withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
    if (writer == nullptr) return juce::Result::fail("Could not write " + target.getFileName() + ".");
    constexpr int block = 32768;
    juce::AudioBuffer<float> sum(2, block), one(2, block);
    for (juce::int64 at = 0; at < length; at += block)
    {
        const auto count = static_cast<int>(std::min<juce::int64>(block, length - at));
        sum.clear();
        for (auto& reader : readers)
        {
            one.clear();
            reader->read(&one, 0, count, at, true, true);
            for (int c = 0; c < 2; ++c) sum.addFrom(c, 0, one, c, 0, count);
        }
        if (!writer->writeFromAudioSampleBuffer(sum, 0, count)) return juce::Result::fail("Could not write " + target.getFileName() + ".");
    }
    return juce::Result::ok();
}
}

ProjectSession::ResampleSettings ProjectSession::lastResampleSettings() const
{
    ResampleSettings settings;
    const auto last = edit ? edit->state.getChildWithName(resampleID) : juce::ValueTree();
    if (!last.isValid()) return settings;
    settings.sum = last[sumID];
    settings.online = last[onlineID];
    settings.tailSeconds = juce::jlimit(0.0, renderExport::maximumTail, static_cast<double>(last.getProperty(tailID, 2.0)));
    return settings;
}
void ProjectSession::setLastResampleSettings(const ResampleSettings& settings)
{
    if (!edit) return;
    const bool wasClean = !isModified();
    auto last = edit->state.getOrCreateChildWithName(resampleID, nullptr);
    last.setProperty(sumID, settings.sum, nullptr);
    last.setProperty(onlineID, settings.online, nullptr);
    last.setProperty(tailID, settings.tailSeconds, nullptr);
    if (wasClean) edit->resetChangedStatus();
}

ProjectSession::ResamplePlan ProjectSession::resamplePlan(const std::vector<juce::ValueTree>& selected) const
{
    ResamplePlan plan;
    if (!edit) { plan.refusal = "No project."; return plan; }
    if (isRecording()) { plan.refusal = "Stop recording before resampling."; return plan; }
    for (auto* track : channelTracks(*edit))
        if (std::find(selected.begin(), selected.end(), track->state) != selected.end()
            && trackRole::read(track->state) != TrackRole::master && !trackDisabled(track->state))
            plan.tracks.push_back(track->state);
    if (plan.tracks.empty()) { plan.refusal = "Select the tracks to resample."; return plan; }
    plan.loop = loopEnabled;
    const auto range = loopEnabled ? loopLocators().value_or(automaticLoop()) : projectRange();
    plan.startBeat = range.start;
    plan.endBeat = range.end;
    const auto barAt = [this](double beat)
    {
        return edit->tempoSequence.toBarsAndBeats(edit->tempoSequence.toTime(te::BeatPosition::fromBeats(std::max(0.0, beat)))).bars + 1;
    };
    plan.startBar = barAt(plan.startBeat);
    plan.endBar = barAt(plan.endBeat - 1.0e-6);
    if (!(plan.endBeat > plan.startBeat)) plan.refusal = "There is nothing to resample yet.";
    return plan;
}

juce::Result ProjectSession::renderResample(const ResamplePlan& plan, const ResampleSettings& settings,
                                            const std::function<bool(const RenderProgress&)>& progress, std::vector<ResampledFile>& made)
{
    const auto folder = mediaRoot().getChildFile(projectPackage::audioFolder);
    renderExport::Settings stems;
    stems.mix = false;
    stems.range = plan.loop ? renderExport::RangeKind::loop : renderExport::RangeKind::project;
    stems.tailSeconds = settings.tailSeconds;
    stems.bitDepth = 32;
    stems.folder = folder.getFullPathName();
    stems.pattern = settings.sum ? "$source Stem" : "$source Resample";
    for (const auto& identity : plan.tracks)
        if (auto* track = resolveTrack(identity)) stems.sources.add(track->itemID.toString());
    const auto files = renderPlan(stems, true);
    if (files.size() != plan.tracks.size()) return juce::Result::fail("A selected track cannot be rendered.");
    RenderOutcome outcome;
    const auto removeFiles = [&] { for (const auto& file : files) file.file.deleteFile(); };
    if (auto result = render(stems, files, {}, progress, outcome); result.failed()) { removeFiles(); return result; }
    const auto start = secondsAtBeat(plan.startBeat);
    const auto length = secondsAtBeat(plan.endBeat) - start + settings.tailSeconds;
    if (!settings.sum)
    {
        for (const auto& file : files) made.push_back({ file.file, start, length, 0 });
        return juce::Result::ok();
    }
    std::vector<juce::File> parts;
    for (const auto& file : files) parts.push_back(file.file);
    const auto target = folder.getChildFile(audioMedia::uniqueName(folder, "Resample.wav"));
    const auto result = sumFiles(parts, target);
    removeFiles();
    if (result.failed()) { target.deleteFile(); return result; }
    made.push_back({ target, start, length, 0 });
    return result;
}

juce::Result ProjectSession::recordResample(const ResamplePlan& plan, const ResampleSettings& settings,
                                            const std::function<bool(const RenderProgress&)>& progress, std::vector<ResampledFile>& made)
{
    if (chordLaneArmed()) return juce::Result::fail("Disarm the chord lane before an online resample.");
    stop();
    auto& history = edit->getUndoManager();
    const auto loop = loopEnabled, punch = punchOn;
    const auto countInBefore = countIn();
    const auto playhead = positionInBeats();
    loopEnabled = punchOn = false;
    setCountIn(CountIn::off);

    history.beginNewTransaction(scaffold);
    edit->state.setProperty("composerResampling", true, &history);

    // Only the new tracks record: every other arm is off for the pass (part of the scaffolding).
    for (auto* track : channelTracks(*edit))
        if (static_cast<bool>(track->state["composerRecordArm"])) track->state.setProperty("composerRecordArm", false, &history);

    std::vector<juce::ValueTree> receivers;
    juce::Result result = juce::Result::ok();
    for (size_t i = 0; i < (settings.sum ? 1 : plan.tracks.size()) && result.wasOk(); ++i)
    {
        auto* source = resolveTrack(plan.tracks[i]);
        auto* track = source != nullptr ? insertAudioTrackBelow(*source, "Resample " + juce::String(static_cast<int>(i) + 1), {}) : nullptr;
        if (track == nullptr) { result = juce::Result::fail("Unable to create the resample track."); break; }
        receivers.push_back(track->state);
    }
    for (size_t i = 0; i < receivers.size() && result.wasOk(); ++i)
    {
        for (size_t s = 0; s < plan.tracks.size() && result.wasOk(); ++s)
            if (settings.sum || s == i) result = setTrackInputSource(receivers[i], plan.tracks[s], true);
        if (result.wasOk()) result = toggleRecordArm(receivers[i]);
    }
    if (result.wasOk()) result = seek(plan.startBeat);
    if (result.wasOk()) result = record();
    std::vector<juce::File> recorded;
    if (result.wasOk())
    {
        const auto start = secondsAtBeat(plan.startBeat), end = secondsAtBeat(plan.endBeat) + settings.tailSeconds;
        bool cancelled = false;
        RenderProgress report;
        report.files = 1;
        report.name = "Recording";
        const bool inTime = renderSupport::pumpUntil([&]
        {
            const auto now = secondsAtBeat(positionInBeats());
            report.fileProgress = report.total = static_cast<float>(juce::jlimit(0.0, 1.0, (now - start) / (end - start)));
            if (progress && !progress(report)) cancelled = true;
            return cancelled || !isRecording() || now >= end;
        }, end - start + 60.0);
        const bool stopped = !isRecording();
        stop();
        for (const auto& identity : receivers)
        {
            auto* track = resolveTrack(identity);
            auto* wave = track != nullptr && !track->getClips().isEmpty() ? dynamic_cast<te::WaveAudioClip*>(track->getClips().getLast()) : nullptr;
            if (wave == nullptr) { result = juce::Result::fail("Nothing was recorded."); continue; }
            const auto position = wave->getPosition();
            const auto file = projectPackage::resolve(mediaRoot(), wave->state[te::IDs::source].toString());
            recorded.push_back(file);
            made.push_back({ file, position.getStart().inSeconds(),
                             std::min(position.getLength().inSeconds(), end - position.getStart().inSeconds()), position.getOffset().inSeconds() });
        }
        if (recording::Queue::instance().stopReason() != recording::Stop::none)
            result = juce::Result::fail("The disk could not keep up, or a write failed: nothing was resampled.");
        else if (cancelled) result = juce::Result::fail("Resample cancelled.");
        else if (result.wasOk() && (!inTime || stopped)) result = juce::Result::fail("The recording stopped early.");
    }
    // Take the scaffolding (tracks, links, arms, take) back out of the history.
    stop();
    while (edit->getUndoManager().canUndo())
    {
        const bool last = undoDescription() == scaffold;
        if (!undo()) break;
        if (last) break;
    }
    loopEnabled = loop;
    punchOn = punch;
    setCountIn(countInBefore);
    seek(playhead);
    if (result.failed())
    {
        for (const auto& file : recorded) file.deleteFile();
        made.clear();
    }
    return result;
}

juce::Result ProjectSession::resample(const std::vector<juce::ValueTree>& selected, const ResampleSettings& requested,
                                      const std::function<bool(const RenderProgress&)>& progress)
{
    auto settings = requested;
    settings.tailSeconds = juce::jlimit(0.0, renderExport::maximumTail, settings.tailSeconds);
    const auto plan = resamplePlan(selected);
    if (plan.refusal.isNotEmpty()) return juce::Result::fail(plan.refusal);
    if (!mediaRoot().getChildFile(projectPackage::audioFolder).createDirectory()) return juce::Result::fail("Could not create the project's Audio folder.");
    const bool wasModified = modified;
    std::vector<ResampledFile> made;
    if (auto result = settings.online ? recordResample(plan, settings, progress, made) : renderResample(plan, settings, progress, made); result.failed())
    {
        modified = wasModified;
        return result;
    }
    mediaPresence.clear();

    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Resample");
    const auto fail = [&](const juce::String& message)
    {
        history.undoCurrentTransactionOnly();
        for (const auto& item : made) item.file.deleteFile();
        modified = wasModified;
        return juce::Result::fail(message);
    };
    std::vector<juce::ValueTree> parts;
    juce::ValueTree first;
    for (size_t i = 0; i < made.size(); ++i)
    {
        // A stem goes below its source; the sum below the last of them.
        auto* source = channelOf(plan.tracks[settings.sum ? plan.tracks.size() - 1 : i]);
        if (source == nullptr) return fail("Track no longer exists.");
        const auto name = settings.sum ? juce::String("Resample") : source->getName() + " Resample";
        auto* track = insertAudioTrackBelow(*source, name, source->state[trackFolder::trackProperty]);
        if (track == nullptr) return fail("Unable to create the resample track.");
        if (const auto colour = source->getColour(); colour.getAlpha() > 0) track->setColour(colour);
        const auto& item = made[i];
        auto wave = track->insertWaveClip(name, item.file, { { te::TimePosition::fromSeconds(item.start), te::TimePosition::fromSeconds(item.start + item.length) },
                                                             te::TimeDuration::fromSeconds(item.offset) }, false);
        if (!wave) return fail("Unable to add the resampled part.");
        const auto reference = projectPackage::reference(item.file.getFileName());
        wave->state.setProperty(te::IDs::source, reference, &history);
        wave->sourceMediaChanged();
        wave->setColour(trackColour(source->state));
        parts.push_back(wave->state);
        if (!first.isValid()) first = track->state;
    }
    setActiveTrack(first);
    clip = nullptr;
    partSelection = parts;
    restoreSelection();
    modified = true;
    edit->restartPlayback();
    return juce::Result::ok();
}
}
