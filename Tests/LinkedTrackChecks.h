#pragma once
#include "LinkedTracks.h"
// D151: linked MIDI tracks. The synthetic instrument writes down every message it receives and plays each held note of
// each channel as its own tone, so a linked track can be compared with the same notes on the instrument track, both as
// messages and as sound. Included after InstrumentOutputChecks.h, whose render helpers it reuses.

namespace
{
// Plays channels 1 to 8 on its first output and 9 to 16 on the second.
struct ChannelInstrument : composer::MultiOutputInstrument
{
    struct Event { juce::int64 at; juce::MidiMessage message; };
    static inline std::vector<Event> events;
    static inline ChannelInstrument* last = nullptr;
    explicit ChannelInstrument(int id = 0xD15A)
        : MultiOutputInstrument("D151 " + juce::String::toHexString(id), id, { { "Main" }, { "Upper" } }) { events.reserve(65536); last = this; }
    ~ChannelInstrument() override { if (last == this) last = nullptr; }
    void prepareToPlay(double rate, int size) override { MultiOutputInstrument::prepareToPlay(rate, size); silence(); }
    void silence() { clock = 0; for (auto& v : voices) v = -1; }
    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
    {
        audio.clear();
        int from = 0;
        for (const auto event : midi)
        {
            play(audio, from, event.samplePosition);
            from = event.samplePosition;
            const auto message = event.getMessage();
            if (events.size() < events.capacity()) events.push_back({ clock + event.samplePosition, message });
            if (message.isNoteOn()) voices[slot(message)] = 0;
            else if (message.isNoteOff()) voices[slot(message)] = -1;
            else if (message.isAllNotesOff()) for (int n = 0; n < 128; ++n) voices[static_cast<size_t>((message.getChannel() - 1) * 128 + n)] = -1;
        }
        play(audio, from, audio.getNumSamples());
        clock += audio.getNumSamples();
    }
    static size_t slot(const juce::MidiMessage& m) { return static_cast<size_t>((m.getChannel() - 1) * 128 + m.getNoteNumber()); }
    int held() const { return static_cast<int>(std::count_if(voices.begin(), voices.end(), [](auto v) { return v >= 0; })); }
    bool holds(int channel, int pitch) const { return voices[static_cast<size_t>((channel - 1) * 128 + pitch)] >= 0; }
private:
    void play(juce::AudioBuffer<float>& audio, int from, int to)
    {
        for (size_t v = 0; v < voices.size(); ++v)
        {
            if (voices[v] < 0) continue;
            const int channel = static_cast<int>(v / 128), pitch = static_cast<int>(v % 128), pair = channel < 8 ? 0 : 2;
            const auto step = juce::MathConstants<double>::twoPi * juce::MidiMessage::getMidiNoteInHertz(pitch) * (1.0 + 0.03 * channel) / sampleRate;
            for (int i = from; i < to; ++i, ++voices[v])
                for (int c = pair; c < std::min(pair + 2, audio.getNumChannels()); ++c)
                    audio.addSample(c, i, 0.05f * static_cast<float>(std::sin(step * static_cast<double>(voices[v]))));
        }
    }
    std::array<juce::int64, 2048> voices {};
    juce::int64 clock = 0;
};

struct LinkedScene
{
    te::Edit& edit;
    double rate = 48000;
    te::AudioTrack& track(const juce::ValueTree& identity) const
    {
        for (auto* t : te::getAudioTracks(edit)) if (t->state == identity) return *t;
        check(false, "D151 a track of the scene");
        throw std::runtime_error("track");
    }
    struct Note { double start, length; int pitch; };
    te::MidiClip::Ptr part(const juce::ValueTree& identity, int channel, const std::vector<Note>& notes, double from = 0, double to = 4) const
    {
        auto clip = track(identity).insertMIDIClip({ te::TimePosition::fromSeconds(from), te::TimePosition::fromSeconds(to) }, nullptr);
        clip->setMidiChannel(te::MidiChannel(channel));
        for (const auto& n : notes)
        {
            const auto start = edit.tempoSequence.toBeats(te::TimePosition::fromSeconds(n.start)), end = edit.tempoSequence.toBeats(te::TimePosition::fromSeconds(n.start + n.length));
            clip->getSequence().addNote(n.pitch, start - toDuration(clip->getStartBeat()), end - start, 100, 0, nullptr);
        }
        return clip;
    }
    // "0.500 on 3 60" for every message of one render, in seconds.
    juce::StringArray messages() const
    {
        juce::StringArray result;
        for (const auto& e : ChannelInstrument::events)
        {
            const auto& m = e.message;
            const auto what = m.isNoteOn() ? "on" : m.isNoteOff() ? "off" : m.isController() ? "cc" : "other";
            result.add(juce::String(static_cast<double>(e.at) / rate, 3) + " " + what + " " + juce::String(m.getChannel()) + " "
                       + juce::String(m.isController() ? m.getControllerNumber() * 1000 + m.getControllerValue() : m.getNoteNumber()));
        }
        return result;
    }
    juce::StringArray notesPlayed() const
    {
        auto all = messages();
        for (int i = all.size(); --i >= 0;) if (!all[i].contains(" on ") && !all[i].contains(" off ")) all.remove(i);
        // Messages at one time have no order that matters across channels.
        all.sort(false);
        return all;
    }
    juce::AudioBuffer<float> play(double seconds = 4.0) const
    {
        edit.getTransport().freePlaybackContext();
        if (ChannelInstrument::last != nullptr) ChannelInstrument::last->silence();
        ChannelInstrument::events.clear();
        return renderBuffer(edit, rate, 512, seconds);
    }
};
void sameNotes(const juce::StringArray& heard, const juce::StringArray& wanted, const char* what)
{
    check(heard == wanted, ("D151 " + juce::String(what) + ": heard [" + heard.joinIntoString(", ") + "], wanted [" + wanted.joinIntoString(", ") + "]").toRawUTF8());
}
}

