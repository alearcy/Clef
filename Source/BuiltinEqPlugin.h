#pragma once
#include <tracktion_engine/tracktion_engine.h>
#include "BuiltinEqDsp.h"
#include "BuiltinFx.h"
#include <atomic>

// D139: Clef EQ, the built-in equalizer as a Tracktion plugin.
//
// Every band setting is an AutomatableParameter attached to a CachedValue in the plugin state, so the
// project, presets, undo and automation carry it like any other parameter. The audio thread copies the
// current parameter values into the DSP before each block (no allocation, no lock). The editor and the
// mixer's mini curve read the same parameters on the message thread and draw the exact digital
// response with eq::bandResponseDb. Two extra inputs ("Sidechain L/R") make it sidechain-capable:
// with External key on, the dynamic bands listen to the sidechain instead of the track.
namespace composer::builtinFx
{
class EqualizerPlugin final : public tracktion::Plugin
{
public:
    static constexpr int analyzerSize = 8192;
    enum class Analyzer : int { off = 0, pre, post };

    struct BandParameters
    {
        juce::CachedValue<float> enabled, type, frequency, gain, q, slope, dynamic, threshold, range, attack, release;
        tracktion::AutomatableParameter::Ptr pEnabled, pType, pFrequency, pGain, pQ, pSlope, pDynamic, pThreshold, pRange, pAttack, pRelease;
    };

