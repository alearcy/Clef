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
