#pragma once
#include <tracktion_engine/tracktion_engine.h>
#include <juce_dsp/juce_dsp.h>
#include "BuiltinCompressorDsp.h"
#include "BuiltinFx.h"
#include <atomic>

// D140: Clef Compressor, the built-in compressor as a Tracktion plugin.
//
// Threshold, ratio, knee, attack, release, make-up, mix, auto make-up and the sidechain high-pass are
// AutomatableParameters attached to CachedValues. Two extra inputs ("Sidechain L/R") take the sidechain
// the plugin window's header routes; when a source is chosen there, the detector listens to it.
// Oversampling (off, 2x, 4x; 2x by default) runs the detector and the gain stage at the higher rate with
// JUCE's linear-phase half-band filters, mixing dry and wet there so they stay aligned; its latency is
// reported for PDC and a change restarts playback so the graph picks it up.
//
// The audio thread publishes the gain reduction two ways, lock-free: the live value for the strip meters
// and a history of 10 ms frames (key level and reduction) for the editor's scrolling display.
namespace composer::builtinFx
{
class CompressorPlugin final : public tracktion::Plugin
{
public:
    static constexpr int historySize = 1024; // frames of 10 ms: ten seconds
    static constexpr double frameSeconds = 0.01;

    explicit CompressorPlugin(tracktion::PluginCreationInfo info) : Plugin(info)
    {
        auto* um = getUndoManager();
        const auto db = [](float v) { return juce::String(v, 1) + " dB"; };
        const auto ms = [](float v) { return juce::String(v, v < 10.0f ? 1 : 0) + " ms"; };
        const auto number = [](const juce::String& s) { return s.retainCharacters("-0123456789.").getFloatValue(); };
        const auto onOff = [](float v) { return v >= 0.5f ? juce::String("On") : juce::String("Off"); };
        const auto toggle = [](const juce::String& s) { return s.trim().equalsIgnoreCase("on") || s.getFloatValue() >= 0.5f ? 1.0f : 0.0f; };
        juce::NormalisableRange<float> ratioRange { 1.0f, 20.0f };
        ratioRange.setSkewForCentre(4.0f);
        juce::NormalisableRange<float> attackRange { 0.1f, 200.0f };
        attackRange.setSkewForCentre(10.0f);
        juce::NormalisableRange<float> releaseRange { 5.0f, 2000.0f };
        releaseRange.setSkewForCentre(150.0f);
        juce::NormalisableRange<float> filterRange { 0.0f, 500.0f };
        filterRange.setSkewForCentre(100.0f);

        threshold.referTo(state, "threshold", um, -18.0f);
        ratio.referTo(state, "ratio", um, 4.0f);
        knee.referTo(state, "knee", um, 6.0f);
        attack.referTo(state, "attack", um, 10.0f);
        release.referTo(state, "release", um, 150.0f);
        makeup.referTo(state, "makeup", um, 0.0f);
        mix.referTo(state, "mix", um, 1.0f);
        autoMakeup.referTo(state, "autoMakeup", um, 0.0f);
        highPass.referTo(state, "sidechainHighPass", um, 0.0f);
        oversampling.referTo(state, "oversampling", um, 1);

        pThreshold = addParam("threshold", "Threshold", { -60.0f, 0.0f }, db, number);
        pRatio = addParam("ratio", "Ratio", ratioRange, [](float v) { return juce::String(v, v < 10.0f ? 1 : 0) + ":1"; }, number);
        pKnee = addParam("knee", "Knee", { 0.0f, 24.0f }, db, number);
        pAttack = addParam("attack", "Attack", attackRange, ms, number);
        pRelease = addParam("release", "Release", releaseRange, ms, number);
        pMakeup = addParam("makeup", "Makeup", { -12.0f, 24.0f }, db, number);
        pMix = addParam("mix", "Mix", { 0.0f, 1.0f }, [](float v) { return juce::String(juce::roundToInt(v * 100.0f)) + " %"; },
                        [](const juce::String& s) { return s.getFloatValue() / 100.0f; });
        pAutoMakeup = addParam("autoMakeup", "Auto Makeup", { 0.0f, 1.0f, 1.0f }, onOff, toggle);
        pHighPass = addParam("sidechainHighPass", "SC HPF", filterRange,
                             [](float v) { return v < 20.0f ? juce::String("Off") : juce::String(juce::roundToInt(v)) + " Hz"; }, number);
        for (auto [p, v] : { std::pair { pThreshold, &threshold }, { pRatio, &ratio }, { pKnee, &knee }, { pAttack, &attack }, { pRelease, &release },
                             { pMakeup, &makeup }, { pMix, &mix }, { pAutoMakeup, &autoMakeup }, { pHighPass, &highPass } })
            p->attachToCurrentValue(*v);
        for (auto& f : history) { f.input.store(-150.0f, std::memory_order_relaxed); f.reduction.store(0.0f, std::memory_order_relaxed); }
    }

