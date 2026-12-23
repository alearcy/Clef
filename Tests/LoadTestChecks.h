#pragma once
// E08: load test with many virtual instruments (Specs/E08-Load-Test.md). It measures and prints; it fails only on
// certain errors (a crash, a build, save or open that does not finish, silent output).
#include "UIPerformanceChecks.h"
#include "LoadTestInstrument.h"
#include <mach/mach.h>
#include <map>

namespace composer
{
struct LoadTestChecks
{
    static constexpr double sampleRate = 48000;
    static constexpr int block = 256;
    static constexpr double audioBudget = 1000.0 * block / sampleRate; // 5.33 ms
    static constexpr double frameBudget = 16.0;

    struct Stats { double median = 0, p99 = 0, max = 0; int over = 0; size_t count = 0; };
    static Stats stats(std::vector<double> times, double budget)
    {
        Stats s;
        if (times.empty()) return s;
        std::sort(times.begin(), times.end());
        s.count = times.size();
        s.median = times[times.size() / 2];
        s.p99 = times[std::min(times.size() - 1, static_cast<size_t>(times.size() * 0.99))];
        s.max = times.back();
        s.over = static_cast<int>(std::count_if(times.begin(), times.end(), [&](double t) { return t > budget; }));
        return s;
    }
    static void print(const char* what, const Stats& s, double budget)
    {
        std::printf("  %-46s median %8.3f  p99 %8.3f  max %8.3f ms  over %.1f ms: %d/%zu%s\n", what, s.median, s.p99, s.max,
                    budget, s.over, s.count, s.over > 0 ? "  <" : "");
    }
    static void line(const char* what, double ms) { std::printf("  %-46s %10.1f ms\n", what, ms); }
    static double now() { return juce::Time::getMillisecondCounterHiRes(); }
    static void pump(int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil(ms); }
    // Physical footprint of the process (what Activity Monitor shows as Memory).
    static double memoryMB()
    {
        task_vm_info_data_t info {};
        mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
        if (task_info(mach_task_self(), TASK_VM_INFO, reinterpret_cast<task_info_t>(&info), &count) != KERN_SUCCESS) return -1;
        return static_cast<double>(info.phys_footprint) / (1024.0 * 1024.0);
    }
    // Every hosted plugin has finished its (possibly asynchronous) load, or the wait gives up.
    static bool waitForPlugins(ProjectSession& s, double timeoutMs)
    {
        const auto until = now() + timeoutMs;
        for (;;)
        {
            bool loading = s.isLoadingInstrument();
            for (auto* plugin : tracktion::getAllPlugins(*s.edit, false))
                if (auto* external = dynamic_cast<tracktion::ExternalPlugin*>(plugin))
                    loading = loading || (external->getAudioPluginInstance() == nullptr && external->isInitialisingAsync());
            if (!loading) return true;
            if (now() > until) return false;
            pump(20);
        }
    }
    static juce::File tone(const juce::File& file, double seconds)
    {
        file.deleteFile();
        juce::WavAudioFormat wav;
        auto stream = std::unique_ptr<juce::OutputStream>(file.createOutputStream().release());
        auto writer = wav.createWriterFor(stream, juce::AudioFormatWriterOptions().withSampleRate(sampleRate).withNumChannels(2).withBitsPerSample(24));
        require(writer != nullptr, "E08: write the audio fixture");
        const int length = static_cast<int>(seconds * sampleRate);
        juce::AudioBuffer<float> buffer(2, length);
        for (int i = 0; i < length; ++i)
            for (int c = 0; c < 2; ++c) buffer.setSample(c, i, 0.2f * std::sin(i * (0.031f + 0.004f * c)) * (0.5f + 0.5f * std::sin(i * 0.00003f)));
        writer->writeFromAudioSampleBuffer(buffer, 0, length);
        return file;
    }

    // ---- The generated project ----------------------------------------------------------------------------------
    struct Section { const char* name; double share; int low, high; double step, length; int chord; };
    static constexpr std::array<Section, 4> sections { {
        { "Woodwinds", 0.25, 60, 84, 0.5, 0.5, 1 },
        { "Brass", 0.20, 43, 72, 2.0, 1.75, 2 },
        { "Percussion", 0.10, 36, 50, 1.0, 0.25, 1 },
        { "Strings", 0.45, 40, 79, 4.0, 3.9, 3 } } };
    static constexpr double cueBeats = 288, partBeats = 72;
    struct Fixture { std::vector<juce::ValueTree> midiTracks; juce::ValueTree midiPart, audioPart; size_t notes = 0; };

