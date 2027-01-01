#include "ProjectSession.h"
#include "PianoRoll.h"
#include "HostedInstrumentChecks.h"
#include "AudioRecoveryChecks.h"
#include "MonitorFxChecks.h"
#include "AudioInputChecks.h"
#include "AudioRecordingChecks.h"
#include "AudioTakesChecks.h"
#include "AudioInputDeviceChecks.h"
#include "LatencyChecks.h"
#include <tracktion_engine/testing/tracktion_EnginePlayer.h>
#include <iostream>
#include <limits>
#include <mutex>
#include <stdexcept>

using namespace composer;
namespace te = tracktion;
static void require(bool value, const char* message)
{
    if (!value) throw std::runtime_error(message);
}
struct Receiver : juce::MidiInputCallback
{
    std::mutex mutex;
    std::vector<juce::MidiMessage> messages;
    void handleIncomingMidiMessage(juce::MidiInput*, const juce::MidiMessage& message) override
    {
        std::lock_guard lock(mutex);
        messages.push_back(message);
    }
};
static void pump(int milliseconds)
{
    juce::MessageManager::getInstance()->runDispatchLoopUntil(milliseconds);
}
void checkTrackStatePlayback();
void checkLatencyPlayback();
void checkLiveInputWithPeerAdvance(int block);
void checkLiveChanges(int block, bool report);
void checkTrackKindPlayback();
void checkAudioEditingPlayback();
void checkAudioFadePlayback();
void checkStretchPlayback();
void checkAudioQuantisePlayback();
void checkStretchModePlayback();
void checkTranspositionPlayback();
int checkAraPlayback();
int checkTrackAra(); // D123
void checkAudioProcessPlayback();
void checkGainCurvePlayback();
void checkGluePlayback();
void checkRenderPlayback();
void checkOfflineEffects();
void checkFreezePlayback();
void checkDisablePlayback(); // D83
void checkInstrumentOutputs();
void checkLinkedTracks();
void checkLinkedTrackModel();
void checkLinkedTrackGroup();
void checkLinkedTrackPlayback();
void checkChangedOutputs(); // D150
void checkInstrumentRecallPlayback(); // F17
void checkConversionMetering(); // E11
void checkMixAccuracy(); // E12
void checkInvalidSamplesPlayback(); // F18
void checkRackUndoPlayback(); // D59
void checkBouncePlayback();
void checkMergePlayback();
void checkTrackInputPlayback();
void checkPlaybackStartup();
#include "TapTempoChecks.h"
#include "ConductorChecks.h"
#include "CaptureChecks.h"
#include "CountIn.h"
#include "TakesNativeChecks.h"
// D30: the click is Tracktion's own click node, summed at the output-device boundary. This renders
// the graph through the engine's hosted device, so tempo alignment, the level setting and the
// post-fader position are measured instead of assumed. Listening is still separate evidence.
static float peakIn(const juce::AudioBuffer<float>& buffer, int start, int numSamples)
{
    return buffer.getMagnitude(0, start, std::min(numSamples, buffer.getNumSamples() - start));
}
static void checkMetronomeAudio(const juce::File& directory)
{
    ProjectSession session(directory.getChildFile("MetronomeAudio"));
    te::Engine* engine = nullptr;
    for (auto* candidate : te::Engine::getEngines())
        if (!candidate->getActiveEdits().getEdits().isEmpty()) { engine = candidate; break; }
    require(engine != nullptr, "Metronome render needs the session engine");
    auto* edit = engine->getActiveEdits().getEdits()[0];
    const te::HostedAudioDeviceInterface::Parameters params {
        .sampleRate = 44100.0, .blockSize = 512, .useMidiDevices = false,
        .inputChannels = 0, .outputChannels = 2 };
    auto player = te::test_utilities::createEnginePlayer(*edit, params);
    // 120 BPM in 4/4: one bar is two seconds, so every two-second window carries the same
    // four clicks (accented downbeat plus three beats) and only the level can differ.
    const int beatSamples = 22050, barSamples = 88200;
    const auto rms = [](const juce::AudioBuffer<float>& b) { return b.getRMSLevel(0, 0, b.getNumSamples()); };
    const auto peak = [](const juce::AudioBuffer<float>& b, int start, int num) { return b.getMagnitude(0, start, num); };

    require(!session.metronomeEnabled(), "Metronome starts off");
    auto silent = player->process(barSamples);
    require(silent.getMagnitude(0, 0, silent.getNumSamples()) < 1e-6f,
        "No click reaches the output while the metronome is off");

    require(session.setMetronomeEnabled(true).wasOk(), "Enable the metronome");
    auto clicks = player->process(barSamples);
    const auto downbeat = peak(clicks, 0, beatSamples / 5);
    const auto secondBeat = peak(clicks, beatSamples, beatSamples / 5);
    const auto between = peak(clicks, beatSamples / 2, beatSamples / 5);
    require(downbeat > 0.05f && secondBeat > 0.05f && between < 0.01f,
        "The click lands on the beat and stops before the next one");
    require(downbeat > secondBeat * 1.05f, "The first beat of the bar carries the accent");
    const auto defaultLevel = rms(clicks);

    require(session.setMetronomeVolumeDb(0).wasOk(), "Unity click level");
    auto unity = player->process(barSamples);
    require(std::abs(rms(unity) / defaultLevel
            - 1.0 / juce::Decibels::decibelsToGain(ProjectSession::metronomeDefaultDb)) < 0.002,
        "The click level setting scales the rendered click");

    require(session.setMetronomeVolumeDb(-14).wasOk(), "Quietest click level");
    auto quiet = player->process(barSamples);
    require(std::abs(rms(quiet) / rms(unity) - 0.2f) < 0.002f,
        "A quiet click level renders a quiet click");

    // The click is summed at the output device, after the master fader and the master fold.
    const auto master = session.masterTrackIdentity();
    require(master.isValid() && session.setTrackGainDb(master, -20.0).wasOk(), "Pull the master fader down");
    require(session.setMetronomeVolumeDb(0).wasOk(), "Restore unity click level");
    auto faderDown = player->process(barSamples);
    require(std::abs(rms(faderDown) / rms(unity) - 1.0f) < 0.002f,
        "The click is mixed after the master fader");

    require(session.setMetronomeEnabled(false).wasOk(), "Disable the metronome");
    auto offAgain = player->process(barSamples);
    require(offAgain.getMagnitude(0, 0, offAgain.getNumSamples()) < 1e-6f,
        "Switching the metronome off silences the click");
    std::cout << "D30 metronome render PASS; listening NOT VERIFIED\n";
}
// D99: a count-in plays the click alone. The live graph is rendered through the engine's hosted device: a
// note inside the count-in bar would sound without the gate, and the music sounds once the start is reached.
static void checkCountInAudio(const juce::File& directory)
{
    struct Tone : composer::HeldNoteInstrument
    {
        void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
        {
            HeldNoteInstrument::processBlock(audio, midi);
            if (held)
                for (int c = 0; c < audio.getNumChannels(); ++c)
                    juce::FloatVectorOperations::fill(audio.getWritePointer(c), 0.125f, audio.getNumSamples());
        }
    };
    ProjectSession session(directory.getChildFile("CountInAudio"));
    require(session.setOpenPluginOnLoad(false).wasOk(), "D99 count-in: no plugin window in the fixture");
    require(session.addPart(0, 0).wasOk(), "D99 count-in: a part");
    std::vector<juce::ValueTree> added;
    // One note inside the count-in bar (beats 0-4) and one from the start (beat 4): the tone never stops.
    require(session.addNotes({ { 0, 4, 64, 100 }, { 4, 8, 60, 100 } }, added).wasOk(), "D99 count-in: notes");
    te::Engine* engine = nullptr;
    for (auto* candidate : te::Engine::getEngines())
        if (!candidate->getActiveEdits().getEdits().isEmpty()) { engine = candidate; break; }
    require(engine != nullptr, "D99 count-in: the session engine");
    engine->getPluginManager().createPluginInstance = [](const juce::PluginDescription& description, double, int, juce::String&)
        -> std::unique_ptr<juce::AudioPluginInstance>
    { return description.name == "D08 test instrument" ? std::make_unique<Tone>() : nullptr; };
    juce::PluginDescription description;
    HeldNoteInstrument().fillInPluginDescription(description);
    require(session.loadInstrument(description).wasOk(), "D99 count-in: host the tone instrument");
    for (int i = 0; i < 40 && session.instrumentName() == "None"; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(25);
    require(session.instrumentName() != "None", "D99 count-in: the tone instrument is in the slot");
    auto* edit = engine->getActiveEdits().getEdits()[0];
    const te::HostedAudioDeviceInterface::Parameters params {
        .sampleRate = 44100.0, .blockSize = 512, .useMidiDevices = false, .inputChannels = 0, .outputChannels = 2 };
    auto player = te::test_utilities::createEnginePlayer(*edit, params);
    const int beatSamples = 22050, barSamples = 88200;
    const auto between = [&](const juce::AudioBuffer<float>& b, int beat) { return peakIn(b, beat * beatSamples + beatSamples / 2, beatSamples / 5); };
    const auto onBeat = [&](const juce::AudioBuffer<float>& b, int beat) { return peakIn(b, beat * beatSamples, beatSamples / 10); };
    require(!session.metronomeEnabled(), "D99 count-in: metronome off");
    session.stop(); // the player starts the transport; the session starts it itself below

    // Control: without a count-in the note in bar 1 sounds.
    require(session.setCountIn(ProjectSession::CountIn::off).wasOk(), "D99 count-in off");
    require(session.seek(0).wasOk(), "D99 control seek");
    { const auto played = session.play(); if (played.failed()) std::cout << played.getErrorMessage() << "\n"; require(played.wasOk(), "D99 control play"); }
    auto plain = player->process(barSamples);
    require(between(plain, 1) > 0.05f, "D99 control: the note in bar 1 sounds without a count-in");
    session.stop();

    // One bar of count-in on Play from beat 4: the bar before is click only, then the music.
    require(session.setCountIn(ProjectSession::CountIn::oneBar).wasOk() && session.setCountInOnPlay(true).wasOk(), "D99 count-in on Play");
    require(session.seek(4).wasOk() && session.play().wasOk() && session.positionInBeats() < 1.0, "D99 Play starts a bar early");
    auto counted = player->process(barSamples);
    for (int beat = 0; beat < 4; ++beat)
    {
        require(onBeat(counted, beat) > 0.05f, "D99 each count-in beat clicks with the metronome off");
        require(between(counted, beat) < 1.0e-4f, "D99 between the clicks the count-in is silent");
    }
    auto music = player->process(beatSamples);
    require(between(music, 0) > 0.05f, "D99 the music sounds from the start position");
    {
        // The tone already sounding at the start fades in: no sample-to-sample step at the gate's opening.
        std::vector<float> edge;
        for (int i = barSamples - 2048; i < barSamples; ++i) edge.push_back(counted.getSample(0, i));
        for (int i = 0; i < 2048; ++i) edge.push_back(music.getSample(0, i));
        float step = 0;
        for (size_t i = 1; i < edge.size(); ++i) step = std::max(step, std::abs(edge[i] - edge[i - 1]));
        require(step < 0.01f, "D99 the start fades in instead of stepping in");
    }
    require(!std::isfinite(composer::countIn::silenceUntilSeconds.load()), "D99 the gate disarms once the start is reached (loop passes play untouched)");
    session.stop();

    // Stop during the count-in returns to the start.
    require(session.seek(4).wasOk() && session.play().wasOk(), "D99 Play again");
    player->process(beatSamples);
    session.stop();
    require(std::abs(session.positionInBeats() - 4.0) < 1.0e-3, "D99 Stop in the count-in returns to the start");

    // A locate while playing keeps playing from the new position, without a fresh count-in.
    require(session.seek(4).wasOk() && session.play().wasOk(), "D99 Play before a live locate");
    player->process(barSamples + beatSamples);
    require(session.seek(0).wasOk() && session.isPlaying() && session.positionInBeats() < 0.1
            && !std::isfinite(composer::countIn::silenceUntilSeconds.load()), "D99 a locate while playing continues from there");
    auto relocated = player->process(beatSamples);
    require(between(relocated, 0) > 0.05f, "D99 the music sounds at once after a live locate");
    session.stop();

    // Record-only count-in: Play starts at the playhead and sounds at once.
    require(session.setCountInOnPlay(false).wasOk() && session.seek(0).wasOk() && session.play().wasOk()
            && session.positionInBeats() < 0.1, "D99 Record-only count-in leaves Play alone");
    auto direct = player->process(beatSamples);
    require(between(direct, 0) > 0.05f, "D99 Play without its count-in sounds at once");
    session.stop();
    // Record counts in through Tracktion (rec-only setting): the bar before the take is click only, then the
    // existing material plays (Merge) while the take records from the playhead.
    juce::String inputID;
    session.updateMidiInputs(); pump(250);
    // The hosted test device lists the "Any" input; nothing is played into it.
    for (const auto& d : session.midiInputs()) if (d.name == "Any") inputID = d.identifier;
    require(inputID.isNotEmpty() && session.setMidiInput(inputID).wasOk(), "D99 count-in: a MIDI input to record from");
    require(session.seek(4).wasOk(), "D99 record seek");
    { const auto recorded = session.record(); if (recorded.failed()) std::cout << recorded.getErrorMessage() << "\n";
      require(recorded.wasOk() && session.isRecording(), "D99 record with a count-in"); }
    auto preRecord = player->process(barSamples + beatSamples);
    // Tracktion's count-in starts half a beat earlier than the bar; its clicks are on the bar's beats.
    const int lead = beatSamples / 2;
    require(peakIn(preRecord, 0, lead - 64) < 1.0e-4f, "D99 nothing sounds before the first record count-in click");
    for (int beat = 0; beat < 4; ++beat)
    {
        require(peakIn(preRecord, lead + beat * beatSamples, beatSamples / 10) > 0.05f, "D99 each record count-in beat clicks");
        require(peakIn(preRecord, lead + beat * beatSamples + beatSamples / 2, beatSamples / 5) < 1.0e-4f,
                "D99 between the record count-in clicks it is silent");
    }
    require(peakIn(preRecord, lead + barSamples + beatSamples / 4, beatSamples / 5) > 0.05f, "D99 the take's material sounds from the start");
    session.stop();
    require(!session.isRecording(), "D99 the take stops");
    // Loop Record with the playhead outside the loop: Tracktion pre-rolls into the loop start, and that bar is
    // click only from its first sample (no blip of music before the first click), then the take's material plays.
    require(session.setLocators(locator::Kind::loop, locator::Range { 8, 12 }).wasOk() && session.setLooping(true).wasOk(),
            "D99 loop 8..12");
    require(session.seek(0).wasOk() && session.record().wasOk() && session.isRecording(), "D99 loop record with a count-in");
    auto looped = player->process(barSamples + beatSamples);
    require(peakIn(looped, 0, lead - 64) < 1.0e-4f, "D99 nothing sounds before the first loop count-in click");
    for (int beat = 0; beat < 4; ++beat)
    {
        require(peakIn(looped, lead + beat * beatSamples, beatSamples / 10) > 0.05f, "D99 each loop count-in beat clicks");
        require(peakIn(looped, lead + beat * beatSamples + beatSamples / 2, beatSamples / 5) < 1.0e-4f,
                "D99 between the loop count-in clicks it is silent");
    }
    require(peakIn(looped, lead + barSamples + beatSamples / 4, beatSamples / 5) > 0.05f, "D99 the loop's material sounds from its start");
    session.stop();
    require(session.setLooping(false).wasOk(), "D99 loop off");
    require(session.setCountIn(ProjectSession::CountIn::off).wasOk(), "D99 count-in off again");
    std::cout << "D99 count-in render PASS (Play, Record, loop Record); listening NOT VERIFIED\n";
}
// UI08: a press on the piano-roll keybed sounds that pitch through the selected track's own
// instrument, at the velocity of the press position. The engine graph is rendered here, so the note
// is proven as the instrument receives it; listening is separate evidence.
static void checkKeybedAudition(const juce::File& directory)
{
    struct AuditionInstrument : composer::HeldNoteInstrument
    {
        std::atomic<int> velocity { 0 };
        void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
        {
            ++blocks;
            audio.clear();
            for (const auto item : midi)
            {
                const auto message = item.getMessage();
                if (message.isNoteOn()) { held = true; ++noteOns; velocity = message.getVelocity(); }
                if (message.isNoteOff()) held = false;
                if (message.isAllNotesOff()) { held = false; velocity = 0; }
            }
        }
    };
    ProjectSession session(directory.getChildFile("KeybedAudition"));
    require(session.addPart(0, 0).wasOk(), "Keybed audition part");
    te::Engine* engine = nullptr;
    for (auto* candidate : te::Engine::getEngines())
        if (!candidate->getActiveEdits().getEdits().isEmpty()) { engine = candidate; break; }
    require(engine != nullptr, "Keybed audition needs the session engine");
    AuditionInstrument* instrument = nullptr;
    engine->getPluginManager().createPluginInstance = [&](const juce::PluginDescription& description, double, int, juce::String&)
        -> std::unique_ptr<juce::AudioPluginInstance>
    {
        if (description.name != "D08 test instrument") return {};
        auto instance = std::make_unique<AuditionInstrument>();
        instrument = instance.get();
        return instance;
    };
    juce::PluginDescription description;
    HeldNoteInstrument().fillInPluginDescription(description);
    require(session.loadInstrument(description).wasOk() && instrument != nullptr, "Host the audition instrument");
    auto* edit = engine->getActiveEdits().getEdits()[0];
    const te::HostedAudioDeviceInterface::Parameters params {
        .sampleRate = 44100.0, .blockSize = 512, .useMidiDevices = false,
        .inputChannels = 0, .outputChannels = 2 };
    auto player = te::test_utilities::createEnginePlayer(*edit, params);
    const auto process = [&player] { return player->process(512); };
    // The keybed gesture, exactly as the composer makes it: a pointer press on the piano keys.
    PianoRoll roll(session);
    roll.setSize(900, 520);
    roll.refresh();
    juce::Component* keys = nullptr;
    for (auto* child : roll.getChildren())
        if (child->getTitle() == "MIDI pitches") keys = child;
    require(keys != nullptr, "Keybed column exists for the audition");
    const juce::Rectangle<int> keyArea(0, -(127 - 72) * 18, keys->getWidth(), 128 * 18);
    const auto keyOf = [&keyArea](int pitch) { return composer::style::keybedKeyBounds(keyArea, pitch, 0, 127, 18); };
    const auto c4 = keyOf(60), e4 = keyOf(64);
    require(c4.has_value() && e4.has_value(), "Keybed keys are painted");
    const auto keyEvent = [keys](juce::Point<float> point, bool down)
    {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point,
            juce::ModifierKeys(down ? juce::ModifierKeys::leftButtonModifier : 0), 1.0f, 0, 0, 0, 0,
            keys, keys, juce::Time::getCurrentTime(), point, juce::Time::getCurrentTime(), 1, false);
    };
    const auto loud = juce::Point<float>(0.0f, c4->getCentreY());
    const auto soft = juce::Point<float>((float) keys->getWidth() - 1.0f, c4->getCentreY());
    const auto couldUndo = session.canUndo(), wasModified = session.isModified();
    process();
    require(!instrument->held, "An untouched keybed stays silent");
    keys->mouseDown(keyEvent(loud, true));
    process();
    require(instrument->held && instrument->velocity == 127,
        "Pressing the loud edge of a key sounds it at full velocity");
    keys->mouseUp(keyEvent(loud, false));
    process();
    require(!instrument->held, "Releasing the key releases the instrument note");
    keys->mouseDown(keyEvent(soft, true));
    process();
    require(instrument->held && instrument->velocity > 0 && instrument->velocity < 8,
        "Pressing the soft edge of the same key sounds it softly");
    keys->mouseDrag(keyEvent({ 0.0f, e4->getCentreY() }, true));
    process();
    require(instrument->held && instrument->noteOns == 3 && instrument->velocity == 127,
        "A glissando retriggers the key it reaches without leaving the previous note held");
    keys->mouseUp(keyEvent({ 0.0f, e4->getCentreY() }, false));
    process();
    require(!instrument->held, "Release after a glissando leaves nothing holding");
    require(session.isModified() == wasModified && session.canUndo() == couldUndo,
        "Keybed audition leaves the document and history untouched");
    std::cout << "UI08 keybed audition render PASS; listening NOT VERIFIED\n";
}

