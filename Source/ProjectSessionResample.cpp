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
const juce::Identifier resampleID { "composerResample" }, sumID { "sum" }, onlineID { "online" }, tailID { "tail" }, preID { "preFader" }, rangeID { "range" };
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
    settings.preFader = last[preID];
    if (last.hasProperty(rangeID)) settings.range = static_cast<renderExport::RangeKind>(juce::jlimit(0, 3, static_cast<int>(last[rangeID])));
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
    last.setProperty(preID, settings.preFader, nullptr);
    if (settings.range) last.setProperty(rangeID, static_cast<int>(*settings.range), nullptr);
    if (wasClean) edit->resetChangedStatus();
}

ProjectSession::ResamplePlan ProjectSession::resamplePlan(const std::vector<juce::ValueTree>& selected, std::optional<renderExport::RangeKind> wanted) const
{
    ResamplePlan plan;
    if (!edit) { plan.refusal = "No project."; return plan; }
    if (isRecording()) { plan.refusal = "Stop recording before resampling."; return plan; }
    for (auto* track : channelTracks(*edit))
        if (std::find(selected.begin(), selected.end(), track->state) != selected.end()
            && trackRole::read(track->state) != TrackRole::master && !trackDisabled(track->state))
        {
            if (const auto link = trackLink(track->state)) // D151
                plan.refusal = track->getName() + " only sends MIDI." + (link->problem.isEmpty() ? " Resample " + link->trackName + ", where it sounds." : juce::String());
            else plan.tracks.push_back(track->state);
        }
    if (plan.tracks.empty() && plan.refusal.isNotEmpty()) return plan;
    plan.refusal.clear();
    if (plan.tracks.empty()) { plan.refusal = "Select the tracks to resample."; return plan; }
    const auto barAt = [this](double seconds)
    {
        return edit->tempoSequence.toBarsAndBeats(te::TimePosition::fromSeconds(std::max(0.0, seconds))).bars + 1;
    };
    using Range = renderExport::RangeKind;
    const auto fallback = loopEnabled ? Range::loop : Range::project;
    for (const auto kind : { Range::project, Range::loop, Range::selection, Range::markers })
    {
        const auto ranges = renderRanges(kind);
        if (ranges.empty()) continue;
        const juce::String name = kind == Range::project ? "First to last part" : kind == Range::loop ? "Loop"
                                : kind == Range::selection ? "Selection" : "Markers";
        const auto extent = kind == Range::markers
            ? juce::String(static_cast<int>(ranges.size())) + (ranges.size() == 1 ? " range" : " ranges")
            : "bar " + juce::String(barAt(ranges.front().start)) + juce::String::fromUTF8(" \xe2\x80\x93 ") + juce::String(barAt(ranges.front().end - 1.0e-6));
        plan.choices.push_back({ kind, name + " (" + extent + ")" });
    }
    const auto offered = [&](Range kind) { return std::any_of(plan.choices.begin(), plan.choices.end(), [&](const auto& c) { return c.range == kind; }); };
    plan.range = wanted && offered(*wanted) ? *wanted : offered(fallback) ? fallback : Range::project;
    for (const auto& range : renderRanges(plan.range))
        plan.spans.push_back({ beatAtSeconds(range.start), beatAtSeconds(range.end) });
    if (plan.spans.empty()) plan.refusal = "There is nothing to resample yet.";
    return plan;
}

juce::Result ProjectSession::renderResample(const ResamplePlan& plan, const ResampleSettings& settings,
                                            const std::function<bool(const RenderProgress&)>& progress, std::vector<ResampledFile>& made)
{
    const auto folder = mediaRoot().getChildFile(projectPackage::audioFolder);
    renderExport::Settings stems;
    stems.mix = false;
    stems.range = plan.range;
    stems.tailSeconds = settings.tailSeconds;
    stems.bitDepth = 32;
    stems.folder = folder.getFullPathName();
    stems.pattern = settings.sum ? "$source Stem" : "$source Resample";
    std::vector<std::vector<RenderFile>> files; // per source, one per span
    const auto removeFiles = [&] { for (const auto& track : files) for (const auto& file : track) file.file.deleteFile(); };
    for (size_t i = 0; i < plan.tracks.size(); ++i)
    {
        auto* track = dynamic_cast<te::AudioTrack*>(resolveTrack(plan.tracks[i]));
        if (track == nullptr) { removeFiles(); return juce::Result::fail("Track no longer exists."); }
        stems.sources = { track->itemID.toString() };
        const auto jobs = renderPlan(stems, true);
        if (jobs.size() != plan.spans.size()) { removeFiles(); return juce::Result::fail("A selected track cannot be rendered."); }
        files.push_back(jobs);
        const bool wasClean = !isModified();
        juce::Result result = juce::Result::ok();
        {
            // Pre fader: the fader and everything after it are bypassed for this source's render only.
            renderSupport::StateRestore bypass;
            if (settings.preFader)
                if (auto* fader = track->getVolumePlugin())
                    for (int p = std::max(0, track->pluginList.indexOf(fader)); p < track->pluginList.size(); ++p)
                        bypass.set(track->pluginList[p]->state, te::IDs::enabled, false);
            RenderOutcome outcome;
            result = render(stems, jobs, {}, [&](const RenderProgress& own)
            {
                auto shown = own;
                shown.total = (static_cast<float>(i) + own.total) / static_cast<float>(plan.tracks.size());
                return !progress || progress(shown);
            }, outcome);
        }
        if (wasClean) edit->resetChangedStatus();
        if (result.failed()) { removeFiles(); return result; }
    }
    for (size_t r = 0; r < plan.spans.size(); ++r)
    {
        const auto start = secondsAtBeat(plan.spans[r].start);
        const auto length = secondsAtBeat(plan.spans[r].end) - start + settings.tailSeconds;
        if (!settings.sum)
        {
            for (size_t i = 0; i < files.size(); ++i) made.push_back({ files[i][r].file, start, length, 0, i });
            continue;
        }
        std::vector<juce::File> parts;
        for (const auto& track : files) parts.push_back(track[r].file);
        const auto target = folder.getChildFile(audioMedia::uniqueName(folder, "Resample.wav"));
        made.push_back({ target, start, length, 0, 0 });
        if (const auto result = sumFiles(parts, target); result.failed()) { removeFiles(); return result; }
    }
    if (settings.sum) removeFiles();
    return juce::Result::ok();
}