    static std::vector<NoteValue> partNotes(const Section& section, int track, int part)
    {
        std::vector<NoteValue> notes;
        const int span = section.high - section.low;
        for (double beat = 0; beat + section.length <= partBeats; beat += section.step)
        {
            const int step = static_cast<int>(beat / section.step);
            const int base = section.low + (track * 5 + part * 7 + step * 3) % juce::jmax(1, span - 8);
            for (int voice = 0; voice < section.chord; ++voice)
                notes.push_back({ beat, section.length, juce::jlimit(0, 127, base + voice * 4), 50 + (step * 13 + track) % 70 });
        }
        return notes;
    }
    static std::vector<controller::Point> swell(int part, int phase)
    {
        std::vector<controller::Point> points;
        for (double beat = 0; beat < partBeats; beat += 1.0)
            points.push_back({ beat, juce::jlimit(0, 127, static_cast<int>(64 + 50 * std::sin((beat + part * 9 + phase) * 0.17))) });
        return points;
    }

    static Fixture build(ProjectSession& s, int trackCount, const juce::File& directory)
    {
        Fixture f;
        const auto started = now();
        require(s.newComposition().wasOk(), "E08: a composition");
        require(s.setTempoPoints({ { 0, 92 }, { 64, 100 }, { 128, 84, 0.5f }, { 200, 96 } }, "Tempo").wasOk(), "E08: tempo changes");
        require(s.setTimeSignature(96, 3, 4).wasOk() && s.setTimeSignature(120, 4, 4).wasOk(), "E08: meter changes");
        // Track 0 exists with its starter part; it counts as the first woodwind.
        int made = 1;
        for (size_t i = 0; i < sections.size(); ++i)
        {
            int count = i + 1 == sections.size() ? trackCount - made : static_cast<int>(std::round(trackCount * sections[i].share)) - (i == 0 ? 1 : 0);
            count = juce::jmax(0, count);
            std::vector<juce::ValueTree> members;
            if (i == 0) members.push_back(s.trackIdentity(0));
            for (int left = count; left > 0;)
            {
                ProjectSession::NewTracks request;
                request.count = juce::jmin(64, left);
                request.baseName = sections[i].name;
                std::vector<juce::ValueTree> created;
                require(s.addTracks(request, &created).wasOk(), "E08: tracks");
                members.insert(members.end(), created.begin(), created.end());
                left -= request.count;
            }
            made += count;
            f.midiTracks.insert(f.midiTracks.end(), members.begin(), members.end());
            require(s.createFolder(sections[i].name, members).wasOk(), "E08: a folder per section");
        }
        require(static_cast<int>(f.midiTracks.size()) == trackCount, "E08: the requested track count");
        line("tracks and folders", now() - started);

        auto t = now();
        juce::PluginDescription instrument;
        LoadTestInstrument().fillInPluginDescription(instrument);
        require(s.loadInstrument(instrument, f.midiTracks).wasOk() && waitForPlugins(s, 600000), "E08: an instrument on every track");
        line("load instruments on every track", now() - t);

        // Parts: track 0's starter part becomes the first of four; the parts of a track are added in one step.
        t = now();
        std::vector<ProjectSession::PartSpec> specs;
        for (int track = 0; track < trackCount; ++track)
            for (int part = track == 0 ? 1 : 0; part < 4; ++part) specs.push_back({ track, part * partBeats, partBeats });
        require(s.selectTrack(0, false), "E08: first track");
        const auto starter = s.selectedPart();
        require(starter.isValid() && s.resizePart(starter, partBeats).wasOk(), "E08: the starter part");
        for (size_t from = 0; from < specs.size(); from += 1000)
            require(s.addParts({ specs.begin() + static_cast<long>(from), specs.begin() + static_cast<long>(std::min(specs.size(), from + 1000)) }).wasOk(), "E08: parts");
        line("parts", now() - t);

        t = now();
        const auto parts = s.parts();
        int sectionOf = 0, sectionEnd = 0;
        std::vector<int> trackSection(static_cast<size_t>(trackCount));
        for (int track = 0, i = 0; track < trackCount; ++track)
        {
            while (track >= sectionEnd && i < static_cast<int>(sections.size()))
            {
                sectionOf = i;
                sectionEnd += i + 1 == static_cast<int>(sections.size()) ? trackCount : static_cast<int>(std::round(trackCount * sections[static_cast<size_t>(i)].share));
                ++i;
            }
            trackSection[static_cast<size_t>(track)] = sectionOf;
        }
        std::vector<double> selectCalls, noteCalls, controllerCalls;
        for (const auto& part : parts)
        {
            if (part.audio || part.track >= trackCount) continue;
            const int index = static_cast<int>(std::round(part.start / partBeats));
            auto call = now();
            require(s.selectPart(part.identity), "E08: select a part");
            selectCalls.push_back(now() - call);
            std::vector<juce::ValueTree> added;
            const auto notes = partNotes(sections[static_cast<size_t>(trackSection[static_cast<size_t>(part.track)])], part.track, index);
            call = now();
            require(s.addNotes(notes, added, "E08 notes").wasOk(), "E08: notes");
            noteCalls.push_back(now() - call);
            f.notes += added.size();
            call = now();
            require(s.setControllerPoints(part.identity, 1, swell(index, part.track), "E08 CC1").wasOk()
                && s.setControllerPoints(part.identity, 11, swell(index, part.track + 5), "E08 CC11").wasOk(), "E08: CC1 and CC11");
            controllerCalls.push_back((now() - call) / 2);
            if (!f.midiPart.isValid() && part.track == 0) f.midiPart = part.identity;
        }
        line("notes, CC1 and CC11", now() - t);
        print("select a part (selectPart)", stats(selectCalls, frameBudget), frameBudget);
        print("one part's notes (addNotes)", stats(noteCalls, frameBudget), frameBudget);
        print("one controller lane (setControllerPoints)", stats(controllerCalls, frameBudget), frameBudget);

        t = now();
        for (size_t i = 0; i < f.midiTracks.size(); ++i)
        {
            std::vector<ProjectSession::AutomationPoint> volume;
            for (double beat = 0; beat <= cueBeats; beat += 18)
                volume.push_back({ beat, 0.55 + 0.25 * std::sin(beat * 0.05 + static_cast<double>(i)), 0 });
            require(s.setAutomationPoints(f.midiTracks[i], "channel/volume", volume, "E08 volume").wasOk(), "E08: volume automation");
        }
        for (double beat = 0; beat < cueBeats; beat += 16) require(s.addMarker({}, beat, 0, false).wasOk(), "E08: markers");
        for (double beat = 0; beat < cueBeats; beat += 4)
            require(s.addChord(beat, beat + 4, chord::Chord { static_cast<int>(beat / 4) * 5 % 12 }).wasOk(), "E08: chords");
        line("automation, markers and chords", now() - t);

        // Two audio tracks: the audio part moved and undone in the UI measure.
        t = now();
        const auto source = tone(directory.getChildFile("E08Tone.wav"), 30);
        for (int i = 0; i < 2; ++i)
        {
            require(s.addAudioTrack().wasOk(), "E08: an audio track");
            require(s.importAudio({ source }, s.selectedTrackIdentity(), 16.0 * i).wasOk(), "E08: audio import");
            for (int wait = 0; wait < 3000 && s.importing(); ++wait) { pump(10); (void) s.updateAudioImport(); }
            require(!s.importing(), "E08: the import ends");
        }
        for (const auto& part : s.parts())
            if (part.audio) { f.audioPart = part.identity; break; }
        require(f.audioPart.isValid(), "E08: an audio part");
        line("audio tracks", now() - t);
        std::printf("  fixture: %d MIDI tracks, %zu parts, %zu notes, built in %.1f s\n", trackCount, s.parts().size(), f.notes,
                    (now() - started) / 1000.0);
        return f;
    }

