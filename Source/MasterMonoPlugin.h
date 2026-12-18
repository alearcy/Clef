#pragma once
#include <tracktion_engine/tracktion_engine.h>
#include "ControlRamp.h"

// D29 master monitoring stage: fold the stereo master into mono without touching the mix.
// MONO is an audition switch (F11): a render graph passes through it, so no delivery is folded.
//
// The stage sits after the master fader and before the master meter, so the meter shows what the
// composer actually hears. The fold is equal-gain mid ((L+R) * 0.5) written to both channels,
// ramped over 20 ms so toggling it never clicks.
//
// The state is a plain plugin property, so it persists with the document, participates in the
// Tracktion undo history and needs no parallel model. applyToBuffer allocates, locks and reads
// nothing: the audio thread only reads the published target and advances one ramp (F13: the message
// thread publishes it on every change of the property, undo and redo included).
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
        // The property listener publishes the new target.
        if (isMono() != shouldBeMono) mono = shouldBeMono;
    }

    void initialise(const tracktion::PluginInitialisationInfo& info) override
    {
        fold.prepare(info.sampleRate, 0.02, amountFor(isMono()));
    }

    void deinitialise() override {}
    void reset() override { fold.requestJump(); }

    void applyToBuffer(const tracktion::PluginRenderContext& fc) override
    {
        auto* buffer = fc.destBuffer;
        // A render leaves the live ramp alone as well.
        if (fc.isRendering || buffer == nullptr || fc.bufferNumSamples <= 0 || buffer->getNumChannels() < 2) return;
        auto& ramp = fold.follow();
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
        fold.publishAndJump(amountFor(isMono()));
    }

protected:
    // Edits, undo and redo all arrive here, before the cached value itself refreshes: read the tree.
    void valueTreePropertyChanged(juce::ValueTree& v, const juce::Identifier& id) override
    {
        Plugin::valueTreePropertyChanged(v, id);
        if (v == state && id == monoId) fold.publish(amountFor(static_cast<bool>(v.getProperty(id, false))));
    }

private:
    static float amountFor(bool isFolded) { return isFolded ? 1.0f : 0.0f; }

    inline static const juce::Identifier monoId { stateProperty };
    juce::CachedValue<bool> mono { state, stateProperty, getUndoManager(), false };
    ControlRamp fold { 0.0f };
};
}
