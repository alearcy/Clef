#pragma once
#include <tracktion_engine/tracktion_engine.h>

// D25 channel primitive: a stereo-width stage for the selected channel.
//
// It is the mid/side width control that Tracktion's VolumeAndPanPlugin does not provide, so the
// inspector can offer pan (L/R) and width as two independent knobs. The stage sits after the
// input trim and before the serial inserts, so inserts still receive a true stereo pair and the
// channel meter stays post-fader.
//
// Width is a plain ratio the inspector shows as 0-200 %: 0 = mono (side removed), 1 = 100% unchanged stereo, 2 = 200% max width.
// A shared 20 ms ramp keeps the change click-free and symmetric, and applyToBuffer performs no
// allocation, lock or I/O on the audio thread.
namespace composer::stereoWidth
{
inline constexpr const char* xmlTypeName = "composerStereoWidth";
inline constexpr const char* stateProperty = "composerWidth";
inline constexpr double minimumWidth = 0.0, maximumWidth = 2.0;

class StereoWidthPlugin final : public tracktion::Plugin
{
public:
    explicit StereoWidthPlugin(tracktion::PluginCreationInfo info) : Plugin(info)
    {
        // D61: width is automatable; the cached value is the base the inspector edits.
        widthParameter = addParam("width", "Width", { static_cast<float>(minimumWidth), static_cast<float>(maximumWidth) },
            [](float v) { return juce::String(juce::roundToInt(v * 100.0f)) + " %"; },
            [](const juce::String& s) { return s.getFloatValue() / 100.0f; });
        widthParameter->attachToCurrentValue(width);
    }
    ~StereoWidthPlugin() override
    {
        notifyListenersOfDeletion();
        widthParameter->detachFromCurrentValue();
    }

    static const char* getPluginName() { return "Stereo Width"; }
    static const char* getShortName() { return "Width"; }

    juce::String getName() const override { return "Stereo Width"; }
    juce::String getPluginType() override { return xmlTypeName; }
    juce::String getSelectableDescription() override { return "Stereo Width Stage"; }
    bool canBeAddedToClip() override { return false; }
    bool canBeAddedToRack() override { return false; }
    bool takesMidiInput() override { return false; }
    bool producesAudioWhenNoAudioInput() override { return false; }
    BusLayout getBusses() const override { return BusLayout::singlePassThrough(); }

    double getWidth() const { return juce::jlimit(minimumWidth, maximumWidth, static_cast<double>(width.get())); }

    void setWidth(double value)
    {
        // Through the parameter, never the attached value (Tracktion keeps the base value there);
        // the session wraps it in an undoable action.
        widthParameter->setParameter(static_cast<float>(juce::jlimit(minimumWidth, maximumWidth, value)), juce::sendNotification);
        updateTargetWidth();
    }
    tracktion::AutomatableParameter::Ptr widthParameter;

    void initialise(const tracktion::PluginInitialisationInfo& info) override
    {
        ramp.reset(info.sampleRate, 0.02);
        ramp.setCurrentAndTargetValue(static_cast<float>(getWidth()));
    }

    void deinitialise() override { ramp.setCurrentAndTargetValue(1.0f); }
    void reset() override { ramp.setCurrentAndTargetValue(static_cast<float>(getWidth())); }

    void applyToBuffer(const tracktion::PluginRenderContext& fc) override
    {
        auto* buffer = fc.destBuffer;
        if (buffer == nullptr || fc.bufferNumSamples <= 0 || buffer->getNumChannels() < 2) return;
        // The automated value, not the stored base, drives the stage.
        ramp.setTargetValue(juce::jlimit(static_cast<float>(minimumWidth), static_cast<float>(maximumWidth),
                                         widthParameter->getCurrentValue()));
        if (!ramp.isSmoothing() && juce::approximatelyEqual(ramp.getCurrentValue(), 1.0f)) return;
        const int start = fc.bufferStartSample, num = fc.bufferNumSamples;
        auto* left = buffer->getWritePointer(0);
        auto* right = buffer->getWritePointer(1);
        for (int i = 0; i < num; ++i)
        {
            // One shared width value per sample: the two channels must stay phase-coherent.
            const auto value = ramp.getNextValue();
            const auto l = left[start + i], r = right[start + i];
            const auto mid = (l + r) * 0.5f;
            const auto side = (l - r) * 0.5f * value;
            left[start + i] = mid + side;
            right[start + i] = mid - side;
        }
    }

    void restorePluginStateFromValueTree(const juce::ValueTree& v) override
    {
        tracktion::copyPropertiesToCachedValues(v, width);
        updateTargetWidth();
    }

private:
    void updateTargetWidth()
    {
        ramp.setTargetValue(static_cast<float>(getWidth()));
    }

    juce::CachedValue<float> width { state, stateProperty, getUndoManager(), 1.0f };
    juce::SmoothedValue<float> ramp { 1.0f };
};
}