    // ---- Audio --------------------------------------------------------------------------------------------------
    // Plays from the start through the hosted device, timing every 256-sample block; seeks back at the cue's end.
    static float play(ProjectSession& s, tracktion::HostedAudioDeviceInterface& io, double seconds, const char* what,
                      const std::function<void(int)>& beforeBlock = {})
    {
        require(s.seek(0).wasOk() && s.play().wasOk(), "E08: play");
        juce::AudioBuffer<float> buffer(2, block);
        juce::MidiBuffer midi;
        const int blocks = static_cast<int>(seconds * sampleRate / block);
        std::vector<double> times;
        times.reserve(static_cast<size_t>(blocks));
        float peak = 0;
        const auto length = s.lengthInBeats();
        for (int b = 0; b < blocks; ++b)
        {
            buffer.clear();
            midi.clear();
            if (beforeBlock) beforeBlock(b);
            const auto start = now();
            io.processBlock(buffer, midi);
            times.push_back(now() - start);
            peak = std::max(peak, buffer.getMagnitude(0, block));
            if (b % 64 == 63)
            {
                pump(1); // Tracktion's message-thread work between callbacks, as in the app
                if (s.positionInBeats() > length - 2) (void) s.seek(0);
            }
        }
        auto* context = s.edit->getTransport().getCurrentPlaybackContext();
        const int latency = context != nullptr ? context->getLatencySamples() : -1;
        s.stop();
        print(what, stats(times, audioBudget), audioBudget);
        std::printf("    %.0f s of audio, peak %.3f, latency compensation %d samples, Tracktion CPU %.0f%%\n", seconds, peak, latency,
                    100.0 * s.engine->getDeviceManager().getCpuUsage());
        return peak;
    }