void checkLinkedTracks()
{
    using Session = composer::ProjectSession;
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("D151-" + juce::Uuid().toString());
    folder.createDirectory();
    Session session(folder.getChildFile("Settings"));
    auto& engine = *te::Engine::getEngines()[0];
    engine.getPluginManager().createPluginInstance = [](const juce::PluginDescription& d, double, int, juce::String&) -> std::unique_ptr<juce::AudioPluginInstance>
    { return std::make_unique<ChannelInstrument>(d.uniqueId); };
    juce::PluginDescription description;
    ChannelInstrument().fillInPluginDescription(description);
    for (const auto& p : partsOn(session, 0)) check(session.deleteParts({ p }).wasOk(), "D151 a clean track");
    LinkedScene scene { freezeEdit() };
    auto& edit = scene.edit;
    const auto strings = session.trackIdentity(0);
    check(session.selectTrack(0) && session.loadInstrument(description).wasOk(), "D151 load");
    std::vector<juce::ValueTree> made;
    Session::NewTracks two;
    two.count = 2;
    check(session.addTracks(two, &made).wasOk() && made.size() == 2, "D151 two MIDI tracks");
    const auto violas = made[0], cellos = made[1];

    const std::vector<LinkedScene::Note> own { { 0.25, 1.0, 60 }, { 1.5, 0.5, 62 } }, high { { 0.5, 1.0, 67 }, { 2.0, 1.0, 69 } }, low { { 0.25, 2.5, 48 } };
    scene.part(strings, 1, own);
    // The reference: everything on the instrument track.
    const auto a = scene.part(strings, 3, high), b = scene.part(strings, 12, low);
    const auto reference = scene.play();
    const auto wanted = scene.notesPlayed();
    check(wanted.size() == 10 && reference.getMagnitude(0, 0, 1000 * 48) > 0.05f, "D151 the reference plays");
    a->removeFromParent(); b->removeFromParent();
    scene.part(violas, 1, high); scene.part(cellos, 5, low);

    const auto instrumentID = [&] { return composer::linkedTrack::instrumentsOf(scene.track(strings)).front()->itemID.toString(); };
    check(scene.play().getMagnitude(0, 0, 192000) > 0 && scene.notesPlayed().size() == 4, "D151 nothing is linked yet");
    check(session.linkTrack(violas, strings, instrumentID(), 3).wasOk() && session.linkTrack(cellos, strings, instrumentID(), 12).wasOk(), "D151 link two tracks");
    const auto linked = scene.play();
    sameNotes(scene.notesPlayed(), wanted, "bare instrument");
    const auto db = residualDb(reference, linked, 0, 192000);
    check(db < -120.0, ("D151 two linked tracks sound as the instrument track: " + juce::String(db, 1) + " dB").toRawUTF8());

    // The global transposition (D78) reaches every track once.
    check(session.addTransposition(0, 2).wasOk(), "D151 transpose");
    scene.play();
    {
        auto moved = wanted;
        for (auto& line : moved) line = line.upToLastOccurrenceOf(" ", true, false) + juce::String(line.fromLastOccurrenceOf(" ", false, false).getIntValue() + 2);
        moved.sort(false);
        sameNotes(scene.notesPlayed(), moved, "transposed once");
    }
    check(session.undo(), "D151 undo the transposition");

    // Two tracks holding one pitch on one channel: it ends with the last of them.
    check(session.setLinkedChannel(cellos, 3).wasOk(), "D151 a channel already taken");
    const auto shared = scene.part(cellos, 1, { { 1.0, 2.0, 67 } }); // over the violas' 67, from 0.5 to 1.5
    scene.play();
    {
        int offs = 0;
        for (const auto& line : scene.messages()) if (line.endsWith(" off 3 67")) { ++offs; check(line.startsWith("3.000"), ("D151 the shared pitch ends with its last owner: " + line).toRawUTF8()); }
        check(offs == 1, "D151 one release of a shared pitch");
    }
    shared->removeFromParent();
    check(session.setLinkedChannel(cellos, 12).wasOk(), "D151 back to its own channel");

    // In a rack, past the MIDI nodes of the instrument track.
    check(session.wrapInstrumentInRack(strings).wasOk(), "D151 wrap");
    sameNotes((scene.play(), scene.notesPlayed()), wanted, "instrument in a rack");
    const auto rack = session.instrumentRack(strings);
    check(session.addRackNode(rack, composer::rackNode::transposeType, { 0.3f, 0.5f }).wasOk(), "D151 a transpose node");
    {
        const auto model = *session.rack(rack);
        juce::String node, instrument;
        for (const auto& n : model.nodes) { if (n.type == composer::rackNode::transposeType) node = n.id; if (n.plugin) instrument = n.id; }
        check(session.disconnectRack(rack, { { Session::rackInput, 0, instrument, 0, true } }).wasOk()
              && session.connectRack(rack, { Session::rackInput, 0, node, 0 }).wasOk() && session.connectRack(rack, { node, 0, instrument, 0 }).wasOk()
              && session.setRackNodeValue(rack, node, "semitones", 12).wasOk(), "D151 only the instrument track goes through it");
        scene.play();
        auto moved = wanted;
        for (auto& line : moved) if (line.contains(" 1 ")) line = line.upToLastOccurrenceOf(" ", true, false) + juce::String(line.fromLastOccurrenceOf(" ", false, false).getIntValue() + 12);
        moved.sort(false);
        sameNotes(scene.notesPlayed(), moved, "past the instrument track's nodes");
    }
    folder.deleteRecursively();
}