// D155: the notes pressed, moved in pitch or drawn in the note area sound on their own tracks, and nothing hangs.
static void checkNotePreview(const juce::File& directory)
{
    struct PreviewInstrument : composer::HeldNoteInstrument
    {
        std::array<std::atomic<int>, 128> down {};
        std::atomic<int> ons { 0 }, velocity { 0 };
        void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
        {
            audio.clear();
            for (const auto item : midi)
            {
                const auto message = item.getMessage();
                if (message.isAllNotesOff()) for (auto& count : down) count = 0;
                else if (message.isNoteOn()) { ++down[(size_t) message.getNoteNumber()]; ++ons; velocity = message.getVelocity(); }
                else if (message.isNoteOff() && down[(size_t) message.getNoteNumber()] > 0) --down[(size_t) message.getNoteNumber()]; // an all-notes-off may come first
            }
        }
        std::vector<int> held() const
        {
            std::vector<int> result;
            for (int pitch = 0; pitch < 128; ++pitch) if (down[(size_t) pitch] != 0) result.push_back(pitch);
            return result;
        }
    };
    using Pitches = std::vector<int>;
    ProjectSession session(directory.getChildFile("NotePreview"));
    te::Engine* engine = nullptr;
    for (auto* candidate : te::Engine::getEngines())
        if (!candidate->getActiveEdits().getEdits().isEmpty()) { engine = candidate; break; }
    require(engine != nullptr, "D155: the session engine");
    std::vector<PreviewInstrument*> instruments;
    engine->getPluginManager().createPluginInstance = [&](const juce::PluginDescription& description, double, int, juce::String&)
        -> std::unique_ptr<juce::AudioPluginInstance>
    {
        if (description.name != "D08 test instrument") return {};
        auto instance = std::make_unique<PreviewInstrument>();
        instruments.push_back(instance.get());
        return instance;
    };
    juce::PluginDescription description;
    HeldNoteInstrument().fillInPluginDescription(description);
    session.setNotePreview(true);
    require(session.addTrack().wasOk(), "D155: a second track");
    std::vector<juce::ValueTree> parts, low, high;
    for (int track = 0; track < 2; ++track)
    {
        require(session.selectTrack(track) && session.addPart(track, 0).wasOk(), "D155: a part per track");
        parts.push_back(session.selectedPart());
        require(session.loadInstrument(description).wasOk() && (int) instruments.size() == track + 1, "D155: an instrument per track");
        require(session.addNotes(track == 0 ? std::vector<NoteValue> { { 1, 1, 60, 90 }, { 2, 1, 64, 70 }, { 4, 1, 60, 50 } }
                                            : std::vector<NoteValue> { { 6, 1, 67, 40 } }, track == 0 ? low : high).wasOk(), "D155: notes");
    }
    require(session.selectParts(parts, parts[0]), "D155: both parts open");
    auto* edit = engine->getActiveEdits().getEdits()[0];
    const te::HostedAudioDeviceInterface::Parameters params {
        .sampleRate = 44100.0, .blockSize = 512, .useMidiDevices = false, .inputChannels = 0, .outputChannels = 2 };
    auto player = te::test_utilities::createEnginePlayer(*edit, params);
    PianoRoll roll(session);
    roll.setSize(1200, 700);
    roll.refresh();
    juce::Component* canvas = nullptr;
    for (auto* child : roll.getChildren())
        if (auto* viewport = dynamic_cast<juce::Viewport*>(child)) canvas = viewport->getViewedComponent();
    require(canvas != nullptr, "D155: the note area");
    const auto event = [canvas](juce::Point<float> point, int mods = 0)
    {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point,
            juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | mods), 1.0f, 0, 0, 0, 0,
            canvas, canvas, juce::Time::getCurrentTime(), point, juce::Time::getCurrentTime(), 1, false);
    };
    const auto zoom = session.viewZoom();
    const auto at = [&zoom](double start, int pitch) // the middle of a one-beat note
    { return juce::Point<float>((float) ((start + 0.5) * zoom.rollPixelsPerQuarter), (127.5f - (float) pitch) * (float) zoom.rollRowHeight); };
    const auto sounds = [&](const Pitches& first, const Pitches& second, const char* what)
    {
        player->process(512);
        if (instruments[0]->held() != first || instruments[1]->held() != second)
            for (const auto* instrument : instruments)
                for (const auto pitch : instrument->held()) std::cerr << "track " << (instrument == instruments[1]) << " holds " << pitch << '\n';
        require(instruments[0]->held() == first && instruments[1]->held() == second, what);
    };
    sounds({}, {}, "D155: silent before a press");
    const bool couldUndo = session.canUndo(), wasModified = session.isModified();

    canvas->mouseDown(event(at(1, 60)));
    sounds({ 60 }, {}, "D155: a pressed note sounds");
    require(instruments[0]->velocity == 90 && session.auditionedPitches()[60], "D155: at its own velocity, with its key lit");
    canvas->mouseUp(event(at(1, 60)));
    sounds({}, {}, "D155: release silences it");

    auto all = low; all.insert(all.end(), high.begin(), high.end());
    roll.setSelectedNotes(all);
    int before = instruments[0]->ons;
    canvas->mouseDown(event(at(2, 64)));
    sounds({ 60, 64 }, { 67 }, "D155: a selected note sounds the whole selection, each note on its own track");
    require(instruments[0]->ons == before + 2, "D155: a repeated pitch sounds once");
    canvas->mouseUp(event(at(2, 64)));
    sounds({}, {}, "D155: release silences every track");
    canvas->mouseDown(event(at(2, 64), juce::ModifierKeys::shiftModifier));
    sounds({}, {}, "D155: a Shift press that deselects is silent");
    canvas->mouseUp(event(at(2, 64), juce::ModifierKeys::shiftModifier));
    require(session.canUndo() == couldUndo && session.isModified() == wasModified, "D155: a preview leaves document and history untouched");

    roll.setSelectedNotes({});
    canvas->mouseDown(event(at(2, 64)));
    player->process(512);
    before = instruments[0]->ons;
    canvas->mouseDrag(event(at(3, 64)));
    sounds({ 64 }, {}, "D155: a move in time keeps the note");
    require(instruments[0]->ons == before, "D155: without retriggering it");
    canvas->mouseDrag(event(at(2, 65)));
    sounds({ 65 }, {}, "D155: a move in pitch sounds the new pitch only");
    roll.cancelGesture();
    sounds({}, {}, "D155: a cancelled drag leaves nothing sounding");
    canvas->mouseUp(event(at(2, 65)));

    roll.setTool(PianoRoll::Tool::draw);
    canvas->mouseDown(event(at(8, 62)));
    sounds({ 62 }, {}, "D155: a drawn note sounds");
    canvas->mouseUp(event(at(8, 62)));
    sounds({}, {}, "D155: and stops on release");
    roll.setTool(PianoRoll::Tool::paint);
    canvas->mouseDown(event(at(10, 62)));
    player->process(512);
    before = instruments[0]->ons;
    canvas->mouseDrag(event(at(12, 62)));
    sounds({ 62 }, {}, "D155: a painted note sounds");
    require(instruments[0]->ons > before, "D155: the same pitch in the next cell sounds again");
    canvas->mouseUp(event(at(12, 62)));
    roll.setTool(PianoRoll::Tool::erase);
    canvas->mouseDown(event(at(1, 60)));
    sounds({}, {}, "D155: Erase is silent");
    roll.cancelGesture();
    roll.setTool(PianoRoll::Tool::select);

    canvas->mouseDown(event(at(1, 60)));
    sounds({ 60 }, {}, "D155: sounding before the switch");
    session.setNotePreview(false);
    sounds({}, {}, "D155: switching off releases it");
    canvas->mouseUp(event(at(1, 60)));
    canvas->mouseDown(event(at(1, 60)));
    require(session.auditionKeyDown(64, 100).wasOk(), "D155: a silenced key is no error");
    sounds({}, {}, "D155: off, notes and keys are silent");
    canvas->mouseUp(event(at(1, 60)));
    session.setNotePreview(true);
    // A key plays the track that is selected now, not the one the last key played.
    require(session.auditionKeyDown(64, 100).wasOk(), "D155: a key on the first track");
    session.auditionKeyUp(64);
    require(session.selectTrack(1) && session.auditionKeyDown(64, 100).wasOk(), "D155: a key on the second track");
    sounds({}, { 64 }, "D155: the key follows the selected track");
    session.stop();
    sounds({}, {}, "D155: Stop releases a held preview");
    std::cout << "D155 note preview render PASS; listening NOT VERIFIED\n";
}