    explicit EqualizerPlugin(tracktion::PluginCreationInfo info) : Plugin(info)
    {
        auto* um = getUndoManager();
        const auto hz = [](float v) { return v >= 1000.0f ? juce::String(v / 1000.0f, v >= 10000.0f ? 1 : 2) + " kHz" : juce::String(juce::roundToInt(v)) + " Hz"; };
        const auto db = [](float v) { return juce::String(v, 1) + " dB"; };
        const auto ms = [](float v) { return juce::String(v, v < 10.0f ? 1 : 0) + " ms"; };
        const auto number = [](const juce::String& s) { return s.retainCharacters("-0123456789.").getFloatValue() * (s.containsIgnoreCase("k") ? 1000.0f : 1.0f); };
        const auto onOff = [](float v) { return v >= 0.5f ? juce::String("On") : juce::String("Off"); };
        const auto toggle = [](const juce::String& s) { return s.trim().equalsIgnoreCase("on") || s.getFloatValue() >= 0.5f ? 1.0f : 0.0f; };
        static const juce::StringArray typeNames { "Bell", "Low Shelf", "High Shelf", "Low Cut", "High Cut", "Notch" };
        const auto typeText = [](float v) { return typeNames[juce::jlimit(0, eq::bandTypeCount - 1, juce::roundToInt(v))]; };
        const auto typeParse = [](const juce::String& s) { return static_cast<float>(juce::jmax(0, typeNames.indexOf(s.trim(), true))); };
        const auto slopeText = [](float v) { return juce::String(eq::cutSlopes[static_cast<size_t>(juce::jlimit(0, 2, juce::roundToInt(v)))]) + " dB/oct"; };
        const auto slopeParse = [](const juce::String& s) { const auto v = s.getIntValue(); return v >= 48 ? 2.0f : v >= 24 ? 1.0f : 0.0f; };

        juce::NormalisableRange<float> frequencyRange { 10.0f, 30000.0f };
        frequencyRange.setSkewForCentre(1000.0f);
        juce::NormalisableRange<float> qRange { static_cast<float>(eq::minimumQ), static_cast<float>(eq::maximumQ) };
        qRange.setSkewForCentre(1.0f);
        juce::NormalisableRange<float> timeRange { 0.1f, 2000.0f };
        timeRange.setSkewForCentre(80.0f);
        const auto gainLimit = static_cast<float>(eq::maximumGainDb);

        for (int i = 0; i < eq::maximumBands; ++i)
        {
            auto& b = bands[static_cast<size_t>(i)];
            const auto prefix = "band" + juce::String(i + 1);
            const auto title = "Band " + juce::String(i + 1) + " ";
            // Default frequencies spread over the audible range, so a new band never lands on another.
            const auto defaultHz = static_cast<float>(40.0 * std::pow(400.0, i / 7.0));
            b.enabled.referTo(state, prefix + "On", um, 0.0f);
            b.type.referTo(state, prefix + "Type", um, 0.0f);
            b.frequency.referTo(state, prefix + "Freq", um, defaultHz);
            b.gain.referTo(state, prefix + "Gain", um, 0.0f);
            b.q.referTo(state, prefix + "Q", um, 0.7071f);
            b.slope.referTo(state, prefix + "Slope", um, 0.0f);
            b.dynamic.referTo(state, prefix + "Dynamic", um, 0.0f);
            b.threshold.referTo(state, prefix + "Threshold", um, -24.0f);
            b.range.referTo(state, prefix + "Range", um, -6.0f);
            b.attack.referTo(state, prefix + "Attack", um, 10.0f);
            b.release.referTo(state, prefix + "Release", um, 120.0f);
            b.pEnabled = addParam(prefix + "on", title + "On", { 0.0f, 1.0f, 1.0f }, onOff, toggle);
            b.pType = addParam(prefix + "type", title + "Type", { 0.0f, static_cast<float>(eq::bandTypeCount - 1), 1.0f }, typeText, typeParse);
            b.pFrequency = addParam(prefix + "freq", title + "Frequency", frequencyRange, hz, number);
            b.pGain = addParam(prefix + "gain", title + "Gain", { -gainLimit, gainLimit }, db, number);
            b.pQ = addParam(prefix + "q", title + "Q", qRange, [](float v) { return juce::String(v, 2); }, number);
            b.pSlope = addParam(prefix + "slope", title + "Slope", { 0.0f, 2.0f, 1.0f }, slopeText, slopeParse);
            b.pDynamic = addParam(prefix + "dynamic", title + "Dynamic", { 0.0f, 1.0f, 1.0f }, onOff, toggle);
            b.pThreshold = addParam(prefix + "threshold", title + "Threshold", { -80.0f, 0.0f }, db, number);
            b.pRange = addParam(prefix + "range", title + "Range", { -gainLimit, gainLimit }, db, number);
            b.pAttack = addParam(prefix + "attack", title + "Attack", timeRange, ms, number);
            b.pRelease = addParam(prefix + "release", title + "Release", timeRange, ms, number);
            b.pEnabled->attachToCurrentValue(b.enabled);
            b.pType->attachToCurrentValue(b.type);
            b.pFrequency->attachToCurrentValue(b.frequency);
            b.pGain->attachToCurrentValue(b.gain);
            b.pQ->attachToCurrentValue(b.q);
            b.pSlope->attachToCurrentValue(b.slope);
            b.pDynamic->attachToCurrentValue(b.dynamic);
            b.pThreshold->attachToCurrentValue(b.threshold);
            b.pRange->attachToCurrentValue(b.range);
            b.pAttack->attachToCurrentValue(b.attack);
            b.pRelease->attachToCurrentValue(b.release);
        }
        autoGainValue.referTo(state, "autoGain", um, 0.0f);
        outputValue.referTo(state, "outputGain", um, 0.0f);
        analyzerValue.referTo(state, "analyzer", um, static_cast<float>(Analyzer::post));
        externalKeyValue.referTo(state, "externalKey", um, 0.0f);
        autoGainParam = addParam("autoGain", "Auto Gain", { 0.0f, 1.0f, 1.0f }, onOff, toggle);
        outputParam = addParam("output", "Output", { -gainLimit, gainLimit }, db, number);
        autoGainParam->attachToCurrentValue(autoGainValue);
        outputParam->attachToCurrentValue(outputValue);
        for (auto& v : analyzer) v.store(0.0f, std::memory_order_relaxed);
        for (auto& v : dynamicDb) v.store(0.0f, std::memory_order_relaxed);
    }

    ~EqualizerPlugin() override
    {
        notifyListenersOfDeletion();
        for (auto& b : bands)
            for (auto* p : { b.pEnabled.get(), b.pType.get(), b.pFrequency.get(), b.pGain.get(), b.pQ.get(), b.pSlope.get(), b.pDynamic.get(),
                             b.pThreshold.get(), b.pRange.get(), b.pAttack.get(), b.pRelease.get() })
                p->detachFromCurrentValue();
        autoGainParam->detachFromCurrentValue();
        outputParam->detachFromCurrentValue();
    }

