#pragma once
// D137: the recording-latency table (rows, storage, limits), the impulse analysis (found, missing, clipped,
// inverted, not repeatable), the loopback probe's channel slots and timing against a simulated device, and
// the correction pushed to Tracktion's wave inputs. --recording-latency-device measures a real loopback.
#include "RecordingLatency.h"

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
        std::cout << "D137 recording latency checks PASS\n";
    }
};
}

#include "MainComponent.h"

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
        {
            MainComponent main(host, directory.getChildFile("Window"), nullptr);
            auto& s = main.session;
            auto& devices = host->engine->getDeviceManager().deviceManager;
            require(s.newComposition().wasOk() && s.initialisePlayback().wasOk(), "D137 device: a composition");
            auto setup = devices.getAudioDeviceSetup();
            auto* device = devices.getCurrentAudioDevice();
            if (device == nullptr) { std::printf("D137 device: no audio device, skipped\n"); return 77; }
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
            auto& corrections = host->recordingLatency();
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
              for (const int pass : { 0, 1, 2, 3 }) // a warm-up take, one without the correction, two with it
              {
                const bool corrected = pass >= 2;
                // Without, then with the correction: the difference is what the correction moved.
                corrections.calibrating = !corrected;
                auto& te = host->engine->getDeviceManager();
                if (corrected) corrections.apply();
                else for (int i = 0; i < te.getNumWaveInDevices(); ++i) te.getWaveInDevice(i)->setRecordAdjustmentMs(0);
                for (int i = 0; i < te.getNumWaveInDevices(); ++i)
                    if (auto* w = te.getWaveInDevice(i); w->getName() == juce::String(input))
                        std::printf("  pass %d: input %s manual %.3f ms, device %.3f ms\n", pass, w->getName().toRawUTF8(), w->getRecordAdjustmentMs(),
                                    te.getRecordAdjustmentMs());
                const auto applied = corrected ? corrections.current() : std::nullopt;
                auto* d = devices.getCurrentAudioDevice();
                const auto before = s.parts().size();
                require(s.seek(0).wasOk() && s.record().wasOk(), "D137 device: record");
                for (const auto until = juce::Time::getMillisecondCounterHiRes() + 12500; juce::Time::getMillisecondCounterHiRes() < until;)
                    juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
                s.stop();
                juce::MessageManager::getInstance()->runDispatchLoopUntil(300);
                std::optional<ProjectSession::AudioPartView> take;
                for (const auto& part : s.parts())
                    if (part.track == recorderIndex && part.audio) take = s.audioPart(part.identity);
                require(s.parts().size() > before && take.has_value(), "D137 device: a take");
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
                std::printf("D137 device: buffer %d, reported in %d + out %d, correction %s, %zu/10 impulses at %.1f dBFS, offset median %+d (min %+d, max %+d) samples: %s\n",
                            buffer, d->getInputLatencyInSamples(), d->getOutputLatencyInSamples(),
                            applied ? juce::String(applied->samples).toRawUTF8() : "none", errors.size(), juce::Decibels::gainToDecibels(peak), median,
                            errors.empty() ? 0 : errors.front(), errors.empty() ? 0 : errors.back(), ok ? "within 1 sample" : "OFF");
                if (!ok && corrected) code = 1;
                juce::ignoreUnused(pass);
              }
              corrections.calibrating = false;
            }
        }
        return code;
    }
};
}