// D59.3a: an instrument rack in the Plugin slot sounds when played live: the slot's instrument
// wrapped in a rack, and an instrument chosen while the slot holds a rack. Notes are injected live,
// as the keybed and a MIDI input deliver them, with the transport stopped.
static void checkInstrumentRackLive(const juce::File& directory)
{
    struct AudibleInstrument : composer::HeldNoteInstrument
    {
        void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
        {
            HeldNoteInstrument::processBlock(audio, midi);
            if (held)
                for (int c = 0; c < audio.getNumChannels(); ++c)
                    juce::FloatVectorOperations::fill(audio.getWritePointer(c), 0.125f, audio.getNumSamples());
        }
    };
    ProjectSession session(directory.getChildFile("InstrumentRackLive"));
    require(session.addPart(0, 0).wasOk(), "D59.3a live: a part");
    te::Engine* engine = nullptr;
    for (auto* candidate : te::Engine::getEngines())
        if (!candidate->getActiveEdits().getEdits().isEmpty()) { engine = candidate; break; }
    require(engine != nullptr, "D59.3a live: the session engine");
    engine->getPluginManager().createPluginInstance = [](const juce::PluginDescription& description, double, int, juce::String&)
        -> std::unique_ptr<juce::AudioPluginInstance>
    { return description.name == "D08 test instrument" ? std::make_unique<AudibleInstrument>() : nullptr; };
    juce::PluginDescription description;
    composer::HeldNoteInstrument().fillInPluginDescription(description);
    auto* edit = engine->getActiveEdits().getEdits()[0];
    const te::HostedAudioDeviceInterface::Parameters params {
        .sampleRate = 44100.0, .blockSize = 512, .useMidiDevices = false, .inputChannels = 0, .outputChannels = 2 };
    const auto track = session.selectedTrackIdentity();
    const auto sounds = [&](const char* what)
    {
        auto player = te::test_utilities::createEnginePlayer(*edit, params);
        player->process(512);
        require(session.auditionKeyDown(60, 100).wasOk(), what);
        float peak = 0;
        for (int i = 0; i < 4; ++i) { const auto out = player->process(512); peak = std::max(peak, out.getMagnitude(0, 0, out.getNumSamples())); }
        session.auditionKeyUpAll();
        player->process(512);
        return peak > 0.05f;
    };
    require(session.loadInstrument(description).wasOk(), "D59.3a live: host the instrument");
    require(sounds("D59.3a live: play the plain instrument"), "D59.3a live: the plain instrument sounds");
    require(session.wrapInstrumentInRack(track).wasOk(), "D59.3a live: wrap it in a rack");
    require(sounds("D59.3a live: play the wrapped instrument"), "D59.3a live: the wrapped instrument sounds");
    require(session.removeInstrument().wasOk() && session.instrumentRack(track).isEmpty(), "D59.3a live: empty the slot");
    require(session.addInstrumentRack(track).wasOk(), "D59.3a live: a new instrument rack");
    require(session.loadInstrument(description).wasOk(), "D59.3a live: choose an instrument for the rack's slot");
    const auto rack = session.rack(session.instrumentRack(track));
    require(rack && rack->nodes.size() == 3 && rack->cables.size() == 2, "D59.3a live: the instrument joins the rack: MIDI in, audio out, no passthrough");
    require(sounds("D59.3a live: play the rack"), "D59.3a live: the instrument in the new rack sounds");
    // The graph's Plugin… menu goes through the same loader, so a late-loading instrument is cabled too.
    require(session.addRackPlugin(rack->id, description, { 0.5f, 0.8f }).wasOk(), "D59.3a live: a second instrument from the node menu");
    const auto layered = session.rack(rack->id);
    int toOut = 0;
    for (const auto& cable : layered->cables) if (cable.dest == ProjectSession::rackOutput && !cable.midi) ++toOut;
    require(layered->nodes.size() == 4 && toOut == 2, "D59.3a live: both instruments reach Rack Out");
    require(session.undo() && session.rack(rack->id)->nodes.size() == 3, "D59.3a live: one undo step removes the second instrument");
    std::cout << "D59.3a instrument rack live render PASS; listening NOT VERIFIED\n";
}

