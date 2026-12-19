#pragma once
// D137: the recording-latency table (rows, storage, limits), the impulse analysis (found, missing, clipped,
// inverted, not repeatable), the loopback probe's channel slots and timing against a simulated device, and
// the correction pushed to Tracktion's wave inputs. --recording-latency-device measures a real loopback.
#include "RecordingLatency.h"
#include "MainComponent.h"
#include "MonitorGainEffect.h"

namespace composer
{
struct RecordingLatencyChecks
{
    static void run(const juce::File& directory)
    {
        using namespace recordingLatency;
        // Rows: offered sizes among 64..1024 plus the normal and low-latency buffers.
        require(rowSizes({ 32, 64, 128, 256, 512, 1024, 2048 }, 256, 64) == juce::Array<int>({ 64, 128, 256, 512, 1024 }),
                "D137: rows are the offered sizes among 64..1024");
        require(rowSizes({ 64, 96, 192 }, 192, 96) == juce::Array<int>({ 64, 96, 192 }), "D137: the normal and low-latency buffers are added");

        // Table: set, read, clear, reset, limits, survives a reload.
        const auto file = directory.getChildFile("RecordingLatency.json");
        file.deleteFile();
        {
            Table table(file);
            require(!table.hasAny("Audient EVO16", 48000), "D137: an empty table");
            table.set("Audient EVO16", 48000, 256, { 56, true, juce::Time(2026, 11, 19, 12, 0), 0 });
            table.set("Audient EVO16", 48000, 128, { 37, true, juce::Time(2026, 11, 19, 12, 0), 0 });
            table.set("Audient EVO16", 48000, 512, { 99999, false, juce::Time(2026, 11, 19, 12, 0), -1 });
            table.set("Audient EVO16", 96000, 256, { 80, true, {}, 1 });
            require(table.get("Audient EVO16", 48000, 512)->samples == manualLimit, "D137: a manual value is limited to ±2400 samples");
            require(!table.get("Audient EVO16", 48000, 1024) && !table.get("MacBook Pro Speakers", 48000, 256),
                    "D137: no correction for another buffer or device");
        }
        {
            Table table(file);
            const auto rows = table.rows("Audient EVO16", 48000);
            require(rows.size() == 3 && rows.at(256).samples == 56 && rows.at(256).measured && rows.at(256).spread == 0
                    && !rows.at(512).measured && rows.at(256).date.getYear() == 2026,
                    "D137: corrections survive a reload, keyed by device, rate and buffer");
            require(table.get("Audient EVO16", 96000, 256)->samples == 80, "D137: each rate has its own rows");
            table.clear("Audient EVO16", 48000, 128);
            require(!table.get("Audient EVO16", 48000, 128), "D137: clearing a row removes its correction");
            table.reset("Audient EVO16", 48000);
            require(!table.hasAny("Audient EVO16", 48000) && table.hasAny("Audient EVO16", 96000), "D137: Reset clears only that device and rate");
        }

        // Analysis.
        const int rate = 48000, window = rate / 10;
        std::vector<int> emitted;
        for (int at = 14400; at < 120000; at += 19200) emitted.push_back(at);
        juce::AudioBuffer<float> capture(1, 134400);
        juce::Random random(7);
        const auto fill = [&](int delay, float level, std::function<int(int)> jitter = {})
        {
            for (int i = 0; i < capture.getNumSamples(); ++i) capture.setSample(0, i, (random.nextFloat() - 0.5f) * 2.0e-5f);
            for (size_t k = 0; k < emitted.size(); ++k)
            {
                const int at = emitted[k] + delay + (jitter ? jitter((int) k) : 0);
                capture.setSample(0, at - 1, level * 0.3f); capture.setSample(0, at, level); capture.setSample(0, at + 1, level * 0.4f);
            }
        };
        fill(311, 0.02f);
        auto a = analyse(capture.getReadPointer(0), capture.getNumSamples(), emitted, window);
        require(a.status == Analysis::Status::ok && a.roundTrip == 311 && a.spread == 0 && a.found == (int) emitted.size(),
                "D137: a clean loopback gives its round trip, spread 0");
        require(correctionFor(200, 167, a.roundTrip) == 56, "D137: the correction is the reported latency minus the round trip");
        fill(311, 0.02f, [](int k) { return k == 2 ? 1 : 0; });
        require(analyse(capture.getReadPointer(0), capture.getNumSamples(), emitted, window).status == Analysis::Status::ok,
                "D137: a spread of one sample is accepted");
        fill(311, 0.02f, [](int k) { return k == 2 ? 3 : 0; });
        a = analyse(capture.getReadPointer(0), capture.getNumSamples(), emitted, window);
        require(a.status == Analysis::Status::notRepeatable && a.spread == 3 && a.reason() == "Not repeatable (spread 3 samples)",
                "D137: a spread above one sample is refused");
        fill(311, 0.95f);
        require(analyse(capture.getReadPointer(0), capture.getNumSamples(), emitted, window).status == Analysis::Status::clipped,
                "D137: a peak above -1 dBFS is clipped");
        fill(311, -0.02f);
        require(analyse(capture.getReadPointer(0), capture.getNumSamples(), emitted, window).status == Analysis::Status::inverted,
                "D137: a negative peak is inverted polarity");
        for (int i = 0; i < capture.getNumSamples(); ++i) capture.setSample(0, i, (random.nextFloat() - 0.5f) * 2.0e-5f);
        a = analyse(capture.getReadPointer(0), capture.getNumSamples(), emitted, window);
        require(a.status == Analysis::Status::noSignal && a.reason().startsWith("No signal"), "D137: noise alone is no signal");

        // The probe against a simulated device: 4 outputs / 4 inputs, channels 2 and 3 active out, 0 and 1 in.
        struct FakeDevice final : juce::AudioIODevice
        {
            FakeDevice() : juce::AudioIODevice("Fake", "Fake") {}
            juce::StringArray getOutputChannelNames() override { return { "1", "2", "3", "4" }; }
            juce::StringArray getInputChannelNames() override { return { "1", "2", "3", "4" }; }
            juce::Array<double> getAvailableSampleRates() override { return { 48000 }; }
            juce::Array<int> getAvailableBufferSizes() override { return { 128 }; }
            int getDefaultBufferSize() override { return 128; }
            juce::String open(const juce::BigInteger&, const juce::BigInteger&, double, int) override { return {}; }
            void close() override {}
            bool isOpen() override { return true; }
            void start(juce::AudioIODeviceCallback*) override {}
            void stop() override {}
            bool isPlaying() override { return true; }
            juce::String getLastError() override { return {}; }
            int getCurrentBufferSizeSamples() override { return 128; }
            double getCurrentSampleRate() override { return 48000; }
            int getCurrentBitDepth() override { return 24; }
            juce::BigInteger getActiveOutputChannels() const override { juce::BigInteger b; b.setBit(2); b.setBit(3); return b; }
            juce::BigInteger getActiveInputChannels() const override { juce::BigInteger b; b.setBit(0); b.setBit(1); return b; }
            int getOutputLatencyInSamples() override { return 0; }
            int getInputLatencyInSamples() override { return 0; }
        } device;
        LoopbackProbe probe(3, 1, 48000, 1.5);
        probe.audioDeviceAboutToStart(&device);
        require(!probe.channelsMissing(), "D137: the probe finds the active slots of its channels");
        // A loopback of 300 samples: what the probe writes to output slot 1 comes back on input slot 1.
        std::vector<float> line(400000, 0.0f);
        juce::AudioBuffer<float> in(2, 128), out(2, 128);
        int clock = 0;
        while (!probe.finished())
        {
            in.clear();
            for (int i = 0; i < 128; ++i) in.setSample(1, i, line[(size_t) (clock + i)]);
            in.setSample(0, 5, 0.5f); // another input: ignored
            probe.audioDeviceIOCallbackWithContext(in.getArrayOfReadPointers(), 2, out.getArrayOfWritePointers(), 2, 128, {});
            require(out.getMagnitude(0, 0, 128) == 0.0f, "D137: other outputs stay silent");
            for (int i = 0; i < 128; ++i) line[(size_t) (clock + i + 300)] += out.getSample(1, i);
            clock += 128;
        }
        require(probe.captureLength() == probe.capture().getNumSamples(), "D137: the probe captures its whole length");
        a = analyse(probe.capture().getReadPointer(0), probe.captureLength(), probe.emitted(), window);
        require(a.status == Analysis::Status::ok && a.roundTrip == 300 && a.found == (int) probe.emitted().size() && a.found >= 2,
                "D137: the probe measures the simulated round trip exactly");
        LoopbackProbe missing(0, 1, 48000, 1.0);
        missing.audioDeviceAboutToStart(&device);
        require(missing.channelsMissing(), "D137: an inactive output channel is reported");
        LoopbackProbe stopped(3, 1, 48000, 1.0);
        stopped.audioDeviceAboutToStart(&device);
        stopped.stop();
        stopped.audioDeviceIOCallbackWithContext(in.getArrayOfReadPointers(), 2, out.getArrayOfWritePointers(), 2, 128, {});
        require(stopped.finished() && out.getMagnitude(1, 0, 128) == 0.0f, "D137: Stop silences the output at once");

        // End-to-end through ProjectSession::record() + MonitorFx + Corrections on HostedAudioDevice.
        {
            const auto endToEndDir = directory.getChildFile("EndToEnd");
            endToEndDir.deleteRecursively();
            endToEndDir.createDirectory();
            ProjectSession session(endToEndDir);
            auto& engine = *tracktion::Engine::getEngines()[0];
            engine.getPluginManager().createPluginInstance = [](const juce::PluginDescription&, double, int, juce::String&)
                -> std::unique_ptr<juce::AudioPluginInstance> { return std::make_unique<MonitorGainEffect>(); };
            auto& devices = engine.getDeviceManager();
            auto& io = devices.getHostedAudioDeviceInterface();
            tracktion::HostedAudioDeviceInterface::Parameters params;
            params.inputChannels = 2; params.outputChannels = 2;
            params.sampleRate = 48000; params.blockSize = 128;
            params.inputLatencyNumSamples = 199; params.outputLatencyNumSamples = 92;
            io.initialise(params);
            io.prepareToPlay(params.sampleRate, params.blockSize);
            require(session.initialisePlayback().wasOk(), "D137 e2e: initialise playback");
            require(session.setCountIn(ProjectSession::CountIn::off).wasOk(), "D137 e2e: count-in off");

            auto& fx = session.monitorFx();
            fx.refreshDevice();
            auto& corrections = session.engineHost().recordingLatency();
            const auto devName = corrections.deviceName();
            require(devName.isNotEmpty() && corrections.sampleRate() == 48000 && corrections.bufferSize() == 128, "D137 e2e: hosted device details");

            const auto wave = endToEndDir.getChildFile("impulses.wav");
            {
                juce::AudioBuffer<float> impulses(1, 48000 * 2);
                impulses.clear();
                impulses.setSample(0, 24000, testLevel);
                impulses.setSample(0, 48000, testLevel);
                juce::WavAudioFormat format;
                std::unique_ptr<juce::AudioFormatWriter> writer(format.createWriterFor(new juce::FileOutputStream(wave), 48000, 1, 24, {}, 0));
                require(writer != nullptr && writer->writeFromAudioSampleBuffer(impulses, 0, impulses.getNumSamples()), "D137 e2e: impulse file");
            }
            require(session.addAudioTrack().wasOk() && session.addAudioTrack().wasOk(), "D137 e2e: two audio tracks");
            std::vector<int> audioTracks;
            for (int i = 0; session.trackIdentity(i).isValid(); ++i)
                if (trackKind::isAudio(session.trackIdentity(i))) audioTracks.push_back(i);
            const int recorderIndex = audioTracks.back();
            const auto player = session.trackIdentity(audioTracks[audioTracks.size() - 2]);
            const auto recorder = session.trackIdentity(recorderIndex);
            require(session.importAudio({ wave }, player, 0).wasOk(), "D137 e2e: import impulses");
            for (const auto until = juce::Time::getMillisecondCounterHiRes() + 10000; juce::Time::getMillisecondCounterHiRes() < until;)
            {
                if (session.updateAudioImport()) break;
                juce::Thread::sleep(2);
            }
            const auto inputs = session.audioInputs();
            require(!inputs.empty(), "D137 e2e: mono input available");
            require(session.setAudioInput(inputs[0].identifier, recorder).wasOk()
                    && session.setAudioMonitoring(false, recorder).wasOk()
                    && session.setTrackState({ recorder }, false, true).wasOk()
                    && session.toggleRecordArm(recorder).wasOk(), "D137 e2e: arm recorder");

            const auto recordOffset = [&]() -> int
            {
                std::vector<juce::File> filesBefore;
                for (const auto& part : session.parts())
                    if (part.track == recorderIndex && part.audio)
                        if (auto view = session.audioPart(part.identity)) filesBefore.push_back(view->file);
                require(session.seek(0).wasOk() && session.record().wasOk(), "D137 e2e: start record");
                juce::AudioBuffer<float> block(2, params.blockSize);
                juce::MidiBuffer midi;
                block.clear();
                // Feed each block's output back as the next block's input: round trip = reported (199 + 92) + blockSize (128).
                const int blocks = 48000 * 2 / params.blockSize;
                for (int b = 0; b < blocks; ++b)
                {
                    midi.clear();
                    io.processBlock(block, midi);
                }
                session.stop();
                std::optional<ProjectSession::AudioPartView> take;
                for (const auto& part : session.parts())
                    if (part.track == recorderIndex && part.audio && !part.muted)
                        if (auto view = session.audioPart(part.identity); view
                            && std::find(filesBefore.begin(), filesBefore.end(), view->file) == filesBefore.end())
                            take = view;
                require(take.has_value(), "D137 e2e: recorded take");
                juce::AudioFormatManager formats;
                formats.registerBasicFormats();
                std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(take->file));
                require(reader != nullptr, "D137 e2e: read recorded take");
                juce::AudioBuffer<float> audio(1, (int) reader->lengthInSamples);
                reader->read(&audio, 0, audio.getNumSamples(), 0, true, false);
                const double expected = (1.0 - take->startSeconds + take->offsetSeconds) * 48000.0;
                const int from = std::max(0, (int) std::floor(expected - 4800)), to = std::min(audio.getNumSamples(), (int) std::ceil(expected + 4800));
                int peak = from;
                for (int i = from; i < to; ++i)
                    if (std::abs(audio.getSample(0, i)) > std::abs(audio.getSample(0, peak))) peak = i;
                require(std::abs(audio.getSample(0, peak)) > 1.0e-3f, "D137 e2e: recorded impulse found");
                return (int) std::llround(peak - expected);
            };

            // 1. Uncalibrated: round trip is 1 block longer than reported latency -> lands +128 samples late.
            const int uncalibrated = recordOffset();
            require(uncalibrated == 128, "D137 e2e: uncalibrated hosted loopback lands +128 samples late");

            // 2. Calibrated (-128 samples): MonitorFx::applyCompensation() inside record() must preserve it -> lands at 0.
            corrections.table().set(devName, 48000, 128, { -128, true, juce::Time::getCurrentTime(), 0 });
            corrections.apply();
            const int calibrated = recordOffset();
            require(calibrated == 0, "D137 e2e: calibrated correction survives MonitorFx::applyCompensation and lands at 0 samples");

            // 3. Positive correction (+35 samples, like EVO16): moves the take +35 samples later than uncalibrated.
            corrections.table().set(devName, 48000, 128, { 35, true, juce::Time::getCurrentTime(), 0 });
            corrections.apply();
            const int positive = recordOffset();
            require(positive == uncalibrated + 35, "D137 e2e: positive correction moves take later by exact sample count");

            // 4. Combined with Monitor FX latency (480 samples): wave input adjustment sums Monitor FX and D137.
            corrections.table().set(devName, 48000, 128, { -128, true, juce::Time::getCurrentTime(), 0 });
            corrections.apply();
            const auto pairs = fx.pairs();
            require(!pairs.empty(), "D137 e2e: monitor pair");
            juce::PluginDescription effect;
            MonitorGainEffect().fillInPluginDescription(effect);
            fx.setEnabled(true);
            require(fx.addPlugin(pairs[0], effect).wasOk(), "D137 e2e: add Monitor FX with 480-sample latency");
            const double expectedCombinedMs = (480.0 + 128.0) * 1000.0 / 48000.0;
            for (auto* w : devices.getWaveInputDevices())
                require(std::abs(w->getRecordAdjustmentMs() - expectedCombinedMs) < 1.0e-6,
                        "D137 e2e: Monitor FX and D137 adjustments combine on wave inputs");
            const int withMonitorFx = recordOffset();
            require(withMonitorFx == -480, "D137 e2e: Monitor FX latency moves take earlier while preserving D137 correction");

            // 5. Turning Monitor FX off restores D137's correction alone (not 0).
            fx.setEnabled(false);
            const double expectedD137Ms = 128.0 * 1000.0 / 48000.0;
            for (auto* w : devices.getWaveInputDevices())
                require(std::abs(w->getRecordAdjustmentMs() - expectedD137Ms) < 1.0e-6,
                        "D137 e2e: disabling Monitor FX keeps D137 correction");
            require(recordOffset() == 0, "D137 e2e: take lands at 0 again after disabling Monitor FX");

            // 6. performRecord() race: a stopped block consuming positionUpdatePending before postPlay() must not shift by 1 block.
            {
                auto& edit = *engine.getActiveEdits().getEdits()[0];
                auto* ctx = edit.getTransport().getCurrentPlaybackContext();
                require(ctx != nullptr, "D137 e2e: playback context for race test");
                // Process a stopped block right after postPosition, then postPlay directly: nextBlockStarted re-arms position.
                ctx->postPosition(tracktion::TimePosition::fromSeconds(0.0));
                juce::AudioBuffer<float> block(2, params.blockSize);
                juce::MidiBuffer midi;
                block.clear();
                io.processBlock(block, midi); // consumes positionUpdatePending while stopped
                ctx->postPlay();
                block.clear();
                io.processBlock(block, midi); // first playing block must start at 0, not 128
                require(ctx->getPosition().inSeconds() >= 0.0 && ctx->getPosition().inSeconds() < 128.0 / 48000.0 * 1.5,
                        "D137 e2e: postPlay after consumed positionUpdatePending starts at 0 without skipping a block");
                ctx->stop();
            }

            engine.getPluginManager().createPluginInstance = {};
            session.retireRecovery();
            devices.deviceManager.closeAudioDevice();
        }
        std::cout << "D137 recording latency checks PASS\n";
    }
};
}