juce::Result ProjectSession::recordResample(const ResamplePlan& plan, const ResampleSettings& settings, const ResamplePlan::Span& range,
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
            if (settings.sum || s == i) result = setTrackInputSource(receivers[i], plan.tracks[s], true, settings.preFader);
        if (result.wasOk()) result = toggleRecordArm(receivers[i]);
    }
    if (result.wasOk()) result = seek(range.start);
    if (result.wasOk()) result = record();
    std::vector<juce::File> recorded;
    if (result.wasOk())
    {
        const auto start = secondsAtBeat(range.start), end = secondsAtBeat(range.end) + settings.tailSeconds;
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
        for (size_t destination = 0; destination < receivers.size(); ++destination)
        {
            const auto identity = receivers[destination];
            auto* track = resolveTrack(identity);
            auto* wave = track != nullptr && !track->getClips().isEmpty() ? dynamic_cast<te::WaveAudioClip*>(track->getClips().getLast()) : nullptr;
            if (wave == nullptr) { result = juce::Result::fail("Nothing was recorded."); continue; }
            const auto position = wave->getPosition();
            const auto file = projectPackage::resolve(mediaRoot(), wave->state[te::IDs::source].toString());
            recorded.push_back(file);
            made.push_back({ file, position.getStart().inSeconds(),
                             std::min(position.getLength().inSeconds(), end - position.getStart().inSeconds()), position.getOffset().inSeconds(), destination });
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
        for (const auto& file : recorded) file.deleteFile();
    return result;
}

juce::Result ProjectSession::resample(const std::vector<juce::ValueTree>& selected, const ResampleSettings& requested,
                                      const std::function<bool(const RenderProgress&)>& progress)
{
    auto settings = requested;
    settings.tailSeconds = juce::jlimit(0.0, renderExport::maximumTail, settings.tailSeconds);
    const auto plan = resamplePlan(selected, settings.range);
    if (plan.refusal.isNotEmpty()) return juce::Result::fail(plan.refusal);
    if (!mediaRoot().getChildFile(projectPackage::audioFolder).createDirectory()) return juce::Result::fail("Could not create the project's Audio folder.");
    const bool wasModified = modified;
    std::vector<ResampledFile> made;
    juce::Result result = juce::Result::ok();
    if (!settings.online) result = renderResample(plan, settings, progress, made);
    else
        for (size_t r = 0; r < plan.spans.size() && result.wasOk(); ++r)
            result = recordResample(plan, settings, plan.spans[r], [&](const RenderProgress& own)
            {
                auto shown = own;
                shown.total = (static_cast<float>(r) + own.total) / static_cast<float>(plan.spans.size());
                return !progress || progress(shown);
            }, made);
    if (result.failed())
    {
        for (const auto& item : made) item.file.deleteFile();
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
    for (size_t destination = 0; destination < (settings.sum ? 1 : plan.tracks.size()); ++destination)
    {
        // A stem goes below its source; the sum below the last of them.
        auto* source = channelOf(plan.tracks[settings.sum ? plan.tracks.size() - 1 : destination]);
        if (source == nullptr) return fail("Track no longer exists.");
        const auto name = settings.sum ? juce::String("Resample") : source->getName() + " Resample";
        auto* track = insertAudioTrackBelow(*source, name, source->state[trackFolder::trackProperty]);
        if (track == nullptr) return fail("Unable to create the resample track.");
        if (const auto colour = source->getColour(); colour.getAlpha() > 0) track->setColour(colour);
        for (const auto& item : made)
        {
            if (item.destination != destination) continue;
            auto wave = track->insertWaveClip(name, item.file, { { te::TimePosition::fromSeconds(item.start), te::TimePosition::fromSeconds(item.start + item.length) },
                                                                 te::TimeDuration::fromSeconds(item.offset) }, false);
            if (!wave) return fail("Unable to add the resampled part.");
            wave->state.setProperty(te::IDs::source, projectPackage::reference(item.file.getFileName()), &history);
            wave->sourceMediaChanged();
            wave->setColour(trackColour(source->state));
            parts.push_back(wave->state);
        }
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