// D53: Play playlist starts at the first entry, jumps at each block end and stops after the last.
// Needs a message-thread timer close to wall time, which a virtual runner cannot hold: only in PlaylistTiming.
static void checkPlaylistPlayback(const juce::File& directory)
{
    ProjectSession session(directory.getChildFile("PlaylistPlayback"));
    // Content past the blocks keeps Tracktion from stopping at the end of an empty edit.
    require(session.newComposition().wasOk() && session.addPart(0, 0, 16).wasOk(), "Playlist fixture");
    int a = 0, b = 0;
    // Quarter-beat blocks: the headless test device stops on its own after about 1.5 beats of playback.
    require(session.addArrangementBlock(0, 0.25, "A", &a).wasOk() && session.addArrangementBlock(4, 4.25, "B", &b).wasOk(), "Two short blocks");
    require(session.startPlaylist().failed(), "An empty playlist does not play");
    require(session.setPlaylist({ b, a, b }).wasOk(), "Playlist B A B");
    require(session.startPlaylist().wasOk() && session.isPlaying() && session.playlistPlayback()
            && session.playlistCurrentEntry() == 0 && std::abs(session.positionInBeats() - 4) < 0.05, "Play starts at the first entry");
    std::vector<int> entries;
    double worstOverrun = 0;
    for (int i = 0; i < 200 && session.playlistPlayback(); ++i)
    {
        pump(15);
        const auto entry = session.playlistCurrentEntry();
        if (entry >= 0 && (entries.empty() || entries.back() != entry)) entries.push_back(entry);
        const auto now = session.positionInBeats();
        const auto end = now >= 4 ? 4.25 : 0.25;
        worstOverrun = std::max(worstOverrun, now - end);
    }
    require(entries == std::vector<int> { 0, 1, 2 }, "Every entry plays in order");
    require(!session.playlistPlayback() && !session.isPlaying(), "The playlist stops after its last entry");
    // Block-end jumps are posted to the engine; only the final stop runs on the message thread.
    require(worstOverrun < 0.03, "No block plays past its end (engine-posted jumps)");
    require(session.startPlaylist().wasOk(), "Play again");
    pump(100);
    session.stop();
    pump(60);
    require(!session.playlistPlayback(), "A transport stop ends playlist playback");
    // An entry that starts exactly where the previous one ends needs no jump: the first one still plays through.
    int c = 0, d = 0;
    require(session.addArrangementBlock(8, 8.25, "C", &c).wasOk() && session.addArrangementBlock(8.25, 8.5, "D", &d).wasOk()
            && session.setPlaylist({ c, d }).wasOk() && session.startPlaylist().wasOk(), "Playlist of two adjacent blocks");
    pump(15);
    require(session.playlistCurrentEntry() == 0 && session.positionInBeats() < 8.2, "The first of two adjacent entries plays, not skipped");
    entries.clear();
    for (int i = 0; i < 200 && session.playlistPlayback(); ++i)
    {
        pump(15);
        if (const auto entry = session.playlistCurrentEntry(); entry >= 0 && (entries.empty() || entries.back() != entry)) entries.push_back(entry);
    }
    if (entries != std::vector<int> { 0, 1 } || session.isPlaying()) // say what a failing machine saw
    {
        std::cerr << "adjacent entries seen:";
        for (const auto entry : entries) std::cerr << ' ' << entry;
        std::cerr << "; playing " << session.isPlaying() << "; playlist " << session.playlistPlayback()
                  << "; beat " << session.positionInBeats() << std::endl;
    }
    require(entries == std::vector<int> { 0, 1 } && !session.isPlaying(), "Adjacent entries play in order and stop after the last");
}
void checkSessionRecovery(const juce::String& executable, const juce::File& directory)
{
    for (const auto* scenario : { "Untitled", "Saved", "Missing input" })
    {
        const bool saved = juce::String(scenario) != "Untitled", missing = juce::String(scenario) == "Missing input";
        const auto fixture = directory.getChildFile(scenario);
        require(fixture.createDirectory().wasOk(), "Create recovery fixture directory");
        juce::ChildProcess child;
        require(child.start(juce::StringArray { executable, "--recovery-crash-fixture", fixture.getFullPathName(),
                                                saved ? "saved" : "untitled" }, 0), "Start capture fixture");
        const auto ready = fixture.getChildFile("Ready");
        for (int i = 0; i < 300 && !ready.existsAsFile() && child.isRunning(); ++i) juce::Thread::sleep(50);
        const bool capturing = ready.existsAsFile() && child.isRunning();
        child.kill();
        require(child.waitForProcessToFinish(5000) && capturing, "Kill the process during a running capture");

        ProjectSession session(fixture.getChildFile("AudioRecording"));
        const auto original = fixture.getChildFile("Original.composer");
        const auto originalXml = projectPackage::editFile(original).loadFileAsString();
        const auto entries = recovery::available(session.recoveryDirectory());
        require(entries.size() == 1 && entries[0].original == (saved ? original : juce::File()), "Find the interrupted session");
        const auto entry = entries[0].checkpoint;
        if (missing)
            for (const auto& manifest : entry.findChildFiles(juce::File::findFiles, false, "Capture-*.xml"))
                if (const auto input = juce::XmlDocument::parse(manifest); input && input->getIntAttribute("channels") == 1)
                    require(juce::File(input->getStringAttribute("source")).deleteFile(), "Simulate an unavailable input file");
        const auto incomplete = entry.getSiblingFile("Writing-interrupted");
        require(incomplete.createDirectory().wasOk(), "Leave an interrupted publication on disk");
        require(recovery::available(session.recoveryDirectory()).size() == 1, "Ignore incomplete publications");
        const auto work = fixture.getChildFile("Recovered-work");
        require(recovery::stageOpen(entry, work), "Prepare a separate working copy");
        bool finished = false;
        auto result = juce::Result::fail("Recovery did not finish");
        auto loader = session.openAsync(work, [&](juce::Result outcome) { result = outcome; finished = true; }, entry);
        for (int i = 0; i < 400 && !finished; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(25);
        require(result.wasOk() && session.isModified() && session.file() == juce::File(), "Open as an unsaved recovery copy");
        require(session.trackIdentity(0).getProperty("name").toString() == "Unsaved MIDI track", "Keep unsaved track changes");
        require(session.notes().size() == 1 && session.automationPoints(session.trackIdentity(0), "channel/volume").size() == 2,
                "Keep unsaved MIDI notes and automation");
        const auto notice = session.takeRecoveryNotice();
        require(notice.contains("Partial audio takes: ") && notice.contains("Audio unavailable") == missing, "Identify partial passes and restore both inputs");
        int mono = 0, stereo = 0, partial = 0;
        juce::AudioFormatManager formats; formats.registerBasicFormats();
        for (const auto& part : session.parts())
            if (part.audio)
            {
                const auto view = session.audioPart(part.identity);
                require(view.has_value() && view->file.existsAsFile(), "Recovered audio is owned by the working package");
                const std::unique_ptr<juce::AudioFormatReader> audio(formats.createReaderFor(view->file));
                require(audio && audio->sampleRate == 48000 && audio->lengthInSamples > 0, "Recovered audio is readable at the input rate");
                require(std::abs(part.start - 8) < 0.01, "All passes keep their alignment at the loop start");
                if (audio->numChannels == 1) ++mono;
                if (audio->numChannels == 2) ++stereo;
                if (part.name.contains("partial")) { require(part.length < 5.0, "Partial pass keeps its actual extent"); ++partial; }
            }
        require((missing ? mono == 0 : mono >= 2) && stereo >= 2 && partial == (missing ? 1 : 2),
                "Keep complete and partial passes for every usable input");
        const auto kept = fixture.getChildFile("Kept.composer");
        require(session.save(kept).wasOk() && recovery::available(session.recoveryDirectory()).empty(), "Save As retires the recovery copy");
        require(projectPackage::editFile(original).loadFileAsString() == originalXml, "Original save has not changed");
    }
    directory.deleteRecursively();
    std::cout << "PASS: forced exit during mono and stereo loop capture, recovery and Save As" << std::endl;
}

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI initialise;
    // UI13: the checks never run the message loop, so a transition would stay where it started.
    composer::style::motion::setEnabled(false);
    const auto directory = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("ComposerTransportTests-" + juce::Uuid().toString());
    try
    {
        if (argc > 1 && juce::String(argv[1]) == "--play-startup")
        {
            checkPlaybackStartup();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--live-latency")
        {
            for (int block : {128, 256}) checkLiveInputWithPeerAdvance(block);
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--live-changes")
        {
            for (int block : {128, 256}) checkLiveChanges(block, argc > 2);
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--audio-editing")
        {
            checkAudioEditingPlayback();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--audio-fades")
        {
            checkAudioFadePlayback();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--stretch")
        {
            checkStretchPlayback();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--audio-quantise")
        {
            checkAudioQuantisePlayback();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--stretch-modes")
        {
            checkStretchModePlayback();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--transposition")
        {
            checkTranspositionPlayback();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--ara") return checkAraPlayback(); // 77: Melodyne is not installed
        if (argc > 1 && juce::String(argv[1]) == "--track-ara") return checkTrackAra(); // D123; 77: Melodyne is not installed
        if (argc > 1 && juce::String(argv[1]) == "--audio-process")
        {
            checkAudioProcessPlayback();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--gain-curve")
        {
            checkGainCurvePlayback();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--glue")
        {
            checkGluePlayback();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--render")
        {
            checkRenderPlayback();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--offline-effects")
        {
            checkOfflineEffects();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--rack-undo")
        {
            checkRackUndoPlayback();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--freeze")
        {
            checkFreezePlayback();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--instrument-outputs")
        {
            checkInstrumentOutputs();
            checkChangedOutputs();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--linked-tracks")
        {
            checkLinkedTracks();
            checkLinkedTrackModel();
            checkLinkedTrackGroup();
            checkLinkedTrackPlayback();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--disable")
        {
            checkDisablePlayback();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--instrument-recall")
        {
            checkInstrumentRecallPlayback();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--conversion")
        {
            checkConversionMetering();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--mix-accuracy")
        {
            checkMixAccuracy();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--invalid-samples")
        {
            checkInvalidSamplesPlayback();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--playlist-timing")
        {
            checkPlaylistPlayback(directory);
            directory.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--bounce")
        {
            checkBouncePlayback();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--merge")
        {
            checkMergePlayback();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--track-input")
        {
            checkTrackInputPlayback();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--track-kinds")
        {
            checkTrackKindPlayback();
            return 0;
        }
        if (argc > 3 && juce::String(argv[1]) == "--recovery-crash-fixture")
        {
            checkAudioRecording(juce::File(argv[2]), true, juce::String(argv[3]) == "saved");
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--session-recovery")
        {
            checkSessionRecovery(juce::File::getSpecialLocation(juce::File::currentExecutableFile).getFullPathName(), directory);
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--evo16-recording-stop")
        {
            checkEvoRecordingStop(directory);
            require(directory.deleteRecursively(), "Remove temporary EVO 16 session");
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--audio-recording")
        {
            checkAudioRecording(directory);
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--audio-takes")
        {
            checkAudioTakes(directory);
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--takes")
        {
            checkNativeTakes(directory);
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--capture")
        {
            checkCaptureSelection();
            checkNativeCapture(directory);
            return 0;
        }
        checkCaptureSelection();
        checkLatencySettings(directory);
        checkLatencyPlayback();
        if (argc > 1 && juce::String(argv[1]) == "--latency") return 0;
        checkTapTempo(directory);
        checkConductor(directory);
        checkSparseAudioInputs(directory);
        checkAudioInputs(directory);
        checkAudioRecovery(directory);
        checkMonitorFx(directory);
        checkTrackStatePlayback();
        {
            ProjectSession session(directory);
            session.setAutoMonitoring(ProjectSession::AutoMonitoring::manual); // D15 manual semantics below
            require(!session.isPlaying() && session.positionInBeats() == 0 && session.tempo() == 120, "Initial transport");
            require(session.midiInputID().isEmpty() && !session.monitoring() && !session.isRecording(), "Initial recording settings");
            require(session.record().failed() && session.setMidiInput("missing-input").failed(), "Reject missing recording input");
            session.setMonitoring(true);
            require(session.monitoring() && session.undo() && !session.monitoring() && session.redo() && session.monitoring(), "Monitoring uses Tracktion history");
            require(session.newComposition().wasOk(), "Reset recording settings test");
            require(session.canPlay() && !session.isPlaying(), "Unvoiced project permits explicit transport playback");
            require(session.seek(8).wasOk() && std::abs(session.positionInBeats() - 8) < 1e-8, "Beat seek");
            for (double bad : {-1.0, 1000001.0, std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()})
                require(session.seek(bad).failed() && std::abs(session.positionInBeats() - 8) < 1e-8, "Invalid seek preserves position");
            require(!session.isModified() && !session.canUndo(), "Transport navigation leaves musical history clean");
            for (double bad : {19.0, 301.0, std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()})
                require(session.setTempo(bad).failed() && session.tempo() == 120, "Tempo validation");
            require(session.setTempo(90).wasOk() && session.tempo() == 90 && session.isModified() && std::abs(session.positionInBeats() - 8) < 1e-8, "Tempo edit preserves musical position");
            require(session.undo() && session.tempo() == 120, "Undo tempo");
            require(session.redo() && session.tempo() == 90, "Redo tempo");
            require(session.setMidiOutput("missing-device").failed() && session.midiOutputID().isEmpty(), "Unavailable output rejected");
            require(session.addTrack().wasOk() && session.addPart(1, 8, 8).wasOk()
                && session.selectedPartStartInBeats() == 8, "Piano-roll origin follows selected part");
            require(session.seek(10).wasOk() && std::abs(session.positionInBeats() - session.selectedPartStartInBeats() - 2) < 1e-8,
                "Absolute transport maps to part-local playhead");
            require(session.save(directory.getChildFile("Ruler.composer")).wasOk(), "Save before ruler navigation");
            const auto selectedPart = session.selectedPart();
            const auto selectedTrack = session.selectedTrackIdentity();
            const auto couldUndo = session.canUndo();
            require(session.seekInSelectedPart(2.5).wasOk() && std::abs(session.positionInBeats() - 10.5) < 1e-8
                && !session.isPlaying() && !session.isModified() && session.canUndo() == couldUndo
                && session.selectedPart() == selectedPart && session.selectedTrackIdentity() == selectedTrack,
                "Part-local ruler seek moves transport without changing document or selections");
            for (double bad : {-1.0, 8.01, std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()})
                require(session.seekInSelectedPart(bad).failed() && std::abs(session.positionInBeats() - 10.5) < 1e-8,
                    "Invalid local ruler positions preserve transport");
            require(session.seekInSelectedPart(0).wasOk() && std::abs(session.positionInBeats() - 8) < 1e-8
                && session.seekInSelectedPart(8).wasOk() && std::abs(session.positionInBeats() - 16) < 1e-8,
                "Ruler can seek to both part boundaries");
            require(session.scrub(10.75).wasOk() && std::abs(session.positionInBeats() - 10.75) < 1e-8
                && !session.isModified() && session.canUndo() == couldUndo,
                "Ruler drag scrub moves the transport without musical history");
            require(session.scrubInSelectedPart(2.25).wasOk() && std::abs(session.positionInBeats() - 10.25) < 1e-8
                && session.selectedPart() == selectedPart && session.selectedTrackIdentity() == selectedTrack,
                "Part-local drag scrub follows the selected part's start");
            for (double bad : {-1.0, 1000001.0, std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()})
                require(session.scrub(bad).failed() && std::abs(session.positionInBeats() - 10.25) < 1e-8,
                    "Invalid drag scrub preserves position");
            for (double bad : {-0.5, 8.01, std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()})
                require(session.scrubInSelectedPart(bad).failed() && std::abs(session.positionInBeats() - 10.25) < 1e-8,
                    "Invalid part-local drag scrub preserves transport");
            require(session.seek(10).wasOk(), "Restore position before moving part");
            require(session.movePart(session.selectedPart(), 1, 12).wasOk()
                && session.selectedPartStartInBeats() == 12 && session.positionInBeats() < session.selectedPartStartInBeats(),
                "Playhead before part remains outside piano-roll range");
            require(session.undo() && session.selectedPartStartInBeats() == 8, "Undo restores playhead origin");
            session.stop(); session.stop();
            require(!session.isPlaying(), "Stop is idempotent");
            const auto file = directory.getChildFile("Transport.composer");
            require(session.save(file).wasOk() && session.newComposition().wasOk() && session.open(file).wasOk()
                && session.tempo() == 90 && !session.isPlaying(), "Tempo persists without auto playback");
        }
        if (argc > 1 && juce::String(argv[1]) == "--hosted")
        {
            checkHostedInstrument(directory, true);
            std::cout << "Hosted native clock/panic PASS; listening NOT VERIFIED\n";
        }
        if (argc > 1 && juce::String(argv[1]) == "--audio-settings")
        {
            juce::AudioDeviceManager::AudioDeviceSetup chosen;
            {
                ProjectSession session(directory);
                require(session.initialisePlayback().wasOk(), "Initialise native audio output");
                pump(200);
                std::vector<juce::ValueTree> notes;
                require(session.addNotes({{0, 1, 60, 90}}, notes).wasOk()
                    && session.save(directory.getChildFile("AudioSettings.composer")).wasOk(), "Saved note before device configuration");
                auto settings = session.createAudioSettings();
                auto& devices = settings->deviceManager;
                require(devices.getCurrentAudioDevice() != nullptr, "Audio settings needs an available native output");
                devices.getAudioDeviceSetup(chosen);
                require(chosen.inputChannels.isZero() && !chosen.outputChannels.isZero(), "Output-only setup");
                const auto sizes = devices.getCurrentAudioDevice()->getAvailableBufferSizes();
                if (!sizes.isEmpty()) chosen.bufferSize = sizes.getLast();
                require(devices.setAudioDeviceSetup(chosen, true).isEmpty(), "Apply chosen native setup");
                pump(200);
                require(!session.isPlaying() && !session.isModified(), "Device settings leave saved project clean");
                require(session.undo() && session.notes().empty() && session.redo() && session.notes().size() == 1,
                    "Device settings preserve musical undo/redo without an intervening transaction");
                require(session.play().wasOk() && session.instrumentName() == "None",
                    "Audio-only transport starts without inventing a MIDI instrument");
                session.stop();
                const auto outputs = session.audioOutputs();
                require(!outputs.empty(), "Enumerate available native audio output groups");
                const auto first = session.selectedTrackIdentity();
                require(session.addTrack().wasOk(), "Second independent audio destination");
                const auto second = session.selectedTrackIdentity();
                require(session.setAudioOutput(outputs.front().identifier, first).wasOk()
                    && session.audioOutputID(first) == outputs.front().identifier
                    && session.audioOutputID(second).isEmpty(), "Route explicit track to audio interface, not current selection");
                require(session.undo() && session.audioOutputID(first).isEmpty() && session.redo()
                    && session.audioOutputID(first) == outputs.front().identifier, "Audio route uses Tracktion history");
                require(session.setAudioOutput("missing-output", first).failed()
                    && session.audioOutputID(first) == outputs.front().identifier, "Unavailable output preserves current audio route");
                const auto audioProject = directory.getChildFile("AudioRoutes.composer");
                require(session.save(audioProject).wasOk() && session.open(audioProject).wasOk()
                    && session.audioOutputID(session.trackIdentity(0)) == outputs.front().identifier
                    && session.audioOutputID(session.trackIdentity(1)).isEmpty(), "Independent native audio destinations persist");
                std::cout << "Audio route selected: " << outputs.front().name << "\n";
            }
            {
                ProjectSession reopened(directory);
                auto settings = reopened.createAudioSettings();
                juce::AudioDeviceManager::AudioDeviceSetup restored;
                settings->deviceManager.getAudioDeviceSetup(restored);
                require(restored.outputDeviceName == chosen.outputDeviceName
                    && restored.outputChannels == chosen.outputChannels && restored.inputChannels.isZero()
                    && restored.sampleRate == chosen.sampleRate && restored.bufferSize == chosen.bufferSize,
                    "Native audio output, channels, sample rate and buffer persist across sessions");
                settings->deviceManager.closeAudioDevice();
                require(reopened.initialisePlayback().failed(), "Missing audio clock reports recovery");
                auto recovery = reopened.createAudioSettings();
                require(recovery != nullptr && !reopened.isPlaying(), "Settings remain accessible with no audio device");
            }
            std::cout << "Native audio settings persistence PASS; listening/hardware routing NOT VERIFIED\n";
        }
        // D90: a punch take keeps only what it captured between punch in and out, in its own undo step.
        if (argc > 1 && juce::String(argv[1]) == "--punch")
        {
            Receiver receiver;
            const auto name = "Composer punch " + juce::Uuid().toString();
            auto destination = juce::MidiInput::createNewDevice(name + " destination", &receiver);
            auto source = juce::MidiOutput::createNewDevice(name + " source");
            require(destination && source, "Create native software MIDI ports");
            destination->start();
            ProjectSession session(directory.getChildFile("Punch"));
            require(session.initialisePlayback().wasOk(), "Native punch clock");
            pump(1400);
            juce::String inputID, outputID;
            for (auto d : session.midiInputs()) if (d.name == name + " source") inputID = d.identifier;
            for (auto d : session.midiOutputs()) if (d.name == name + " destination") outputID = d.identifier;
            require(inputID.isNotEmpty() && outputID.isNotEmpty(), "Discover native MIDI ports");
            require(session.setMidiInput(inputID).wasOk() && session.setMidiOutput(outputID).wasOk(), "Choose track input/output");
            const auto part = session.parts()[0].identity;
            std::vector<juce::ValueTree> added;
            require(session.selectPart(part) && session.addNotes({ { 0.5, 0.5, 60, 70 } }, added).wasOk(), "A note before the punch zone");
            require(session.setTempo(120).wasOk() && session.setLocators(locator::Kind::punch, locator::Range { 2, 4 }).wasOk(),
                    "Punch 2..4 at 120 BPM: one to two seconds");
            session.setPunchEnabled(true);
            session.updateMidiInputs(); pump(250);
            const auto started = juce::Time::getMillisecondCounterHiRes();
            const auto until = [&](double seconds)
            { pump(std::max(1, static_cast<int>(started + seconds * 1000.0 - juce::Time::getMillisecondCounterHiRes()))); };
            const auto note = [&](int pitch, double on, double off)
            {
                until(on); source->sendMessageNow(juce::MidiMessage::noteOn(1, pitch, (juce::uint8) 90));
                until(off); source->sendMessageNow(juce::MidiMessage::noteOff(1, pitch));
            };
            require(session.seek(0).wasOk() && session.record().wasOk() && session.isRecording(), "Record with punch on");
            note(62, 0.3, 0.45);  // beat 0.6: before punch in
            note(64, 1.3, 1.45);  // beat 2.6: kept
            note(65, 1.85, 2.3);  // beat 3.7, released at 4.6: kept, cut at punch out
            note(67, 2.6, 2.75);  // beat 5.2: after punch out
            until(2.4);
            session.updateRecordingPreview();
            const auto preview = session.recordingPreview();
            require(preview && std::none_of(preview->notes.begin(), preview->notes.end(), [](const NoteEdit& n)
                    { return n.value.pitch == 62 || n.value.pitch == 67; }),
                    "The recording preview shows only punched notes");
            until(3.0);
            session.stop(); pump(200);
            std::vector<NoteValue> all;
            for (const auto& p : session.parts())
                for (const auto& n : session.notes(p.identity))
                    all.push_back({ p.start + n.value.start, n.value.duration, n.value.pitch, n.value.velocity });
            const auto find = [&all](int pitch) { return std::find_if(all.begin(), all.end(), [pitch](const NoteValue& n) { return n.pitch == pitch; }); };
            require(all.size() == 3 && find(60) != all.end() && find(64) != all.end() && find(65) != all.end(),
                    "Only the punched notes are kept, beside the existing one");
            require(find(64)->start >= 2 && find(65)->start >= 2 && std::abs(find(65)->start + find(65)->duration - 4) < 1.0e-6,
                    "A note held past punch out ends on it");
            require(session.undo(), "Undo the take");
            all.clear();
            for (const auto& p : session.parts())
                for (const auto& n : session.notes(p.identity)) all.push_back(n.value);
            require(all.size() == 1 && all[0].pitch == 60, "One undo removes the whole punched take");
            require(session.redo(), "Redo the take");

            // A take on an empty track: the part it creates keeps only the punch zone.
            require(session.addTrack().wasOk() && session.setMidiInput(inputID).wasOk()
                        && session.setMidiOutput("", session.trackIdentity(0)).wasOk() && session.setMidiOutput(outputID).wasOk(),
                    "A second, empty track records");
            const auto second = session.selectedTrackIdentity();
            session.updateMidiInputs(); pump(250);
            const auto restarted = juce::Time::getMillisecondCounterHiRes();
            const auto at = [&](double seconds)
            { pump(std::max(1, static_cast<int>(restarted + seconds * 1000.0 - juce::Time::getMillisecondCounterHiRes()))); };
            require(session.seek(0).wasOk() && session.record().wasOk(), "Record the empty track");
            at(0.3); source->sendMessageNow(juce::MidiMessage::noteOn(1, 70, (juce::uint8) 90));
            at(0.45); source->sendMessageNow(juce::MidiMessage::noteOff(1, 70));
            at(1.4); source->sendMessageNow(juce::MidiMessage::noteOn(1, 72, (juce::uint8) 90));
            at(1.55); source->sendMessageNow(juce::MidiMessage::noteOff(1, 72));
            at(2.8);
            session.stop(); pump(200);
            std::vector<PartInfo> created;
            for (const auto& p : session.parts()) if (session.trackIdentity(p.track) == second) created.push_back(p);
            require(created.size() == 1 && std::abs(created[0].start - 2) < 1.0e-6 && std::abs(created[0].length - 2) < 1.0e-6
                        && session.notes(created[0].identity).size() == 1 && session.notes(created[0].identity)[0].value.pitch == 72,
                    "The take's new part spans the punch zone and holds only the punched note");
            // Beat 2.8 in the project is 0.8 into the trimmed part: the editor reads part-local beats.
            const auto local = session.notes(created[0].identity)[0].value.start;
            require(local > 0.6 && local < 1.0, "Trimming the new part keeps the note on its absolute beat");
            // Punch on without a range refuses before anything starts.
            require(session.setLocators(locator::Kind::punch, std::nullopt).wasOk() && session.record().failed() && !session.isRecording(),
                    "Punch on without a range refuses to record");
            std::cout << "D90 native software MIDI punch PASS; physical MIDI timing and listening NOT VERIFIED\n";
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--tap-midi")
        {
            // D40 over native software MIDI: learn a note, then the trigger taps and never reaches the track.
            Receiver receiver;
            const auto name = "Composer tap " + juce::Uuid().toString();
            auto destination = juce::MidiInput::createNewDevice(name + " destination", &receiver);
            auto source = juce::MidiOutput::createNewDevice(name + " source");
            require(destination && source, "Create native software MIDI ports");
            destination->start();
            ProjectSession session(directory.getChildFile("TapMidi"));
            require(session.initialisePlayback().wasOk(), "Native tap clock");
            pump(1400);
            juce::String inputID, outputID;
            for (auto d : session.midiInputs()) if (d.name == name + " source") inputID = d.identifier;
            for (auto d : session.midiOutputs()) if (d.name == name + " destination") outputID = d.identifier;
            require(inputID.isNotEmpty() && outputID.isNotEmpty(), "Discover native MIDI ports");
            require(session.setMidiInput(inputID).wasOk() && session.setMidiOutput(outputID).wasOk(), "Choose track input/output");
            session.setMonitoring(true); session.updateMidiInputs(); pump(250);
            const auto received = [&](int pitch)
            {
                std::lock_guard lock(receiver.mutex);
                return std::count_if(receiver.messages.begin(), receiver.messages.end(), [pitch](const auto& m)
                { return m.isNoteOn() && m.getNoteNumber() == pitch; });
            };
            const auto hit = [&](int pitch, int gapMs)
            {
                source->sendMessageNow(juce::MidiMessage::noteOn(1, pitch, (juce::uint8) 100));
                pump(60);
                source->sendMessageNow(juce::MidiMessage::noteOff(1, pitch));
                pump(gapMs - 60);
            };
            session.learnTapTrigger(true);
            require(session.learningTapTrigger(), "Learning armed");
            hit(70, 300);
            require(!session.learningTapTrigger() && session.tapTrigger() && session.tapTrigger()->number == 70
                        && session.tapTrigger()->device == name + " source",
                    "The next note-on from the device becomes the trigger");
            const auto before = received(70);
            const auto tempo = session.tempo();
            for (int i = 0; i < 4; ++i) hit(70, 400);
            require(received(70) == before && session.tempo() != tempo && std::abs(session.tempo() - 150) < 8,
                    "The trigger taps about 150 BPM and never reaches the monitored track");
            hit(62, 200);
            require(received(62) == 1, "Other notes still reach the track");
            session.setTapTrigger(std::nullopt); pump(200);
            hit(70, 200);
            require(received(70) == before + 1, "A cleared trigger passes through again");
            std::cout << "D40 native software MIDI tap trigger PASS (tempo " << session.tempo()
                      << "); hardware NOT VERIFIED\n";
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--recording")
        {
            Receiver receiver;
            const auto name = "Composer recording " + juce::Uuid().toString();
            auto destination = juce::MidiInput::createNewDevice(name + " destination", &receiver);
            auto source = juce::MidiOutput::createNewDevice(name + " source");
            require(destination && source, "Create native software MIDI ports");
            destination->start();
            ProjectSession session(directory);
            require(session.initialisePlayback().wasOk(), "Native recording clock");
            pump(1400);
            juce::String inputID, outputID;
            for (auto d : session.midiInputs()) if (d.name == name + " source") inputID = d.identifier;
            for (auto d : session.midiOutputs()) if (d.name == name + " destination") outputID = d.identifier;
            require(inputID.isNotEmpty() && outputID.isNotEmpty(), "Discover native MIDI ports");
            require(session.setMidiInput(inputID).wasOk() && session.setMidiOutput(outputID).wasOk(), "Choose track input/output");
            auto received = [&]
            {
                std::lock_guard lock(receiver.mutex);
                return std::count_if(receiver.messages.begin(), receiver.messages.end(), [](const auto& m)
                { return m.isNoteOn() && m.getNoteNumber() == 62 && m.getVelocity() == 93; });
            };
            auto send = [&]
            {
                source->sendMessageNow(juce::MidiMessage::noteOn(1, 62, (juce::uint8)93));
                pump(180);
                source->sendMessageNow(juce::MidiMessage::noteOff(1, 62));
                pump(120);
            };
            // D67: the selected Auto track monitors; Off silences it; a take still forces monitoring.
            session.setAutoMonitoring(ProjectSession::AutoMonitoring::onArmOrSelection);
            session.updateMidiInputs(); pump(250);
            send(); require(received() == 1, "D67 selected Auto track monitors live input");
            session.setMonitorMode(ProjectSession::MonitorMode::off); pump(250);
            send(); require(received() == 1, "D67 Off silences the selected track");
            require(session.record().wasOk() && session.isRecording(), "D67 record an Off track");
            send(); session.stop(); pump(200);
            require(received() == 2 && session.monitorMode() == ProjectSession::MonitorMode::off, "D67 recording forces Off; Stop restores Off");
            send(); require(received() == 2, "D67 Off stays silent after Stop");
            require(session.undo() && session.notes().empty(), "D67 remove the probe take");
            session.setMonitorMode(ProjectSession::MonitorMode::automatic);
            session.setAutoMonitoring(ProjectSession::AutoMonitoring::onArm); pump(250);
            send(); require(received() == 2, "D67 On arm: unarmed selected Auto track is silent");
            require(session.toggleRecordArm(session.selectedTrackIdentity()).wasOk(), "D67 arm the track"); pump(250);
            send(); require(received() == 3, "D67 On arm: arming starts Auto monitoring at once");
            require(session.toggleRecordArm(session.selectedTrackIdentity()).wasOk(), "D67 disarm");
            session.setMonitorMode(ProjectSession::MonitorMode::automatic);
            session.setAutoMonitoring(ProjectSession::AutoMonitoring::manual); // D15 manual semantics below
            { std::lock_guard lock(receiver.mutex); receiver.messages.clear(); }
            session.updateMidiInputs(); pump(250);
            send(); require(received() == 0, "Monitor off suppresses stopped live input");
            require(session.record().wasOk() && session.isRecording(), "Start selected-track MIDI capture");
            send();
            pump(100); send();
            session.stop(); pump(200);
            require(received() == 2 && !session.monitoring() && !session.isRecording(), "Recording forces monitoring without changing toggle");
            require(session.notes().size() == 2 && session.notes()[0].value.pitch == 62
                && session.notes()[0].value.velocity == 93 && session.notes()[0].value.duration > 0.1,
                "Native capture creates editable notes");
            send(); require(received() == 2, "Stop restores monitoring off");
            require(session.undo() && session.notes().empty() && session.redo() && session.notes().size() == 2,
                "Undo/redo recorded take");
            session.setMonitoring(true); pump(250); send();
            require(received() == 3, "Explicit monitoring works while stopped");
            require(session.addTrack().wasOk() && session.setMidiInput(inputID).wasOk()
                && session.setMidiOutput(outputID).failed() && !session.monitoring(), "Shared input is allowed; ambiguous shared external output is rejected");
            pump(250); send(); require(received() == 4, "Unmonitored second track does not double live notes");
            const auto armed = session.selectedTrackIdentity();
            require(session.setMidiOutput("", session.trackIdentity(0)).wasOk()
                && session.setMidiOutput(outputID, armed).wasOk(), "Explicitly transfer dedicated external output to recording track");
            require(session.toggleRecordArm(armed).wasOk() && session.selectTrack(0), "Arm second track then select first");
            require(session.record().wasOk() && session.recordingOn(armed), "Record armed track despite changed selection");
            require(session.setMidiInput("", armed).failed() && session.toggleRecordArm(session.trackIdentity(0)).failed()
                && session.isRecording(), "Input and arm changes reject without interrupting take");
            session.setMonitoring(true, armed);
            require(!session.monitoring(armed) && session.isRecording(), "Manual monitor cannot change during take");
            send(); session.stop(); pump(150);
            require(session.armedTrackIdentity() == armed && !session.monitoring(armed), "Stop preserves arm and manual monitor off");
            require(session.toggleRecordArm(armed).wasOk(), "Disarm after take");
            require(session.selectedTrackIndex() == 0 && session.parts().size() == 2
                && session.notes(session.parts()[1].identity).size() == 1 && session.notes(session.parts()[0].identity).size() == 2,
                "Only armed target captures; unrelated user selection remains unchanged");
            require(session.selectPart(session.parts()[1].identity), "Select recorded part for persistence proof");
            const auto file = directory.getChildFile("Recorded.composer");
            require(session.save(file).wasOk() && session.newComposition().wasOk() && session.open(file).wasOk(), "Save/reopen recording");
            require(session.selectedPart() == session.parts()[1].identity, "Reopen preserves the explicitly saved part selection");
            require(session.selectPart(session.parts()[0].identity), "Select the first recorded part to inspect its notes");
            session.updateMidiInputs(); pump(250);
            require(session.midiInputID() == inputID && session.monitoring() && session.notes().size() == 2, "Persist input, monitoring and notes");
            session.setMonitoring(false); pump(200);
            require(session.setMidiOutput("", session.trackIdentity(1)).wasOk()
                && session.setMidiOutput(outputID, session.trackIdentity(0)).wasOk(),
                "Transfer the dedicated fixture output back before recording the first track again");
            require(session.seek(0).wasOk() && session.record().wasOk(), "Record another take");
            pump(250); send(); session.stop(); pump(150);
            require(session.notes().size() == 3, "Recording preserves existing notes");
            require(session.seek(0).wasOk() && session.record().wasOk(), "Start hotplug take");
            send();
            auto unrelated = juce::MidiOutput::createNewDevice(name + " hotplug");
            pump(1200);
            session.updateMidiInputs(); pump(200);
            require(!session.isRecording() && session.notes().size() == 4, "Hotplug commits active take before device rebuild");
            unrelated->sendMessageNow(juce::MidiMessage::noteOn(1, 62, (juce::uint8)93));
            pump(100);
            pump(1200);
            require(session.record().wasOk(), "Start unplug take");
            source->sendMessageNow(juce::MidiMessage::noteOn(1, 62, (juce::uint8)93));
            pump(180);
            source.reset();
            for (int i = 0; i < 15 && session.isRecording(); ++i)
            {
                pump(200);
                session.updateMidiInputs();
            }
            pump(200);
            require(!session.isRecording() && session.notes().size() == 5, "Unplug held note commits take");
            pump(2400);
            require(session.record().failed(), "Disconnected input cannot start recording");
            std::cout << "Native MIDI recording/monitoring/persistence PASS; listening and physical timing NOT VERIFIED\n";
        }
        if (argc > 1 && juce::String(argv[1]) == "--recording")
        {
            Receiver receiver;
            const auto name = "Composer Any " + juce::Uuid().toString();
            auto destination = juce::MidiInput::createNewDevice(name + " destination", &receiver);
            auto first = juce::MidiOutput::createNewDevice(name + " first");
            auto second = juce::MidiOutput::createNewDevice(name + " second");
            require(destination && first && second, "Create Any input ports");
            destination->start();
            ProjectSession session(directory.getChildFile("Any"));
            require(session.initialisePlayback().wasOk(), "Any input native clock");
            pump(1400);
            juce::String anyID, firstID, outputID;
            for (auto d : session.midiInputs())
            {
                if (d.name == "Any") anyID = d.identifier;
                if (d.name == name + " first") firstID = d.identifier;
            }
            for (auto d : session.midiOutputs()) if (d.name == name + " destination") outputID = d.identifier;
            require(anyID.isNotEmpty() && firstID.isNotEmpty() && outputID.isNotEmpty(), "Any alongside individual inputs");
            require(session.setMidiInput(anyID).wasOk() && session.setMidiOutput(outputID).wasOk()
                && session.setTempo(90).wasOk() && session.seek(8).wasOk() && session.record().wasOk(), "Record Any from nonzero position");
            first->sendMessageNow(juce::MidiMessage::noteOn(1, 62, (juce::uint8)93));
            pump(80);
            second->sendMessageNow(juce::MidiMessage::noteOn(2, 62, (juce::uint8)83));
            pump(100); session.updateRecordingPreview();
            auto preview = session.recordingPreview();
            require(preview && preview->part.track == 0 && std::abs(preview->part.start - 8) < 0.01
                && preview->notes.size() == 2 && preview->notes[0].value.pitch == 62
                && preview->notes[0].value.velocity == 93 && preview->notes[1].value.velocity == 83
                && session.notes().empty(), "Two sources appear live before musical commit with correct tempo/origin");
            const auto heldLength = preview->notes[0].value.duration;
            pump(100); session.updateRecordingPreview();
            require(session.recordingPreview()->notes[0].value.duration > heldLength, "Held preview duration grows");
            first->sendMessageNow(juce::MidiMessage::noteOff(1, 62));
            pump(80); session.updateRecordingPreview();
            const auto released = session.recordingPreview()->notes[0].value.duration;
            const auto secondHeld = session.recordingPreview()->notes[1].value.duration;
            pump(100); session.updateRecordingPreview();
            require(session.recordingPreview()->notes[0].value.duration == released
                && session.recordingPreview()->notes[1].value.duration > secondHeld, "Release freezes only matching channel note");
            second->sendMessageNow(juce::MidiMessage::noteOff(2, 62));
            pump(80); session.updateRecordingPreview(); session.stop(); pump(100);
            require(!session.recordingPreview() && session.notes().size() == 2, "Stop replaces preview with one committed copy per source");
            {
                std::lock_guard lock(receiver.mutex);
                require(std::count_if(receiver.messages.begin(), receiver.messages.end(), [](const auto& m)
                    { return m.isNoteOn() && m.getNoteNumber() == 62; }) == 2, "Any monitors each source once");
            }
            const auto file = directory.getChildFile("Any.composer");
            require(session.save(file).wasOk(), "Save Any selection");
            require(session.setMidiInput(firstID).wasOk() && session.seek(0).wasOk() && session.record().wasOk(), "Switch Any to specific input");
            second->sendMessageNow(juce::MidiMessage::noteOn(2, 65, (juce::uint8)80));
            pump(80);
            second->sendMessageNow(juce::MidiMessage::noteOff(2, 65));
            pump(80); session.updateRecordingPreview();
            require(session.recordingPreview()->notes.empty(), "Specific input excludes other sources");
            first->sendMessageNow(juce::MidiMessage::noteOn(1, 67, (juce::uint8)80));
            pump(80);
            first->sendMessageNow(juce::MidiMessage::noteOn(1, 67, (juce::uint8)90));
            pump(80);
            first->sendMessageNow(juce::MidiMessage::noteOff(1, 67));
            pump(80); session.updateRecordingPreview();
            preview = session.recordingPreview();
            require(preview && preview->notes.size() == 2, "Same-pitch retrigger appears live");
            const auto retriggerNotes = preview->notes;
            pump(100); session.updateRecordingPreview();
            require(session.recordingPreview()->notes[0].value.duration == retriggerNotes[0].value.duration
                && session.recordingPreview()->notes[1].value.duration == retriggerNotes[1].value.duration, "Retrigger closes previous note and release closes latest");
            session.stop();
            require(session.open(file).wasOk() && session.midiInputID() == anyID && !session.recordingPreview()
                && session.notes().size() == 2, "Any persists; transient preview does not");
            require(session.setMidiOutput("").wasOk() && session.addTrack().wasOk()
                && session.setMidiInput(anyID).wasOk() && session.setMidiOutput(outputID).wasOk()
                && session.record().wasOk(), "Any records on empty track with a dedicated output");
            first->sendMessageNow(juce::MidiMessage::noteOn(1, 60, (juce::uint8)80));
            pump(100); session.updateRecordingPreview();
            require(session.recordingPreview() && session.recordingPreview()->part.track == 1
                && session.recordingPreview()->notes.size() == 1, "Empty-track live preview has recording target");
            session.stop();
            require(!session.recordingPreview() && session.notes().size() == 1, "Held-note Stop clears preview and commits note");
            std::cout << "Any input and live recording preview PASS; GUI/listening NOT VERIFIED\n";
        }
        if (argc > 1 && juce::String(argv[1]) == "--loopback")
        {
            Receiver receiver;
            const auto name = "Composer D04 test " + juce::Uuid().toString();
            auto input = juce::MidiInput::createNewDevice(name, &receiver);
            auto secondInput = juce::MidiInput::createNewDevice(name + " second", &receiver);
            require(input && secondInput, "Create independent local MIDI receivers");
            input->start(); secondInput->start();
            ProjectSession session(directory);
            require(session.initialisePlayback().wasOk(), "Initialise real audio clock");
            pump(1200);
            juce::String id;
            for (auto output : session.midiOutputs()) if (output.name == name) id = output.identifier;
            require(id.isNotEmpty() && session.setMidiOutput(id).wasOk(), "Connect loopback destination");
            std::vector<juce::ValueTree> notes;
            require(session.addNotes({{0, 4, 60, 91}}, notes).wasOk(), "Held note");
            require(session.addTrack().wasOk() && session.addPart(1, 0).wasOk()
                && session.setMidiOutput(id).failed(), "Reject same-port ownership before changing route");
            id.clear();
            for (auto output : session.midiOutputs()) if (output.name == name + " second") id = output.identifier;
            require(id.isNotEmpty() && session.setMidiOutput(id).wasOk()
                && session.addNotes({{0.25, 4, 67, 83}}, notes).wasOk(), "Second track delayed note on an independent destination");
            require(session.play().wasOk(), "Start native Tracktion playback");
            pump(600);
            require(session.positionInBeats() > 0.5, "Native transport advances");
            session.stop();
            pump(150);
            {
                std::lock_guard lock(receiver.mutex);
                double first = -1, second = -1;
                bool off = false, sustainOff = false;
                for (const auto& m : receiver.messages)
                {
                    if (m.isNoteOn() && m.getNoteNumber() == 60 && m.getVelocity() == 91) first = m.getTimeStamp();
                    if (m.isNoteOn() && m.getNoteNumber() == 67 && m.getVelocity() == 83) second = m.getTimeStamp();
                    if (m.isNoteOff() && m.getNoteNumber() == 60) off = true;
                    if (m.isController() && m.getControllerNumber() == 64 && m.getControllerValue() == 0) sustainOff = true;
                }
                std::cout << "Loopback note timestamps: " << first << ", " << second
                          << " (" << receiver.messages.size() << " received messages)\n";
                require(first >= 0 && second > first && second - first < 0.4, "Two-track MIDI output order and bounded software interval");
                require(off && sustainOff, "Stop releases held note and sustain");
                std::cout << "Loopback note interval: " << second - first << " seconds (nominal 0.125)\n";
            }
            require(session.seek(0).wasOk() && session.play().wasOk(), "Restart");
            pump(150);
            require(session.setMidiOutput({}).wasOk() && !session.isPlaying(), "None stops playback");
            require(session.setMidiOutput(id).wasOk() && session.play().wasOk(), "Reconnect explicitly");
            pump(150);
            {
                auto settings = session.createAudioSettings();
                require(!session.isPlaying() && session.midiOutputID() == id,
                    "Opening audio settings stops playback and retains MIDI destination");
            }
            require(session.play().wasOk(), "Explicit restart after audio configuration");
            pump(150);
            secondInput->stop(); secondInput.reset();
            pump(2400);
            require(!session.checkMidiConnection() && !session.isPlaying() && session.midiOutputID() == id, "Disconnect stops and preserves legacy destination");
            std::cout << "Native software MIDI loopback PASS; physical timing/listening NOT VERIFIED\n";
        }
        checkMetronomeAudio(directory);
        checkCountInAudio(directory);
        checkKeybedAudition(directory);
        checkNotePreview(directory);
        checkInstrumentRackLive(directory);
        directory.deleteRecursively();
        std::cout << "Transport PASS\n";
        return 0;
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << std::endl;
        directory.deleteRecursively();
        return 1;
    }
}
