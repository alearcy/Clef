#pragma once
#include <tracktion_engine/tracktion_engine.h>

// D29 master monitoring stage: fold the stereo master into mono without touching the mix.
// MONO is an audition switch (F11): a render graph passes through it, so no delivery is folded.
//
// The stage sits after the master fader and before the master meter, so the meter shows what the
// composer actually hears. The fold is equal-gain mid ((L+R) * 0.5) written to both channels,
// ramped over 20 ms so toggling it never clicks.
//
// The state is a plain plugin property, so it persists with the document, participates in the
// Tracktion undo history and needs no parallel model. applyToBuffer allocates, locks and reads
// nothing: the audio thread only reads a cached value and advances one ramp.
namespace composer::masterMono
{
inline constexpr const char* xmlTypeName = "composerMasterMono";
inline constexpr const char* stateProperty = "composerMono";

class MasterMonoPlugin final : public tracktion::Plugin
{
public:
    using Plugin::Plugin;

    static const char* getPluginName() { return "Master Mono"; }
    static const char* getShortName() { return "Mono"; }

    juce::String getName() const override { return "Master Mono"; }
    juce::String getPluginType() override { return xmlTypeName; }
    juce::String getSelectableDescription() override { return "Master Mono Monitor"; }
    bool canBeAddedToClip() override { return false; }
    bool canBeAddedToRack() override { return false; }
    bool takesMidiInput() override { return false; }
    bool producesAudioWhenNoAudioInput() override { return false; }
    BusLayout getBusses() const override { return BusLayout::singlePassThrough(); }

    bool isMono() const { return static_cast<bool>(mono.get()); }

    void setMono(bool shouldBeMono)
    {
        if (isMono() == shouldBeMono) return;
        mono = shouldBeMono;
        ramp.setTargetValue(shouldBeMono ? 1.0f : 0.0f);
    }

    void initialise(const tracktion::PluginInitialisationInfo& info) override
    {
        ramp.reset(info.sampleRate, 0.02);
        ramp.setCurrentAndTargetValue(isMono() ? 1.0f : 0.0f);
    }

    void deinitialise() override { ramp.setCurrentAndTargetValue(isMono() ? 1.0f : 0.0f); }
    void reset() override { ramp.setCurrentAndTargetValue(isMono() ? 1.0f : 0.0f); }

    void applyToBuffer(const tracktion::PluginRenderContext& fc) override
    {
        auto* buffer = fc.destBuffer;
        // A render leaves the live ramp alone as well.
        if (fc.isRendering || buffer == nullptr || fc.bufferNumSamples <= 0 || buffer->getNumChannels() < 2) return;
        // Fully disengaged and already settled: leave the master bit-identical to the unprocessed mix.
        if (!ramp.isSmoothing() && juce::approximatelyEqual(ramp.getCurrentValue(), 0.0f)) return;
        const int start = fc.bufferStartSample, num = fc.bufferNumSamples;
        auto* left = buffer->getWritePointer(0);
        auto* right = buffer->getWritePointer(1);
        for (int i = 0; i < num; ++i)
        {
            // One shared fold per sample: both channels converge on the same mid signal.
            const auto amount = ramp.getNextValue();
            const auto l = left[start + i], r = right[start + i];
            const auto mid = (l + r) * 0.5f;
            left[start + i] = l + (mid - l) * amount;
            right[start + i] = r + (mid - r) * amount;
        }
    }

    void restorePluginStateFromValueTree(const juce::ValueTree& v) override
    {
        tracktion::copyPropertiesToCachedValues(v, mono);
        ramp.setCurrentAndTargetValue(isMono() ? 1.0f : 0.0f);
    }

private:
    juce::CachedValue<bool> mono { state, stateProperty, getUndoManager(), false };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> ramp { 0.0f };
};
}