    ~CompressorPlugin() override
    {
        notifyListenersOfDeletion();
        for (auto* p : { pThreshold.get(), pRatio.get(), pKnee.get(), pAttack.get(), pRelease.get(), pMakeup.get(), pMix.get(), pAutoMakeup.get(),
                         pHighPass.get() })
            p->detachFromCurrentValue();
    }

    static const char* getPluginName() { return "Clef Compressor"; }
    static constexpr const char* xmlTypeName = compressorType;
    juce::String getName() const override { return getPluginName(); }
    juce::String getPluginType() override { return compressorType; }
    juce::String getShortName(int) override { return "Comp"; }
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
    double getLatencySeconds() override { return latencySeconds.load(std::memory_order_relaxed); }

    // 0 off, 1 2x, 2 4x.
    int oversamplingFactorLog2() const { return juce::jlimit(0, 2, oversampling.get()); }
    void setOversampling(int factorLog2) { oversampling = juce::jlimit(0, 2, factorLog2); }

    compressor::Settings settings() const
    {
        compressor::Settings s;
        s.thresholdDb = pThreshold->getCurrentValue();
        s.ratio = pRatio->getCurrentValue();
        s.kneeDb = pKnee->getCurrentValue();
        s.attackMs = pAttack->getCurrentValue();
        s.releaseMs = pRelease->getCurrentValue();
        s.makeupDb = pMakeup->getCurrentValue();
        s.mix = pMix->getCurrentValue();
        s.autoMakeup = pAutoMakeup->getCurrentValue() >= 0.5f;
        const auto hz = pHighPass->getCurrentValue();
        s.sidechainHighPassHz = hz < 20.0f ? 0.0 : hz;
        return s;
    }

    // Live gain reduction (dB, <= 0), held for the strip meter; message thread.
    float liveReductionDb() const { return liveReduction.load(std::memory_order_relaxed); }
    bool keyedExternally() const { return externalKey.load(std::memory_order_relaxed); }
    struct Frame { float inputDb, reductionDb; };
    Frame frame(std::uint32_t index) const
    {
        const auto& f = history[static_cast<size_t>(index % historySize)];
        return { f.input.load(std::memory_order_relaxed), f.reduction.load(std::memory_order_relaxed) };
    }
    std::uint32_t framesWritten() const { return framePosition.load(std::memory_order_acquire); }

    tracktion::AutomatableParameter::Ptr pThreshold, pRatio, pKnee, pAttack, pRelease, pMakeup, pMix, pAutoMakeup, pHighPass;

    void initialise(const tracktion::PluginInitialisationInfo& info) override
    {
        rate = info.sampleRate;
        const auto factorLog2 = static_cast<size_t>(oversamplingFactorLog2());
        upsampler.reset();
        keyUpsampler.reset();
        if (factorLog2 > 0)
        {
            using OS = juce::dsp::Oversampling<float>;
            upsampler = std::make_unique<OS>(2, factorLog2, OS::filterHalfBandFIREquiripple, true, true);
            keyUpsampler = std::make_unique<OS>(2, factorLog2, OS::filterHalfBandFIREquiripple, true, true);
            upsampler->initProcessing(static_cast<size_t>(juce::jmax(512, info.blockSizeSamples)));
            keyUpsampler->initProcessing(static_cast<size_t>(juce::jmax(512, info.blockSizeSamples)));
            maximumBlock = juce::jmax(512, info.blockSizeSamples);
        }
        latencySeconds.store(upsampler != nullptr ? upsampler->getLatencyInSamples() / info.sampleRate : 0.0, std::memory_order_relaxed);
        processor.settings = settings();
        processor.prepare(info.sampleRate * static_cast<double>(1 << factorLog2));
        externalKey.store(getSidechainSourceID().isValid(), std::memory_order_relaxed);
        frameLength = juce::jmax(1, juce::roundToInt(info.sampleRate * frameSeconds));
        frameFill = 0;
    }
    void deinitialise() override {}
    void reset() override
    {
        processor.reset();
        if (upsampler) upsampler->reset();
        if (keyUpsampler) keyUpsampler->reset();
    }