// The session's side: what can be linked, each change as one undo step, and what happens around the instrument.
void checkLinkedTrackModel()
{
    using Session = composer::ProjectSession;
    namespace linked = composer::linkedTrack;
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("D151m-" + juce::Uuid().toString());
    folder.createDirectory();
    Session session(folder.getChildFile("Settings"));
    te::Engine::getEngines()[0]->getPluginManager().createPluginInstance = [](const juce::PluginDescription& d, double, int, juce::String&) -> std::unique_ptr<juce::AudioPluginInstance>
    { return std::make_unique<ChannelInstrument>(d.uniqueId); };
    juce::PluginDescription description, other;
    ChannelInstrument().fillInPluginDescription(description);
    ChannelInstrument(0xD15B).fillInPluginDescription(other);
    LinkedScene scene { freezeEdit() };
    auto& edit = scene.edit;
    const auto strings = session.trackIdentity(0);
    for (const auto& p : partsOn(session, 0)) check(session.deleteParts({ p }).wasOk(), "D151 a clean track");
    std::vector<juce::ValueTree> made;
    Session::NewTracks three;
    three.count = 3;
    check(session.addTracks(three, &made).wasOk(), "D151 three tracks");
    const auto violas = made[0], cellos = made[1], basses = made[2];
    check(session.linkTargets(violas).empty() && session.addLinkedRefusal(strings).isNotEmpty(), "D151 nothing to play yet");
    check(session.selectTrack(0) && session.loadInstrument(description).wasOk(), "D151 load");
    check(session.renameTrack(strings, "Strings").wasOk() && session.renameTrack(violas, "Violas").wasOk()
          && session.renameTrack(cellos, "Cellos").wasOk() && session.renameTrack(basses, "Basses").wasOk(), "D151 names");
    scene.part(strings, 1, { { 0.25, 1.0, 60 } });
    const auto node = [&] { return linked::instrumentsOf(scene.track(strings)).front()->itemID.toString(); };
    {
        const auto targets = session.linkTargets(violas);
        check(targets.size() == 1 && targets[0].track == strings && targets[0].firstFree == 2 && targets[0].free == 15
              && targets[0].channels[0] == "Strings" && targets[0].refusal.isEmpty(), "D151 the instrument's own part takes channel 1");
    }
    const auto undoes = [&](const juce::String& before, const auto& state, const char* what)
    {
        const auto after = state();
        check(after != before, ("D151 it changes: " + juce::String(what)).toRawUTF8());
        check(session.undo() && state() == before, ("D151 one undo: " + juce::String(what) + " is " + state() + ", was " + before).toRawUTF8());
        check(session.redo() && state() == after, ("D151 one redo: " + juce::String(what) + " is " + state() + ", was " + after).toRawUTF8());
    };
    const auto names = [&]
    {
        juce::StringArray result;
        for (int i = 0; i < session.trackNames().size(); ++i) result.add(session.trackNames()[i] + "=" + session.instrumentName(session.trackIdentity(i)));
        return result.joinIntoString("|");
    };
    // Linking a track in use: its instrument goes, its MIDI nodes and inserts stay.
    check(session.loadInstrument(other, { violas }).wasOk() && session.wrapInstrumentInRack(violas).wasOk(), "D151 the violas have their own instrument");
    const auto rack = session.instrumentRack(violas);
    check(session.addRackNode(rack, composer::rackNode::transposeType, { 0.3f, 0.5f }).wasOk(), "D151 and a MIDI node");
    auto before = names();
    check(session.linkTrack(violas, strings, node(), 3).wasOk(), "D151 link a track in use");
    check(session.instrumentName(violas) == juce::String::fromUTF8("Strings \xc2\xb7 Ch 3") && session.instrumentRack(violas) == rack, "D151 it says what it plays, in its own rack");
    {
        const auto model = *session.rack(rack);
        check(std::none_of(model.nodes.begin(), model.nodes.end(), [](const auto& n) { return n.plugin; }), "D151 its own instrument is gone");
        const auto end = std::find_if(model.nodes.begin(), model.nodes.end(), [](const auto& n) { return n.type == composer::rackNode::linkType; });
        check(end != model.nodes.end() && end->inputs.size() == 1 && end->outputs.empty(), "D151 the rack ends in the instrument it plays");
        check(std::any_of(model.cables.begin(), model.cables.end(), [&](const auto& c) { return c.dest == end->id; }), "D151 fed as the old one was");
        check(session.duplicateRackNodes(rack, { end->id }).failed(), "D151 and stays single");
    }
    undoes(before, names, "linking a track in use");
    check(session.linkTargets(violas)[0].firstFree == 2 && session.linkTargets(cellos)[0].channels[2] == session.trackName(violas), "D151 who plays each channel");
    check(session.linkTargets(cellos).size() == 1, "D151 a linked track is not an instrument to play");
    // The same step again is nothing to undo; another channel is.
    check(session.linkTrack(violas, strings, node(), 3).wasOk(), "D151 link again as it is");
    before = names();
    check(session.setLinkedChannel(violas, 5).wasOk(), "D151 another channel");
    undoes(before, names, "the channel");
    // Audio has no way out.
    check(session.linkRefusal(violas).isEmpty() && session.setLinkedChannel(violas, 17).failed() && session.setLinkedChannel(cellos, 2).failed(), "D151 invalid channels");
    {
        const auto wave = folder.getChildFile("tone.wav");
        juce::AudioBuffer<float> tone(1, 48000);
        for (int i = 0; i < 48000; ++i) tone.setSample(0, i, 0.2f * std::sin(static_cast<float>(i) * 0.05f));
        juce::WavAudioFormat format;
        std::unique_ptr<juce::OutputStream> stream = wave.createOutputStream();
        auto writer = format.createWriterFor(stream, juce::AudioFormatWriterOptions().withSampleRate(48000).withNumChannels(1).withBitsPerSample(24));
        check(writer != nullptr && writer->writeFromAudioSampleBuffer(tone, 0, 48000), "D151 a file");
        writer.reset();
        check(session.importAudio({ wave }, violas, 0).getErrorMessage() == Session::linkedAudioMessage, "D151 no audio on a linked track");
        auto clip = scene.track(cellos).insertWaveClip("tone", wave, { { te::TimePosition(), te::TimePosition::fromSeconds(1.0) }, {} }, false);
        check(clip != nullptr && session.linkRefusal(cellos).contains("audio parts") && session.linkTrack(cellos, strings, node(), 4).failed(), "D151 a track with audio is not linked");
        check(session.movePart(clip->state, 1, 0).getErrorMessage() == Session::linkedAudioMessage, "D151 nor does audio move onto one");
        clip->removeFromParent();
    }
    // Nor anything else of an audio path; what the track had waits, and its MIDI nodes stay automatable.
    {
        const juce::String refusal = Session::linkedChannelMessage;
        check(session.loadEffect(other, violas).getErrorMessage() == refusal && session.addRack(violas).getErrorMessage() == refusal
              && session.setSend(violas, 1, true, 0, false).getErrorMessage() == refusal && session.setTrackOutput(violas, session.masterTrackIdentity()).getErrorMessage() == refusal, "D151 no effects, sends or output");
        const auto rackNodes = session.automationTargets(violas);
        check(!rackNodes.empty() && std::none_of(rackNodes.begin(), rackNodes.end(), [](const auto& t) { return t.key.startsWith("channel/"); }), "D151 only its MIDI nodes are automated");
        const auto plan = session.resamplePlan({ violas });
        check(plan.tracks.empty() && plan.refusal == "Violas only sends MIDI. Resample Strings, where it sounds.", "D151 nothing of its own to resample");
    }
    // Several new tracks at once, below the instrument and its outputs.
    before = names();
    check(session.addLinkedTracks(strings, node(), 15, nullptr).failed(), "D151 no more than the free channels");
    std::vector<juce::ValueTree> added;
    check(session.addLinkedTracks(strings, node(), 3, &added).wasOk() && added.size() == 3, "D151 three more");
    check(session.trackName(added[0]) == "Strings Ch 2" && session.trackName(added[1]) == "Strings Ch 3" && session.trackName(added[2]) == "Strings Ch 4"
          && session.trackIdentity(2) == added[0] && session.trackIdentity(4) == added[2], ("D151 named and placed: " + names()).toRawUTF8());
    undoes(before, names, "adding linked tracks");
    check(session.linkedTracks(strings).size() == 4, "D151 four play it");
    // Losing the instrument: the tracks stay, say so, and come back with one undo or another instrument.
    before = names();
    check(session.selectTrack(0) && session.removeInstrument().wasOk(), "D151 remove the instrument");
    check(session.trackLink(violas)->problem == "Strings has no instrument. Choose another instrument.", "D151 the link says the instrument is gone");
    undoes(before, names, "removing the instrument");
    check(session.loadInstrument(other, { strings }).wasOk() && session.trackLink(violas)->problem.isEmpty() && session.trackLink(added[2])->node == node(), "D151 the next instrument in the track is played");
    check(session.undo() && session.trackLink(violas)->problem.isNotEmpty(), ("D151 undo the load: " + names()).toRawUTF8());
    // After a redo the restored plugin can leave an empty step in the history, linked or not.
    for (int i = 0; i < 2 && names() != before; ++i) session.undo();
    check(names() == before && session.trackLink(violas)->problem.isEmpty(), "D151 undo to the first instrument");
    check(session.loadInstrument(other, { strings }).wasOk() && session.trackLink(violas)->node == node() && session.trackLink(violas)->problem.isEmpty(), "D151 replacing it keeps the links");
    check(session.undo() && session.trackLink(violas)->node == node(), "D151 undo the replacement");
    check(session.wrapInstrumentInRack(strings).wasOk() && session.trackLink(violas)->problem.isEmpty(), "D151 a rack around it changes nothing");
    check(session.undo(), "D151 undo the rack");
    before = names();
    check(session.deleteTracks({ strings }, false).wasOk(), "D151 delete the instrument track");
    check(session.trackLink(violas)->problem == "Strings no longer exists. Choose another instrument."
          && session.instrumentName(violas) == juce::String::fromUTF8("No instrument \xc2\xb7 Ch 5"), "D151 the warning");
    undoes(before, names, "deleting the instrument track");
    check(session.undo() && session.trackLink(violas)->problem.isEmpty(), "D151 the track is back");
    // Leaving the instrument.
    before = names();
    check(session.unlinkInstrument(added[0]).wasOk() && session.instrumentName(added[0]) == "None", "D151 unlink");
    undoes(before, names, "unlinking");
    check(session.undo(), "D151 undo the unlink");
    check(session.unlinkInstrument(violas).wasOk() && session.instrumentRack(violas) == rack, "D151 the rack with its MIDI node stays");
    check(session.undo() && session.instrumentName(violas) == juce::String::fromUTF8("Strings \xc2\xb7 Ch 5"), "D151 linked again");
    before = names();
    check(session.loadInstrument(other, { violas }).wasOk() && !session.trackLink(violas), "D151 an instrument of its own unlinks it");
    {
        const auto model = *session.rack(rack);
        const auto host = std::find_if(model.nodes.begin(), model.nodes.end(), [](const auto& n) { return n.plugin; });
        check(host != model.nodes.end() && std::count_if(model.cables.begin(), model.cables.end(), [&](const auto& c) { return c.dest == host->id; }) == 1, "D151 in the place of the link");
    }
    undoes(before, names, "an instrument of its own");
    check(session.undo(), "D151 linked once more");
    // Save and reopen.
    const auto document = folder.getChildFile("linked.clef");
    check(session.save(document).wasOk(), "D151 save");
    const auto saved = names();
    check(session.open(document).wasOk() && names() == saved, ("D151 reopened: " + names()).toRawUTF8());
}

