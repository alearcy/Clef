#pragma once
// D139: the built-in equalizer's DSP, free of JUCE and Tracktion so the tests can check it directly.
//
// Minimum phase only. Each band is one or more biquads designed by magnitude matching (M. Vicanek,
// "Matched Second Order Digital Filters", 2016): the poles come from the analog prototype by impulse
// invariance and the zeros are solved so the digital magnitude equals the analog one at DC, at Nyquist
// and at the band frequency. Unlike the bilinear transform there is no cramping near Nyquist, so a
// bell at 16 kHz keeps its analog shape at 44.1 kHz instead of folding into a narrow peak.
//
// Filters run in double precision (transposed direct form II). Parameters glide in the log domain and
// coefficients are recomputed every `updateInterval` samples, so a sweep or a dynamic band never
// zippers. process() allocates nothing and takes no lock.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace composer::eq
{
inline constexpr int maximumBands = 8;
inline constexpr int updateInterval = 16;
inline constexpr double minimumFrequency = 10.0, maximumFrequency = 30000.0;
inline constexpr double minimumQ = 0.1, maximumQ = 40.0;
inline constexpr double maximumGainDb = 30.0;
inline constexpr double pi = 3.14159265358979323846;

enum class BandType : int { bell = 0, lowShelf, highShelf, lowCut, highCut, notch };
inline constexpr int bandTypeCount = 6;
// Cut slopes in dB per octave; each 12 dB is one biquad.
inline constexpr std::array<int, 3> cutSlopes { 12, 24, 48 };

struct BandSettings
{
    bool enabled = false;
    BandType type = BandType::bell;
    double frequency = 1000.0, gainDb = 0.0, q = 0.7071;
    int slope = 12; // cuts only
    // Dynamic band: when the band's own level passes the threshold, the band's gain moves toward
    // gainDb + range (negative range: downward, positive: upward). Cuts and notches have no gain, so
    // they are never dynamic.
    bool dynamic = false;
    double thresholdDb = -24.0, rangeDb = -6.0, attackMs = 10.0, releaseMs = 120.0;
};

inline bool operator==(const BandSettings& a, const BandSettings& b)
{
    return a.enabled == b.enabled && a.type == b.type && a.frequency == b.frequency && a.gainDb == b.gainDb && a.q == b.q && a.slope == b.slope
        && a.dynamic == b.dynamic && a.thresholdDb == b.thresholdDb && a.rangeDb == b.rangeDb && a.attackMs == b.attackMs && a.releaseMs == b.releaseMs;
}

inline bool hasGain(BandType type) { return type == BandType::bell || type == BandType::lowShelf || type == BandType::highShelf; }

struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
};

// Analog prototype H(s) = (n0 + n1 s + n2 s^2) / (d0 + d1 s + d2 s^2), s normalised to the band frequency.
struct Analog
{
    double n0, n1, n2, d0, d1, d2;
    double magnitudeSquared(double omegaRatio) const
    {
        const auto w2 = omegaRatio * omegaRatio;
        const auto nr = n0 - n2 * w2, ni = n1 * omegaRatio;
        const auto dr = d0 - d2 * w2, di = d1 * omegaRatio;
        return (nr * nr + ni * ni) / std::max(1e-300, dr * dr + di * di);
    }
};

