#include "ProjectSession.h"
#include "ProjectSessionHelpers.h"

namespace composer::midiFile
{
bool isMidiFile(const juce::File& file) { return file.hasFileExtension("mid;midi"); }

juce::String overlapNotice(int overlaps)
{
    if (overlaps <= 0) return {};
    return " " + juce::String(overlaps) + (overlaps == 1 ? " overlapping or empty note was adjusted." : " overlapping or empty notes were adjusted.");
}

double Content::endBeat() const
{
    double end = 0;
    for (const auto& part : parts) end = std::max(end, part.events.getEndTime());
    return end;
}

juce::Result read(const juce::File& file, Content& content)
{
    content = {};
    content.name = file.getFileNameWithoutExtension();
    if (!file.existsAsFile() || file.getSize() > 64 * 1024 * 1024)
        return juce::Result::fail("MIDI file missing or larger than 64 MB.");
    juce::FileInputStream input(file);
    juce::MidiFile midi;
    int type = 0;
    if (!input.openedOk() || !midi.readFrom(input, false, &type) || type == 2 || midi.getTimeFormat() <= 0)
        return juce::Result::fail("Import MIDI format 0 or 1 with PPQ timing; SMPTE and format 2 are not supported.");
    // JUCE decodes channel messages without enforcing their 7-bit data-byte range.
    for (int track = 0; track < midi.getNumTracks(); ++track)
        for (const auto* event : *midi.getTrack(track))
        {
            const auto& message = event->message;
            const auto* bytes = message.getRawData();
            if (bytes[0] >= 0x80 && bytes[0] < 0xf0)
                for (int i = 1; i < message.getRawDataSize(); ++i)
                    if (bytes[i] > 127) return juce::Result::fail("Invalid MIDI data byte: expected a value from 0 to 127.");
        }
    const double ppq = midi.getTimeFormat();
    juce::MidiMessageSequence tempos;
    midi.findAllTempoEvents(tempos);
    for (int i = 0; i < tempos.getNumEvents(); ++i)
    {
        const auto& message = tempos.getEventPointer(i)->message;
        const double bpm = 60.0 / message.getTempoSecondsPerQuarterNote();
        if (!std::isfinite(bpm) || bpm < te::TempoSetting::minBPM || bpm > te::TempoSetting::maxBPM)
            return juce::Result::fail("MIDI tempo outside the supported 20-300 BPM range.");
        const auto beat = message.getTimeStamp() / ppq;
        if (!content.tempo.empty() && std::abs(content.tempo.back().beat - beat) < 1.0e-9) content.tempo.back().bpm = bpm;
        else content.tempo.push_back({ beat, bpm, 1.0f });
    }
    if (!content.tempo.empty() && content.tempo.front().beat > 1.0e-9)
        content.tempo.insert(content.tempo.begin(), { 0.0, 120.0, 1.0f });
    // D43: any meter and any sequence of meter changes is accepted.
    juce::MidiMessageSequence signatures;
    midi.findAllTimeSigEvents(signatures);
    auto& meters = content.meters;
    for (int i = 0; i < signatures.getNumEvents(); ++i)
    {
        int numerator = 0, denominator = 0;
        signatures.getEventPointer(i)->message.getTimeSignatureInfo(numerator, denominator);
        if (!meter::isValid(numerator, denominator))
            return juce::Result::fail("A MIDI time signature is outside 1-64 over 1, 2, 4, 8, 16 or 32.");
        const auto beat = signatures.getEventPointer(i)->message.getTimeStamp() / ppq;
        if (!std::isfinite(beat) || beat < 0 || beat > 1000000.0)
            return juce::Result::fail("A MIDI time signature is placed outside the project.");
        // A later event at the same beat replaces the earlier one, exactly as a MIDI player would read it.
        const auto snapped = std::round(beat);
        if (!meters.empty() && std::abs(snapped - meters.back().startBeat) < 1.0e-9)
            meters.back() = { snapped, numerator, denominator };
        else
            meters.push_back({ snapped, numerator, denominator });
    }
    std::stable_sort(meters.begin(), meters.end(), [](const meter::Change& a, const meter::Change& b)
    { return a.startBeat < b.startBeat; });
    if (!meters.empty() && meters.front().startBeat > 1.0e-9)
        meters.insert(meters.begin(), { 0, 4, 4 });
    // D45: Marker and Cue point meta events from every track become point markers.
    for (int i = 0; i < midi.getNumTracks(); ++i)
        for (const auto* event : *midi.getTrack(i))
            if (const auto& message = event->message; message.isMetaEvent() && (message.getMetaEventType() == 6 || message.getMetaEventType() == 7))
            {
                const auto beat = message.getTimeStamp() / ppq;
                if (!std::isfinite(beat) || beat < 0 || beat > 1000000.0)
                    return juce::Result::fail("A MIDI marker is placed outside the project.");
                content.markers.push_back({ beat, message.getTextFromTextMetaEvent().trim() });
            }
    for (int i = 0; i < midi.getNumTracks(); ++i)
    {
        const auto& source = *midi.getTrack(i);
        juce::String name = "Track " + juce::String(i + 1);
        for (int e = 0; e < source.getNumEvents(); ++e)
            if (source.getEventPointer(e)->message.isTrackNameEvent())
                name = source.getEventPointer(e)->message.getTextFromTextMetaEvent();
        for (int channel = 1; channel <= 16; ++channel)
        {
            juce::MidiMessageSequence sequence;
            source.extractMidiChannelMessages(channel, sequence, false);
            if (channel == 1) source.extractSysExMessages(sequence);
            if (sequence.getNumEvents() == 0) continue;
            sequence.sort();
            // One pitch sounds once per channel: a note ends where the next one on its pitch starts, the last
            // of them holds until the last note-off, and two that start together are one note.
            juce::MidiMessageSequence separated;
            std::array<int, 128> held {};
            std::array<double, 128> since {};
            // Zero-length notes are skipped. JUCE usually orders the note-off first at one time, so it arrives with
            // nothing held, then the note on; where another note starts there it can leave the on first.
            std::array<double, 128> strayAt {};
            std::array<int, 128> strays {}; // offs at strayAt still waiting for their note on
            for (int e = 0; e < sequence.getNumEvents(); ++e)
            {
                const auto& message = sequence.getEventPointer(e)->message;
                if (message.isNoteOn())
                {
                    const auto pitch = static_cast<size_t>(message.getNoteNumber());
                    if (strays[pitch] > 0 && strayAt[pitch] == message.getTimeStamp())
                    {
                        --strays[pitch];
                        ++content.overlaps;
                        continue;
                    }
                    if (held[pitch]++ > 0)
                    {
                        ++content.overlaps;
                        if (message.getTimeStamp() <= since[pitch]) continue;
                        auto off = juce::MidiMessage::noteOff(channel, message.getNoteNumber());
                        off.setTimeStamp(message.getTimeStamp());
                        separated.addEvent(off);
                    }
                    since[pitch] = message.getTimeStamp();
                }
                else if (message.isNoteOff())
                {
                    const auto pitch = static_cast<size_t>(message.getNoteNumber());
                    auto& count = held[pitch];
                    if (count == 0)
                    {
                        if (strayAt[pitch] != message.getTimeStamp()) strays[pitch] = 0;
                        strayAt[pitch] = message.getTimeStamp();
                        ++strays[pitch];
                        continue;
                    }
                    if (--count > 0) continue;
                }
                separated.addEvent(message);
            }
            if (std::any_of(held.begin(), held.end(), [](int count) { return count > 0; }))
                return juce::Result::fail("The MIDI file has notes without a note-off.");
            sequence.swapWith(separated);
            sequence.updateMatchedPairs();
            for (int e = sequence.getNumEvents(); --e >= 0;)
            {
                const auto* event = sequence.getEventPointer(e);
                if (!event->message.isNoteOn() || !event->noteOffObject
                    || event->noteOffObject->message.getTimeStamp() > event->message.getTimeStamp()) continue;
                sequence.deleteEvent(e, true);
                ++content.overlaps;
            }
            if (sequence.getNumEvents() == 0) continue;
            sequence.updateMatchedPairs();
            for (int e = 0; e < sequence.getNumEvents(); ++e)
            {
                auto* event = sequence.getEventPointer(e);
                const auto time = event->message.getTimeStamp() / ppq;
                if (!std::isfinite(time) || time < 0 || time > 1000000)
                    return juce::Result::fail("MIDI position outside the project limits.");
                if (event->message.isNoteOn() && !event->noteOffObject)
                    return juce::Result::fail("The MIDI file has notes without a note-off.");
                event->message.setTimeStamp(time);
            }
            // Match again after converting all event timestamps to beats.
            sequence.updateMatchedPairs();
            content.parts.push_back({ name, channel, std::move(sequence) });
        }
    }
    if (content.parts.empty()) return juce::Result::fail("The file has no importable MIDI events.");
    return juce::Result::ok();
}
}