// Mute, solo, folders, stems, freeze and what a copy keeps, heard through an instrument with an output channel.
void checkLinkedTrackGroup()
{
    using Session = composer::ProjectSession;
    namespace rx = composer::renderExport;
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("D151-" + juce::Uuid().toString());
    folder.createDirectory();
    Session session(folder.getChildFile("Settings"));
    auto& engine = *te::Engine::getEngines()[0];
    const double rate = engine.getDeviceManager().getSampleRate() > 0 ? engine.getDeviceManager().getSampleRate() : 48000.0; // a freeze is at the device's
    engine.getPluginManager().createPluginInstance = [](const juce::PluginDescription& d, double, int, juce::String&) -> std::unique_ptr<juce::AudioPluginInstance>
    { return std::make_unique<ChannelInstrument>(d.uniqueId); };
    juce::PluginDescription description;
    ChannelInstrument().fillInPluginDescription(description);
    for (const auto& p : partsOn(session, 0)) check(session.deleteParts({ p }).wasOk(), "D151 a clean track");
    auto strings = session.trackIdentity(0);
    check(session.selectTrack(0) && session.loadInstrument(description).wasOk(), "D151 load");
    std::vector<juce::ValueTree> made;
    Session::NewTracks two;
    two.count = 2;
    check(session.addTracks(two, &made).wasOk(), "D151 two MIDI tracks");
    auto violas = made[0], cellos = made[1];
    check(session.renameTrack(strings, "Strings").wasOk() && session.renameTrack(violas, "Violas").wasOk() && session.renameTrack(cellos, "Cellos").wasOk(), "D151 names");
    const auto node = [&] { return composer::linkedTrack::instrumentsOf(LinkedScene { freezeEdit(), rate }.track(strings)).front()->itemID.toString(); };
    check(session.linkTrack(violas, strings, node(), 3).wasOk() && session.linkTrack(cellos, strings, node(), 12).wasOk(), "D151 link both");
    {
        const LinkedScene scene { freezeEdit(), rate };
        scene.part(strings, 1, { { 0.25, 1.0, 60 } });
        scene.part(violas, 1, { { 0.5, 1.0, 67 } });
        scene.part(cellos, 1, { { 0.25, 2.0, 48 } });
    }
    check(session.setInstrumentOutputs(strings, { { node(), 1 } }).wasOk() && session.outputChannels(strings).size() == 1, "D151 the second output has a channel");
    auto upper = session.outputChannels(strings).front();
    const auto find = [&](const juce::String& name)
    {
        for (auto* t : composer::channelTracks(freezeEdit())) if (t->getName() == name) return t->state;
        return juce::ValueTree();
    };
    const auto upperName = session.trackName(upper);
    const auto everyone = [&] { strings = find("Strings"); violas = find("Violas"); cellos = find("Cellos"); upper = find(upperName); };

    // The channels heard by the instrument, and the sound.
    juce::AudioBuffer<float> audio;
    const auto expect = [&](const juce::String& wanted, const juce::String& what)
    {
        audio = LinkedScene { freezeEdit(), rate }.play(3.0);
        juce::StringArray heard;
        for (const auto& e : ChannelInstrument::events) if (e.message.isNoteOn()) heard.addIfNotAlreadyThere(juce::String(e.message.getChannel()));
        heard.sort(true);
        check(heard.joinIntoString(" ") == wanted, ("D151 " + what + ": channels [" + heard.joinIntoString(" ") + "], wanted [" + wanted + "]").toRawUTF8());
        check((audio.getMagnitude(0, 0, audio.getNumSamples()) > 0.01f) == wanted.isNotEmpty(), ("D151 the sound follows: " + what).toRawUTF8());
        return audio;
    };
    const auto set = [&](const juce::ValueTree& track, bool solo, bool on) { check(session.setTrackState({ track }, solo, on).wasOk(), "D151 mute or solo"); };
    const auto all = expect("1 12 3", "everyone");
    set(violas, false, true);  expect("1 12", "a linked track muted");        set(violas, false, false);
    set(strings, false, true); expect("", "the instrument track muted");
    check(session.trackLink(violas)->silence == "Strings muted", "D151 a linked track says why it is silent"); set(strings, false, false);
    set(violas, true, true);   const auto violasAlone = expect("3", "a linked track soloed");
    set(cellos, true, true);   expect("12 3", "two linked tracks soloed");   set(cellos, true, false); set(violas, true, false);
    set(strings, true, true);  expect("1 12 3", "the instrument track soloed"); set(strings, true, false);
    set(upper, true, true);    expect("1 12 3", "an output channel soloed");    set(upper, true, false);
    set(upper, false, true);   set(cellos, true, true);
    check(LinkedScene { freezeEdit(), rate }.play(3.0).getMagnitude(0, 0, static_cast<int>(3 * rate)) < 1.0e-5f, "D151 a soloed linked track respects the mute of its output"); set(cellos, true, false); set(upper, false, false);
    check(session.setTracksDisabled({ violas }, {}, true).wasOk(), "D151 disable a linked track"); expect("1 12", "a linked track disabled");
    check(session.setTracksDisabled({ violas }, {}, false).wasOk() && session.setTracksDisabled({ strings }, {}, true).wasOk(), "D151 disable the instrument track");
    check(LinkedScene { freezeEdit(), rate }.play(3.0).getMagnitude(0, 0, static_cast<int>(3 * rate)) < 1.0e-5f && session.trackLink(violas)->silence == "Strings disabled", "D151 the instrument track disabled");
    check(session.setTracksDisabled({ strings }, {}, false).wasOk(), "D151 enable it");
    for (int i = 0; i < 100 && ChannelInstrument::last == nullptr; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    const auto nulls = [&](const juce::AudioBuffer<float>& reference, const juce::String& what, int from = 0)
    {
        const auto db = residualDb(reference, LinkedScene { freezeEdit(), rate }.play(3.0), from, static_cast<int>(3 * rate));
        check(db < -90.0, ("D151 " + what + ": residual " + juce::String(db, 1) + " dB").toRawUTF8());
    };
    nulls(all, "enabled again");

    // The mixer has no strip for a linked track, and a bounce points to the instrument.
    for (const auto& column : session.mixerLayout().bank) check(column.track != violas && column.track != cellos, "D151 no mixer strip");
    {
        Session::BounceSettings bounce;
        const auto plan = session.bouncePlan(bounce, { {}, { violas } });
        check(plan.targets.empty() && plan.outputsOf == strings && plan.refusal.startsWith("Violas plays the instrument of Strings."), ("D151 bounce is refused: " + plan.refusal).toRawUTF8());
    }

    // Stems: none for the linked tracks, whose notes are in the others.
    const auto stems = [&](size_t wanted)
    {
        rx::Settings settings;
        settings.mix = true;
        settings.range = rx::RangeKind::project;
        settings.folder = folder.getChildFile("Stems " + juce::Uuid().toString()).getFullPathName();
        for (const auto& source : session.renderSources()) settings.sources.add(source.id);
        settings.pattern = "$source";
        Session::RenderOutcome outcome;
        const auto plan = session.renderPlan(settings);
        const auto result = session.render(settings, plan, rx::lameExecutable({}), {}, outcome);
        check(result.wasOk() && outcome.files.size() == wanted, ("D151 stems: " + result.getErrorMessage() + " " + juce::String(static_cast<int>(outcome.files.size()))).toRawUTF8());
        std::vector<juce::AudioBuffer<float>> files;
        for (const auto& f : outcome.files) files.push_back(readAudio(f.file));
        return files;
    };
    const auto sums = [&](const std::vector<juce::AudioBuffer<float>>& files, const juce::String& what)
    {
        auto sum = files[1];
        for (size_t f = 2; f < files.size(); ++f) for (int c = 0; c < 2; ++c) sum.addFrom(c, 0, files[f], c, 0, std::min(sum.getNumSamples(), files[f].getNumSamples()));
        const auto db = residualDb(files[0], sum, 0, std::min(files[0].getNumSamples(), static_cast<int>(2 * rate)));
        check(db < -90.0 && files[1].getMagnitude(0, 0, static_cast<int>(rate)) > 0.01f && files[2].getMagnitude(0, 0, static_cast<int>(rate)) > 0.01f, ("D151 the stems sum to the mix, " + what + ": " + juce::String(db, 1) + " dB").toRawUTF8());
    };
    sums(stems(3), "everyone");
    set(violas, false, true); sums(stems(3), "one muted"); set(violas, false, false);

    // A bus folder's mute and solo reach the notes of a linked track in it.
    check(session.createFolder("Low", { cellos }).wasOk(), "D151 a folder");
    const auto low = session.folders().front().id;
    check(session.convertFolderToBus(low).wasOk(), "D151 a bus folder");
    const auto bus = session.folder(low).bus;
    set(bus, false, true); expect("1 3", "its folder muted"); check(session.trackLink(cellos)->silence == "Low muted", "D151 and it says so"); set(bus, false, false);
    set(bus, true, true);  expect("12", "its folder soloed"); set(bus, true, false);
    nulls(all, "in a folder");

    // Freeze: the group in one pass, from any of its tracks.
    const auto frozenAll = [&] { return session.trackFrozen(strings) && session.trackFrozen(upper) && session.trackFrozen(violas) && session.trackFrozen(cellos); };
    const auto frozenNone = [&] { return !session.trackFrozen(strings) && !session.trackFrozen(upper) && !session.trackFrozen(violas) && !session.trackFrozen(cellos); };
    session.setFreezeTailSeconds(1.0);
    int done = 0;
    const auto frozen = session.freezeTracks({ violas }, {}, &done);
    check(frozen.wasOk() && done == 1 && frozenAll(), ("D151 freeze from a linked track: " + frozen.getErrorMessage()).toRawUTF8());
    const int declick = 64;
    nulls(all, "the frozen group", declick);
    check(session.frozenTracks(false).size() == 1 && !session.freezeStale(strings) && !session.freezeStale(violas), "D151 one frozen group, up to date");
    check(session.setLinkedChannel(violas, 5).failed() && session.unlinkInstrument(violas).failed(), "D151 locked while frozen");
    set(violas, false, true); check(session.freezeStale(strings), "D151 a mute after the freeze makes it out of date"); set(violas, false, false);
    check(!session.freezeStale(strings), "D151 and up to date again");
    const auto document = folder.getChildFile("Linked.composer");
    check(session.save(document).wasOk() && session.open(document).wasOk(), "D151 save and reopen frozen");
    everyone();
    check(frozenAll() && !session.isModified(), "D151 it reopens frozen");
    nulls(all, "reopened frozen", declick);
    check(session.freezeTracks({ cellos }).wasOk() && frozenAll(), "D151 freeze again");
    nulls(all, "frozen again", declick);
    check(session.deleteTracks({ strings }).wasOk() && !session.trackFrozen(violas) && session.trackLink(violas)->problem.startsWith("Strings no longer exists"), "D151 without the instrument they are free");
    check(session.undo() && (everyone(), frozenAll()), "D151 undo brings the frozen group back");
    nulls(all, "after the undo", declick);
    check(session.unfreezeTracks({ cellos }).wasOk() && frozenNone(), "D151 unfreeze from a linked track");
    for (int i = 0; i < 100 && ChannelInstrument::last == nullptr; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    nulls(all, "unfrozen");

    // Copies: with the instrument track the link goes to the copy's; alone it says what it played.
    {
        std::vector<juce::ValueTree> copies;
        check(session.loadTrackPreset(session.trackPreset(violas), 1, {}, nullptr, &copies).wasOk() && session.trackLink(copies.front())->problem.startsWith("Strings no longer exists"), "D151 a preset of a linked track alone");
        check(session.undo(), "D151 undo the preset");
        composer::ImportChoice choice;
        std::vector<composer::ImportRow> rows;
        check(session.save(document).wasOk() && session.readImportSource(document, rows).wasOk(), "D151 read the project to import");
        for (const auto& row : rows) if (row.name == "Strings" || row.name == "Violas") choice.rows.insert(row.id);
        composer::ImportOutcome outcome;
        check(choice.rows.size() == 2 && session.importFromSession(document, choice, 0, {}, &outcome).wasOk() && outcome.created.size() == 3, "D151 import two tracks");
        juce::ValueTree owner, linked;
        for (const auto& t : outcome.created) { if (session.trackLink(t)) linked = t; else if (session.role(t) == composer::trackRole::Role::hybrid) owner = t; }
        check(linked.isValid() && session.trackLink(linked)->problem.isEmpty() && session.trackLink(linked)->track == owner && owner != strings, "D151 the imported pair is linked to itself");
        check(session.undo(), "D151 undo the import");
        choice.rows.clear();
        for (const auto& row : rows) if (row.name == "Violas") choice.rows.insert(row.id);
        check(session.importFromSession(document, choice, 0, {}, &outcome).wasOk() && session.trackLink(outcome.created.front())->problem.startsWith("Strings no longer exists"), "D151 a linked track imported alone");
        check(session.undo(), "D151 undo it");
    }
    juce::ignoreUnused(violasAlone);
    folder.deleteRecursively();
}

// Live: chase, stop, loop, shared notes and pedals, and a linked track's own articulations, on the hosted clock.
void checkLinkedTrackPlayback()
{
    using Session = composer::ProjectSession;
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("D151-" + juce::Uuid().toString());
    folder.createDirectory();
    Session session(folder.getChildFile("Settings"));
    auto& engine = *te::Engine::getEngines()[0];
    engine.getPluginManager().createPluginInstance = [](const juce::PluginDescription& d, double, int, juce::String&) -> std::unique_ptr<juce::AudioPluginInstance>
    { return std::make_unique<ChannelInstrument>(d.uniqueId); };
    juce::PluginDescription description;
    ChannelInstrument().fillInPluginDescription(description);
    for (const auto& p : partsOn(session, 0)) check(session.deleteParts({ p }).wasOk(), "D151 a clean track");
    const auto strings = session.trackIdentity(0);
    check(session.selectTrack(0) && session.loadInstrument(description).wasOk(), "D151 load");
    std::vector<juce::ValueTree> made;
    Session::NewTracks two;
    two.count = 2;
    check(session.addTracks(two, &made).wasOk(), "D151 two MIDI tracks");
    const auto violas = made[0], cellos = made[1];
    auto& io = engine.getDeviceManager().getHostedAudioDeviceInterface();
    te::HostedAudioDeviceInterface::Parameters params;
    params.inputChannels = 0; params.outputChannels = 2; params.sampleRate = 48000; params.blockSize = 128;
    io.initialise(params); io.prepareToPlay(48000, 128);
    check(session.initialisePlayback().wasOk(), "D151 hosted clock");
    const auto settle = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil(80); };
    settle();
    juce::AudioBuffer<float> buffer(2, 128);
    juce::MidiBuffer midi;
    const auto run = [&](double seconds)
    {
        for (int i = 0, blocks = static_cast<int>(seconds * 48000 / 128); i < blocks; ++i) { buffer.clear(); midi.clear(); io.processBlock(buffer, midi); }
        settle();
        for (int i = 0; i < 4; ++i) { buffer.clear(); midi.clear(); io.processBlock(buffer, midi); }
    };
    const LinkedScene scene { freezeEdit() };
    const auto beat = [&](double seconds) { return scene.edit.tempoSequence.toBeats(te::TimePosition::fromSeconds(seconds)).inBeats(); };
    const auto playFrom = [&](double seconds, double length)
    {
        ChannelInstrument::events.clear();
        check(session.seek(beat(seconds)).wasOk() && session.play().wasOk(), "D151 play");
        run(length);
    };
    const auto holds = [](int channel, int pitch) { return ChannelInstrument::last->holds(channel, pitch); };
    const auto node = [&] { return composer::linkedTrack::instrumentsOf(scene.track(strings)).front()->itemID.toString(); };
    const auto pedal = [&](const te::MidiClip::Ptr& clip, double at, int type, int value)
    { clip->getSequence().addControllerEvent(scene.edit.tempoSequence.toBeats(te::TimePosition::fromSeconds(at)) - toDuration(clip->getStartBeat()), type, value << 7, nullptr); };
    // Every message as "on 3 60", in order of channel and kind: what a start in the middle sends first has no time that
    // matters. Without the releases Tracktion sends on every channel at a start and a stop, and each once: the chase may repeat.
    const auto sent = [&]
    {
        juce::StringArray all;
        for (const auto& line : scene.messages()) if (!line.contains(" other ") && !(line.contains(" cc ") && line.endsWith("000"))) all.addIfNotAlreadyThere(line.fromFirstOccurrenceOf(" ", false, false));
        all.sort(false);
        return all;
    };

    // Chase: a start in the middle of notes, with a controller and a pedal set before, sends what it would from the instrument track.
    const std::vector<LinkedScene::Note> held { { 0.5, 3.0, 67 }, { 2.5, 0.5, 71 } };
    const auto prepare = [&](const juce::ValueTree& track, int channel)
    {
        auto clip = scene.part(track, channel, held);
        pedal(clip, 0.25, 1, 90); pedal(clip, 0.75, 64, 127); pedal(clip, 2.75, 1, 40);
        return clip;
    };
    const auto own = scene.part(strings, 1, { { 0.25, 3.5, 60 } });
    auto reference = prepare(strings, 3);
    playFrom(2.0, 1.2); session.stop(); run(0.05);
    const auto wanted = sent();
    check(wanted.joinIntoString(",").contains("cc 3 1055") && wanted.joinIntoString(",").contains("on 3 71"), ("D151 the reference is chased: " + wanted.joinIntoString(", ")).toRawUTF8());
    check(ChannelInstrument::last->held() == 0, "D151 the reference ends");
    reference->removeFromParent();
    const auto violaPart = prepare(violas, 9);
    check(session.linkTrack(violas, strings, node(), 3).wasOk() && session.linkTrack(cellos, strings, node(), 3).wasOk(), "D151 link both on one channel");
    settle();
    playFrom(2.0, 1.2); session.stop(); run(0.05);
    sameNotes(sent(), wanted, "chased through the link");
    check(ChannelInstrument::last->held() == 0, "D151 nothing is left after a stop");

    // Two tracks hold one pitch on one channel: only the last to leave ends it, whatever makes it leave.
    const auto celloPart = scene.part(cellos, 1, { { 0.5, 3.0, 67 } });
    const auto set = [&](const juce::ValueTree& track, bool solo, bool on) { check(session.setTrackState({ track }, solo, on).wasOk(), "D151 mute or solo while playing"); };
    settle();
    playFrom(0, 1.5);
    check(holds(1, 60) && holds(3, 67), "D151 all sound");
    set(violas, false, true); run(0.1);
    check(holds(1, 60) && holds(3, 67), "D151 muting one track keeps the pitch the other holds");
    set(cellos, false, true); run(0.1);
    check(holds(1, 60) && !holds(3, 67), "D151 muting the last one ends it, and nothing else");
    session.stop(); run(0.05);
    set(violas, false, false); set(cellos, false, false);
    playFrom(0, 1.5);
    check(session.setLinkedChannel(cellos, 5).wasOk() && session.isPlaying(), "D151 a channel changed while playing"); run(0.1);
    check(holds(3, 67) && holds(1, 60), "D151 the old channel keeps what the other track holds");
    session.stop(); run(0.05);
    check(ChannelInstrument::last->held() == 0, "D151 no note is left on either channel");
    check(session.setLinkedChannel(cellos, 3).wasOk(), "D151 back on the shared channel");
    playFrom(0, 1.5);
    set(violas, true, true); run(0.1);
    check(!holds(1, 60) && holds(3, 67), "D151 a solo ends the instrument track's own notes");
    set(violas, true, false); session.stop(); run(0.05);
    check(ChannelInstrument::last->held() == 0, "D151 silence after the solo");
    playFrom(0, 1.5);
    check(session.unlinkInstrument(cellos).wasOk(), "D151 unlink after playing"); run(0.05);
    check(ChannelInstrument::last->held() == 0, "D151 unlinking leaves nothing sounding");
    check(session.undo(), "D151 link it again");

    // A loop shorter than the notes: no pass adds to the one before.
    check(session.setLocators(composer::locator::Kind::loop, composer::locator::Range { beat(0.25), beat(1.25) }).wasOk() && session.setLooping(true).wasOk(), "D151 a loop");
    playFrom(0.25, 3.3);
    check(session.isPlaying() && holds(1, 60) && holds(3, 67) && ChannelInstrument::last->held() == 2, "D151 looping holds each note once");
    session.stop(); run(0.05);
    check(ChannelInstrument::last->held() == 0 && session.setLooping(false).wasOk(), "D151 a stopped loop is silent");

    // A key pressed on an empty linked track reaches the instrument on the track's channel.
    violaPart->removeFromParent(); celloPart->removeFromParent(); own->removeFromParent();
    settle();
    int row = -1;
    for (int i = 0; i < 8; ++i) if (session.trackIdentity(i) == violas) row = i;
    check(session.selectTrack(row) && session.auditionKeyDown(64, 90).wasOk(), "D151 press a key"); run(0.1);
    check(holds(3, 64) && ChannelInstrument::last->held() == 1, "D151 a previewed note leaves on the track's channel");
    session.auditionKeyUp(64); run(0.1);
    check(ChannelInstrument::last->held() == 0, "D151 and ends there");
    session.stop();

    // Its own Articulation Split, with an advance: as the same split on the instrument track, and CHn keeps its channel.
    const auto split = [&](const juce::ValueTree& track)
    {
        check(session.wrapInstrumentInRack(track).wasOk(), "D151 a rack for the split");
        const auto rack = session.instrumentRack(track);
        check(session.addRackNode(rack, composer::rackNode::articulationType, { 0.3f, 0.5f }).wasOk(), "D151 a split");
        juce::String id, end;
        const auto model = *session.rack(rack);
        for (const auto& n : model.nodes)
        {
            if (n.type == composer::rackNode::articulationType) id = n.id;
            else if (n.plugin || n.type == composer::rackNode::linkType) end = n.id;
        }
        for (const auto& c : model.cables)
            if (c.source == Session::rackInput && c.dest == end) check(session.disconnectRack(rack, { c }).wasOk(), "D151 nothing around the split");
        const auto fed = session.connectRack(rack, { Session::rackInput, 0, id, 0 });
        check(fed.wasOk(), ("D151 feed the split: " + fed.getErrorMessage()).toRawUTF8());
        check(session.connectRack(rack, { id, 0, end, 0 }).wasOk(), "D151 a row into the instrument");
        check(session.setRackNodeText(rack, id, "out1", "CC32:5,CH7").wasOk() && session.setRackNodeValue(rack, id, "advance1", 120).wasOk(), "D151 a row that sends");
        return rack;
    };
    const std::vector<LinkedScene::Note> line { { 0.5, 0.4, 62 }, { 1.0, 0.4, 64 }, { 1.5, 0.4, 65 } };
    const auto stringsPart = scene.part(strings, 3, line);
    split(strings);
    scene.play();
    const auto direct = scene.messages();
    check(direct.joinIntoString(",").contains("0.380 on 3 62") && direct.joinIntoString(",").contains(" cc 7 32005"), ("D151 the reference split plays: " + direct.joinIntoString(", ")).toRawUTF8());
    stringsPart->removeFromParent();
    const auto undone = [&] { return session.instrumentRack(strings).isEmpty(); };
    for (int i = 0; i < 12 && !undone(); ++i) session.undo();
    check(undone() && session.trackLink(violas)->problem.isEmpty(), "D151 the instrument is bare again");
    for (const auto& track : { strings, violas, cellos }) // the undo brought back the parts of the earlier checks
        for (auto* clip : juce::Array<te::Clip*>(scene.track(track).getClips())) clip->removeFromParent();
    scene.part(violas, 1, line);
    split(violas);
    scene.play();
    sameNotes(scene.messages(), direct, "its own articulations");
    folder.deleteRecursively();
}
