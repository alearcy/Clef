#pragma once
#include <tracktion_engine/tracktion_engine.h>
#include "ControlRamp.h"

// D25 channel primitive: a project-local input-trim gain stage.
//
// It is deliberately NOT one of the shipped effects and it is not the track fader. The channel
// signal order is: input (MIDI instrument audio, physical input or aux-return sum) -> trim ->
// serial effect inserts -> pan/fader -> level meter -> sends/output. Trim therefore colours any
// insert that follows it, which is what "input gain before inserts" means for a composer.
//
// Tracktion's own VolumeAndPanPlugin cannot host a trim stage: it is a fader-law parameter limited
// to +6 dB, and AudioTrack::getVolumePlugin() resolves to the fader. This stage owns its own
// decibel range (-24...+24 dB), its own 20 ms ramp and a single state property, so it stays a
// plain audio-thread node with no allocation, lock or I/O in applyToBuffer().
//
// F13: the message thread owns the property (edits, undo, restore) and publishes the target gain on
// every change; only the processing thread advances the ramp.
namespace composer::inputTrim
{
inline constexpr const char* xmlTypeName = "composerInputTrim";
inline constexpr const char* stateProperty = "composerTrimDb";
inline constexpr double minimumDb = -24.0, maximumDb = 24.0;

class InputTrimPlugin final : public tracktion::Plugin
{
public:
    using Plugin::Plugin;

    static const char* getPluginName() { return "Input Trim"; }
    static const char* getShortName() { return "Trim"; }

    juce::String getName() const override { return "Input Trim"; }
    juce::String getPluginType() override { return xmlTypeName; }
    juce::String getSelectableDescription() override { return "Input Trim Gain Stage"; }
    bool canBeAddedToClip() override { return false; }
    bool canBeAddedToRack() override { return false; }
    bool takesMidiInput() override { return false; }
    bool producesAudioWhenNoAudioInput() override { return false; }
    BusLayout getBusses() const override { return BusLayout::singlePassThrough(); }

    // Trim is not an automation target: the inspector owns one undoable value change per gesture.
    double getTrimDb() const { return static_cast<double>(trimDb.get()); }

    void setTrimDb(double db)
    {
        // The property listener publishes the new target.
        trimDb = static_cast<float>(juce::jlimit(minimumDb, maximumDb, db));
    }

    void initialise(const tracktion::PluginInitialisationInfo& info) override
    {
        gain.prepare(info.sampleRate, 0.02, gainFor(getTrimDb()));
    }

    void deinitialise() override {}
    void reset() override { gain.requestJump(); }

    void applyToBuffer(const tracktion::PluginRenderContext& fc) override
    {
        if (fc.destBuffer == nullptr || fc.bufferNumSamples <= 0) return;
        auto& buffer = *fc.destBuffer;
        auto& ramp = gain.follow();
        const int start = fc.bufferStartSample, num = fc.bufferNumSamples;
        if (!ramp.isSmoothing())
        {
            // A settled, unity stage is a real bypass: no touch, no denormal work.
            const auto value = ramp.getCurrentValue();
            if (juce::approximatelyEqual(value, 1.0f)) return;
            buffer.applyGain(start, num, value);
            return;
        }
        // One shared ramp for every channel: a trim change must not image between L and R.
        for (int i = 0; i < num; ++i)
        {
            const auto value = ramp.getNextValue();
            for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
                buffer.getWritePointer(channel)[start + i] *= value;
        }
    }

    void restorePluginStateFromValueTree(const juce::ValueTree& v) override
    {
        tracktion::copyPropertiesToCachedValues(v, trimDb);
        gain.publish(gainFor(getTrimDb()));
    }

protected:
    // Edits, undo and redo all arrive here, before the cached value itself refreshes: read the tree.
    void valueTreePropertyChanged(juce::ValueTree& v, const juce::Identifier& id) override
    {
        Plugin::valueTreePropertyChanged(v, id);
        if (v == state && id == trimId)
            gain.publish(gainFor(juce::jlimit(minimumDb, maximumDb, static_cast<double>(v.getProperty(id, 0.0)))));
    }

private:
    static float gainFor(double db) { return juce::Decibels::decibelsToGain(static_cast<float>(db)); }

    inline static const juce::Identifier trimId { stateProperty };
    juce::CachedValue<float> trimDb { state, stateProperty, getUndoManager(), 0.0f };
    ControlRamp gain { 1.0f };
};
}