// Magnitude-matched digital biquad for an analog prototype centred on w0 (radians per sample).
inline Biquad matched(const Analog& h, double w0, bool fit = false)
{
    Biquad c;
    // Poles: natural frequency and damping of the denominator, mapped by impulse invariance.
    const auto wp = w0 * std::sqrt(h.d0 / h.d2);
    const auto zeta = h.d1 / (2.0 * std::sqrt(h.d0 * h.d2));
    const auto decay = std::exp(-zeta * wp);
    if (zeta <= 1.0) c.a1 = -2.0 * decay * std::cos(std::sqrt(1.0 - zeta * zeta) * wp);
    else c.a1 = -2.0 * decay * std::cosh(std::sqrt(zeta * zeta - 1.0) * wp);
    c.a2 = decay * decay;

    // |A(e^jw)|^2 = A0 phi0 + A1 phi1 + A2 phi2 with phi1 = sin^2(w/2), phi0 = 1 - phi1, phi2 = 4 phi0 phi1.
    const auto A0 = (1.0 + c.a1 + c.a2) * (1.0 + c.a1 + c.a2);
    const auto A1 = (1.0 - c.a1 + c.a2) * (1.0 - c.a1 + c.a2);
    const auto A2 = -4.0 * c.a2;
    const auto denominator = [&](double phi0, double phi1, double phi2) { return A0 * phi0 + A1 * phi1 + A2 * phi2; };

    // Exact at DC and at Nyquist. Bells, cuts and notches are also exact at the band frequency
    // (Vicanek's match: a bell keeps its peak gain, a cut its -3 dB point). A shelf has no peak to keep,
    // so its last term is the least-squares fit of the relative error on a log grid around the band
    // (closed form: the squared magnitude is linear in B2), which halves its error near Nyquist.
    const auto B0 = h.magnitudeSquared(0.0) * A0;
    const auto B1 = h.magnitudeSquared(pi / w0) * A1;
    const auto term = [&](double w, double& phi0, double& phi1, double& phi2)
    {
        const auto s = std::sin(w * 0.5);
        phi1 = s * s; phi0 = 1.0 - phi1; phi2 = 4.0 * phi0 * phi1;
        return std::max(1e-30, h.magnitudeSquared(w / w0) * denominator(phi0, phi1, phi2));
    };
    double B2 = 0.0;
    if (!fit)
    {
        double phi0, phi1, phi2;
        const auto target = term(std::min(w0, 0.9 * pi), phi0, phi1, phi2);
        B2 = (target - B0 * phi0 - B1 * phi1) / phi2;
    }
    else
    {
        constexpr int grid = 12;
        const auto low = std::min(w0 * 0.25, 0.5 * pi), high = 0.98 * pi;
        double numerator = 0.0, energy = 0.0;
        for (int k = 0; k < grid; ++k)
        {
            double phi0, phi1, phi2;
            const auto target = term(low * std::pow(high / low, (k + 0.5) / grid), phi0, phi1, phi2);
            const auto weight = 1.0 / (target * target);
            numerator += weight * phi2 * (target - B0 * phi0 - B1 * phi1);
            energy += weight * phi2 * phi2;
        }
        B2 = numerator / std::max(1e-300, energy);
    }

    const auto r0 = std::sqrt(std::max(0.0, B0)), r1 = std::sqrt(std::max(0.0, B1));
    c.b1 = 0.5 * (r0 - r1);
    const auto w = 0.5 * (r0 + r1);
    const auto root = std::sqrt(std::max(0.0, w * w + B2));
    c.b0 = 0.5 * (w + root);
    c.b2 = 0.5 * (w - root);
    return c;
}

// Butterworth section Qs for a cut of 1, 2 or 4 biquads; the band's Q scales the most resonant one.
inline double cutSectionQ(int sections, int index, double q)
{
    static constexpr double two[] { 0.54119610, 1.30656296 };
    static constexpr double four[] { 0.50979558, 0.60134489, 0.89997622, 2.56291545 };
    if (sections == 1) return q;
    const auto base = sections == 2 ? two[index] : four[index];
    return index == sections - 1 ? base * q / 0.70710678 : base;
}

inline int sectionsFor(const BandSettings& band)
{
    if (band.type == BandType::lowCut || band.type == BandType::highCut) return band.slope >= 48 ? 4 : band.slope >= 24 ? 2 : 1;
    return 1;
}

// Section `index` of a band with the given (possibly modulated) gain.
inline Analog prototype(BandType type, double gainDb, double q, int sections, int index)
{
    const auto A = std::pow(10.0, gainDb / 40.0);
    const auto sa = std::sqrt(A);
    switch (type)
    {
        case BandType::bell: return { 1.0, A / q, 1.0, 1.0, 1.0 / (A * q), 1.0 };
        case BandType::lowShelf: return { A * A, A * sa / q, A, 1.0, sa / q, A };
        case BandType::highShelf: return { A, A * sa / q, A * A, A, sa / q, 1.0 };
        case BandType::lowCut: { const auto sq = cutSectionQ(sections, index, q); return { 0.0, 0.0, 1.0, 1.0, 1.0 / sq, 1.0 }; }
        case BandType::highCut: { const auto sq = cutSectionQ(sections, index, q); return { 1.0, 0.0, 0.0, 1.0, 1.0 / sq, 1.0 }; }
        case BandType::notch: return { 1.0, 0.0, 1.0, 1.0, 1.0 / q, 1.0 };
    }
    return { 1, 0, 0, 1, 0, 0 };
}