    // MIDI recorded into the first track while every instrument plays: notes in, notes kept, block times.
    static void record(ProjectSession& s, tracktion::HostedAudioDeviceInterface& io, double seconds)
    {
        auto& engine = *s.engine;
        tracktion::MidiInputDevice* input = nullptr;
        for (const auto& device : engine.getDeviceManager().getMidiInDevices())
            if (auto* virtualInput = dynamic_cast<tracktion::VirtualMidiInputDevice*>(device.get()); virtualInput && virtualInput->useAllInputs)
                input = device.get();
        if (input == nullptr) { std::printf("  recording: no virtual MIDI input, not measured\n"); return; }
        // A new, empty MIDI track records: what it holds afterwards is what was kept.
        std::vector<juce::ValueTree> created;
        require(s.addTracks({}, &created).wasOk() && created.size() == 1, "E08: a recording track");
        int index = 0;
        while (s.trackIdentity(index).isValid() && s.trackIdentity(index) != created[0]) ++index;
        juce::PluginDescription instrument;
        LoadTestInstrument().fillInPluginDescription(instrument);
        require(s.loadInstrument(instrument, created).wasOk() && waitForPlugins(s, 60000), "E08: the recording track's instrument");
        require(s.selectTrack(index, false) && s.setMidiInput(input->getDeviceID()).wasOk(), "E08: the new track records MIDI");
        require(s.seek(8).wasOk(), "E08: seek before recording");
        if (const auto result = s.record(); result.failed()) { std::printf("  recording refused: %s\n", result.getErrorMessage().toRawUTF8()); throw std::runtime_error("E08: record"); }
        juce::AudioBuffer<float> buffer(2, block);
        juce::MidiBuffer midi;
        const int blocks = static_cast<int>(seconds * sampleRate / block);
        std::vector<double> times;
        int sent = 0;
        for (int b = 0; b < blocks; ++b)
        {
            buffer.clear();
            midi.clear();
            if (b % 24 == 0) { ++sent; input->handleIncomingMidiMessage(juce::MidiMessage::noteOn(1, 60 + sent % 24, (juce::uint8) 90), input->getMPESourceID()); }
            if (b % 24 == 12) input->handleIncomingMidiMessage(juce::MidiMessage::noteOff(1, 60 + sent % 24), input->getMPESourceID());
            const auto start = now();
            io.processBlock(buffer, midi);
            times.push_back(now() - start);
            if (b % 64 == 63) { pump(1); s.updateRecordingPreview(); }
        }
        s.stop();
        pump(50);
        size_t kept = 0;
        for (const auto& part : s.parts())
            if (part.track == index) kept += s.notes(part.identity).size();
        print("recording MIDI while all play", stats(times, audioBudget), audioBudget);
        std::printf("    notes sent %d, recorded %zu, missed %d\n", sent, kept, sent - static_cast<int>(kept));
        (void) s.undo(); // the recording
        (void) s.undo(); // the instrument
        (void) s.undo(); // the track
    }

    // ---- UI -----------------------------------------------------------------------------------------------------
    template <typename Step>
    static Stats frames(int repetitions, Step&& step)
    {
        std::vector<double> times;
        for (int i = 0; i < repetitions; ++i)
        {
            const auto start = now();
            step(i);
            times.push_back(now() - start);
        }
        return stats(times, frameBudget);
    }
    static juce::Viewport* findViewport(juce::Component& parent)
    {
        for (auto* child : parent.getChildren())
        {
            if (auto* view = dynamic_cast<juce::Viewport*>(child)) return view;
            if (auto* found = findViewport(*child)) return found;
        }
        return nullptr;
    }
    // A scroll in 40-px steps over at most `steps` positions: each step moves the view and repaints the area.
    static Stats scroll(MainComponent& main, juce::Viewport& view, juce::Rectangle<int> area, bool vertical, int steps)
    {
        const int end = vertical ? view.getViewedComponent()->getHeight() - view.getViewHeight()
                                 : view.getViewedComponent()->getWidth() - view.getViewWidth();
        const auto origin = view.getViewPosition();
        std::vector<double> times;
        for (int i = 0, p = 0; i < steps && p <= end; ++i, p += 40)
        {
            const auto start = now();
            view.setViewPosition(vertical ? origin.x : p, vertical ? p : origin.y);
            UIPerformanceChecks::paintArea(main, area);
            times.push_back(now() - start);
        }
        view.setViewPosition(origin);
        return stats(times, frameBudget);
    }

