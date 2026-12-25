#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <cstring>

namespace composer
{
// D60 fixture: a ×4 gain effect with 480 samples of latency and its gain as plugin state.
struct MonitorGainEffect : juce::AudioPluginInstance
{
    MonitorGainEffect() : AudioPluginInstance(BusesProperties()
        .withInput("Input", juce::AudioChannelSet::stereo(), true).withOutput("Output", juce::AudioChannelSet::stereo(), true))
    { setLatencySamples(480); }
    float gain = 4.0f;
    void fillInPluginDescription(juce::PluginDescription& d) const override
    {
        d.name = "D60 monitor gain"; d.fileOrIdentifier = "/test/D60.vst3";
        d.uniqueId = 0xD60; d.deprecatedUid = 0xD60;
        d.pluginFormatName = "VST3"; d.isInstrument = false; d.numInputChannels = d.numOutputChannels = 2;
    }
    const juce::String getName() const override { return "D60 monitor gain"; }
    void prepareToPlay(double, int) override {}
    void releaseResources() override {}
    using AudioProcessor::processBlock;
    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override { audio.applyGain(gain); }
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& block) override { block.replaceAll(&gain, sizeof(gain)); }
    void setStateInformation(const void* data, int size) override
    { if (size == static_cast<int>(sizeof(gain))) std::memcpy(&gain, data, sizeof(gain)); }
};

}