    static const char* getPluginName() { return "Clef EQ"; }
    static constexpr const char* xmlTypeName = equalizerType;
    juce::String getName() const override { return getPluginName(); }
    juce::String getPluginType() override { return equalizerType; }
    juce::String getShortName(int) override { return "EQ"; }
    juce::String getSelectableDescription() override { return getPluginName(); }
    bool canBeAddedToClip() override { return false; }
    bool canBeAddedToRack() override { return true; }
    bool takesMidiInput() override { return false; }
    bool producesAudioWhenNoAudioInput() override { return false; }
    BusLayout getBusses() const override { return BusLayout::singleStereoInOut(); }
    int getNumOutputChannelsGivenInputs(int inputs) override { return juce::jlimit(1, 2, inputs); }
    void getChannelNames(juce::StringArray* ins, juce::StringArray* outs) override
    {
        if (ins != nullptr) ins->addArray({ "In L", "In R", "Sidechain L", "Sidechain R" });
        if (outs != nullptr) outs->addArray({ "Out L", "Out R" });
    }

    // Message thread: the settings the parameters hold now (base value or automation).
    eq::BandSettings bandSettings(int index) const
    {
        const auto& b = bands[static_cast<size_t>(index)];
        eq::BandSettings s;
        s.enabled = b.pEnabled->getCurrentValue() >= 0.5f;
        s.type = static_cast<eq::BandType>(juce::jlimit(0, eq::bandTypeCount - 1, juce::roundToInt(b.pType->getCurrentValue())));
        s.frequency = b.pFrequency->getCurrentValue();
        s.gainDb = b.pGain->getCurrentValue();
        s.q = b.pQ->getCurrentValue();
        s.slope = eq::cutSlopes[static_cast<size_t>(juce::jlimit(0, 2, juce::roundToInt(b.pSlope->getCurrentValue())))];
        s.dynamic = b.pDynamic->getCurrentValue() >= 0.5f;
        s.thresholdDb = b.pThreshold->getCurrentValue();
        s.rangeDb = b.pRange->getCurrentValue();
        s.attackMs = b.pAttack->getCurrentValue();
        s.releaseMs = b.pRelease->getCurrentValue();
        return s;
    }
    std::array<eq::BandSettings, eq::maximumBands> allSettings() const
    {
        std::array<eq::BandSettings, eq::maximumBands> all {};
        for (int i = 0; i < eq::maximumBands; ++i) all[static_cast<size_t>(i)] = bandSettings(i);
        return all;
    }
    bool autoGain() const { return autoGainParam->getCurrentValue() >= 0.5f; }
    double outputDb() const { return outputParam->getCurrentValue(); }
    Analyzer analyzerMode() const { return static_cast<Analyzer>(juce::jlimit(0, 2, juce::roundToInt(analyzerValue.get()))); }
    void setAnalyzerMode(Analyzer mode) { analyzerValue = static_cast<float>(mode); }
    bool externalKey() const { return externalKeyValue.get() >= 0.5f; }
    void setExternalKey(bool on) { externalKeyValue = on ? 1.0f : 0.0f; }
    double currentSampleRate() const { return rate.load(std::memory_order_relaxed); }
    float liveDynamicDb(int band) const { return dynamicDb[static_cast<size_t>(band)].load(std::memory_order_relaxed); }
    // The analyzer's ring of mono samples; written by the audio thread, read by the editor.
    float analyzerSample(std::uint32_t index) const { return analyzer[static_cast<size_t>(index & (analyzerSize - 1u))].load(std::memory_order_relaxed); }
    std::uint32_t analyzerWritePosition() const { return writePosition.load(std::memory_order_acquire); }