    void applyToBuffer(const tracktion::PluginRenderContext& fc) override
    {
        auto* buffer = fc.destBuffer;
        if (buffer == nullptr || fc.bufferNumSamples <= 0) return;
        processor.settings = settings();
        const int channels = juce::jmin(2, buffer->getNumChannels());
        const bool keyed = externalKey.load(std::memory_order_relaxed) && buffer->getNumChannels() > 2;
        for (int done = 0; done < fc.bufferNumSamples;)
        {
            const int num = upsampler != nullptr ? juce::jmin(maximumBlock, fc.bufferNumSamples - done) : fc.bufferNumSamples - done;
            const int start = fc.bufferStartSample + done;
            float* main[2] { buffer->getWritePointer(0, start), channels > 1 ? buffer->getWritePointer(1, start) : nullptr };
            float* key[2] { nullptr, nullptr };
            if (keyed)
            {
                key[0] = buffer->getWritePointer(2, start);
                key[1] = buffer->getNumChannels() > 3 ? buffer->getWritePointer(3, start) : key[0];
            }
            if (upsampler == nullptr)
            {
                processor.process(main, channels, num, keyed ? static_cast<const float* const*>(key) : nullptr, keyed ? 2 : 0);
            }
            else
            {
                juce::dsp::AudioBlock<float> block(main, static_cast<size_t>(channels), static_cast<size_t>(num));
                auto up = upsampler->processSamplesUp(block);
                float* upMain[2] { up.getChannelPointer(0), channels > 1 ? up.getChannelPointer(1) : nullptr };
                const float* upKey[2] { nullptr, nullptr };
                if (keyed)
                {
                    juce::dsp::AudioBlock<float> keyBlock(key, 2, static_cast<size_t>(num));
                    auto keyUp = keyUpsampler->processSamplesUp(keyBlock);
                    upKey[0] = keyUp.getChannelPointer(0);
                    upKey[1] = keyUp.getChannelPointer(1);
                }
                processor.process(upMain, channels, static_cast<int>(up.getNumSamples()), keyed ? upKey : nullptr, keyed ? 2 : 0);
                upsampler->processSamplesDown(block);
            }
            publish(num);
            done += num;
        }
        // The sidechain channels never leave the plugin.
        for (int ch = 2; ch < buffer->getNumChannels(); ++ch) buffer->clear(ch, fc.bufferStartSample, fc.bufferNumSamples);
    }

    void restorePluginStateFromValueTree(const juce::ValueTree& v) override
    {
        tracktion::copyPropertiesToCachedValues(v, threshold, ratio, knee, attack, release, makeup, mix, autoMakeup, highPass, oversampling);
    }

    std::unique_ptr<EditorComponent> createEditor() override;

protected:
    void valueTreePropertyChanged(juce::ValueTree& tree, const juce::Identifier& id) override
    {
        Plugin::valueTreePropertyChanged(tree, id);
        if (tree != state) return;
        // A new oversampling factor changes the latency: the graph is rebuilt around the new filters.
        if (id == juce::Identifier("oversampling")) edit.restartPlayback();
        if (id == tracktion::IDs::sidechainSourceID) externalKey.store(getSidechainSourceID().isValid(), std::memory_order_relaxed);
    }

private:
    void publish(int samples)
    {
        const auto reduction = static_cast<float>(processor.takeReduction());
        const auto input = static_cast<float>(processor.takeInput());
        // The meters poll at ~30 Hz from several views: a held value that recovers at 40 dB/s keeps every
        // peak visible without a reader taking it from the others.
        heldReduction = juce::jmin(0.0f, juce::jmin(reduction, heldReduction + 40.0f * static_cast<float>(samples / rate)));
        liveReduction.store(heldReduction, std::memory_order_relaxed);
        frameReduction = juce::jmin(frameReduction, reduction);
        frameInput = juce::jmax(frameInput, input);
        frameFill += samples;
        if (frameFill < frameLength) return;
        auto position = framePosition.load(std::memory_order_relaxed);
        auto& f = history[static_cast<size_t>(position % historySize)];
        f.input.store(frameInput, std::memory_order_relaxed);
        f.reduction.store(frameReduction, std::memory_order_relaxed);
        framePosition.store(position + 1, std::memory_order_release);
        frameFill = 0;
        frameReduction = 0.0f;
        frameInput = -150.0f;
    }

    juce::CachedValue<float> threshold, ratio, knee, attack, release, makeup, mix, autoMakeup, highPass;
    juce::CachedValue<int> oversampling;
    compressor::Processor processor;
    std::unique_ptr<juce::dsp::Oversampling<float>> upsampler, keyUpsampler;
    int maximumBlock = 512;
    double rate = 48000.0;
    std::atomic<double> latencySeconds { 0.0 };
    std::atomic<bool> externalKey { false };
    std::atomic<float> liveReduction { 0.0f };
    struct AtomicFrame { std::atomic<float> input, reduction; };
    std::array<AtomicFrame, historySize> history;
    std::atomic<std::uint32_t> framePosition { 0 };
    int frameLength = 480, frameFill = 0;
    float frameReduction = 0.0f, frameInput = -150.0f, heldReduction = 0.0f;
};
}
