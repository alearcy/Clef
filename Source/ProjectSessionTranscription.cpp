// D131: a transcription joins the document: under each audio track one MIDI track per instrument found, with one
// MIDI part per transcribed audio part at its position and length, all in one undo step. Message thread only.
#include "ProjectSession.h"
#include "ProjectSessionHelpers.h"

namespace composer
{
juce::Result ProjectSession::addTranscription(const std::vector<std::pair<juce::ValueTree, transcription::Result>>& transcribed)
{
    if (!edit) return juce::Result::fail("No composition is open.");
    if (isRecording()) return juce::Result::fail("Stop recording before adding the transcription.");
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
    if (sources.empty()) return juce::Result::fail("No notes were found. Nothing was added to the project.");

    stop();
    closeConductorPass();
    auto& undo = edit->getUndoManager();
    undo.beginNewTransaction("Transcribe to MIDI");
    const auto fail = [&](const juce::String& reason) { undo.undoCurrentTransactionOnly(); return juce::Result::fail(reason); };
    const auto beatAt = [this](double seconds)
    { return edit->tempoSequence.toBeats(te::TimePosition::fromSeconds(seconds)).inBeats(); };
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
                const auto local = [&](double seconds) { return juce::jlimit(0.0, length, beatAt(startSeconds + seconds) - start); };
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
    rangeSelected.reset();
    partSelection = added;
    clip = dynamic_cast<te::MidiClip*>(findPart(added.back()));
    if (clip) setActiveTrack(clip->getTrack()->state);
    modified = true;
    refreshMidiChase();
    updateLowLatency();
    scoreRollState.dynamicsShown = true; // view state, outside the history
    return juce::Result::ok();
}
}
