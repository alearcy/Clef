// D131: a transcription joins the document: under each audio track one MIDI track per instrument found, with one
// MIDI part per transcribed audio part at its position and length, all in one undo step. Message thread only.
// D139: optionally the tempo read from one of the parts replaces the map over its range, the parts move so its first
// downbeat lands on a bar line, and warp markers put its beats on the grid (Spec D139 › Tempo).
#include "ProjectSession.h"
#include "ProjectSessionHelpers.h"
#include "MeterMap.h"

namespace composer
{
namespace
{
// conductor::punch, keeping the points' own curves: the original map before `from`, `points`, then the original
// tempo from `end` on.
std::vector<conductor::Point> replaced(const std::vector<conductor::Point>& original, const std::vector<conductor::Point>& points, double end)
{
    std::vector<conductor::Point> map;
    for (const auto& p : original)
        if (p.beat < points.front().beat - 1e-9) map.push_back(p);
    map.insert(map.end(), points.begin(), points.end());
    const conductor::Point* containing = nullptr;
    for (const auto& p : original)
        if (p.beat <= end) containing = &p;
    if (end > points.back().beat + 1e-9 && (containing == nullptr || containing->beat < end))
        map.push_back({ end, conductor::bpmAt(original, end), containing ? containing->curve : 1.0f });
    for (const auto& p : original)
        if (p.beat >= end && p.beat > points.back().beat + 1e-9) map.push_back(p);
    return map;
}

// Piecewise linear through (0, 0), the pairs and (length, length): where a warped part plays a moment of its audio.
double warped(const std::vector<std::pair<double, double>>& pairs, double length, double seconds)
{
    auto x0 = 0.0, y0 = 0.0;
    for (const auto& [x, y] : pairs)
    {
        if (seconds < x) return y0 + (seconds - x0) * (y - y0) / std::max(1e-9, x - x0);
        x0 = x;
        y0 = y;
    }
    return y0 + (seconds - x0) * (length - y0) / std::max(1e-9, length - x0);
}
}

juce::Result ProjectSession::addTranscription(const std::vector<std::pair<juce::ValueTree, transcription::Result>>& transcribed,
                                              transcription::Writing& writing)
{
    if (!edit) return juce::Result::fail("No composition is open.");
    using Step = transcription::Writing::Step;
    auto& undo = edit->getUndoManager();
    // D139 Adjust: close or roll back the open preview.
    if (writing.step == Step::apply || writing.step == Step::cancel)
    {
        if (writing.previewOpen)
        {
            if (writing.step == Step::apply) undo.beginNewTransaction();
            else undo.undoCurrentTransactionOnly();
        }
        writing.previewOpen = false;
        return juce::Result::ok();
    }
    if (isRecording()) return juce::Result::fail("Stop recording before adding the transcription.");
    const auto preview = writing.step == Step::preview;
    auto settings = writing.settings;
    if (preview) settings.tempo.set = false; // Adjust keeps the tempo the transcription wrote
    writing.tracks.clear();
    writing.parts.clear();
    // Per source track, its parts in the given order.
    std::vector<std::pair<te::AudioTrack*, std::vector<std::pair<te::WaveAudioClip*, const transcription::Result*>>>> sources;
    for (const auto& [identity, result] : transcribed)
    {
        auto* wave = findAudioPart(identity);
        auto* track = wave ? dynamic_cast<te::AudioTrack*>(wave->getTrack()) : nullptr;
        if (!track) return juce::Result::fail("A transcribed audio part no longer exists.");
        if (result.notes.empty()) continue;
        auto found = std::find_if(sources.begin(), sources.end(), [&](const auto& source) { return source.first == track; });
        if (found == sources.end()) found = sources.insert(sources.end(), { track, {} });
        found->second.emplace_back(wave, &result);
    }
    if (sources.empty() && !preview) return juce::Result::fail("No notes were found. Nothing was added to the project.");

    stop();
    closeConductorPass();
    if (preview && writing.previewOpen) undo.undoCurrentTransactionOnly();
    writing.previewOpen = false;
    undo.beginNewTransaction(preview ? "Adjust Transcription" : "Transcribe to MIDI");
    const auto fail = [&](const juce::String& reason) { undo.undoCurrentTransactionOnly(); return juce::Result::fail(reason); };
    const auto beatAt = [this](double seconds)
    { return edit->tempoSequence.toBeats(te::TimePosition::fromSeconds(seconds)).inBeats(); };
    const auto timeAt = [this](double beat) { return edit->tempoSequence.toTime(te::BeatPosition::fromBeats(beat)).inSeconds(); };

    // D139: the tempo. Warped parts keep (their seconds, where they now play them) for the notes.
    std::map<te::WaveAudioClip*, std::vector<std::pair<double, double>>> warps;
    if (preview)
    {
        for (const auto& [identity, pairs] : writing.warps)
            if (auto* wave = findAudioPart(identity)) warps[wave] = pairs;
        if (const auto result = deleteTracksInTransaction(writing.replace, true); result.failed()) return fail(result.getErrorMessage());
    }
    if (settings.tempo.set)
    {
        const auto& tempo = settings.tempo;
        juce::StringArray notes;
        int source = tempo.source >= 0 && tempo.source < static_cast<int>(transcribed.size()) ? tempo.source : -1;
        if (source < 0)
            for (size_t i = 0; i < transcribed.size(); ++i)
                if (transcribed[i].second.beats.times.size() >= 8
                    && (source < 0 || transcribed[i].second.beats.strength > transcribed[static_cast<size_t>(source)].second.beats.strength))
                    source = static_cast<int>(i);
        const auto* beats = source >= 0 ? &transcribed[static_cast<size_t>(source)].second.beats : nullptr;
        std::vector<double> fromDownbeat;
        if (beats != nullptr)
            for (size_t k = static_cast<size_t>(beats->downbeat); k < beats->times.size(); ++k)
                fromDownbeat.push_back(beats->times[k] - beats->times[static_cast<size_t>(beats->downbeat)]);
        const auto quarter = 4.0 / tempo.denominator;
        const auto fit = tempoAnalysis::fit(fromDownbeat, tempo.mode, tempo.roundWhole, tempo.numerator, quarter);
        auto* sourceWave = source >= 0 ? findAudioPart(transcribed[static_cast<size_t>(source)].first) : nullptr;
        if (fit.points.empty() || sourceWave == nullptr) notes.add("No steady beat was found: the tempo is unchanged.");
        else
        {
            // The bar line nearest the fitted downbeat, at or after the part's start.
            const auto partStart = sourceWave->getPosition().getStart().inSeconds();
            const auto downbeat = partStart + beats->times[static_cast<size_t>(beats->downbeat)] + fit.offset;
            const auto around = beatAt(downbeat);
            double bar = -1;
            for (const auto& b : meter::barsBetween(timeSignatures(), std::max(0.0, around - 64), around + 64))
                if (timeAt(b.start) >= partStart - 1e-6 && (bar < 0 || std::abs(timeAt(b.start) - downbeat) < std::abs(timeAt(bar) - downbeat)))
                    bar = b.start;
            if (bar < 0) return fail("No bar line follows the part's start.");
            const auto move = timeAt(bar) - downbeat;
            std::vector<te::WaveAudioClip*> waves;
            for (const auto& [identity, result] : transcribed)
                if (auto* wave = findAudioPart(identity); wave && std::find(waves.begin(), waves.end(), wave) == waves.end()) waves.push_back(wave);
            for (auto* wave : waves)
                if (wave->getPosition().getStart().inSeconds() + move < -1e-9) return fail("A part would move before the start of the project.");
            for (auto* wave : waves)
                wave->setStart(te::TimePosition::fromSeconds(std::max(0.0, wave->getPosition().getStart().inSeconds() + move)), false, true);
            auto points = fit.points;
            for (auto& p : points) p.beat += bar;
            writeTempoMap(replaced(tempoPoints(), points, bar + (static_cast<double>(fromDownbeat.size()) - 1) * quarter));
            if (tempo.mode != tempoAnalysis::Mode::follow && tempo.warp)
            {
                std::vector<juce::ValueTree> identities;
                for (auto* wave : waves) identities.push_back(wave->state);
                if (const auto refusal = audioQuantiseRefusal(identities); refusal.isNotEmpty()) notes.add("Not warped: " + refusal);
                else
                    for (auto* wave : waves)
                    {
                        const auto start = wave->getPosition().getStart().inSeconds(), length = wave->getPosition().getLength().inSeconds();
                        std::vector<audioQuantise::Marker> markers;
                        std::vector<std::pair<double, double>> pairs;
                        for (size_t k = 0; k < fromDownbeat.size(); ++k)
                        {
                            const auto heard = timeAt(bar) - fit.offset + fromDownbeat[k] - start, placed = timeAt(bar + static_cast<double>(k) * quarter) - start;
                            if (heard <= 0 || placed <= 0 || heard >= length || placed >= length) continue;
                            if (!pairs.empty() && (heard <= pairs.back().first + 1e-3 || placed <= pairs.back().second + 1e-3)) continue;
                            markers.push_back({ sourceSecondsOf(wave->state, heard), warpSecondsAt(wave->state, placed), audioQuantise::MarkerKind::guided });
                            pairs.push_back({ heard, placed });
                        }
                        writeWarp(*wave, markers);
                        warps[wave] = pairs;
                    }
            }
            if (std::abs(move) >= 0.005)
                notes.add(juce::String::fromUTF8("The audio moved ") + juce::String(std::abs(move), 2) + (move > 0 ? " s later" : " s earlier")
                          + " to put the first downbeat on bar " + juce::String(meter::barsBetween(timeSignatures(), bar, bar + 1e-6).front().number) + ".");
            if (!fit.roundingNote.empty()) notes.add(fit.roundingNote + ".");
            notes.insert(0, juce::String::fromUTF8(tempoAnalysis::summary(fit, tempo.mode, tempo.numerator, tempo.denominator,
                                                                           beats->times[static_cast<size_t>(beats->downbeat)]).c_str()) + ".");
        }
        writing.tempoSummary = notes.joinIntoString(" ");
    }
    std::vector<juce::ValueTree> added;
    for (const auto& [sourceTrack, parts] : sources)
    {
        std::set<int> instruments;
        for (const auto& [wave, result] : parts)
            for (const auto& note : result->notes) instruments.insert(note.instrument);
        te::AudioTrack* previous = sourceTrack;
        for (const auto instrument : instruments)
        {
            const auto name = transcription::instrumentName(instrument);
            auto* destination = insertChannel(name, TrackRole::hybrid, {}, TrackKind::midi);
            if (!destination) return fail("Unable to create the track.");
            edit->moveTrack(destination, te::TrackInsertPoint(*previous, false));
            if (const auto folder = sourceTrack->state[trackFolder::trackProperty].toString(); folder.isNotEmpty())
                destination->state.setProperty(trackFolder::trackProperty, folder, &undo);
            reconcileRouting();
            previous = destination;
            writing.tracks.push_back(destination->state);
            for (const auto& [wave, result] : parts)
            {
                if (std::none_of(result->notes.begin(), result->notes.end(),
                                 [&](const auto& note) { return note.instrument == instrument; })) continue;
                const auto position = wave->getPosition();
                const auto startSeconds = position.getStart().inSeconds();
                const auto start = beatAt(startSeconds);
                const auto length = beatAt(position.getEnd().inSeconds()) - start;
                if (!validPartRange(*edit, start, length)) return fail("The part exceeds the engine's time limit.");
                auto part = te::insertMIDIClip(*destination, name, position.time);
                if (!part) return fail("Could not create a MIDI part.");
                auto& sequence = part->getSequence();
                const auto found = warps.find(wave);
                const auto partLength = position.getLength().inSeconds();
                const auto local = [&](double seconds)
                {
                    const auto played = found == warps.end() ? seconds : warped(found->second, partLength, seconds);
                    return juce::jlimit(0.0, length, beatAt(startSeconds + played) - start);
                };
                for (const auto& note : result->notes)
                {
                    if (note.instrument != instrument) continue;
                    const auto from = local(note.onset), to = local(note.offset);
                    if (to - from < 1.0e-3) continue; // starts past the part's end
                    sequence.addNote(note.pitch, te::BeatPosition::fromBeats(from), te::BeatDuration::fromBeats(to - from),
                                     juce::jlimit(1, 127, note.velocity), 0, &undo);
                }
                // The audio's level as notation dynamics, shared by the instruments of one part; marks closer than a beat
                // are merged.
                std::vector<transcription::Dynamic> inBeats;
                for (const auto& dynamic : result->dynamics)
                {
                    const auto from = local(dynamic.time);
                    if (from >= length) continue;
                    const auto span = dynamic.hairpin() ? local(dynamic.time + dynamic.length) - from : 0.0;
                    if (dynamic.hairpin() && span < 1.0e-3) continue;
                    inBeats.push_back({ from, span, dynamic.value });
                }
                std::vector<dynamics::Mark> marks;
                for (const auto& dynamic : transcription::merged(inBeats, 1.0))
                    marks.push_back({ dynamic.time, dynamic.length, dynamic.value });
                dynamics::write(part->state, marks, &undo);
                added.push_back(part->state);
            }
        }
    }
    if (!preview)
    {
        writing.warps.clear();
        for (const auto& [wave, pairs] : warps) writing.warps.push_back({ wave->state, pairs });
    }
    writing.parts = added;
    if (preview) writing.previewOpen = true;
    rangeSelected.reset();
    partSelection = added;
    clip = added.empty() ? nullptr : dynamic_cast<te::MidiClip*>(findPart(added.back()));
    if (clip) setActiveTrack(clip->getTrack()->state);
    modified = true;
    refreshMidiChase();
    updateLowLatency();
    scoreRollState.dynamicsShown = true; // view state, outside the history
    return juce::Result::ok();
}
}