inline std::array<Biquad, 4> design(const BandSettings& band, double gainDb, double sampleRate, int& sections)
{
    std::array<Biquad, 4> result {};
    sections = sectionsFor(band);
    const auto w0 = 2.0 * pi * std::clamp(band.frequency, minimumFrequency, maximumFrequency) / sampleRate;
    const auto q = std::clamp(band.q, minimumQ, maximumQ);
    for (int i = 0; i < sections; ++i) result[static_cast<size_t>(i)] = matched(prototype(band.type, gainDb, q, sections, i), w0,
                                                band.type == BandType::lowShelf || band.type == BandType::highShelf);
    return result;
}

// Exact digital magnitude of one biquad at w (radians per sample), in dB.
inline double magnitudeDb(const Biquad& c, double w)
{
    const auto cr = std::cos(w), ci = -std::sin(w), c2r = std::cos(2 * w), c2i = -std::sin(2 * w);
    const auto nr = c.b0 + c.b1 * cr + c.b2 * c2r, ni = c.b1 * ci + c.b2 * c2i;
    const auto dr = 1.0 + c.a1 * cr + c.a2 * c2r, di = c.a1 * ci + c.a2 * c2i;
    return 10.0 * std::log10(std::max(1e-30, (nr * nr + ni * ni) / std::max(1e-30, dr * dr + di * di)));
}

// The band's response at frequency hz, in dB, for the display, the mixer curve and auto gain.
inline double bandResponseDb(const BandSettings& band, double gainDb, double sampleRate, double hz)
{
    if (!band.enabled) return 0.0;
    int sections = 0;
    const auto coefficients = design(band, gainDb, sampleRate, sections);
    const auto w = 2.0 * pi * std::min(hz, 0.4999 * sampleRate) / sampleRate;
    double total = 0.0;
    for (int i = 0; i < sections; ++i) total += magnitudeDb(coefficients[static_cast<size_t>(i)], w);
    return total;
}

// Auto gain: the negated mean of the static curve over 20 Hz–20 kHz on a log axis, so switching the
// EQ in and out compares at the same average level. Cuts count only inside the audible band.
inline double autoGainDb(const std::array<BandSettings, maximumBands>& bands, double sampleRate)
{
    constexpr int points = 64;
    double sum = 0.0;
    for (int p = 0; p < points; ++p)
    {
        const auto hz = 20.0 * std::pow(1000.0, (p + 0.5) / points);
        double db = 0.0;
        for (const auto& band : bands) db += bandResponseDb(band, band.gainDb, sampleRate, hz);
        sum += std::max(db, -48.0);
    }
    return std::clamp(-sum / points, -maximumGainDb, maximumGainDb);
}

// One biquad section's running state (TDF-II, double).
struct Section
{
    double z1 = 0, z2 = 0;
    double process(const Biquad& c, double x)
    {
        const auto y = c.b0 * x + z1;
        z1 = c.b1 * x - c.a1 * y + z2;
        z2 = c.b2 * x - c.a2 * y;
        return y;
    }
    void reset() { z1 = z2 = 0; }
};

// One-pole glide shared by every smoothed parameter.
struct Glide
{
    double value = 0, target = 0, coefficient = 0;
    void prepare(double rate, double seconds) { coefficient = std::exp(-1.0 / std::max(1.0, rate * seconds)); }
    void jump(double v) { value = target = v; }
    double next(int steps)
    {
        const auto k = std::pow(coefficient, steps);
        value = target + (value - target) * k;
        if (std::abs(value - target) < 1e-9) value = target;
        return value;
    }
};

// The equalizer for up to two channels. The settings are written by the owning plugin before each
// block (from its automatable parameters); process() glides toward them.
class Processor
{
public:
    static constexpr int maximumChannels = 2;

    void prepare(double rate)
    {
        sampleRate = rate;
        for (auto& b : state)
        {
            b.frequency.prepare(rate / updateInterval, 0.03);
            b.gain.prepare(rate / updateInterval, 0.03);
            b.q.prepare(rate / updateInterval, 0.03);
        }
        output.prepare(rate / updateInterval, 0.05);
        reset();
    }

