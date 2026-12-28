#include "ProjectSession.h"
#include "LinkedTracks.h"
#include "AppClipboard.h"
#include "AudioAnalysis.h"
#include "AudioQuantise.h"
#include "ProjectPackage.h"

// D112: range selection and the edits that act on it. Message thread only. Parts are cut with the Scissors' split
// (D92), so notes, takes, region automation and directions behave as they do there.
namespace composer
{
namespace te = tracktion;

namespace
{
constexpr double tick = 1.0 / 960.0; // the split ignores cuts closer than this to an edge
double beatOf(te::Edit& edit, te::TimePosition time) { return edit.tempoSequence.toBeats(time).inBeats(); }
te::TimePosition timeOf(te::Edit& edit, double beat) { return edit.tempoSequence.toTime(te::BeatPosition::fromBeats(beat)); }
std::pair<double, double> beatsOf(te::Edit& edit, const te::Clip& clip)
{
    const auto time = clip.getPosition().time;
    return { beatOf(edit, time.getStart()), beatOf(edit, time.getEnd()) };
}
std::vector<juce::ValueTree> identities(const std::vector<te::Clip*>& clips)
{
    std::vector<juce::ValueTree> result;
    for (auto* c : clips) result.push_back(c->state);
    return result;
}
// The zero crossing of `reader` (all channels summed) first met from sample `from` towards `to`, as the sample of the
// pair nearer zero. Only a sample strictly beyond `from` counts, so repeated steps always advance.
std::optional<juce::int64> zeroCrossing(juce::AudioFormatReader& reader, juce::int64 from, juce::int64 to)
{
    const bool forward = to > from;
    constexpr int block = 4096;
    const auto low = juce::jlimit<juce::int64>(0, reader.lengthInSamples, std::min(from, to) - 1);
    const auto high = juce::jlimit<juce::int64>(0, reader.lengthInSamples, std::max(from, to) + 2);
    const auto channels = static_cast<int>(reader.numChannels);
    juce::AudioBuffer<float> buffer(channels, block + 1);
    // Blocks share one sample, so a crossing on their seam is seen.
    for (auto edge = forward ? low : high; forward ? edge < high - 1 : edge > low + 1;)
    {
        const auto start = forward ? edge : std::max(low, edge - block - 1);
        const auto count = static_cast<int>(std::min<juce::int64>(block + 1, (forward ? high : edge) - start));
        if (count < 2 || !reader.read(&buffer, 0, count, start, true, true)) break;
        const auto sum = [&](int i)
        {
            float total = 0;
            for (int c = 0; c < channels; ++c) total += buffer.getSample(c, i);
            return total;
        };
        for (int step = 1; step < count; ++step)
        {
            const int i = forward ? step : count - step;
            const auto previous = sum(i - 1), current = sum(i);
            if (!((previous < 0 && current >= 0) || (previous > 0 && current <= 0))) continue;
            const auto sample = start + (std::abs(previous) < std::abs(current) ? i - 1 : i);
            if (forward ? sample > from && sample <= to : sample < from && sample >= to) return sample;
        }
        edge = forward ? start + count - 1 : start + 1;
    }
    return std::nullopt;
}
}

std::vector<double> ProjectSession::tabTransients(const te::WaveAudioClip& wave) const
{
    std::vector<double> result;
    const auto analysed = transients(wave.state);
    if (!analysed.empty() || !ignoredTransients(wave.state).empty())
    {
        for (const auto& t : analysed) result.push_back(t.seconds);
        return result;
    }
    const auto file = audioOriginalFile(wave.state);
    const auto reversed = wave.getIsReversed();
    const auto key = std::pair { file.getFullPathName(), reversed };
    if (const auto found = tabAttacks.find(key); found != tabAttacks.end()) return found->second;
    // shortcut: the whole file is analysed here, once, on the message thread; a very long file stalls its first Tab.
    // Move it to the D73 background job if that is felt.
    const std::atomic<bool> cancel { false };
    const auto threshold = static_cast<float>(audioAnalysis::dbToGain(transientThreshold(wave.state)));
    for (const auto& onset : audioQuantise::detectOnsets(file, reversed, cancel))
        if (onset.peak >= threshold) result.push_back(onset.seconds);
    tabAttacks[key] = result;
    return result;
}

std::optional<double> ProjectSession::tabTarget(const juce::ValueTree& identity, double beat, bool forward, range::Target mode) const
{
    auto* track = resolveTrack(identity);
    if (track == nullptr || !std::isfinite(beat)) return std::nullopt;
    const auto now = secondsAtBeat(beat);
    const auto seconds = [](const te::Clip& c) { return std::pair { c.getPosition().getStart().inSeconds(), c.getPosition().getEnd().inSeconds() }; };
    constexpr double nudge = 1.0e-5; // seconds: under a sample at any rate
    te::WaveAudioClip* under = nullptr;
    std::vector<double> edges, notePositions;
    for (auto* c : track->getClips())
    {
        const auto [from, to] = seconds(*c);
        const auto [start, end] = beatsOf(*edit, *c);
        if (auto* wave = dynamic_cast<te::WaveAudioClip*>(c))
            if (forward ? now >= from - nudge && now < to - nudge : now > from + nudge && now <= to + nudge) under = wave;
        edges.push_back(start);
        edges.push_back(end);
        if (dynamic_cast<te::MidiClip*>(c) != nullptr)
            for (const auto& note : notes(c->state))
                for (const auto position : { start + note.value.start, start + note.value.start + note.value.duration })
                    if (position >= start && position <= end) notePositions.push_back(position);
    }
    const auto nearest = [&](std::vector<double> candidates, const std::function<double(double)>& placed) -> std::optional<double>
    {
        std::sort(candidates.begin(), candidates.end());
        if (!forward) std::reverse(candidates.begin(), candidates.end());
        for (const auto candidate : candidates)
        {
            // A snapped candidate may land behind the cursor: the next one is taken then.
            if (forward ? candidate < beat - 1.0 : candidate > beat + 1.0) continue;
            const auto result = placed(candidate);
            if (forward ? secondsAtBeat(result) > now + nudge : secondsAtBeat(result) < now - nudge) return result;
        }
        return std::nullopt;
    };
    std::unique_ptr<juce::AudioFormatReader> reader;
    const auto open = [this](te::WaveAudioClip& wave)
    {
        const auto file = wave.getAudioFile().getFile(); // what plays: the reversed, warped or stretched copy
        return std::unique_ptr<juce::AudioFormatReader>(file.existsAsFile()
            ? engine->getAudioFileFormatManager().readFormatManager.createReaderFor(file) : nullptr);
    };
    if (under != nullptr) reader = open(*under);
    if (reader == nullptr)
    {
        edges.insert(edges.end(), notePositions.begin(), notePositions.end());
        return nearest(edges, [](double b) { return b; });
    }
    // A file sample of the played copy is at the part's start plus its time, less the part's offset.
    const auto sampleAt = [](const te::WaveAudioClip& wave, double rate, double time)
    { return static_cast<juce::int64>(std::llround((time - wave.getPosition().getStart().inSeconds() + wave.getPosition().getOffset().inSeconds()) * rate)); };
    const auto beatOfSample = [this](const te::WaveAudioClip& wave, double rate, juce::int64 sample)
    { return beatAtSeconds(wave.getPosition().getStart().inSeconds() - wave.getPosition().getOffset().inSeconds() + static_cast<double>(sample) / rate); };
    const auto [from, to] = seconds(*under);
    if (mode == range::Target::zeroCrossing)
    {
        const auto rate = reader->sampleRate;
        if (const auto found = zeroCrossing(*reader, sampleAt(*under, rate, now), sampleAt(*under, rate, forward ? to : from)))
            return beatOfSample(*under, rate, *found);
        const auto edge = beatAtSeconds(forward ? to : from);
        return std::abs(secondsAtBeat(edge) - now) > nudge ? std::optional(edge) : std::nullopt;
    }
    for (const auto source : tabTransients(*under))
        if (const auto local = partSecondsOf(under->state, source); local > 0 && local < to - from)
            edges.push_back(beatAtSeconds(from + local));
    // The nearest zero crossing, within 20 ms, of the audio at the candidate.
    const auto snapped = [&](double candidate)
    {
        const auto time = secondsAtBeat(candidate);
        for (auto* c : track->getClips())
        {
            auto* wave = dynamic_cast<te::WaveAudioClip*>(c);
            if (wave == nullptr) continue;
            const auto [start, end] = seconds(*wave);
            if (time < start - nudge || time > end + nudge) continue;
            auto source = open(*wave);
            if (source == nullptr) continue;
            const auto rate = source->sampleRate;
            const auto centre = sampleAt(*wave, rate, time);
            const auto reach = static_cast<juce::int64>(rate * 0.02);
            const auto first = sampleAt(*wave, rate, start), last = sampleAt(*wave, rate, end);
            std::optional<juce::int64> best;
            for (const auto limit : { std::min(last, centre + reach), std::max(first, centre - reach) })
                if (limit != centre)
                    if (const auto found = zeroCrossing(*source, limit > centre ? centre - 1 : centre + 1, limit);
                        found && (!best || std::abs(*found - centre) < std::abs(*best - centre))) best = found;
            return best ? beatOfSample(*wave, rate, *best) : candidate;
        }
        return candidate;
    };
    return nearest(edges, snapped);
}

bool ProjectSession::moveRangeCursor(bool forward, bool extend, range::Target mode)
{
    const auto selection = rangeSelection();
    if (!selection) return false;
    const auto track = selection->tracks.front();
    const auto target = tabTarget(track, forward ? selection->end : selection->start, forward, mode);
    if (!target) return false;
    if (!extend) selectRange({ track }, *target, *target);
    else selectRange(selection->tracks, forward ? selection->start : *target, forward ? *target : selection->end);
    return true;
}

bool ProjectSession::partZones() const { return engine->getPropertyStorage().getPropertiesFile().getBoolValue("rangePartZones", false); }
void ProjectSession::setPartZones(bool on)
{
    auto& properties = engine->getPropertyStorage().getPropertiesFile();
    properties.setValue("rangePartZones", on);
    properties.saveIfNeeded();
}
range::Target ProjectSession::tabTargetMode() const
{
    return engine->getPropertyStorage().getPropertiesFile().getBoolValue("rangeTabZeroCrossing", false)
        ? range::Target::zeroCrossing : range::Target::transient;
}
void ProjectSession::setTabTargetMode(range::Target target)
{
    auto& properties = engine->getPropertyStorage().getPropertiesFile();
    properties.setValue("rangeTabZeroCrossing", target == range::Target::zeroCrossing);
    properties.saveIfNeeded();
}

std::optional<range::Selection> ProjectSession::rangeSelection() const
{
    if (!rangeSelected || rangeSelected->timeline || !partSelection.empty()) return std::nullopt;
    auto result = *rangeSelected;
    std::erase_if(result.tracks, [this](const juce::ValueTree& track) { return resolveTrack(track) == nullptr; });
    if (result.tracks.empty()) return std::nullopt;
    return result;
}

void ProjectSession::selectRange(const std::vector<juce::ValueTree>& tracks, double start, double end)
{
    range::Selection selection;
    for (const auto& track : tracks)
        if (auto* found = resolveTrack(track); found != nullptr && trackRole::acceptsClips(trackRole::read(found->state)))
            selection.tracks.push_back(track);
    if (selection.tracks.empty() || !std::isfinite(start) || !std::isfinite(end)) return;
    selection.start = std::max(0.0, std::min(start, end));
    selection.end = std::max(0.0, std::max(start, end));
    takeInEditor.reset();
    partSelection.clear();
    activeAudioPart = {};
    rangeSelected = selection;
    setActiveTrack(selection.tracks.front());
}

std::vector<te::Clip*> ProjectSession::partsAcross(const std::vector<juce::ValueTree>& tracks, double from, double to) const
{
    std::vector<te::Clip*> result;
    for (auto* track : channelTracks(*edit))
    {
        if (!trackRole::acceptsClips(trackRole::read(track->state))) continue;
        if (!tracks.empty() && std::find(tracks.begin(), tracks.end(), track->state) == tracks.end()) continue;
        for (auto* c : track->getClips())
        {
            // D76: a host's comp segments are no parts; they follow their host.
            if (c->state.hasProperty(audioTakes::segmentOfID)) continue;
            const auto [start, end] = beatsOf(*edit, *c);
            if (end > from + tick && start < to - tick) result.push_back(c);
        }
    }
    return result;
}

juce::Result ProjectSession::rangeRefusal(const std::vector<juce::ValueTree>& tracks) const
{
    if (isRecording()) return juce::Result::fail("Stop recording first.");
    for (auto* track : channelTracks(*edit))
        if ((tracks.empty() || std::find(tracks.begin(), tracks.end(), track->state) != tracks.end())
            && static_cast<bool>(track->state["composerFrozen"]))
            return juce::Result::fail(frozenMessage); // D81
    return juce::Result::ok();
}

bool ProjectSession::rangeCrossesNotes() const
{
    const auto selection = rangeSelection();
    if (!selection) return false;
    return splitCrossesNotes(identities(partsAcross(selection->tracks, selection->start - 1.0, selection->end + 1.0)), { selection->start, selection->end });
}

juce::Result ProjectSession::splitAcross(const std::vector<juce::ValueTree>& tracks, const std::vector<double>& beats, bool cutNotes)
{
    std::vector<juce::ValueTree> crossing;
    for (const auto beat : beats)
        for (auto* c : partsAcross(tracks, beat, beat))
            if (std::find(crossing.begin(), crossing.end(), c->state) == crossing.end()) crossing.push_back(c->state);
    return splitParts(crossing, beats, cutNotes);
}

juce::Result ProjectSession::clearAcross(const std::vector<juce::ValueTree>& tracks, double from, double to, bool cutNotes)
{
    if (auto result = splitAcross(tracks, { from, to }, cutNotes); result.failed()) return result;
    std::vector<juce::ValueTree> inside;
    for (auto* c : partsAcross(tracks, from, to)) inside.push_back(c->state);
    return deleteParts(inside);
}

juce::Result ProjectSession::splitRange(bool cutNotes)
{
    const auto selection = rangeSelection();
    if (!selection) return juce::Result::fail("Select a range first.");
    if (auto refused = rangeRefusal(selection->tracks); refused.failed()) return refused;
    return splitAcross(selection->tracks, { selection->start, selection->end }, cutNotes);
}

// One undo step that is rolled back, leaving no history, when any part of it fails.
juce::Result ProjectSession::inOneStep(const juce::String& name, const std::function<juce::Result()>& change)
{
    auto result = juce::Result::ok();
    runUndoStep(name, [&] { result = change(); return result.wasOk(); });
    return result;
}

juce::Result ProjectSession::deleteRange(bool cutNotes)
{
    const auto selection = rangeSelection();
    if (!selection || selection->cursor()) return juce::Result::fail("Select a range first.");
    if (auto refused = rangeRefusal(selection->tracks); refused.failed()) return refused;
    return inOneStep("Delete range", [&] { return clearAcross(selection->tracks, selection->start, selection->end, cutNotes); });
}

juce::Result ProjectSession::deleteRangeAndCloseGap(bool cutNotes)
{
    const auto selection = rangeSelection();
    if (!selection || selection->cursor()) return juce::Result::fail("Select a range first.");
    if (auto refused = rangeRefusal(selection->tracks); refused.failed()) return refused;
    const auto result = inOneStep("Delete range and close gap", [&]
    {
        if (auto cleared = clearAcross(selection->tracks, selection->start, selection->end, cutNotes); cleared.failed()) return cleared;
        shiftTime(selection->tracks, { selection->start, selection->length(), false });
        return juce::Result::ok();
    });
    // The time is gone: what is left is a cursor where it was.
    if (result.wasOk()) selectRange({ selection->tracks.front() }, selection->start, selection->start);
    return result;
}

juce::Result ProjectSession::duplicateRange(bool cutNotes)
{
    const auto selection = rangeSelection();
    if (!selection || selection->cursor()) return juce::Result::fail("Select a range first.");
    if (auto refused = rangeRefusal(selection->tracks); refused.failed()) return refused;
    const auto start = selection->start, end = selection->end, length = selection->length();
    double contentEnd = end;
    for (auto* c : partsAcross(selection->tracks, 0.0, std::numeric_limits<double>::max())) contentEnd = std::max(contentEnd, beatsOf(*edit, *c).second);
    if (!beatIsReachable(contentEnd + length)) return juce::Result::fail("The copy exceeds the project limit.");
    const auto result = inOneStep("Duplicate range", [&]
    {
        if (auto split = splitAcross(selection->tracks, { start, end }, cutNotes); split.failed()) return split;
        const auto originals = partsAcross(selection->tracks, start, end);
        shiftTime(selection->tracks, { end, length, true });
        for (auto* source : originals)
        {
            const auto at = beatsOf(*edit, *source).first + length;
            if (auto* audio = dynamic_cast<te::WaveAudioClip*>(source))
            {
                // D05: an audio copy keeps its real time; D87: and its ARA edits.
                const auto copied = te::ClipCopy::fromClipboardState(araCopyState(*audio), false).withNewItemID(*edit);
                auto* added = te::insertClipCopy(*dynamic_cast<te::ClipTrack*>(audio->getTrack()),
                    te::ClipCopy::fromClipboardState(copied.getState().createCopy(), copied.wasInLauncher()));
                if (added == nullptr) return juce::Result::fail("Could not duplicate the range.");
                const auto time = timeOf(*edit, at);
                added->setPosition({ { time, time + audio->getPosition().getLength() }, audio->getPosition().getOffset() });
                added->state.removeProperty(audioTakes::groupID, &edit->getUndoManager()); // D76
            }
            else if (copyClip(*source, at) == nullptr) return juce::Result::fail("Could not duplicate the range.");
        }
        reconcileCrossfades(); // D70
        reconcileAra();
        return juce::Result::ok();
    });
    if (result.wasOk()) selectRange(selection->tracks, end, end + length);
    return result;
}

// Removes or inserts time on the range tracks: their later parts and their automation move. Other tracks, the tempo,
// meter, markers, chords, transposition, arrangement blocks and locators stay.
void ProjectSession::shiftTime(const std::vector<juce::ValueTree>& tracks, const range::TimeEdit& time)
{
    auto& undo = edit->getUndoManager();
    auto& sequence = edit->tempoSequence;
    // Every part is wholly before or after the edit: the callers split what crossed it.
    const auto boundary = time.insert ? time.at : time.end();
    const auto delta = time.insert ? time.length : -time.length;
    for (auto* c : partsAcross(tracks, boundary, std::numeric_limits<double>::max()))
    {
        const auto [start, end] = beatsOf(*edit, *c);
        if (start < boundary - tick) continue;
        const auto position = c->getPosition();
        const auto moved = std::max(0.0, start + delta);
        const auto from = timeOf(*edit, moved);
        // D05: an audio part keeps its length in seconds, a MIDI part its length in beats.
        const auto to = dynamic_cast<te::WaveAudioClip*>(c) != nullptr ? from + position.getLength() : timeOf(*edit, moved + end - start);
        c->setPosition({ { from, to }, position.getOffset() });
    }
    for (auto* parameter : edit->getAllAutomatableParams(true))
    {
        auto* owner = parameter->getTrack();
        if (owner == nullptr || !parameter->hasAutomationPoints()
            || std::find(tracks.begin(), tracks.end(), owner->state) == tracks.end()) continue;
        auto& curve = parameter->getCurve();
        std::vector<range::CurvePoint> points;
        for (int i = 0; i < curve.getNumPoints(); ++i)
            points.push_back({ te::toBeats(curve.getPointPosition(i), sequence).inBeats(), curve.getPointValue(i), curve.getPointCurve(i) });
        const auto moved = range::curve(points, [&](double beat)
        { return curve.getValueAt(te::EditPosition(timeOf(*edit, beat)), parameter->getCurrentBaseValue()); }, time);
        if (moved == points) continue;
        curve.clear(&undo);
        for (const auto& point : moved) curve.addPoint(te::EditPosition(timeOf(*edit, point.beat)), point.value, point.bend, &undo);
    }
    reconcileCrossfades(); // D70
    reconcileAra();
    restoreSelection();
    modified = true;
}

AppClipboard::Range ProjectSession::captureRange(const std::vector<juce::ValueTree>& tracks, double start, double end, bool cutNotes) const
{
    AppClipboard::Range copied;
    copied.length = end - start;
    copied.tracks = static_cast<int>(tracks.size());
    copied.cutNotes = cutNotes;
    for (int index = 0; index < copied.tracks; ++index)
        for (auto* c : partsAcross({ tracks[static_cast<size_t>(index)] }, start, end))
        {
            const auto [partStart, partEnd] = beatsOf(*edit, *c);
            const auto a = std::max(start, partStart), b = std::min(end, partEnd);
            AppClipboard::RangePart part;
            part.track = index;
            if (auto* audio = dynamic_cast<te::WaveAudioClip*>(c))
            {
                part.audio = true;
                part.state = araCopyState(*audio).createCopy(); // D87
                part.file = projectPackage::resolve(mediaRoot(), audio->state[te::IDs::source].toString());
            }
            else if (auto* midi = dynamic_cast<te::MidiClip*>(c))
            {
                part.state = te::ClipCopy::fromClip(*midi).getState().createCopy();
                part.directions = directions::describe(*midi).changes;
            }
            else continue;
            part.offset = a - start;
            part.sourceLength = partEnd - partStart;
            part.from = a - partStart;
            part.to = b - partStart;
            part.fromSeconds = (timeOf(*edit, a) - timeOf(*edit, partStart)).inSeconds();
            part.seconds = (timeOf(*edit, b) - timeOf(*edit, a)).inSeconds();
            copied.parts.push_back(std::move(part));
        }
    return copied;
}

juce::Result ProjectSession::copyRange(bool cutNotes)
{
    const auto selection = rangeSelection();
    if (!selection || selection->cursor()) return juce::Result::fail("Select a range first.");
    auto copied = captureRange(selection->tracks, selection->start, selection->end, cutNotes);
    auto& clipboard = *host->clipboard;
    clipboard.part.reset();
    clipboard.partArticulations.reset();
    clipboard.timeline.reset();
    clipboard.range = std::move(copied);
    return juce::Result::ok();
}

bool ProjectSession::canPasteRange() const { return host->clipboard->range.has_value(); }

bool ProjectSession::pasteCrossesNotes(const std::vector<juce::ValueTree>& tracks, double at) const
{
    const auto& copied = host->clipboard->range;
    if (!copied || static_cast<int>(tracks.size()) < copied->tracks) return false;
    const std::vector<juce::ValueTree> destinations(tracks.begin(), tracks.begin() + copied->tracks);
    return splitCrossesNotes(identities(partsAcross(destinations, at, at + copied->length)), { at, at + copied->length });
}

juce::Result ProjectSession::placeRange(const AppClipboard::Range& copiedRange, const std::vector<juce::ValueTree>& destinations, double at, bool cutNotes)
{
    const auto* copied = &copiedRange;
    std::vector<te::ClipTrack*> targets;
    for (const auto& identity : destinations)
    {
        auto* track = resolveTrack(identity);
        if (track == nullptr || !trackRole::acceptsClips(trackRole::read(track->state)))
            return juce::Result::fail("Routing channels and the master cannot hold MIDI or audio parts.");
        targets.push_back(track);
    }
    // D111: another project gets its own copy of the media before anything changes here.
    std::vector<juce::String> references(copied->parts.size());
    for (size_t i = 0; i < copied->parts.size(); ++i)
    {
        const auto& part = copied->parts[i];
        if (!part.audio)
        {
            if (trackKind::isAudio(targets[static_cast<size_t>(part.track)]->state)) return juce::Result::fail(trackKind::midiPartRefusal);
            continue;
        }
        if (const auto* target = dynamic_cast<te::AudioTrack*>(targets[static_cast<size_t>(part.track)]); target != nullptr && linkedTrack::linkOf(*target))
            return juce::Result::fail(linkedAudioMessage); // D151
        references[i] = part.state[te::IDs::source].toString();
        if (projectPackage::resolve(mediaRoot(), references[i]) != part.file)
            if (auto adopted = adoptMediaFile(part.file, references[i]); adopted.failed()) return adopted;
    }
    if (auto cleared = clearAcross(destinations, at, at + copied->length, cutNotes); cleared.failed()) return cleared;
    // A MIDI window is cut out of a whole copy placed past the content, with the Scissors' own split.
    double scratch = at + copied->length;
    for (auto* c : partsAcross({}, 0.0, std::numeric_limits<double>::max())) scratch = std::max(scratch, beatsOf(*edit, *c).second);
    scratch = std::ceil(scratch) + 4.0;
    for (size_t i = 0; i < copied->parts.size(); ++i)
    {
        const auto& part = copied->parts[i];
        auto& track = *targets[static_cast<size_t>(part.track)];
        auto state = part.state.createCopy();
        if (part.audio) state.setProperty(te::IDs::source, references[i], nullptr);
        else { state.removeProperty(te::IDs::linkID, nullptr); state.removeProperty(te::IDs::groupID, nullptr); }
        const auto fresh = te::ClipCopy::fromClipboardState(state, false).withNewItemID(*edit);
        auto* added = te::insertClipCopy(track, te::ClipCopy::fromClipboardState(fresh.getState().createCopy(), fresh.wasInLauncher()));
        if (added == nullptr) return juce::Result::fail("Unable to paste the range.");
        const bool cutStart = part.from > tick, cutEnd = part.to < part.sourceLength - tick;
        if (part.audio)
        {
            const auto from = timeOf(*edit, at + part.offset);
            added->setPosition({ { from, from + te::TimeDuration::fromSeconds(part.seconds) },
                                 added->getPosition().offset + te::TimeDuration::fromSeconds(part.fromSeconds) });
            if (auto* audio = dynamic_cast<te::AudioClipBase*>(added))
            {
                // A cut edge takes the anti-click fade (D70), not the source's fade.
                if (cutStart) audio->setFadeIn({});
                if (cutEnd) audio->setFadeOut({});
            }
            added->state.removeProperty(audioTakes::groupID, &edit->getUndoManager()); // D76
            continue;
        }
        auto* midi = dynamic_cast<te::MidiClip*>(added);
        if (midi == nullptr) return juce::Result::fail("Unable to paste the range.");
        midi->setPosition({ { timeOf(*edit, scratch), timeOf(*edit, scratch + part.sourceLength) }, midi->getPosition().offset });
        if (!part.directions.empty()) directions::write(midi->state, part.directions, &edit->getUndoManager(), true);
        if (cutStart || cutEnd)
            if (auto split = splitParts({ midi->state }, { scratch + part.from, scratch + part.to }, copied->cutNotes); split.failed()) return split;
        te::Clip* window = nullptr;
        std::vector<te::Clip*> rest;
        for (auto* c : partsAcross({ track.state }, scratch, scratch + part.sourceLength))
            if (std::abs(beatsOf(*edit, *c).first - (scratch + part.from)) < 2.0 * tick) window = c;
            else rest.push_back(c);
        if (window == nullptr) return juce::Result::fail("Unable to paste the range.");
        for (auto* c : rest) c->removeFromParent();
        window->setPosition({ { timeOf(*edit, at + part.offset), timeOf(*edit, at + part.offset + part.to - part.from) },
                              window->getPosition().offset });
    }
    reconcileCrossfades(); // D70
    reconcileAra();
    restoreSelection();
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::pasteRange(const std::vector<juce::ValueTree>& tracks, double at, bool cutNotes)
{
    const auto& copied = host->clipboard->range;
    if (!copied) return juce::Result::fail("Copy a range first.");
    auto* first = tracks.empty() ? nullptr : resolveTrack(tracks.front());
    if (first == nullptr) return juce::Result::fail("Choose a track to paste on.");
    if (static_cast<int>(tracks.size()) < copied->tracks)
        return juce::Result::fail("The copy needs " + juce::String(copied->tracks) + " tracks; only " + juce::String(static_cast<int>(tracks.size()))
            + (tracks.size() == 1 ? " is" : " are") + " there from \"" + first->getName() + "\" down.");
    if (!beatIsReachable(at) || !beatIsReachable(at + copied->length)) return juce::Result::fail("The copy exceeds the project limit.");
    const std::vector<juce::ValueTree> destinations(tracks.begin(), tracks.begin() + copied->tracks);
    if (auto refused = rangeRefusal(destinations); refused.failed()) return refused;
    return inOneStep("Paste range", [&] { return placeRange(*copied, destinations, at, cutNotes); });
}
}