namespace composer
{
// D119: the files' parts join the open document in one undo step.
juce::Result ProjectSession::importMidiParts(const std::vector<midiFile::Content>& files, const juce::ValueTree& track,
                                             double startBeat, const MidiImportChoice& choice)
{
    if (!edit) return juce::Result::fail("No composition is open.");
    if (files.empty()) return juce::Result::fail("Choose MIDI files to import.");
    if (isRecording()) return juce::Result::fail("Stop recording before importing.");
    if (!std::isfinite(startBeat) || startBeat < 0 || !beatIsReachable(startBeat))
        return juce::Result::fail("Invalid import position.");
    te::AudioTrack* target = nullptr;
    if (track.isValid())
    {
        target = resolveTrack(track);
        if (!target) return juce::Result::fail("Track no longer exists.");
        if (trackFrozen(track)) return juce::Result::fail(frozenMessage); // D81
        if (!trackRole::acceptsClips(trackRole::read(target->state)))
            return juce::Result::fail("Routing channels and the master cannot hold MIDI or audio parts.");
        if (trackKind::isAudio(target->state)) return juce::Result::fail(trackKind::midiPartRefusal);
    }
    for (const auto& file : files)
    {
        double end = file.endBeat();
        for (const auto& [beat, name] : file.markers) end = std::max(end, beat);
        if (!beatIsReachable(startBeat + end + 256.0)) return juce::Result::fail("The MIDI length exceeds the engine's time limit.");
    }
    if (choice.meters && !startsBar(startBeat))
        return juce::Result::fail("Time signatures import only at the start of a bar.");
    // The span a map replaces: the file it comes from, to the end of its last bar.
    const auto spanOf = [](const midiFile::Content& file)
    {
        const auto meters = file.meters.empty() ? std::vector<meter::Change> { { 0, 4, 4 } } : file.meters;
        double length = meter::barLength(meters.front());
        for (const auto& bar : meter::barsBetween(meters, 0, file.endBeat() + 1.0e-9)) length = bar.start + bar.length;
        return length;
    };
    stop();
    closeConductorPass();
    auto& undo = edit->getUndoManager();
    undo.beginNewTransaction("Import MIDI");
    const auto fail = [&](const juce::String& reason) { undo.undoCurrentTransactionOnly(); return juce::Result::fail(reason); };
    // The maps first: parts are placed against the final ones.
    if (choice.tempo)
        for (const auto& file : files)
        {
            if (file.tempo.empty()) continue;
            const auto before = tempoPoints();
            const auto map = range::tempoSlot(before, file.tempo, before, startBeat, spanOf(file));
            if (map != before) writeTempoMap(map);
            break;
        }
    if (choice.meters)
        for (const auto& file : files)
        {
            if (file.meters.empty()) continue;
            const auto before = timeSignatures();
            const auto* held = meter::changeAt(before, startBeat);
            const auto map = range::barLines(range::slot<meter::Change>(before, &meter::Change::startBeat, file.meters,
                { startBeat, held != nullptr ? held->numerator : 4, held != nullptr ? held->denominator : 4 }, startBeat, spanOf(file),
                [](const meter::Change& a, const meter::Change& b) { return a.numerator == b.numerator && a.denominator == b.denominator; },
                [](meter::Change&) {}), startBeat);
            if (!writeTimeSignatures(map)) return fail("Could not create the bar from the MIDI file.");
            break;
        }
    te::AudioTrack* previous = target;
    te::MidiClip::Ptr last;
    for (const auto& file : files)
        for (const auto& source : file.parts)
        {
            auto* destination = !last && target ? target : nullptr;
            if (!destination)
            {
                destination = insertChannel(source.name + " | ch " + juce::String(source.channel), TrackRole::hybrid, {}, TrackKind::midi);
                if (!destination) return fail("Unable to create the track.");
                if (previous)
                {
                    edit->moveTrack(destination, te::TrackInsertPoint(*previous, false));
                    if (const auto folderID = previous->state[trackFolder::trackProperty].toString(); folderID.isNotEmpty())
                        destination->state.setProperty(trackFolder::trackProperty, folderID, &undo);
                }
                reconcileRouting();
            }
            const auto end = startBeat + source.events.getEndTime();
            double length = 0;
            for (const auto& bar : barsInRange(startBeat, end + 1.0e-9)) length = bar.start + bar.length - startBeat;
            if (length <= 0 || !validPartRange(*edit, startBeat, length)) return fail("The MIDI length exceeds the engine's time limit.");
            auto part = te::insertMIDIClip(*destination, source.name, edit->tempoSequence.toTime(
                te::BeatRange { te::BeatPosition::fromBeats(startBeat), te::BeatPosition::fromBeats(startBeat + length) }));
            if (!part) return fail("Could not create a part from the MIDI file.");
            part->getSequence().setMidiChannel(te::MidiChannel(static_cast<uint8_t>(source.channel)));
            part->getSequence().importMidiSequence(source.events, nullptr, te::TimePosition(), &undo);
            for (auto* note : part->getSequence().getNotes())
                if (const auto result = validate({ note->getStartBeat().inBeats(), note->getLengthBeats().inBeats(),
                                                   note->getNoteNumber(), note->getVelocity() }, length); result.failed())
                    return fail(result.getErrorMessage());
            previous = destination;
            last = part;
        }
    if (choice.markers)
        for (const auto& file : files)
        {
            if (file.markers.empty()) continue;
            const auto lane = appendMarkerLane(file.name.isNotEmpty() ? file.name : "Markers");
            for (const auto& [beat, name] : file.markers)
            {
                marker::Marker added;
                added.lane = lane;
                added.name = name.isNotEmpty() ? name : "Marker " + juce::String(marker::firstFreeId(markers()));
                if (!placeMarker(added, startBeat + beat, startBeat + beat)) return fail("The marker could not be created.");
            }
        }
    rangeSelected.reset();
    partSelection = { last->state };
    clip = last.get();
    setActiveTrack(last->getTrack()->state);
    modified = true;
    refreshMidiChase();
    updateLowLatency();
    return juce::Result::ok();
}

bool ProjectSession::startsBar(double beat) const
{
    const auto bars = barsInRange(beat, beat + 1.0e-6);
    return !bars.empty() && std::abs(bars.front().start - beat) < 1.0e-6;
}
}