    // `advance` moves the transport between playing ticks (blocks through the hosted device, or real time).
    static void measureUI(MainComponent& main, const Fixture& f, const std::function<void()>& advance)
    {
        auto& s = main.session;
        main.setSize(1600, 1000);
        main.addToDesktop(0);
        main.setVisible(true);
        main.setEditorOpen(true);
        main.showView(MainComponent::CentreView::editor);
        if (f.midiPart.isValid()) s.selectPart(f.midiPart);
        main.refresh();
        pump(300);
        const auto arrangement = main.getLocalArea(&main.arrangement, main.arrangement.getLocalBounds());
        const auto roll = main.getLocalArea(&main.roll, main.roll.getLocalBounds());
        const auto strip = arrangement.withX(arrangement.getX() + arrangement.getWidth() / 2).withWidth(10);
        const auto rollStrip = roll.withX(roll.getX() + roll.getWidth() / 2).withWidth(10);
        constexpr int reps = 15;
        std::printf("UI (window 1600x1000, frame budget 16 ms)\n");
        print("arrangement full paint", frames(reps, [&](int) { UIPerformanceChecks::paintArea(main, arrangement); }), frameBudget);
        print("arrangement refresh", frames(reps, [&](int) { main.arrangement.refresh(); }), frameBudget);
        print("window refresh", frames(reps, [&](int) { main.refresh(); }), frameBudget);
        print("arrangement scroll, vertical", scroll(main, main.arrangement.viewport, arrangement, true, 60), frameBudget);
        print("arrangement scroll, horizontal", scroll(main, main.arrangement.viewport, arrangement, false, 60), frameBudget);
        print("arrangement zoom in and out", frames(20, [&](int i)
        {
            main.arrangement.zoom(i % 2 == 0 ? 1.25 : 0.8);
            UIPerformanceChecks::paintArea(main, arrangement);
        }), frameBudget);
        if (s.play().wasOk())
        {
            print("playhead tick while playing", frames(reps * 4, [&](int)
            {
                advance();
                main.updatePlayheads(now() * 0.001);
                main.timerCallback();
                UIPerformanceChecks::paintArea(main, strip);
                UIPerformanceChecks::paintArea(main, rollStrip);
            }), frameBudget);
            s.stop();
        }
        else std::printf("  (no playback device: playing tick not measured)\n");

        if (f.midiPart.isValid())
        {
            s.selectPart(f.midiPart);
            main.refresh();
            pump(100);
            print("piano roll full paint", frames(reps, [&](int) { UIPerformanceChecks::paintArea(main, roll); }), frameBudget);
            auto notes = s.notes();
            notes.resize(std::min<size_t>(notes.size(), 8));
            print("piano roll note drag (8 notes)", frames(reps, [&](int i)
            {
                for (auto& note : notes) note.value.pitch += i % 2 == 0 ? 1 : -1;
                require(s.editNotes(notes, "E08 drag").wasOk(), "E08: drag notes");
                main.roll.refresh();
                UIPerformanceChecks::paintArea(main, roll);
            }), frameBudget);
            print("piano roll note draw", frames(reps, [&](int i)
            {
                std::vector<juce::ValueTree> added;
                require(s.addNotes({ { 0.25 * i, 0.25, 90, 80 } }, added).wasOk(), "E08: draw a note");
                main.roll.refresh();
                UIPerformanceChecks::paintArea(main, roll);
            }), frameBudget);
        }

        main.setMixerOpen(true);
        pump(200);
        const auto mixer = main.getLocalArea(&main.mixer, main.mixer.getLocalBounds());
        print("mixer full paint", frames(reps, [&](int) { UIPerformanceChecks::paintArea(main, mixer); }), frameBudget);
        print("mixer refresh", frames(reps, [&](int) { main.mixer.refresh(); }), frameBudget);
        print("mixer meters tick", frames(reps * 4, [&](int) { main.mixer.timerCallback(); }), frameBudget);
        if (auto* bank = findViewport(main.mixer)) print("mixer scroll", scroll(main, *bank, mixer, false, 60), frameBudget);
        main.showView(MainComponent::CentreView::editor);

        if (f.audioPart.isValid())
        {
            // Each edit split into the model change, the window refresh and the repaint, to show where the time goes.
            std::vector<double> move, moveRefresh, undo, undoRefresh, paint;
            for (int i = 0; i < 6; ++i)
            {
                const auto parts = s.parts();
                const auto part = std::find_if(parts.begin(), parts.end(), [&](const auto& p) { return p.identity == f.audioPart; });
                require(part != parts.end(), "E08: the audio part");
                auto start = now();
                require(s.movePart(f.audioPart, part->track, part->start + 4).wasOk(), "E08: move the audio part");
                move.push_back(now() - start);
                start = now();
                main.refresh();
                moveRefresh.push_back(now() - start);
                start = now();
                UIPerformanceChecks::paintArea(main, arrangement);
                paint.push_back(now() - start);
                start = now();
                require(s.undo(), "E08: undo the move");
                undo.push_back(now() - start);
                start = now();
                main.refresh();
                undoRefresh.push_back(now() - start);
                UIPerformanceChecks::paintArea(main, arrangement);
            }
            print("audio part move: model", stats(move, frameBudget), frameBudget);
            print("audio part move: window refresh", stats(moveRefresh, frameBudget), frameBudget);
            print("audio part move: repaint", stats(paint, frameBudget), frameBudget);
            print("audio part move undo: model", stats(undo, frameBudget), frameBudget);
            print("audio part move undo: window refresh", stats(undoRefresh, frameBudget), frameBudget);
        }
        {
            std::vector<double> add, refresh;
            for (int i = 0; i < 5; ++i)
            {
                auto start = now();
                require(s.addTracks({}).wasOk(), "E08: a new track");
                add.push_back(now() - start);
                start = now();
                main.refresh();
                UIPerformanceChecks::paintArea(main, arrangement);
                refresh.push_back(now() - start);
            }
            print("track creation: model", stats(add, frameBudget), frameBudget);
            print("track creation: refresh and repaint", stats(refresh, frameBudget), frameBudget);
            for (int i = 0; i < 5; ++i) (void) s.undo();
        }
        main.removeFromDesktop();
    }

