#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

namespace composer
{
// D150: an instrument with several outputs that plays a different tone on each, so what a channel plays says which
// output fed it.
struct MultiOutputInstrument : juce::AudioPluginInstance
{
    struct Output { const char* name; bool mono = false; };
    static inline std::atomic<int> blocks { 0 }, instances { 0 }; // blocks played, instances alive

    // The first output is the main one, enabled as in a real plugin; the others start disabled.
    MultiOutputInstrument(const juce::String& pluginName, int id, const std::vector<Output>& outputs)
        : AudioPluginInstance(layout(outputs)), name(pluginName), uid(id) { ++instances; }
    ~MultiOutputInstrument() override { --instances; }
    static BusesProperties layout(const std::vector<Output>& outputs)
    {
        BusesProperties buses;
        for (const auto& output : outputs)
            buses = buses.withOutput(output.name, output.mono ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo(), &output == &outputs.front());
        return buses;
    }
    // The tone of plugin channel c, 0-based: a harmonic of the held note.
    static float sample(int c, double at) { return 0.2f * static_cast<float>(std::sin(at * (c + 1))); }
    void fillInPluginDescription(juce::PluginDescription& d) const override
    {
        d.name = name; d.fileOrIdentifier = "/test/" + juce::String::toHexString(uid) + ".vst3"; d.uniqueId = d.deprecatedUid = uid;
        d.pluginFormatName = "VST3"; d.isInstrument = true; d.numOutputChannels = 0;
        for (int i = 0; i < getBusCount(false); ++i) d.numOutputChannels += getBus(false, i)->getDefaultLayout().size();
    }
    const juce::String getName() const override { return name; }
    void prepareToPlay(double rate, int) override { sampleRate = rate; }
    void releaseResources() override {}
    using AudioProcessor::processBlock;
    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
    {
        ++blocks;
        audio.clear();
        int from = 0;
        const auto play = [&](int to)
        {
            if (note < 0) return;
            const auto step = juce::MathConstants<double>::twoPi * juce::MidiMessage::getMidiNoteInHertz(note) / sampleRate;
            for (int i = from; i < to; ++i, phase += step)
                for (int c = 0; c < audio.getNumChannels(); ++c) audio.setSample(c, i, sample(c, phase));
        };
        for (const auto event : midi)
        {
            play(event.samplePosition);
            from = event.samplePosition;
            const auto message = event.getMessage();
            if (message.isNoteOn()) { note = message.getNoteNumber(); phase = 0; }
            else if (message.isNoteOff() && message.getNoteNumber() == note) note = -1;
        }
        play(audio.getNumSamples());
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
    const juce::String name;
    const int uid;
    double sampleRate = 48000, phase = 0;
    int note = -1;
};
}
