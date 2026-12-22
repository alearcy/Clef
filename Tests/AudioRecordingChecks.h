#pragma once
#include "ProjectSession.h"
#include "AudioRecordQueue.h"
#include "AudioInputPermission.h"
#include "SessionRecovery.h"
#include <atomic>
#include <cstdlib>
#include <new>
#include <stdexcept>
#include <thread>

// D106: audio recording through the hosted software device. The injected inputs are ramps whose value names the
// sample, so a recorded file shows exactly where it starts, that it has no gap and which input it came from.
namespace composer::allocationProbe
{
inline std::atomic<bool> counting { false };
inline std::atomic<long> count { 0 };
inline std::thread::id thread;
}
// Counts the allocations made on the thread that drives the hosted device while a probe is counting.
void* operator new(std::size_t size)
{
    if (composer::allocationProbe::counting.load(std::memory_order_relaxed) && std::this_thread::get_id() == composer::allocationProbe::thread)
        composer::allocationProbe::count.fetch_add(1, std::memory_order_relaxed);
    if (auto* p = std::malloc(size == 0 ? 1 : size)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t size) { return operator new(size); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace composer
{
// Explicit local hardware run only. Never select another device or enable monitoring.
inline void checkEvoRecordingStop(const juce::File& directory)
{
    const auto check = [](bool ok, const juce::String& message) { if (!ok) throw std::runtime_error(message.toStdString()); };
    const auto pump = [](int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil(ms); };
    if (!audioInputPermissionGranted())
    {
        auto done = std::make_shared<bool>(false);
        requestAudioInputPermission([done](bool) { *done = true; });
        for (int i = 0; i < 600 && !*done; ++i) pump(100);
        check(audioInputPermissionGranted(), "Microphone permission is required for the EVO 16 test");
    }
    ProjectSession session(directory.getChildFile("EvoStop"));
    check(session.initialisePlayback().wasOk(), "Start Core Audio");
    auto& devices = tracktion::Engine::getEngines()[0]->getDeviceManager();
    auto& manager = devices.deviceManager;
    auto setup = manager.getAudioDeviceSetup();
    setup.inputDeviceName = "Audient EVO16";
    setup.useDefaultInputChannels = false;
    setup.inputChannels.clear();
    setup.inputChannels.setRange(0, 2, true);
    const auto error = manager.setAudioDeviceSetup(setup, false);
    check(error.isEmpty(), "EVO 16 inputs: " + error);
    pump(400);
    devices.setAllWaveInputsToNumChannels(1);
    devices.dispatchPendingUpdates();
    pump(250);
    const auto inputs = session.audioInputs();
    check(inputs.size() == 2 && manager.getAudioDeviceSetup().inputDeviceName == setup.inputDeviceName
        && manager.getCurrentAudioDevice()->getActiveInputChannels() == setup.inputChannels, "Require only EVO 16 inputs 1 and 2");
    for (const auto& input : inputs)
        check(session.addAudioTrack().wasOk() && session.setAudioInput(input.identifier).wasOk()
            && !session.audioMonitoring() && session.toggleRecordArm(session.selectedTrackIdentity()).wasOk(), "Arm without monitoring");
    check(session.setCountIn(ProjectSession::CountIn::off).wasOk() && session.setLowLatencyAutomatic(false).wasOk(), "Use current buffer");
    auto& queue = recording::Queue::instance();
    for (int pass = 0; pass < 3; ++pass)
    {
        check(session.seek(4.0 * pass).wasOk() && session.record().wasOk(), "Record two EVO 16 inputs");
        std::cout << "EVO 16 pass " << pass + 1 << ", " << devices.getSampleRate() << " Hz, " << devices.getBlockSize() << " frames" << std::endl;
        pump(420);
        check(session.isRecording() && queue.stopReason() == recording::Stop::none, "Clean prefix");
        if (pass < 2)
        {
            queue.stallWriter = pass == 1;
            queue.setWriteFunction([](void*, void*, juce::AudioBuffer<float>&) { return false; });
            pump(100);
            check(queue.stopReason() == (pass == 0 ? recording::Stop::writeFailed : recording::Stop::none),
                "Failure timing before Stop or during drain");
        }
        session.stop();
        session.stop();
        const auto notice = session.checkAudioRecording();
        check((pass == 2 ? !notice : notice && notice->cause.contains("Writing") && notice->rows.size() == 2)
            && !session.checkAudioRecording(), "Exactly one notice per failure, none on the next clean take");
        int found = 0;
        for (const auto& part : session.parts())
            if (part.audio && part.start >= 4.0 * pass - 0.1)
            {
                const auto view = session.audioPart(part.identity);
                check(view.has_value(), "EVO 16 part has a file");
                const auto frames = recording::recoverableFrames(view->file, 3);
                check(frames > 0, "EVO 16 recorded complete sample frames");
                if (notice)
                    check(std::any_of(notice->rows.begin(), notice->rows.end(), [&](const auto& row)
                        { return row.file == view->file.getFileName() && row.kept == "Partial: " + juce::String(frames) + " frames"; }),
                        "EVO 16 notice matches the closed file");
                std::cout << "Input " << ++found << ": " << frames << " frames" << std::endl;
            }
        check(found == 2, "One file per input");
    }
    session.retireRecovery();
    manager.closeAudioDevice();
}

inline void checkAudioRecording(const juce::File& directory, bool crashFixture = false, bool savedFixture = false)
{
    namespace te = tracktion;
    const auto check = [](bool ok, const juce::String& message) { if (!ok) throw std::runtime_error(message.toStdString()); };
    ProjectSession session(directory.getChildFile("AudioRecording"));
    auto& engine = *te::Engine::getEngines()[0];
    auto& devices = engine.getDeviceManager();
    auto& io = devices.getHostedAudioDeviceInterface();
    te::HostedAudioDeviceInterface::Parameters params;
    params.inputChannels = 4; params.outputChannels = 4;
    params.sampleRate = 48000; params.blockSize = 128;
    io.initialise(params); io.prepareToPlay(params.sampleRate, params.blockSize);
    check(session.initialisePlayback().wasOk(), "Initialise the software device");
    devices.setAllWaveInputsToNumChannels(2);
    devices.dispatchPendingUpdates();
    auto inputs = session.audioInputs();
    check(session.setAudioInputChannels(inputs[0].identifier, 1).wasOk(), "Split the first pair into mono inputs");
    inputs = session.audioInputs();
    const auto mono = inputs[0], stereo = inputs.back();
    check(session.setCountIn(ProjectSession::CountIn::off).wasOk(), "No count-in");

    // Tracks: the default MIDI track, then Violin (mono input 1, monitored), Room (stereo 3-4) and Spare (no input).
    const auto midi = session.trackIdentity(0);
    check(session.addAudioTrack().wasOk(), "Violin track");
    const auto violin = session.selectedTrackIdentity();
    check(session.renameTrack(violin, "Violin I").wasOk() && session.setAudioInput(mono.identifier, violin).wasOk()
        && session.setAudioMonitoring(true, violin).wasOk(), "Violin input, monitored");
    check(session.addAudioTrack().wasOk(), "Room track");
    const auto room = session.selectedTrackIdentity();
    check(session.renameTrack(room, "Room L/R").wasOk() && session.setAudioInput(stereo.identifier, room).wasOk(), "Room stereo input, not monitored");
    check(session.addAudioTrack().wasOk(), "Spare track");
    const auto spare = session.selectedTrackIdentity();

    // Arm: audio tracks arm independently; the MIDI arm stays exclusive among MIDI tracks and never disarms audio.
    check(session.toggleRecordArm(violin).wasOk() && session.toggleRecordArm(room).wasOk()
        && session.recordArmed(violin) && session.recordArmed(room) && session.armedAudioTracks().size() == 2, "Two audio tracks armed");
    check(!session.armedTrackIdentity().isValid(), "No MIDI track armed");
    check(session.toggleRecordArm(midi).wasOk() && session.armedTrackIdentity() == midi && session.recordArmed(violin) && session.recordArmed(room),
        "A MIDI arm leaves the audio arms");
    check(session.toggleRecordArm(midi).wasOk() && !session.armedTrackIdentity().isValid(), "MIDI disarmed");
    check(session.undo() && session.armedTrackIdentity() == midi && session.undo() && !session.armedTrackIdentity().isValid()
        && session.recordArmed(room), "Arm changes undo one by one");
    check(session.toggleRecordArm(spare).wasOk(), "Arm the track without an input");
    const auto refused = session.record();
    check(refused.failed() && refused.getErrorMessage().contains("choose an audio input") && !session.isRecording(), "Record refuses an armed track without input: " + refused.getErrorMessage());
    check(session.toggleRecordArm(spare).wasOk(), "Disarm it");

    const int blockSize = params.blockSize;
    juce::int64 rendered = 0;
    const auto ramp = [](juce::int64 n, int channel)
    {
        const auto v = static_cast<float>(static_cast<double>(n % 192000) / 192000.0);
        return channel == 0 ? 0.5f * v : channel == 1 ? 0.0f : channel == 2 ? -0.5f * v : 0.25f * v;
    };
    juce::AudioBuffer<float> buffer(4, blockSize);
    juce::MidiBuffer noMidi;
    const auto render = [&](double seconds)
    {
        const auto blocks = static_cast<int>(std::ceil(seconds * params.sampleRate / blockSize));
        for (int b = 0; b < blocks; ++b)
        {
            for (int c = 0; c < 4; ++c)
                for (int i = 0; i < blockSize; ++i) buffer.setSample(c, i, ramp(rendered + i, c));
            io.processBlock(buffer, noMidi);
            rendered += blockSize;
        }
    };
    const auto readFile = [&](const juce::File& file)
    {
        juce::AudioFormatManager formats; formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
        check(reader != nullptr, "Read " + file.getFullPathName());
        juce::AudioBuffer<float> samples(static_cast<int>(reader->numChannels), static_cast<int>(reader->lengthInSamples));
        reader->read(&samples, 0, samples.getNumSamples(), 0, true, true);
        return std::make_pair(static_cast<int>(reader->bitsPerSample), samples);
    };
    // A ramp recorded without a gap: every step is one sample of the ramp (24-bit rounding allowed).
    const auto contiguous = [&](const juce::AudioBuffer<float>& samples, int channel, float scale)
    {
        const auto step = scale / 192000.0f;
        for (int i = 1; i < samples.getNumSamples(); ++i)
        {
            const auto d = samples.getSample(channel, i) - samples.getSample(channel, i - 1);
            if (std::abs(d - step) > 2.0e-6f && std::abs(d + scale - step) > 2.0e-6f) return false;
        }
        return true;
    };
    const auto partsOn = [&](const juce::ValueTree& track)
    {
        std::vector<PartInfo> result;
        int index = 0;
        while (session.trackIdentity(index).isValid() && session.trackIdentity(index) != track) ++index;
        for (const auto& part : session.parts()) if (part.track == index) result.push_back(part);
        return result;
    };

    if (crashFixture)
    {
        if (savedFixture) check(session.save(directory.getChildFile("Original.composer")).wasOk(), "Save the original");
        check(session.renameTrack(midi, "Unsaved MIDI track").wasOk(), "Make an unsaved edit");
        for (const auto& part : session.parts()) if (!part.audio) session.selectPart(part.identity);
        std::vector<juce::ValueTree> notes;
        check(session.addNotes({ { 1, 0.5, 64, 91 } }, notes).wasOk(), "Add an unsaved MIDI note");
        check(session.setAutomationPoints(midi, "channel/volume", { { 0, 0.3, 0 }, { 4, 0.6, 0 } }).wasOk(),
              "Add an unsaved automation curve");
        check(session.setLocators(locator::Kind::loop, locator::Range { 8, 13 }).wasOk() && session.setLooping(true).wasOk(),
              "Set a 2.5 second recording loop");
        check(session.seek(8).wasOk() && session.record().wasOk(), "Start the interrupted take");
        for (int i = 0; i < 7; ++i) { render(1.0); recording::Queue::instance().drain(); }
        check(session.isRecording() && recording::Queue::instance().stopReason() == recording::Stop::none, "Capture still running");
        check(directory.getChildFile("Ready").replaceWithText("Recording"), "Tell the parent to terminate this process");
        for (;;) juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
    }

    // Playback alone first: the allocations the graph makes on the device thread without a take.
    check(session.play().wasOk(), "Play");
    render(0.3);
    allocationProbe::thread = std::this_thread::get_id();
    allocationProbe::count = 0; allocationProbe::counting = true;
    render(0.5);
    allocationProbe::counting = false;
    const auto playingAllocations = allocationProbe::count.load();
    // A monitored mono input meters on both sides of its track.
    (void) session.trackMeter(violin, 0);
    render(0.2);
    {
        const auto meter = session.trackMeter(violin, 0);
        check(meter.leftDb > -60.0 && std::abs(meter.leftDb - meter.rightDb) < 0.5,
            "Mono input metered on both sides: " + juce::String(meter.leftDb) + " / " + juce::String(meter.rightDb));
    }
    session.stop();
    check(session.seek(0).wasOk(), "Back to the start");

    // One pass records both audio tracks from bar 1.
    check(session.record().wasOk() && session.isRecording() && session.recordingOn(violin) && session.recordingOn(room)
        && !session.recordingOn(spare), "Record both armed audio tracks");
    check(session.toggleRecordArm(spare).failed(), "Arm changes are refused during a take");
    render(0.3);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(60); // the playhead position is published on the message thread
    check(session.audioRecordingPreviews().size() == 2, "Both tracks show a live recording region");
    allocationProbe::count = 0; allocationProbe::counting = true;
    render(1.0);
    allocationProbe::counting = false;
    const auto recordingAllocations = allocationProbe::count.load();
    std::cout << "D106 device-thread allocations: playback " << playingAllocations << ", recording " << recordingAllocations << std::endl;
    check(recordingAllocations <= playingAllocations, "A take adds no allocation on the device thread");
    session.stop();
    check(session.pollRecovery().isEmpty(), "Checkpoint the committed take");
    {
        const auto copies = recovery::available(session.recoveryDirectory());
        check(copies.size() == 1, "Stop leaves one complete checkpoint");
        const auto files = copies[0].checkpoint.findChildFiles(juce::File::findFiles, false, "Capture-*.xml");
        check(files.isEmpty(), "Stop retires the interrupted recording manifest");
        check(copies[0].checkpoint.getChildFile("Audio/Violin I 1.wav").existsAsFile(), "Finalized audio is in the checkpoint");
    }
    auto violinParts = partsOn(violin), roomParts = partsOn(room);
    check(violinParts.size() == 1 && roomParts.size() == 1 && violinParts[0].audio && !violinParts[0].muted, "One audio part per recorded track");
    check(violinParts[0].name == "Violin I 1" && roomParts[0].name == "Room L-R 1", "Parts named after their files: " + violinParts[0].name + ", " + roomParts[0].name);
    const auto violinView = session.audioPart(violinParts[0].identity), roomView = session.audioPart(roomParts[0].identity);
    check(violinView && roomView && violinView->reference == "Audio/Violin I 1.wav" && roomView->reference == "Audio/Room L-R 1.wav"
        && violinView->file.existsAsFile(), "Files in the package's Audio folder, referenced as imports are");
    check(std::abs(violinParts[0].start) < 0.02, "The part starts where the take started");
    {
        const auto [bits, samples] = readFile(violinView->file);
        check(bits == 24 && samples.getNumChannels() == 1 && samples.getNumSamples() > 48000, "Violin: mono WAV 24-bit of the whole pass");
        check(contiguous(samples, 0, 0.5f), "Violin: every sample of input 1, no gap");
    }
    {
        const auto [bits, samples] = readFile(roomView->file);
        check(bits == 24 && samples.getNumChannels() == 2, "Room: stereo WAV 24-bit");
        check(contiguous(samples, 0, -0.5f) && contiguous(samples, 1, 0.25f), "Room: inputs 3 and 4 on left and right, no gap");
        bool isolated = true;
        for (int i = 0; i < samples.getNumSamples(); ++i)
            if (std::abs(samples.getSample(0, i) * -0.5f - samples.getSample(1, i)) > 2.0e-6f) isolated = false;
        check(isolated, "Room: left and right keep their channels");
    }
    check(session.undo() && partsOn(violin).empty() && partsOn(room).empty() && violinView->file.existsAsFile(), "Undo removes the take; its files stay");
    check(session.redo() && partsOn(violin).size() == 1 && partsOn(room).size() == 1, "Redo brings it back");

    // A second take over part of the first: the old part is split at the new part's edges, the covered piece muted.
    check(session.toggleRecordArm(room).wasOk(), "Room disarmed");
    check(session.seek(1).wasOk() && session.record().wasOk(), "Record Violin again from beat 2");
    render(0.6);
    session.stop();
    violinParts = partsOn(violin);
    const auto active = std::count_if(violinParts.begin(), violinParts.end(), [](const auto& p) { return !p.muted; });
    const auto silent = std::count_if(violinParts.begin(), violinParts.end(), [](const auto& p) { return p.muted; });
    check(violinParts.size() == 4 && active == 3 && silent == 1, "Old part in three pieces, the covered one muted, the new part on top");
    const auto newer = std::find_if(violinParts.begin(), violinParts.end(), [](const auto& p) { return p.name == "Violin I 2"; });
    const auto covered = std::find_if(violinParts.begin(), violinParts.end(), [](const auto& p) { return p.muted; });
    check(newer != violinParts.end() && std::abs(covered->start - newer->start) < 1.0e-6 && std::abs(covered->length - newer->length) < 1.0e-6,
        "The muted piece is exactly the stretch the new part covers");
    check(partsOn(room).size() == 1, "A disarmed track is untouched");
    check(session.setPartsMuted({ covered->identity }, false).wasOk() && !session.partMuted(covered->identity)
        && session.undo() && session.partMuted(covered->identity), "Mute Part unmutes, undoably");
    check(session.undo() && partsOn(violin).size() == 1 && !partsOn(violin)[0].muted, "One undo restores the whole older part");
    check(session.redo() && partsOn(violin).size() == 4, "Redo the take");

    // Punch: only the punch range is kept.
    session.setLocators(locator::Kind::punch, locator::Range { 4, 6 });
    session.setPunchEnabled(true);
    check(session.toggleRecordArm(room).wasOk() && session.toggleRecordArm(violin).wasOk(), "Arm Room only");
    check(session.seek(2).wasOk() && session.record().wasOk(), "Punch take");
    // The playhead reaches the message thread asynchronously: wait until it shows the rendered beat.
    const auto livePreview = [&](double beat)
    {
        juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
        for (int i = 0; i < 10 && std::abs(session.positionInBeats() - beat) > 0.1; ++i)
        {
            render(static_cast<double>(blockSize) / params.sampleRate); // one more block lets a stalled playhead publish
            juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
        }
        return session.audioRecordingPreviews();
    };
    render(0.75);
    check(livePreview(3.5).empty(), "Nothing is drawn before punch in");
    render(1.0);
    {
        const auto live = livePreview(5.5);
        check(live.size() == 1 && std::abs(live[0].part.start - 4) < 1.0e-6 && live[0].part.length > 1.0 && live[0].part.length < 2.0
            && std::abs(live[0].fileStart - (session.secondsAtBeat(4) - session.secondsAtBeat(2))) < 1.0e-6,
            "Inside punch the region starts at punch in, reading the file from there");
    }
    render(0.75);
    {
        const auto live = livePreview(7.0);
        check(live.size() == 1 && std::abs(live[0].part.start - 4) < 1.0e-6 && std::abs(live[0].part.length - 2) < 1.0e-6,
            "Past punch out the region stops at punch out");
    }
    session.stop();
    session.setPunchEnabled(false);
    roomParts = partsOn(room);
    const auto punched = std::find_if(roomParts.begin(), roomParts.end(), [](const auto& p) { return p.name == "Room L-R 2"; });
    check(punched != roomParts.end() && std::abs(punched->start - 4) < 1.0e-3 && std::abs(punched->length - 2) < 1.0e-3,
        "The punched part covers the punch range only");

    // Loop: one long pass; the part plays the last complete pass, the other passes stay as files.
    check(session.setLocators(locator::Kind::loop, locator::Range { 16, 24 }).wasOk() && session.setLooping(true).wasOk(), "Loop bars 5-6");
    check(session.seek(16).wasOk() && session.record().wasOk(), "Loop take");
    render(6.0);
    {
        const auto live = livePreview(20.0);
        const auto loopSeconds = session.secondsAtBeat(24) - session.secondsAtBeat(16);
        check(live.size() == 1 && std::abs(live[0].part.start - 16) < 1.0e-6 && std::abs(live[0].fileStart - loopSeconds) < 1.0e-6,
            "The second pass draws from its own start in the file: " + juce::String(static_cast<int>(live.size())) + " at " + juce::String(session.positionInBeats()) + (session.isRecording() ? " rec" : " stopped") + (live.empty() ? juce::String(" none") : " " + juce::String(live[0].part.start) + " " + juce::String(live[0].fileStart) + " loop " + juce::String(loopSeconds)));
    }
    render(3.5);
    session.stop();
    check(session.setLooping(false).wasOk(), "Loop off");
    roomParts = partsOn(room);
    const auto looped = std::find_if(roomParts.begin(), roomParts.end(), [](const auto& p) { return p.name.startsWith("Room L-R 3"); });
    check(looped != roomParts.end() && std::abs(looped->start - 16) < 1.0e-3 && std::abs(looped->length - 8) < 1.0e-2,
        "The loop part covers the loop: " + (looped != roomParts.end() ? looped->name + " " + juce::String(looped->start) + " " + juce::String(looped->length) : juce::String("none")));
    {
        const auto view = session.audioPart(looped->identity);
        check(view && view->file.getFileName().contains("_take_2") && view->file.existsAsFile(), "The loop part plays the second (last complete) pass: " + (view ? view->file.getFileName() : juce::String()));
        check(view->file.getSiblingFile("Room L-R 3.wav").existsAsFile(), "The first pass stays in Audio");
    }

    // Save and reopen: parts, muted pieces and references survive.
    const auto document = directory.getChildFile("Recorded.composer");
    check(session.save(document).wasOk() && session.open(document).wasOk(), "Save and reopen");
    {
        int muted = 0, audio = 0;
        for (const auto& part : session.parts()) { muted += part.muted ? 1 : 0; audio += part.audio && !part.missing ? 1 : 0; }
        check(muted == 1 && audio >= 7, "Reopened with every recorded part found and the covered piece still muted");
    }

    // A disk that cannot keep up: the take stops, keeps every sample up to the last queued block, and says so.
    auto& queue = recording::Queue::instance();
    const auto room2 = session.trackIdentity(2);
    check(session.recordArmed(room2), "Room is still armed after reopening");
    check(session.seek(40).wasOk() && session.record().wasOk(), "Take with a stalled writer");
    queue.stallWriter = true;
    for (int i = 0; i < 100 && queue.stopReason() == recording::Stop::none; ++i) render(0.25);
    check(queue.stopReason() == recording::Stop::overflow, "The pool runs out while the writer is held");
    queue.stallWriter = false;
    const auto notice = session.checkAudioRecording();
    check(notice && !session.isRecording() && notice->heading.startsWith("Recording stopped at bar ")
        && notice->cause.contains("could not keep up") && notice->rows.size() == 1, "The take stops with its notice");
    {
        const auto parts = partsOn(room2);
        const auto kept = std::find_if(parts.begin(), parts.end(), [](const auto& p) { return p.name == "Room L-R 4"; });
        check(kept != parts.end(), "The stopped take is in the project");
        const auto [bits, samples] = readFile(session.audioPart(kept->identity)->file);
        int firstBreak = -1;
        for (int i = 1; i < samples.getNumSamples() && firstBreak < 0; ++i)
            if (std::abs(samples.getSample(0, i) - samples.getSample(0, i - 1) + 0.5f / 192000.0f) > 2.0e-6f
                && std::abs(samples.getSample(0, i) - samples.getSample(0, i - 1) + 0.5f / 192000.0f - 0.5f) > 2.0e-6f) firstBreak = i;
        std::cout << "D106 overflow file: " << samples.getNumSamples() << " samples, first break " << firstBreak << std::endl;
        check(samples.getNumSamples() > 48000 * 4 && contiguous(samples, 0, -0.5f), "Everything up to the overflow, with no gap");
    }
    check(session.seek(80).wasOk() && session.record().wasOk(), "Take on a filling disk");
    render(0.3);
    queue.raise(recording::Stop::diskFull);
    const auto full = session.checkAudioRecording();
    check(full && full->cause.startsWith("The disk is full"), "A full disk stops the take with its own cause");
    check(!session.checkAudioRecording(), "Nothing more to report");
    // The engine load passes Tracktion's muting limit for a moment: a take loses no input.
    check(session.seek(64).wasOk() && session.record().wasOk(), "Take through an overload");
    render(0.5);
    const auto beforeOverload = rendered;
    devices.setCpuLimitBeforeMuting(1.0e-9);
    render(0.05);
    devices.setCpuLimitBeforeMuting(0.98);
    const auto overloaded = rendered - beforeOverload;
    render(0.5);
    session.stop();
    {
        const auto parts = partsOn(room2);
        const auto kept = std::find_if(parts.begin(), parts.end(), [](const auto& p) { return std::abs(p.start - 64) < 0.1; });
        check(kept != parts.end(), "The overloaded take is in the project");
        const auto [bits, samples] = readFile(session.audioPart(kept->identity)->file);
        std::cout << "D106 overloaded take: " << samples.getNumSamples() << " samples, " << overloaded << " under overload" << std::endl;
        check(samples.getNumSamples() > 48000 && contiguous(samples, 0, -0.5f), "An overload leaves no gap in the take");
    }
    check(!session.checkAudioRecording(), "The overloaded take is whole: nothing to report");
    // F10: a failed append before the timer, Stop twice, then a clean take before delivery.
    const auto failWrite = +[](void*, void*, juce::AudioBuffer<float>&) { return false; };
    const auto beforeFailure = partsOn(room2).size();
    check(session.seek(84).wasOk() && session.record().wasOk(), "Start Stop-first take");
    render(0.3);
    queue.drain();
    queue.setWriteFunction(failWrite);
    render(0.1);
    queue.drain();
    check(queue.stopReason() == recording::Stop::writeFailed && session.isRecording(), "Writer fails before Stop");
    queue.raise(recording::Stop::diskFull);
    session.stop();
    session.stop();
    check(partsOn(room2).size() == beforeFailure + 1, "Repeated Stop places the partial file once");
    check(session.seek(88).wasOk() && session.record().wasOk(), "Record again before polling");
    render(0.3);
    const auto previous = session.checkAudioRecording();
    check(previous && previous->cause.contains("Writing") && previous->rows.size() == 1
        && previous->rows.front().kept.contains("Partial") && session.isRecording()
        && !session.checkAudioRecording(), "First failure survives Record, without stopping the next take");
    session.stop();
    check(!session.checkAudioRecording() && partsOn(room2).size() == beforeFailure + 2, "Clean take is unaffected");

    // No block reaches disk. A native transport stop can precede both Session::stop and the timer.
    check(session.seek(92).wasOk() && session.record().wasOk(), "Native Stop take");
    queue.setWriteFunction(failWrite);
    render(0.2);
    queue.drain();
    auto& transport = engine.getActiveEdits().getEdits()[0]->getTransport();
    transport.stop(false, false, false);
    check(!session.isRecording(), "Native transport already stopped");
    const auto empty = session.checkAudioRecording();
    check(empty && empty->cause.contains("No audio") && empty->rows.size() == 1
        && empty->rows.front().kept == "No audio placed" && !session.checkAudioRecording()
        && partsOn(room2).size() == beforeFailure + 2, "Zero written frames create no part or success claim");

    // A very short prefix in the first loop pass must survive Tracktion's normal
    // short-take rejection and must not be extended to its half-second loop minimum.
    check(session.setLocators(locator::Kind::loop, locator::Range { 94, 102 }).wasOk()
        && session.setLooping(true).wasOk() && session.seek(94).wasOk(), "Locate short loop take");
    const auto shortStart = session.record();
    check(shortStart.wasOk(), "Short loop take: " + shortStart.getErrorMessage());
    render(0.008);
    queue.drain();
    queue.setWriteFunction(failWrite);
    render(0.05);
    session.stop();
    const auto shortLoop = session.checkAudioRecording();
    check(shortLoop && shortLoop->rows.size() == 1 && shortLoop->rows[0].kept.contains("frames")
        && partsOn(room2).size() == beforeFailure + 3, "Short partial loop is placed");
    for (const auto& part : partsOn(room2))
        if (part.start > 93.9)
        {
            const auto [bits, samples] = readFile(session.audioPart(part.identity)->file);
            const auto length = session.secondsAtBeat(part.start + part.length) - session.secondsAtBeat(part.start);
            check(bits == 24 && samples.getNumSamples() > 0 && samples.getNumSamples() <= 384
                && std::llround(length * params.sampleRate) == samples.getNumSamples()
                && contiguous(samples, 0, -0.5f), "No padded or dropped frames in a short partial loop");
        }
    check(session.setLooping(false).wasOk(), "Loop off after interruption");

    // Both files fail only while Stop drains. Each writer would accept later blocks again.
    const auto violin2 = session.trackIdentity(1);
    check(session.toggleRecordArm(violin2).wasOk(), "Arm both inputs for drain failure");
    const auto oldMono = partsOn(violin2).size(), oldStereo = partsOn(room2).size();
    check(session.seek(96).wasOk() && session.record().wasOk(), "Start drain failure take");
    struct Counts { int calls = 0, frames = 0; };
    static Counts counts[2];
    queue.stallWriter = true;
    queue.setWriteFunction([](void* writer, void*, juce::AudioBuffer<float>& block)
    {
        const auto index = block.getNumChannels() - 1;
        auto& count = counts[index];
        if (++count.calls == (index == 0 ? 50 : 100)) return false;
        if (!static_cast<te::AudioFileWriter*>(writer)->appendBuffer(block, block.getNumSamples())) return false;
        count.frames += block.getNumSamples();
        return true;
    });
    render(0.5);
    check(queue.stopReason() == recording::Stop::none, "Both failures are still pending");
    session.stop();
    const auto drained = session.checkAudioRecording();
    check(drained && drained->cause.contains("Writing") && drained->rows.size() == 2 && !session.checkAudioRecording()
        && counts[0].calls == 50 && counts[1].calls == 100, "Drain stops each writer at its own first failure");
    for (int i = 0; i < 2; ++i)
    {
        const auto parts = partsOn(i == 0 ? violin2 : room2);
        const auto found = std::find_if(parts.begin(), parts.end(), [](const auto& part) { return part.start > 95.9; });
        check(parts.size() == (i == 0 ? oldMono : oldStereo) + 1 && found != parts.end(), "One partial part per input");
        const auto file = session.audioPart(found->identity)->file;
        const auto [bits, samples] = readFile(file);
        const auto frames = counts[i].frames;
        const auto duration = session.secondsAtBeat(found->start + found->length) - session.secondsAtBeat(found->start);
        check(bits == 24 && samples.getNumSamples() == frames && frames > 0 && std::llround(duration * params.sampleRate) == frames
            && contiguous(samples, 0, i == 0 ? 0.5f : -0.5f) && (i == 0 || contiguous(samples, 1, 0.25f)),
            "File and clip end at the last contiguous frame for " + file.getFileName());
        check(std::any_of(drained->rows.begin(), drained->rows.end(), [&](const auto& row)
            { return row.file == file.getFileName() && row.kept == "Partial: " + juce::String(frames) + " frames"; }),
            "Notice uses the verified length of each input");
    }
    check(session.undo() && partsOn(violin2).size() == oldMono && partsOn(room2).size() == oldStereo,
        "One undo removes both partial files from the arrangement");
    check(session.toggleRecordArm(violin2).wasOk(), "Disarm Violin after drain test");

    check(session.seek(100).wasOk() && session.record().wasOk(), "Poll-first writer failure");
    render(0.25);
    queue.drain();
    queue.setWriteFunction(failWrite);
    render(0.1);
    queue.drain();
    const auto polled = session.checkAudioRecording();
    session.stop();
    check(polled && polled->cause.contains("Writing") && !session.isRecording() && !session.checkAudioRecording(),
        "Poll stops once and later Stop does not report again");
    check(session.seek(104).wasOk() && session.record().wasOk(), "Save-first take");
    render(0.3);
    queue.raise(recording::Stop::diskFull);
    check(session.save(document).wasOk(), "Save commits the interrupted recording");
    const auto saved = session.checkAudioRecording();
    check(saved && saved->cause.contains("disk is full") && !session.checkAudioRecording(), "Save leaves a single full-disk notice");

    const auto midi2 = session.trackIdentity(0);
    juce::String anyID;
    session.updateMidiInputs();
    for (const auto& device : session.midiInputs()) if (device.name == "Any") anyID = device.identifier;
    check(anyID.isNotEmpty() && session.addInstrumentRack(midi2).wasOk() && session.setMidiInput(anyID, midi2).wasOk()
        && session.toggleRecordArm(midi2).wasOk(), "Arm MIDI with Room");
    const auto oldMidi = partsOn(midi2).size(), oldAudio = partsOn(room2).size();
    check(session.seek(106).wasOk() && session.record().wasOk(), "Mixed take");
    const auto send = [&](juce::MidiMessage message)
    {
        // The virtual device converts a zero timestamp to its current stream clock.
        for (auto& device : devices.getMidiInDevices())
            if (device->getDeviceID() == anyID) device->handleIncomingMidiMessage(nullptr, message);
    };
    render(0.1);
    send(juce::MidiMessage::noteOn(1, 67, static_cast<juce::uint8>(90)));
    render(0.2);
    send(juce::MidiMessage::noteOff(1, 67));
    render(0.1);
    queue.drain();
    queue.setWriteFunction(failWrite);
    render(0.1);
    session.stop();
    const auto mixed = session.checkAudioRecording();
    check(mixed && mixed->rows.size() == 2 && mixed->rows.back().file == "MIDI"
        && partsOn(room2).size() == oldAudio + 1 && partsOn(midi2).size() == oldMidi + 1,
        "An audio failure preserves the simultaneous MIDI part: rows " + juce::String(mixed ? (int) mixed->rows.size() : 0)
            + ", audio " + juce::String((int) partsOn(room2).size() - (int) oldAudio)
            + ", MIDI " + juce::String((int) partsOn(midi2).size() - (int) oldMidi));
    check(session.undo() && partsOn(room2).size() == oldAudio && partsOn(midi2).size() == oldMidi,
        "Mixed take undoes together");
    check(session.toggleRecordArm(midi2).wasOk(), "Disarm MIDI");

    // Device rebuild runs on the message thread before the change broadcaster.
    const auto beforeRebuild = partsOn(room2).size();
    check(session.seek(108).wasOk() && session.record().wasOk(), "Device rebuild take");
    render(0.3);
    { te::EditPlaybackContext::ScopedDeviceListReleaser rebuild(*transport.getCurrentPlaybackContext(), true); }
    const auto interrupted = session.checkAudioRecording();
    check(interrupted && interrupted->cause.contains("device") && !session.isRecording() && !session.checkAudioRecording()
        && partsOn(room2).size() == beforeRebuild + 1, "Device rebuild preserves the take and reports interruption once");

    // D127: track inputs are captured by several graph threads at once; no block may be lost or counted full.
    queue.reserve(4, 48000.0, 64);
    queue.beginTake();
    {
        recording::WriterState unused;
        std::vector<std::thread> producers;
        for (int t = 0; t < 4; ++t)
            producers.emplace_back([&queue, &unused]
            {
                for (int i = 0; i < 4000; ++i) queue.push(unused, nullptr, nullptr, nullptr, 2, 0, 64);
            });
        for (auto& producer : producers) producer.join();
    }
    queue.drain();
    check(queue.stopReason() == recording::Stop::none, "D127 parallel capture: nothing overflows while the pool has room");
    queue.endTake();
    check(session.seek(112).wasOk() && session.record().wasOk(), "Disconnect take");
    render(0.3);
    devices.deviceManager.closeAudioDevice();
    session.stop();
    const auto disconnected = session.checkAudioRecording();
    check(disconnected && disconnected->cause.contains("disconnected") && !session.checkAudioRecording()
        && partsOn(room2).size() == beforeRebuild + 2, "Disconnect before the timer keeps the file and reports once");
}
}