    void reset()
    {
        for (size_t i = 0; i < state.size(); ++i)
        {
            auto& b = state[i];
            for (auto& channel : b.sections) for (auto& s : channel) s.reset();
            for (auto& d : b.detector) d.reset();
            b.envelopeDb = -150.0;
            b.dynamicDb = 0.0;
            b.frequency.jump(std::log(std::clamp(settings[i].frequency, minimumFrequency, maximumFrequency)));
            b.gain.jump(settings[i].gainDb);
            b.q.jump(std::log(std::clamp(settings[i].q, minimumQ, maximumQ)));
            b.wasEnabled = settings[i].enabled;
            b.mix.jump(settings[i].enabled ? 1.0 : 0.0);
        }
        autoFor = settings;
        cachedAutoDb = autoGainDb(settings, sampleRate);
        autoCountdown = 0;
        output.jump(liveOutputDb());
        counter = 0;
    }

    std::array<BandSettings, maximumBands> settings {};
    bool autoGain = false;
    double outputTrimDb = 0.0;

    // Live dynamic gain offset of each band (dB), for the display. Written on the audio thread.
    double dynamicOffsetDb(int band) const { return state[static_cast<size_t>(band)].dynamicDb; }

    double outputGainDb() const { return outputTrimDb + (autoGain ? autoGainDb(settings, sampleRate) : 0.0); }

    // In-place processing of `channels` (1 or 2) buffers. An optional key (sidechain) drives the
    // dynamic bands' detectors; nullptr means the input itself.
    template <typename Sample>
    void process(Sample* const* data, int channels, int samples, const Sample* const* key = nullptr, int keyChannels = 0)
    {
        channels = std::clamp(channels, 1, maximumChannels);
        for (int start = 0; start < samples;)
        {
            if (counter == 0) refresh();
            const int run = std::min(samples - start, updateInterval - counter);
            for (size_t bi = 0; bi < state.size(); ++bi)
            {
                auto& b = state[bi];
                const auto& s = settings[bi];
                if (!s.enabled && b.mix.value <= 0.0) continue;
                if (s.dynamic && hasGain(s.type)) detect(b, s, data, channels, key, keyChannels, start, run);
                const auto mixStart = b.mixFrom, mixEnd = b.mix.value;
                for (int ch = 0; ch < channels; ++ch)
                {
                    auto* x = data[ch] + start;
                    auto& sections = b.sections[static_cast<size_t>(ch)];
                    for (int i = 0; i < run; ++i)
                    {
                        double y = x[i];
                        for (int k = 0; k < b.count; ++k) y = sections[static_cast<size_t>(k)].process(b.coefficients[static_cast<size_t>(k)], y);
                        // Band switch crossfade: on/off and type changes are click-free.
                        const auto m = mixStart + (mixEnd - mixStart) * (i + 1) / run;
                        x[i] = static_cast<Sample>(m >= 1.0 ? y : x[i] + (y - x[i]) * m);
                    }
                }
                b.mixFrom = b.mix.value;
            }
            if (std::abs(outputFrom) > 1e-9 || std::abs(output.value) > 1e-9)
            {
                const auto gFrom = std::pow(10.0, outputFrom / 20.0), gTo = std::pow(10.0, output.value / 20.0);
                for (int ch = 0; ch < channels; ++ch)
                {
                    auto* x = data[ch] + start;
                    for (int i = 0; i < run; ++i) x[i] = static_cast<Sample>(x[i] * (gFrom + (gTo - gFrom) * (i + 1) / run));
                }
            }
            outputFrom = output.value;
            counter = (counter + run) % updateInterval;
            start += run;
        }
    }

private:
    struct BandState
    {
        std::array<std::array<Section, 4>, maximumChannels> sections {};
        std::array<Biquad, 4> coefficients {};
        int count = 1;
        std::array<Section, 2> detector {};
        Biquad detectorCoefficients {};
        Glide frequency, gain, q, mix;
        double mixFrom = 0.0;
        double envelopeDb = -150.0, dynamicDb = 0.0;
        bool wasEnabled = false;
        BandType lastType = BandType::bell;
        int lastSections = 1;
    };