    // ---- Load and save ------------------------------------------------------------------------------------------
    static void saveAndReopen(MainComponent& main, const juce::File& document, int trackCount)
    {
        auto& s = main.session;
        std::printf("Load and save\n");
        auto t = now();
        require(s.save(document).wasOk(), "E08: save");
        line("save", now() - t);
        t = now();
        require(s.writeRecoveryCheckpoint().wasOk(), "E08: recovery checkpoint");
        line("recovery checkpoint (message thread)", now() - t);
        require(s.newComposition().wasOk(), "E08: close");
        pump(100);
        const auto before = memoryMB();
        t = now();
        require(s.open(document).wasOk(), "E08: open");
        main.documentOpened();
        require(waitForPlugins(s, 600000), "E08: every instrument loads");
        line("open to playable", now() - t);
        require(static_cast<int>(s.trackNames().size()) >= trackCount, "E08: every track reopens");
        std::printf("  memory: %.0f MB after open (%.0f MB before)\n", memoryMB(), before);
    }
    // F07: what an edit costs in playback graph: a full rebuild, and a selection moved to another track.
    static void graphRebuild(ProjectSession& s)
    {
        std::printf("Playback graph\n");
        print("graph rebuild", frames(10, [&](int) { s.edit->restartPlayback(); s.edit->dispatchPendingUpdatesSynchronously(); }), frameBudget);
        std::map<int, juce::ValueTree> firstPart; // the first part of each track
        for (const auto& part : s.parts()) firstPart.emplace(part.track, part.identity);
        std::vector<juce::ValueTree> spread; // 10 of them, spread across the project, each on another track
        const auto step = std::max<size_t>(1, firstPart.size() / 10);
        size_t n = 0;
        for (const auto& [track, identity] : firstPart) if (n++ % step == 0 && spread.size() < 10) spread.push_back(identity);
        print("part selection on another track", frames(static_cast<int>(spread.size()), [&](int i) { require(s.selectPart(spread[static_cast<size_t>(i)]), "F07: select a part"); }), frameBudget);
    }

    // The front project goes to a second tab and comes back: graph released, rebuilt, first block played.
    static void tabSwitch(const std::shared_ptr<EngineHost>& host, ProjectSession& s, tracktion::HostedAudioDeviceInterface& io)
    {
        std::printf("Tab switch\n");
        juce::AudioBuffer<float> buffer(2, block);
        juce::MidiBuffer midi;
        for (int pass = 0; pass < 3; ++pass)
        {
            auto t = now();
            auto other = std::make_unique<ProjectSession>(host);
            const auto away = now() - t;
            t = now();
            s.activate();
            require(s.play().wasOk(), "E08: play after the switch");
            io.processBlock(buffer, midi);
            const auto back = now() - t;
            s.stop();
            other.reset();
            std::printf("  pass %d: away %.1f ms, back to playing %.1f ms\n", pass + 1, away, back);
        }
    }

    // ---- Entry points -------------------------------------------------------------------------------------------
    static void injectInstrument(tracktion::Engine& engine)
    {
        engine.getPluginManager().createPluginInstance = [](const juce::PluginDescription& d, double, int, juce::String&)
            -> std::unique_ptr<juce::AudioPluginInstance>
        { return d.name == LoadTestInstrument::name ? std::make_unique<LoadTestInstrument>() : nullptr; };
    }