namespace composer
{
// D137 on the real interface (manual, never in CI): --recording-latency-device <output> <input> <rate> <buffers...>.
// Copies the app's settings (device and recording-latency corrections) into a scratch folder, plays a 12-s train of
// single-sample impulses at -20 dBFS from an audio track routed to the hardware output pair that starts at <output>
// (1-based), records <input> (1-based, mono) on a second audio track through Tracktion's own recording path, and
// reports where each recorded impulse landed against where it was played. 77 = skipped (no such device).
struct RecordingLatencyDeviceChecks
{
    static int run(const juce::File& directory, int output, int input, double rate, juce::Array<int> buffers)
    {
        std::setvbuf(stdout, nullptr, _IOLBF, 0);
        const auto app = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Application Support/ComposerDAW");
        const auto settings = directory.getChildFile("Settings");
        settings.createDirectory();
        for (const auto* name : { "Settings.xml", "RecordingLatency.json" })
            app.getChildFile(name).copyFileTo(settings.getChildFile(name));
        auto host = std::make_shared<EngineHost>(settings);
        int code = 0;
        juce::String evoName;
        {
            MainComponent main(host, directory.getChildFile("Window"), nullptr);
            auto& s = main.session;
            auto& devices = host->engine->getDeviceManager().deviceManager;
            require(s.newComposition().wasOk() && s.initialisePlayback().wasOk(), "D137 device: a composition");
            auto setup = devices.getAudioDeviceSetup();
            const auto initialSetup = setup;
            auto* device = devices.getCurrentAudioDevice();
            if (device == nullptr) { std::printf("D137 device: no audio device, skipped\n"); return 77; }
            evoName = device->getName();
            setup.sampleRate = rate;
            require(devices.setAudioDeviceSetup(setup, true).isEmpty(), "D137 device: the sample rate");
            device = devices.getCurrentAudioDevice();
            std::printf("D137 device: %s at %.0f Hz\n", device->getName().toRawUTF8(), device->getCurrentSampleRate());

            // The impulses: one every second from 1 s to 10 s, in a 12-s file.
            const auto wave = directory.getChildFile("impulses.wav");
            {
                juce::AudioBuffer<float> impulses(1, juce::roundToInt(rate * 12));
                impulses.clear();
                for (int k = 1; k <= 10; ++k) impulses.setSample(0, juce::roundToInt(rate * k), recordingLatency::testLevel);
                juce::WavAudioFormat format;
                std::unique_ptr<juce::AudioFormatWriter> writer(format.createWriterFor(new juce::FileOutputStream(wave), rate, 1, 24, {}, 0));
                require(writer != nullptr && writer->writeFromAudioSampleBuffer(impulses, 0, impulses.getNumSamples()), "D137 device: the impulse file");
            }
            require(s.addAudioTrack().wasOk() && s.addAudioTrack().wasOk(), "D137 device: two audio tracks");
            std::vector<int> audioTracks;
            for (int i = 0; s.trackIdentity(i).isValid(); ++i)
                if (trackKind::isAudio(s.trackIdentity(i))) audioTracks.push_back(i);
            require(audioTracks.size() >= 2, "D137 device: the audio tracks");
            const int recorderIndex = audioTracks[audioTracks.size() - 1];
            const auto player = s.trackIdentity(audioTracks[audioTracks.size() - 2]), recorder = s.trackIdentity(recorderIndex);
            require(s.importAudio({ wave }, player, 0).wasOk(), "D137 device: import the impulses");
            for (const auto until = juce::Time::getMillisecondCounterHiRes() + 20000; juce::Time::getMillisecondCounterHiRes() < until;)
            {
                if (s.updateAudioImport()) break;
                juce::Thread::sleep(2);
            }
            juce::String outputID, inputID;
            for (const auto& o : s.audioOutputs())
            {
                std::printf("  output: %s\n", o.name.toRawUTF8());
                if (outputID.isEmpty() && o.name.startsWith("Output " + juce::String(output) + " ")) outputID = o.identifier;
            }
            for (const auto& i : s.audioInputs())
            {
                std::printf("  input: %s\n", i.name.toRawUTF8());
                if (inputID.isEmpty() && i.name.startsWith("Mono: " + juce::String(input) + " ")) inputID = i.identifier;
            }
            require(outputID.isNotEmpty() && inputID.isNotEmpty(), "D137 device: the output pair and the mono input exist");
            require(s.setAudioOutput(outputID, player).wasOk(), "D137 device: route the impulses to the hardware output");
            for (auto step : { s.setAudioInput(inputID, recorder), s.setAudioMonitoring(false, recorder), s.toggleRecordArm(recorder) })
                if (step.failed()) std::printf("D137 device: %s\n", step.getErrorMessage().toRawUTF8());
            require(s.recordArmed(recorder), "D137 device: arm the recorder on the input");
            // The player track feeds hardware output <output> directly, bypassing Monitor FX; disable Monitor FX
            // in this scratch copy so its master-output latency compensation does not shift the hardware loopback.
            if (host->monitorFx().enabled())
            {
                std::printf("D137 device: disabling Monitor FX in scratch settings (was %.3f ms)\n",
                            host->monitorFx().compensationSeconds() * 1000.0);
                host->monitorFx().setEnabled(false);
            }
            auto& corrections = host->recordingLatency();
            // If this rate has no stored calibration yet (e.g. a second sample rate), calibrate via Calibration first.
            if (!corrections.table().hasAny(evoName, rate))
            {
                std::printf("D137 device: calibrating %s at %.0f Hz via recordingLatency::Calibration\n", evoName.toRawUTF8(), rate);
                recordingLatency::Calibration pass(*host->engine, corrections, output - 1, input - 1, buffers);
                require(pass.start().wasOk(), "D137 device: start Calibration");
                for (const auto until = juce::Time::getMillisecondCounterHiRes() + 60000;
                     !pass.finished() && juce::Time::getMillisecondCounterHiRes() < until;)
                    juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
                require(pass.finished() && pass.error().isEmpty(), "D137 device: Calibration finished cleanly");
                const auto now = juce::Time::getCurrentTime();
                for (const auto& row : pass.rows())
                {
                    std::printf("  calibrated buffer %d: state=%d corr=%+d spread=%d %s\n",
                                row.buffer, (int) row.state, row.correction, row.spread, row.refusal.toRawUTF8());
                    if (row.state == recordingLatency::Calibration::Row::State::measured)
                        corrections.table().set(evoName, rate, row.buffer, { row.correction, true, now, row.spread });
                }
                corrections.apply();
            }
            for (int buffer : buffers)
            {
                setup = devices.getAudioDeviceSetup();
                setup.bufferSize = buffer;
                const auto changed = devices.setAudioDeviceSetup(setup, true);
                s.setLowLatencyBufferSize(buffer); // the low-latency buffer must not replace it while recording
                devices.dispatchPendingMessages();
                host->engine->getDeviceManager().dispatchPendingUpdates();
                if (changed.isNotEmpty() || devices.getCurrentAudioDevice()->getCurrentBufferSizeSamples() != buffer)
                {
                    std::printf("D137 device: buffer %d refused\n", buffer);
                    continue;
                }
              const auto saved = corrections.table().get(device->getName(), rate, buffer);
              // Measure the raw physical loopback on the exact same open device before recording takes.
              {
                  auto& te = host->engine->getDeviceManager();
                  auto* engineCb = (juce::AudioIODeviceCallback*) &te;
                  devices.removeAudioCallback(engineCb);
                  recordingLatency::LoopbackProbe probe(output - 1, input - 1, rate, 1.8);
                  devices.addAudioCallback(&probe);
                  for (const auto until = juce::Time::getMillisecondCounterHiRes() + 4000;
                       !probe.finished() && juce::Time::getMillisecondCounterHiRes() < until;)
                      juce::Thread::sleep(10);
                  devices.removeAudioCallback(&probe);
                  devices.addAudioCallback(engineCb);
                  devices.dispatchPendingMessages();
                  te.dispatchPendingUpdates();
                  const auto a = recordingLatency::analyse(probe.capture().getReadPointer(0), probe.captureLength(), probe.emitted(),
                                                           juce::roundToInt(rate * 0.1));
                  auto* d = devices.getCurrentAudioDevice();
                  const int corr = recordingLatency::correctionFor(d->getInputLatencyInSamples(), d->getOutputLatencyInSamples(), a.roundTrip);
                  std::printf("  probe (buffer %d): status %d, roundTrip %d (spread %d), reported %d+%d=%d -> corr %+d\n",
                              buffer, (int) a.status, a.roundTrip, a.spread,
                              d->getInputLatencyInSamples(), d->getOutputLatencyInSamples(),
                              d->getInputLatencyInSamples() + d->getOutputLatencyInSamples(), corr);
              }
              for (const int pass : { 0, 1, 2, 3 }) // a warm-up take, one without the correction, two with it
              {
                const bool corrected = pass >= 2;
                // Without, then with the correction: use the real table + MonitorFx path.
                if (corrected && saved) corrections.table().set(device->getName(), rate, buffer, *saved);
                else corrections.table().clear(device->getName(), rate, buffer);
                corrections.apply();
                auto& te = host->engine->getDeviceManager();
                const auto applied = corrected ? corrections.current() : std::nullopt;
                auto* d = devices.getCurrentAudioDevice();
                std::vector<juce::File> filesBefore;
                for (const auto& part : s.parts())
                    if (part.track == recorderIndex && part.audio)
                        if (auto view = s.audioPart(part.identity)) filesBefore.push_back(view->file);
                require(s.seek(0).wasOk() && s.record().wasOk(), "D137 device: record");
                for (int i = 0; i < te.getNumWaveInDevices(); ++i)
                    if (auto* w = te.getWaveInDevice(i); w->getName() == juce::String(input))
                        std::printf("  pass %d (recording): input %s manual %.3f ms, device %.3f ms, monitorFx %.3f ms, pdc %.3f ms\n",
                                    pass, w->getName().toRawUTF8(), w->getRecordAdjustmentMs(), te.getRecordAdjustmentMs(),
                                    host->monitorFx().compensationSeconds() * 1000.0, s.playbackLatencySeconds() * 1000.0);
                for (const auto until = juce::Time::getMillisecondCounterHiRes() + 12500; juce::Time::getMillisecondCounterHiRes() < until;)
                    juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
                s.stop();
                juce::MessageManager::getInstance()->runDispatchLoopUntil(300);
                std::optional<ProjectSession::AudioPartView> take;
                for (const auto& part : s.parts())
                    if (part.track == recorderIndex && part.audio && !part.muted)
                        if (auto view = s.audioPart(part.identity); view
                            && std::find(filesBefore.begin(), filesBefore.end(), view->file) == filesBefore.end())
                            take = view;
                require(take.has_value(), "D137 device: a take");
                juce::AudioFormatManager formats;
                formats.registerBasicFormats();
                std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(take->file));
                require(reader != nullptr, "D137 device: read the take");
                juce::AudioBuffer<float> audio(1, (int) reader->lengthInSamples);
                reader->read(&audio, 0, audio.getNumSamples(), 0, true, false);
                std::vector<int> errors;
                float peak = 0;
                for (int k = 1; k <= 10; ++k)
                {
                    // Where the impulse played at k seconds sits in the file.
                    const double expected = (k - take->startSeconds + take->offsetSeconds) * rate;
                    const int from = std::max(0, (int) std::floor(expected - rate * 0.1)), to = std::min(audio.getNumSamples(), (int) std::ceil(expected + rate * 0.1));
                    int at = from;
                    for (int i = from; i < to; ++i) if (std::abs(audio.getSample(0, i)) > std::abs(audio.getSample(0, at))) at = i;
                    if (to <= from || std::abs(audio.getSample(0, at)) < 1.0e-3f) continue;
                    peak = std::max(peak, std::abs(audio.getSample(0, at)));
                    errors.push_back((int) std::llround(at - expected));
                }
                std::sort(errors.begin(), errors.end());
                const int median = errors.empty() ? 0 : errors[errors.size() / 2];
                const bool ok = errors.size() == 10 && std::abs(errors.front()) <= 1 && std::abs(errors.back()) <= 1;
                std::printf("D137 device: buffer %d, reported in %d + out %d, correction %s, take start %.6f off %.6f, %zu/10 impulses at %.1f dBFS, offset median %+d (min %+d, max %+d) samples: %s\n",
                            buffer, d->getInputLatencyInSamples(), d->getOutputLatencyInSamples(),
                            applied ? juce::String(applied->samples).toRawUTF8() : "none", take->startSeconds, take->offsetSeconds,
                            errors.size(), juce::Decibels::gainToDecibels(peak), median,
                            errors.empty() ? 0 : errors.front(), errors.empty() ? 0 : errors.back(), ok ? "within 1 sample" : "OFF");
                if (!ok && corrected) code = 1;
                juce::ignoreUnused(pass);
              }
              if (saved) corrections.table().set(device->getName(), rate, buffer, *saved);
              else if (auto measured = corrections.table().get(evoName, rate, buffer)) corrections.table().set(evoName, rate, buffer, *measured);
            }
            // Verify uncalibrated buffer warning and device switch (Mac built-in -> back to EVO16).
            const auto calibratedSample = corrections.table().get(evoName, rate, buffers[0]);
            require(calibratedSample.has_value(), "D137 device: first buffer has a stored correction");
            const auto availableBuffers = devices.getCurrentAudioDevice()->getAvailableBufferSizes();
            int uncalBuffer = 0;
            for (int candidate : { 512, 1024, 32 })
                if (availableBuffers.contains(candidate) && !buffers.contains(candidate)) { uncalBuffer = candidate; break; }
            if (uncalBuffer > 0)
            {
                corrections.table().clear(evoName, rate, uncalBuffer);
                auto uncalSetup = devices.getAudioDeviceSetup();
                uncalSetup.bufferSize = uncalBuffer;
                if (devices.setAudioDeviceSetup(uncalSetup, true).isEmpty())
                {
                    devices.dispatchPendingMessages();
                    host->engine->getDeviceManager().dispatchPendingUpdates();
                    require(corrections.uncalibratedBuffer() && !corrections.current(),
                            "D137 device: uncalibrated buffer shows warning and has no correction");
                    for (auto* w : host->engine->getDeviceManager().getWaveInputDevices())
                        require(std::abs(w->getRecordAdjustmentMs()) < 1.0e-6,
                                "D137 device: uncalibrated buffer applies driver-only compensation (0 manual)");
                    std::printf("D137 device: uncalibrated buffer %d check PASS (warning active, manual 0.000 ms)\n", uncalBuffer);
                }
            }
            if (auto* type = devices.getCurrentDeviceTypeObject())
            {
                type->scanForDevices();
                juce::String builtInOut, builtInIn;
                for (const auto& name : type->getDeviceNames(false))
                    if (name != evoName && name.containsIgnoreCase("Mac")) { builtInOut = name; break; }
                for (const auto& name : type->getDeviceNames(true))
                    if (name != evoName && name.containsIgnoreCase("Mac")) { builtInIn = name; break; }
                if (builtInOut.isNotEmpty())
                {
                    auto evoSetup = devices.getAudioDeviceSetup();
                    evoSetup.bufferSize = buffers[0];
                    auto macSetup = evoSetup;
                    macSetup.outputDeviceName = builtInOut;
                    macSetup.inputDeviceName = builtInIn;
                    macSetup.useDefaultInputChannels = macSetup.useDefaultOutputChannels = true;
                    if (devices.setAudioDeviceSetup(macSetup, true).isEmpty())
                    {
                        devices.dispatchPendingMessages();
                        host->engine->getDeviceManager().dispatchPendingUpdates();
                        require(!corrections.current() && !corrections.uncalibratedBuffer(),
                                "D137 device: Mac built-in device shows no correction and no warning");
                        for (auto* w : host->engine->getDeviceManager().getWaveInputDevices())
                            require(std::abs(w->getRecordAdjustmentMs()) < 1.0e-6,
                                    "D137 device: Mac built-in device uses 0 manual adjustment");
                        std::printf("D137 device: switched to %s (no correction, no warning) PASS\n", builtInOut.toRawUTF8());
                    }
                    require(devices.setAudioDeviceSetup(evoSetup, true).isEmpty(), "D137 device: switch back to EVO16");
                    devices.dispatchPendingMessages();
                    host->engine->getDeviceManager().dispatchPendingUpdates();
                    require(corrections.current() && corrections.current()->samples == calibratedSample->samples,
                            "D137 device: switching back to EVO16 restores correction without recalibrating");
                    std::printf("D137 device: switched back to %s -> restored %+d samples PASS\n",
                                evoName.toRawUTF8(), corrections.current()->samples);
                }
            }
            devices.setAudioDeviceSetup(initialSetup, true);
        }
        // Verify restart persistence on a fresh EngineHost reading the same scratch settings folder.
        host.reset();
        {
            auto reloaded = std::make_shared<EngineHost>(settings);
            const auto& table = reloaded->recordingLatency().table();
            for (int buffer : buffers)
                require(table.get(evoName, rate, buffer).has_value(), "D137 device: calibrated rows survive restart");
            std::printf("D137 device: restart reload check PASS (%s at %.0f Hz)\n", evoName.toRawUTF8(), rate);
        }
        return code;
    }
};
}