    void refresh()
    {
        for (size_t i = 0; i < state.size(); ++i)
        {
            auto& b = state[i];
            const auto& s = settings[i];
            b.frequency.target = std::log(std::clamp(s.frequency, minimumFrequency, maximumFrequency));
            b.gain.target = s.gainDb;
            b.q.target = std::log(std::clamp(s.q, minimumQ, maximumQ));
            b.mix.target = s.enabled ? 1.0 : 0.0;
            b.mix.coefficient = b.frequency.coefficient;
            if (s.enabled && !b.wasEnabled) b.mix.jump(0.0), b.mixFrom = 0.0;
            b.wasEnabled = s.enabled;
            b.mix.next(1);
            if (b.mix.value < 1e-4 && !s.enabled) { b.mix.jump(0.0); b.mixFrom = 0.0; for (auto& c : b.sections) for (auto& sec : c) sec.reset(); continue; }
            BandSettings live = s;
            live.frequency = std::exp(b.frequency.next(1));
            live.q = std::exp(b.q.next(1));
            const auto staticGain = b.gain.next(1);
            if (!(s.dynamic && hasGain(s.type))) b.dynamicDb = 0.0;
            int sections = 1;
            const auto designed = design(live, std::clamp(staticGain + b.dynamicDb, -maximumGainDb, maximumGainDb), sampleRate, sections);
            // A new section count or type starts its filters from rest.
            if (sections != b.lastSections || s.type != b.lastType)
                for (auto& c : b.sections) for (auto& sec : c) sec.reset();
            b.lastSections = sections;
            b.lastType = s.type;
            b.coefficients = designed;
            b.count = sections;
            if (s.dynamic && hasGain(s.type))
            {
                // The detector hears the band's region: a band-pass at the band frequency and Q.
                const auto w0 = 2.0 * pi * live.frequency / sampleRate;
                b.detectorCoefficients = matched({ 0.0, 1.0 / live.q, 0.0, 1.0, 1.0 / live.q, 1.0 }, w0);
            }
        }
        // Auto gain is a 64-point curve evaluation: redone only when the settings changed, and at most
        // every 1024 samples while they keep changing; the output glide hides the steps.
        if (autoGain && autoCountdown-- <= 0 && !(autoFor == settings))
        {
            autoFor = settings;
            cachedAutoDb = autoGainDb(settings, sampleRate);
            autoCountdown = 1024 / updateInterval;
        }
        output.target = liveOutputDb();
        output.next(1);
    }

    template <typename Sample>
    void detect(BandState& b, const BandSettings& s, Sample* const* data, int channels, const Sample* const* key, int keyChannels,
                int start, int run)
    {
        const auto* const* source = key != nullptr && keyChannels > 0 ? key : data;
        const int sourceChannels = key != nullptr && keyChannels > 0 ? std::min(keyChannels, 2) : channels;
        double peak = 0.0;
        for (int i = 0; i < run; ++i)
        {
            double v = 0.0;
            for (int ch = 0; ch < sourceChannels; ++ch)
                v = std::max(v, std::abs(b.detector[static_cast<size_t>(ch)].process(b.detectorCoefficients, source[ch][start + i])));
            peak = std::max(peak, v);
        }
        const auto levelDb = 20.0 * std::log10(std::max(1e-8, peak));
        const auto dt = static_cast<double>(run) / sampleRate;
        const auto timeMs = levelDb > b.envelopeDb ? s.attackMs : s.releaseMs;
        const auto k = std::exp(-dt / std::max(1e-4, timeMs * 0.001));
        b.envelopeDb = levelDb + (b.envelopeDb - levelDb) * k;
        // 4:1 above the threshold, held to the range.
        const auto over = std::max(0.0, b.envelopeDb - s.thresholdDb) * 0.75;
        const auto range = std::clamp(s.rangeDb, -maximumGainDb, maximumGainDb);
        b.dynamicDb = range < 0 ? -std::min(over, -range) : std::min(over, range);
    }

    double liveOutputDb() const { return outputTrimDb + (autoGain ? cachedAutoDb : 0.0); }

    double sampleRate = 48000.0;
    std::array<BandState, maximumBands> state {};
    std::array<BandSettings, maximumBands> autoFor {};
    double cachedAutoDb = 0.0;
    int autoCountdown = 0;
    Glide output;
    double outputFrom = 0.0;
    int counter = 0;
};
}
