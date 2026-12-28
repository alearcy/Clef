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

// Changes its outputs while loaded, as Kontakt does: the names at once, the outputs themselves when it is activated
// again, which is when the build-local JUCE reads them. The configuration is its state.
struct ChangingInstrument : MultiOutputInstrument, private juce::AudioPluginExtensions::VST3Client
{
    ChangingInstrument(const juce::String& pluginName, int id, const std::vector<Output>& first, const std::vector<Output>& second)
        : MultiOutputInstrument(pluginName, id, first), configurations { first, second } {}
    void configure(int which) { current = which; updateHostDisplay(); }
    void prepareToPlay(double rate, int size) override
    {
        MultiOutputInstrument::prepareToPlay(rate, size);
        setRateAndBufferSizeDetails(rate, size);
        const auto& outputs = configurations[static_cast<size_t>(current)];
        if (std::exchange(active, current) == current) return;
        reading = true;
        while (getBusCount(false) > 0 && removeBus(false)) {}
        for (const auto& output : outputs)
        {
            next.busName = output.name; next.isActivatedByDefault = true;
            next.defaultLayout = output.mono ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo();
            addBus(false);
        }
        reading = false;
    }
    const juce::String getOutputChannelName(int channel) const override
    {
        const auto& outputs = configurations[static_cast<size_t>(current)];
        for (int b = 0; b < getBusCount(false); channel -= getChannelCountOfBus(false, b++))
            if (channel < getChannelCountOfBus(false, b)) return static_cast<size_t>(b) < outputs.size() ? outputs[static_cast<size_t>(b)].name : "";
        return {};
    }
    bool canAddBus(bool isInput) const override { return !isInput && reading; }
    bool canRemoveBus(bool isInput) const override { return !isInput && reading; }
    bool canApplyBusCountChange(bool isInput, bool isAdding, BusProperties& properties) override
    {
        if (isAdding) properties = next;
        return !isInput && reading;
    }
    void getStateInformation(juce::MemoryBlock& block) override { block.append(&current, sizeof(current)); }
    void setStateInformation(const void* data, int size) override { if (size == sizeof(current)) std::memcpy(&current, data, sizeof(current)); }
    juce::AudioPluginExtensions::VST3Client* getVST3Client() override { return this; }
    const juce::AudioPluginExtensions::VST3Client* getVST3Client() const override { return this; }
    Steinberg::Vst::IComponent* getIComponentPtr() const noexcept override { return nullptr; }
    juce::MemoryBlock getPreset() const override { return {}; }
    bool setPreset(const juce::MemoryBlock&) override { return false; }
    const std::vector<std::vector<Output>> configurations;
    int current = 0, active = 0;
    bool reading = false;
    BusProperties next;
};
}