    // The total static curve at hz, in dB (for the editor and the mixer curve; message thread).
    double responseDb(double hz) const
    {
        const auto sr = currentSampleRate();
        double total = 0.0;
        for (int i = 0; i < eq::maximumBands; ++i)
        {
            const auto s = bandSettings(i);
            total += eq::bandResponseDb(s, s.gainDb, sr, hz);
        }
        return total;
    }
    // True when at least one band is on: the mixer draws a flat grey line otherwise.
    bool anyBandOn() const
    {
        for (const auto& b : bands) if (b.pEnabled->getCurrentValue() >= 0.5f) return true;
        return false;
    }

    BandParameters& band(int index) { return bands[static_cast<size_t>(index)]; }
    tracktion::AutomatableParameter::Ptr autoGainParam, outputParam;

    void initialise(const tracktion::PluginInitialisationInfo& info) override
    {
        rate.store(info.sampleRate, std::memory_order_relaxed);
        load();
        processor.prepare(info.sampleRate);
    }
    void deinitialise() override {}
    void reset() override { load(); processor.reset(); }

    void applyToBuffer(const tracktion::PluginRenderContext& fc) override
    {
        auto* buffer = fc.destBuffer;
        if (buffer == nullptr || fc.bufferNumSamples <= 0) return;
        load();
        const int start = fc.bufferStartSample, num = fc.bufferNumSamples;
        const int channels = juce::jmin(2, buffer->getNumChannels());
        float* data[2] { buffer->getWritePointer(0, start), channels > 1 ? buffer->getWritePointer(1, start) : nullptr };
        const auto mode = analyzerMode();
        if (mode == Analyzer::pre) capture(data, channels, num);
        const float* key[2] { nullptr, nullptr };
        int keyChannels = 0;
        if (externalKey() && buffer->getNumChannels() > 2)
        {
            key[0] = buffer->getReadPointer(2, start);
            key[1] = buffer->getNumChannels() > 3 ? buffer->getReadPointer(3, start) : key[0];
            keyChannels = 2;
        }
        processor.process(data, channels, num, keyChannels > 0 ? key : nullptr, keyChannels);
        if (mode == Analyzer::post) capture(data, channels, num);
        for (int i = 0; i < eq::maximumBands; ++i)
            dynamicDb[static_cast<size_t>(i)].store(static_cast<float>(processor.dynamicOffsetDb(i)), std::memory_order_relaxed);
        // The sidechain channels never leave the plugin.
        for (int ch = 2; ch < buffer->getNumChannels(); ++ch) buffer->clear(ch, start, num);
    }

    void restorePluginStateFromValueTree(const juce::ValueTree& v) override
    {
        for (auto& b : bands)
            tracktion::copyPropertiesToCachedValues(v, b.enabled, b.type, b.frequency, b.gain, b.q, b.slope, b.dynamic, b.threshold, b.range,
                                                    b.attack, b.release);
        tracktion::copyPropertiesToCachedValues(v, autoGainValue, outputValue, analyzerValue, externalKeyValue);
    }

    std::unique_ptr<EditorComponent> createEditor() override;

private:
    void load()
    {
        for (int i = 0; i < eq::maximumBands; ++i) processor.settings[static_cast<size_t>(i)] = bandSettings(i);
        processor.autoGain = autoGain();
        processor.outputTrimDb = outputDb();
    }
    void capture(float* const* data, int channels, int num)
    {
        auto position = writePosition.load(std::memory_order_relaxed);
        for (int i = 0; i < num; ++i)
        {
            const auto v = channels > 1 ? 0.5f * (data[0][i] + data[1][i]) : data[0][i];
            analyzer[static_cast<size_t>(position & (analyzerSize - 1u))].store(v, std::memory_order_relaxed);
            ++position;
        }
        writePosition.store(position, std::memory_order_release);
    }

    std::array<BandParameters, eq::maximumBands> bands;
    juce::CachedValue<float> autoGainValue, outputValue, analyzerValue, externalKeyValue;
    eq::Processor processor;
    std::atomic<double> rate { 48000.0 };
    std::array<std::atomic<float>, analyzerSize> analyzer;
    std::array<std::atomic<float>, eq::maximumBands> dynamicDb;
    std::atomic<std::uint32_t> writePosition { 0 };
};

}