    // The generated project at one scale. `seconds` of playback; cost and memory per instrument.
    static void run(const juce::File& directory, int trackCount, double seconds, double costMicroseconds, double memoryMB_)
    {
        std::setvbuf(stdout, nullptr, _IOLBF, 0); // progress readable while it runs into a file
        auto& settings = LoadTestInstrument::settings();
        settings.costMicroseconds = costMicroseconds;
        settings.memoryBytes = static_cast<size_t>(memoryMB_ * 1024 * 1024);
        LoadTestInstrument::calibrate();
        std::printf("E08 load test: %d tracks, %.0f s playback, instrument %.0f us/block (%d iterations), %.1f MB\n", trackCount,
                    seconds, costMicroseconds, settings.iterationsPerBlock, memoryMB_);
        style::LookAndFeel look;
        juce::LookAndFeel::setDefaultLookAndFeel(&look);
        struct Reset { ~Reset() { juce::LookAndFeel::setDefaultLookAndFeel(nullptr); } } reset;
        auto host = std::make_shared<EngineHost>(directory.getChildFile("Settings"));
        injectInstrument(*host->engine);
        auto& io = host->engine->getDeviceManager().getHostedAudioDeviceInterface();
        tracktion::HostedAudioDeviceInterface::Parameters params;
        params.inputChannels = 0; params.outputChannels = 2; params.sampleRate = sampleRate; params.blockSize = block;
        io.initialise(params);
        io.prepareToPlay(params.sampleRate, params.blockSize);
        {
            MainComponent main(host, directory.getChildFile("Window"), nullptr);
            auto& s = main.session;
            std::printf("Build\n");
            auto fixture = build(s, trackCount, directory);
            saveAndReopen(main, directory.getChildFile("E08-" + juce::String(trackCount) + ".clefproject"), trackCount);
            // Identities after reopening: the first MIDI part on track 0 and the first audio part.
            fixture.midiPart = {};
            fixture.audioPart = {};
            for (const auto& part : s.parts())
            {
                if (part.audio && !fixture.audioPart.isValid()) fixture.audioPart = part.identity;
                if (!part.audio && part.track == 0 && !fixture.midiPart.isValid()) fixture.midiPart = part.identity;
            }
            // E08_PROFILE=window-refresh: the opened project's window refresh, repeated for 20 s under a sampler.
            if (juce::SystemStats::getEnvironmentVariable("E08_PROFILE", {}) == "window-refresh")
            {
                main.setSize(1600, 1000);
                main.addToDesktop(0);
                main.setVisible(true);
                main.refresh();
                pump(300);
                std::printf("profiling window-refresh\n");
                for (const auto until = now() + 20000; now() < until;) main.refresh();
                main.removeFromDesktop();
                return;
            }
            // F07: E08_PROFILE=graph-rebuild, tab-switch or part-move: the opened project's graph rebuild, tab switch or audio part move and undo, repeated for 20 s under a sampler.
            if (juce::SystemStats::getEnvironmentVariable("E08_PROFILE", {}) == "graph-rebuild")
            {
                std::printf("profiling graph-rebuild\n");
                for (const auto until = now() + 20000; now() < until;) { s.edit->restartPlayback(); s.edit->dispatchPendingUpdatesSynchronously(); }
                return;
            }
            if (juce::SystemStats::getEnvironmentVariable("E08_PROFILE", {}) == "part-move" && fixture.audioPart.isValid())
            {
                main.setSize(1600, 1000);
                main.addToDesktop(0);
                main.setVisible(true);
                main.refresh();
                pump(300);
                std::printf("profiling part-move\n");
                for (const auto until = now() + 20000; now() < until;)
                {
                    const auto parts = s.parts();
                    const auto part = std::find_if(parts.begin(), parts.end(), [&](const auto& p) { return p.identity == fixture.audioPart; });
                    require(part != parts.end() && s.movePart(fixture.audioPart, part->track, part->start + 4).wasOk(), "E08: move the audio part");
                    main.refresh();
                    require(s.undo(), "E08: undo the move");
                    main.refresh();
                }
                main.removeFromDesktop();
                return;
            }
            if (juce::SystemStats::getEnvironmentVariable("E08_PROFILE", {}) == "tab-switch")
            {
                std::printf("profiling tab-switch\n");
                for (const auto until = now() + 20000; now() < until;) tabSwitch(host, s, io);
                return;
            }
            graphRebuild(s);
            std::printf("Audio (block 256 at 48 kHz, budget %.2f ms)\n", audioBudget);
            const auto peak = play(s, io, seconds, "playback with automation");
            require(peak > 1.0e-4f, "E08: the instruments are heard");
            record(s, io, std::min(seconds, 20.0));
            tabSwitch(host, s, io);
            juce::AudioBuffer<float> buffer(2, block);
            juce::MidiBuffer midi;
            measureUI(main, fixture, [&] { for (int i = 0; i < 6; ++i) { buffer.clear(); io.processBlock(buffer, midi); } });
        }
    }

