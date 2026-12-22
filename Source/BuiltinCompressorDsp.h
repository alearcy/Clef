#pragma once
// D140: the built-in compressor's DSP, free of JUCE and Tracktion so the tests can check it directly.
//
// A classic feed-forward design (Giannoulis, Massberg, Reiss, "Digital Dynamic Range Compressor Design",
// JAES 2012): a stereo-linked peak level in dB, a static curve with a quadratic soft knee, and the gain
// reduction smoothed in the log domain with independent attack and release (a smooth decoupled peak
// detector), so the timing does not depend on the sample rate and the release never pumps from a
// discontinuity. The key is the track itself or the plugin's sidechain input, through an optional
// high-pass. Mix blends the dry signal in (parallel compression); make-up is manual, plus an automatic
// part that restores the level the curve takes away at 0 dBFS.
//
// The owner runs process() at the oversampled rate when oversampling is on; dry and wet are mixed there,
// so they stay aligned through the resampling filters. process() allocates nothing and takes no lock.
#include "BuiltinEqDsp.h"
#include <algorithm>
#include <cmath>

namespace composer::compressor
{
struct Settings
{
    double thresholdDb = -18.0, ratio = 4.0, kneeDb = 6.0, attackMs = 10.0, releaseMs = 120.0;
    double makeupDb = 0.0, mix = 1.0; // mix 0..1
    bool autoMakeup = false;
    double sidechainHighPassHz = 0.0; // 0: off
};

// The static curve: the gain change (dB, <= 0) for an input level in dB.
inline double gainComputerDb(double inputDb, double thresholdDb, double ratio, double kneeDb)
{
    const auto slope = 1.0 / std::max(1.0, ratio) - 1.0;
    const auto over = inputDb - thresholdDb;
    if (kneeDb > 0.0 && std::abs(over) <= kneeDb * 0.5)
    {
        const auto t = over + kneeDb * 0.5;
        return slope * t * t / (2.0 * kneeDb);
    }
    return over > 0.0 ? slope * over : 0.0;
}

// Automatic make-up: half of what the curve takes from a 0 dBFS signal, a common, conservative choice that
// keeps peaks below full scale while bringing the average level back.
inline double autoMakeupDb(const Settings& s) { return -0.5 * gainComputerDb(0.0, s.thresholdDb, s.ratio, s.kneeDb); }

class Processor
{
public:
    void prepare(double rate)
    {
        sampleRate = rate;
        reset();
    }
    void reset()
    {
        reductionDb = 0.0;
        for (auto& f : highPass) f.reset();
        makeup.jump(currentMakeup());
        mixGlide.jump(settings.mix);
        meterReductionDb = 0.0;
        meterInputDb = -150.0;
    }

    Settings settings;

    // The deepest gain reduction (dB, <= 0) and the loudest key level (dB) since the last call, for the
    // display and the strip meters. The owner reads and clears them after each block.
    double takeReduction() { const auto v = meterReductionDb; meterReductionDb = 0.0; return v; }
    double takeInput() { const auto v = meterInputDb; meterInputDb = -150.0; return v; }
    double currentReductionDb() const { return reductionDb; }

    template <typename Sample>
    void process(Sample* const* data, int channels, int samples, const Sample* const* key = nullptr, int keyChannels = 0)
    {
        channels = std::clamp(channels, 1, 2);
        const bool external = key != nullptr && keyChannels > 0;
        const int sourceChannels = external ? std::min(keyChannels, 2) : channels;
        const auto attack = std::exp(-1.0 / std::max(1.0, sampleRate * std::max(0.01, settings.attackMs) * 0.001));
        const auto release = std::exp(-1.0 / std::max(1.0, sampleRate * std::max(1.0, settings.releaseMs) * 0.001));
        const bool filtered = settings.sidechainHighPassHz > 0.0;
        if (filtered && !approximately(settings.sidechainHighPassHz, designedHz))
        {
            designedHz = settings.sidechainHighPassHz;
            const auto w0 = 2.0 * eq::pi * std::clamp(designedHz, 10.0, 0.45 * sampleRate) / sampleRate;
            highPassCoefficients = eq::matched({ 0.0, 0.0, 1.0, 1.0, 1.0 / 0.7071, 1.0 }, w0);
        }
        makeup.coefficient = mixGlide.coefficient = std::exp(-1.0 / (sampleRate * 0.03));
        makeup.target = currentMakeup();
        mixGlide.target = std::clamp(settings.mix, 0.0, 1.0);
        for (int i = 0; i < samples; ++i)
        {
            double level = 0.0;
            for (int ch = 0; ch < sourceChannels; ++ch)
            {
                double x = external ? key[ch][i] : data[ch][i];
                if (filtered) x = highPass[static_cast<size_t>(ch)].process(highPassCoefficients, x);
                level = std::max(level, std::abs(x));
            }
            const auto levelDb = 20.0 * std::log10(std::max(1e-9, level));
            meterInputDb = std::max(meterInputDb, levelDb);
            const auto target = gainComputerDb(levelDb, settings.thresholdDb, settings.ratio, settings.kneeDb);
            // Smooth decoupled peak detector on the gain change: attack when the reduction deepens.
            reductionDb = target < reductionDb ? attack * reductionDb + (1.0 - attack) * target
                                               : release * reductionDb + (1.0 - release) * target;
            meterReductionDb = std::min(meterReductionDb, reductionDb);
            const auto gain = std::exp((reductionDb + makeup.next(1)) * 0.11512925464970229); // 10^(dB/20)
            const auto wet = mixGlide.next(1);
            for (int ch = 0; ch < channels; ++ch)
            {
                const double dry = data[ch][i];
                data[ch][i] = static_cast<Sample>(dry * (1.0 - wet) + dry * gain * wet);
            }
        }
    }

private:
    static bool approximately(double a, double b) { return std::abs(a - b) < 1e-9; }
    double currentMakeup() const { return settings.makeupDb + (settings.autoMakeup ? autoMakeupDb(settings) : 0.0); }

    double sampleRate = 48000.0;
    double reductionDb = 0.0, meterReductionDb = 0.0, meterInputDb = -150.0;
    std::array<eq::Section, 2> highPass {};
    eq::Biquad highPassCoefficients {};
    double designedHz = -1.0;
    eq::Glide makeup, mixGlide;
};
}
