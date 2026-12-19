#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <cmath>

namespace composer
{
// E08: a synthetic orchestral instrument hosted like a VST3. It plays real sine voices from its MIDI, then spends a
// fixed amount of arithmetic per block (calibrated once to `costMicroseconds` on this machine) and holds a memory
// footprint allocated and touched in prepareToPlay. The callback never allocates, locks or waits.
class LoadTestInstrument final : public juce::AudioPluginInstance
{
public:
    struct Settings
    {
        double costMicroseconds = 50; // per 256-sample block, voices included
        size_t memoryBytes = 4u << 20;
        int iterationsPerBlock = 0;   // set by calibrate()
    };
    static Settings& settings() { static Settings s; return s; }
    static constexpr const char* name = "E08 load instrument";

    // The arithmetic one block spends, sized so a lone block of 256 samples costs `costMicroseconds` here.
    static void calibrate()
    {
        auto& s = settings();
        float scratch[256] {};
        int iterations = 1000;
        for (;;)
        {
            const auto start = juce::Time::getMillisecondCounterHiRes();
            for (int repeat = 0; repeat < 20; ++repeat) work(scratch, iterations);
            const auto perBlock = (juce::Time::getMillisecondCounterHiRes() - start) * 1000.0 / 20.0;
            if (perBlock > 200.0 || iterations > (1 << 26))
            {
                s.iterationsPerBlock = juce::jmax(1, static_cast<int>(iterations * s.costMicroseconds / perBlock));
                return;
            }
            iterations *= 2;
        }
    }

    LoadTestInstrument() : AudioPluginInstance(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)) {}
    const juce::String getName() const override { return name; }
    void prepareToPlay(double rate, int) override
    {
        sampleRate = rate;
        // The footprint a sampler keeps resident; written so the pages are really committed.
        footprint.assign(settings().memoryBytes / sizeof(float), 0.0f);
        for (size_t i = 0; i < footprint.size(); i += 1024) footprint[i] = static_cast<float>(i);
        for (auto& voice : voices) voice = {};
    }
    void releaseResources() override { footprint.clear(); footprint.shrink_to_fit(); }
    using AudioProcessor::processBlock;
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
        buffer.clear();
        int position = 0;
        for (const auto event : midi)
        {
            render(buffer, position, event.samplePosition);
            position = event.samplePosition;
            handle(event.getMessage());
        }
        render(buffer, position, buffer.getNumSamples());
        // The rest of a sampler's cost: interpolation, filters, envelopes, scripting.
        float scratch[256];
        juce::FloatVectorOperations::copy(scratch, buffer.getReadPointer(0), juce::jmin(256, buffer.getNumSamples()));
        work(scratch, juce::jmax(1, static_cast<int>(static_cast<juce::int64>(settings().iterationsPerBlock) * buffer.getNumSamples() / 256)));
        sink.store(scratch[0], std::memory_order_relaxed);
    }
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool hasEditor() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override {}
    void setStateInformation(const void*, int) override {}
    void fillInPluginDescription(juce::PluginDescription& d) const override
    {
        d.name = name; d.descriptiveName = name; d.manufacturerName = "Clef tests";
        d.fileOrIdentifier = "/test/E08LoadInstrument.vst3";
        d.uniqueId = 0xE08; d.deprecatedUid = 0xE08;
        d.pluginFormatName = "VST3"; d.isInstrument = true;
        d.numInputChannels = 0; d.numOutputChannels = 2;
    }

private:
    struct Voice { int note = -1; double phase = 0, step = 0; float level = 0, release = 1; };
    std::array<Voice, 16> voices {};
    std::vector<float> footprint;
    double sampleRate = 48000;
    std::atomic<float> sink { 0 };

    static void work(float* scratch, int iterations)
    {
        float a = 0.5f, b = 0.25f;
        for (int i = 0; i < iterations; ++i)
        {
            auto& x = scratch[i & 255];
            a = a * 0.999f + x * 0.001f;
            b = b * 0.98f + a * 0.02f;
            x = b - 0.5f * a;
        }
    }
    void handle(const juce::MidiMessage& message)
    {
        if (message.isNoteOn())
        {
            auto* voice = std::min_element(voices.begin(), voices.end(), [](const Voice& l, const Voice& r) { return l.level < r.level; });
            voice->note = message.getNoteNumber();
            voice->phase = 0;
            voice->step = juce::MathConstants<double>::twoPi * juce::MidiMessage::getMidiNoteInHertz(voice->note) / sampleRate;
            voice->level = 0.005f * message.getFloatVelocity(); // a hundred instruments stay below full scale
            voice->release = 1.0f;
        }
        else if (message.isNoteOff())
        {
            for (auto& voice : voices)
                if (voice.note == message.getNoteNumber()) voice.release = 0.999f;
        }
        else if (message.isAllNotesOff() || message.isAllSoundOff())
            for (auto& voice : voices) voice.release = 0.99f;
    }
    void render(juce::AudioBuffer<float>& buffer, int from, int to)
    {
        auto* left = buffer.getWritePointer(0);
        auto* right = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : nullptr;
        for (auto& voice : voices)
        {
            if (voice.level < 1.0e-5f) continue;
            for (int i = from; i < to; ++i)
            {
                const auto sample = voice.level * static_cast<float>(std::sin(voice.phase));
                voice.phase += voice.step;
                voice.level *= voice.release;
                left[i] += sample;
                if (right) right[i] += sample;
            }
            if (voice.phase > 1.0e6) voice.phase = std::fmod(voice.phase, juce::MathConstants<double>::twoPi);
        }
    }
};
} // namespace composer