    // The composer's own project, opened with the real devices and plugins: a copy of the project and of the app's
    // settings (device and plugin list), never the originals. Returns 77 (skipped) without a project.
    static int runTemplate(const juce::File& directory, const juce::File& project, double minutes)
    {
        if (!project.exists())
        {
            std::printf("SKIP E08 real template: set CLEF_LOAD_TEMPLATE to a project (none at '%s')\n", project.getFullPathName().toRawUTF8());
            return 77;
        }
        const auto settingsFolder = directory.getChildFile("TemplateSettings");
        require(settingsFolder.createDirectory().wasOk(), "E08: settings copy");
        const auto appSettings = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
            .getChildFile("Application Support/ComposerDAW/Settings.xml");
        if (appSettings.existsAsFile()) require(appSettings.copyFileTo(settingsFolder.getChildFile("Settings.xml")), "E08: copy the app settings");
        const auto copy = directory.getChildFile(project.getFileName());
        require(project.isDirectory() ? project.copyDirectoryTo(copy) : project.copyFileTo(copy), "E08: copy the project");

        style::LookAndFeel look;
        juce::LookAndFeel::setDefaultLookAndFeel(&look);
        struct Reset { ~Reset() { juce::LookAndFeel::setDefaultLookAndFeel(nullptr); } } reset;
        auto host = std::make_shared<EngineHost>(settingsFolder);
        MainComponent main(host, directory.getChildFile("Window"), nullptr);
        auto& s = main.session;
        auto& devices = host->engine->getDeviceManager().deviceManager;
        auto setup = devices.getAudioDeviceSetup();
        setup.sampleRate = sampleRate;
        setup.bufferSize = block;
        require(devices.setAudioDeviceSetup(setup, true).isEmpty(), "E08: 48 kHz, 256 samples");
        require(s.initialisePlayback().wasOk(), "E08: the audio device");
        auto* device = devices.getCurrentAudioDevice();
        std::printf("E08 real template: %s\n  device %s, %.0f Hz, %d samples\n", project.getFullPathName().toRawUTF8(),
                    device->getName().toRawUTF8(), device->getCurrentSampleRate(), device->getCurrentBufferSizeSamples());
        std::printf("Load and save\n");
        const auto before = memoryMB();
        auto t = now();
        require(s.open(copy).wasOk(), "E08: open the template");
        main.documentOpened();
        require(waitForPlugins(s, 600000), "E08: every plugin loads");
        line("open to playable", now() - t);
        std::printf("  %d tracks, %zu parts, memory %.0f MB after open (%.0f MB before)\n", s.trackNames().size(), s.parts().size(), memoryMB(), before);
        if (const auto warnings = s.pluginWarnings(); warnings.isNotEmpty()) std::printf("  plugin warnings: %s\n", warnings.toRawUTF8());
        t = now();
        require(s.save(copy).wasOk(), "E08: save the copy");
        line("save", now() - t);
        t = now();
        require(s.writeRecoveryCheckpoint().wasOk(), "E08: recovery checkpoint");
        line("recovery checkpoint (message thread)", now() - t);

        Fixture f;
        for (const auto& part : s.parts())
        {
            if (part.audio && !f.audioPart.isValid()) f.audioPart = part.identity;
            if (!part.audio && !f.midiPart.isValid() && !s.notes(part.identity).empty()) f.midiPart = part.identity;
        }
        measureUI(main, f, [] { pump(33); });

        std::printf("Playback, %.0f minutes on the device\n", minutes);
        const int xrunsBefore = device->getXRunCount();
        require(s.seek(0).wasOk() && s.play().wasOk(), "E08: play the template");
        std::vector<double> cpu;
        double peakMemory = 0;
        const auto length = s.lengthInBeats();
        for (int second = 0; second < static_cast<int>(minutes * 60); ++second)
        {
            pump(1000);
            cpu.push_back(100.0 * host->engine->getDeviceManager().getCpuUsage());
            peakMemory = std::max(peakMemory, memoryMB());
            if (s.positionInBeats() > length - 2) (void) s.seek(0);
        }
        s.stop();
        const int xruns = device->getXRunCount();
        const auto load = stats(cpu, 100.0);
        std::printf("  dropouts reported by the device: %s\n",
                    xruns < 0 ? "not reported by this driver" : juce::String(xruns - xrunsBefore).toRawUTF8());
        std::printf("  Tracktion CPU per second: median %.0f%%, p99 %.0f%%, max %.0f%%; peak memory %.0f MB\n", load.median, load.p99,
                    load.max, peakMemory);
        return 0;
    }
};
} // namespace composer
