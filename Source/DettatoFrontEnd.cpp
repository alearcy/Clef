// D139: Dettato's front ends (Apache-2.0, KobiMusic; modified: ported to C++ with Accelerate). See DettatoFrontEnd.h.
#include "DettatoFrontEnd.h"
#include <Accelerate/Accelerate.h>
#include <algorithm>
#include <cmath>
#include <complex>
#include <map>
#include <memory>
#include <mutex>

namespace composer::dettato
{
namespace
{
constexpr double pi = 3.14159265358979323846;
constexpr float logFloor = 1.0e-5f;

// |DFT|² of real frames of length n (bins n / 2 + 1). vDSP where it takes the length, else a matrix product.
class PowerSpectrum
{
public:
    explicit PowerSpectrum(int length) : n(length), bins(length / 2 + 1)
    {
        if (n % 2 == 0) setup = vDSP_DFT_zrop_CreateSetup(nullptr, static_cast<vDSP_Length>(n), vDSP_DFT_FORWARD);
        if (setup != nullptr)
        {
            // vDSP's real DFT scales its output; measure the factor on an impulse (whose true DFT is all ones).
            std::vector<float> impulse(static_cast<size_t>(n)), out(static_cast<size_t>(bins));
            impulse[0] = 1.0f;
            scale = 1.0f;
            transform(impulse.data(), out.data());
            scale = 1.0f / std::sqrt(out[1]);
            return;
        }
        cosines.resize(static_cast<size_t>(n * bins));
        sines.resize(cosines.size());
        for (int t = 0; t < n; ++t)
            for (int k = 0; k < bins; ++k)
            {
                const auto angle = 2.0 * pi * static_cast<double>((static_cast<long long>(t) * k) % n) / n;
                cosines[static_cast<size_t>(t * bins + k)] = static_cast<float>(std::cos(angle));
                sines[static_cast<size_t>(t * bins + k)] = static_cast<float>(std::sin(angle));
            }
    }
    ~PowerSpectrum() { if (setup != nullptr) vDSP_DFT_DestroySetup(setup); }
    PowerSpectrum(const PowerSpectrum&) = delete;
    PowerSpectrum& operator=(const PowerSpectrum&) = delete;

    // frames rows of n samples -> frames rows of bins powers.
    void framesToPower(const float* frames, int count, float* power) const
    {
        if (setup != nullptr)
        {
            for (int f = 0; f < count; ++f) transform(frames + static_cast<size_t>(f) * n, power + static_cast<size_t>(f) * bins);
            return;
        }
        std::vector<float> re(static_cast<size_t>(count * bins)), im(re.size());
        cblas_sgemm(CblasRowMajor, CblasNoTrans, CblasNoTrans, count, bins, n, 1.0f, frames, n, cosines.data(), bins, 0.0f,
                    re.data(), bins);
        cblas_sgemm(CblasRowMajor, CblasNoTrans, CblasNoTrans, count, bins, n, 1.0f, frames, n, sines.data(), bins, 0.0f,
                    im.data(), bins);
        for (size_t i = 0; i < re.size(); ++i) power[i] = re[i] * re[i] + im[i] * im[i];
    }

private:
    void transform(const float* x, float* power) const
    {
        const auto half = static_cast<size_t>(n / 2);
        std::vector<float> ir(half), ii(half), outR(half), outI(half);
        for (size_t k = 0; k < half; ++k) { ir[k] = x[2 * k]; ii[k] = x[2 * k + 1]; }
        vDSP_DFT_Execute(setup, ir.data(), ii.data(), outR.data(), outI.data());
        const auto sq = [this](float v) { v *= scale; return v * v; };
        power[0] = sq(outR[0]);
        power[half] = sq(outI[0]);
        for (size_t k = 1; k < half; ++k) power[k] = sq(outR[k]) + sq(outI[k]);
    }

    int n, bins;
    vDSP_DFT_Setup setup = nullptr;
    float scale = 1.0f;
    std::vector<float> cosines, sines;
};

const PowerSpectrum& powerSpectrum(int n)
{
    static std::mutex lock;
    static std::map<int, std::unique_ptr<PowerSpectrum>> made;
    const std::scoped_lock guard(lock);
    auto& p = made[n];
    if (p == nullptr) p = std::make_unique<PowerSpectrum>(n);
    return *p;
}

// torch.stft(center=True, pad_mode="constant", periodic Hann) power, the first `count` frames: [frame][bin].
std::vector<float> stftPower(const float* audio, int length, int n, int hopSize, int count)
{
    std::vector<float> window(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) window[static_cast<size_t>(i)] = static_cast<float>(0.5 - 0.5 * std::cos(2.0 * pi * i / n));
    std::vector<float> frames(static_cast<size_t>(count) * static_cast<size_t>(n));
    for (int f = 0; f < count; ++f)
        for (int i = 0; i < n; ++i)
        {
            const auto at = f * hopSize + i - n / 2;
            const auto v = at >= 0 && at < length ? audio[at] : 0.0f;
            frames[static_cast<size_t>(f) * n + i] = v * window[static_cast<size_t>(i)];
        }
    std::vector<float> power(static_cast<size_t>(count) * static_cast<size_t>(n / 2 + 1));
    powerSpectrum(n).framesToPower(frames.data(), count, power.data());
    return power;
}

// transcriber.frontend.logfreq_filterbank: [band][fft bin], each band summing to 1.
std::vector<float> logFrequencyBands(int count, int n, double fmin, int perSemitone = 3, double minWidthBins = 2.0)
{
    const auto fftBins = n / 2 + 1;
    std::vector<float> fb(static_cast<size_t>(count * fftBins));
    std::vector<double> row(static_cast<size_t>(fftBins));
    for (int i = 0; i < count; ++i)
    {
        const auto centre = fmin * std::pow(2.0, i / (12.0 * perSemitone));
        auto lo = centre * std::pow(2.0, -1.0 / (12 * perSemitone)), hi = centre * std::pow(2.0, 1.0 / (12 * perSemitone));
        const auto width = std::max(hi - lo, minWidthBins * sampleRate / n);
        lo = centre - width / 2;
        hi = centre + width / 2;
        double sum = 0;
        for (int k = 0; k < fftBins; ++k)
        {
            const auto f = static_cast<double>(k) * (sampleRate / 2.0) / (fftBins - 1);
            const auto up = (f - lo) / std::max(centre - lo, 1e-9), down = (hi - f) / std::max(hi - centre, 1e-9);
            row[static_cast<size_t>(k)] = std::max(0.0, std::min(up, down));
            sum += row[static_cast<size_t>(k)];
        }
        if (sum > 0)
            for (int k = 0; k < fftBins; ++k) fb[static_cast<size_t>(i * fftBins + k)] = static_cast<float>(row[static_cast<size_t>(k)] / sum);
    }
    return fb;
}

// drums.features.mel_filterbank (Slaney-normalised): [band][fft bin].
std::vector<float> melBands(int rate, int n, int count, double fmin, double fmax)
{
    const auto toMel = [](double f) { return 2595.0 * std::log10(1.0 + f / 700.0); };
    const auto toHz = [](double m) { return 700.0 * (std::pow(10.0, m / 2595.0) - 1.0); };
    const auto fftBins = n / 2 + 1;
    std::vector<double> points(static_cast<size_t>(count + 2));
    for (int i = 0; i < count + 2; ++i)
        points[static_cast<size_t>(i)] = toHz(toMel(fmin) + (toMel(fmax) - toMel(fmin)) * i / (count + 1));
    std::vector<float> fb(static_cast<size_t>(count * fftBins));
    for (int i = 0; i < count; ++i)
    {
        const auto lo = points[static_cast<size_t>(i)], centre = points[static_cast<size_t>(i + 1)], hi = points[static_cast<size_t>(i + 2)];
        const auto norm = static_cast<float>(2.0 / (hi - lo));
        for (int k = 0; k < fftBins; ++k)
        {
            const auto f = static_cast<double>(k) * (rate / 2.0) / (fftBins - 1);
            const auto up = (f - lo) / std::max(centre - lo, 1e-9), down = (hi - f) / std::max(hi - centre, 1e-9);
            fb[static_cast<size_t>(i * fftBins + k)] = static_cast<float>(std::max(0.0, std::min(up, down))) * norm;
        }
    }
    return fb;
}

// bands [band][fft bin] × power [frame][fft bin] -> [band][frame].
std::vector<float> applyBands(const std::vector<float>& fb, int bands, const std::vector<float>& power, int frames, int fftBins)
{
    std::vector<float> out(static_cast<size_t>(bands * frames));
    cblas_sgemm(CblasRowMajor, CblasNoTrans, CblasTrans, bands, frames, fftBins, 1.0f, fb.data(), fftBins, power.data(), fftBins,
                0.0f, out.data(), frames);
    return out;
}

constexpr int harmonicShifts[] = { -36, 0, 36, 57, 72, 84, 93, 101 }; // round(36 log2 h) for h = 0.5, 1, 2 ... 7
constexpr int lowestShift = -36;

struct Banks
{
    std::vector<float> wide = logFrequencyBands(extendedBins, 2048, 27.5 * std::pow(2.0, lowestShift / 36.0));
    std::vector<float> narrow = logFrequencyBands(bins, 512, 27.5);
};
const Banks& banks()
{
    static const Banks b;
    return b;
}

// The extended linear power P [extendedBins][frames] and the 512-point log bands [bins][frames] of one window.
void spectra(const float* audio, int n, int frames, std::vector<float>& wide, std::vector<float>& narrow)
{
    wide = applyBands(banks().wide, extendedBins, stftPower(audio, n, 2048, hop, frames), frames, 1025);
    narrow = applyBands(banks().narrow, bins, stftPower(audio, n, 512, hop, frames), frames, 257);
}

std::vector<float> stack(const std::vector<float>& wide, const std::vector<float>& narrow, int frames)
{
    std::vector<float> out(static_cast<size_t>(channels) * static_cast<size_t>(frames) * bins);
    for (int c = 0; c < channels; ++c)
        for (int b = 0; b < bins; ++b)
        {
            const auto* row = c < 8 ? &wide[static_cast<size_t>((harmonicShifts[c] - lowestShift + b) * frames)]
                                    : &narrow[static_cast<size_t>(b * frames)];
            for (int t = 0; t < frames; ++t)
                out[(static_cast<size_t>(c) * frames + t) * bins + b] = std::log(row[t] + logFloor);
        }
    return out;
}

// grouper.front.pcen on log power [channel][frame][bin], in place. The 200-tap causal smoother is the exact
// recursion of its truncated geometric kernel.
void pcen(std::vector<float>& X, int frames)
{
    constexpr double s = 0.025, alpha = 0.98, delta = 2.0, r = 0.5, eps = 1e-6;
    constexpr int taps = 200;
    const auto tail = s * std::pow(1.0 - s, taps);
    std::vector<double> e(static_cast<size_t>(frames));
    for (int c = 0; c < channels; ++c)
        for (int b = 0; b < bins; ++b)
        {
            double m = 0;
            for (int t = 0; t < frames; ++t)
            {
                auto& x = X[(static_cast<size_t>(c) * frames + t) * bins + b];
                e[static_cast<size_t>(t)] = std::exp(static_cast<double>(x));
                m = (1.0 - s) * m + s * e[static_cast<size_t>(t)] - (t >= taps ? tail * e[static_cast<size_t>(t - taps)] : 0.0);
                const auto level = std::max(m, 0.0);
                const auto out = std::pow(e[static_cast<size_t>(t)] / std::pow(eps + level, alpha) + delta, r) - std::pow(delta, r);
                x = static_cast<float>(std::log(out + 1e-4));
            }
        }
}

// grouper.front.standardise, per channel over its active region (the top 12 log units), in place.
void standardise(std::vector<float>& X, int frames)
{
    const auto plane = static_cast<size_t>(frames) * bins;
    for (int c = 0; c < channels; ++c)
    {
        auto* x = &X[static_cast<size_t>(c) * plane];
        const auto top = *std::max_element(x, x + plane) - 12.0f;
        double count = 0, sum = 0;
        for (size_t i = 0; i < plane; ++i)
            if (x[i] > top) { count += 1; sum += x[i]; }
        count = std::max(count, 1.0);
        const auto mean = sum / count;
        double var = 0;
        for (size_t i = 0; i < plane; ++i)
            if (x[i] > top) var += (x[i] - mean) * (x[i] - mean);
        const auto sd = std::max(std::sqrt(var / count), 0.5);
        for (size_t i = 0; i < plane; ++i) x[i] = static_cast<float>((x[i] - mean) / sd);
    }
}
}

std::vector<float> harmonicSpectrum(const float* audio, int n)
{
    const auto frames = n / hop;
    std::vector<float> wide, narrow;
    spectra(audio, n, frames, wide, narrow);
    return stack(wide, narrow, frames);
}

void grouperFront(const float* audio, int n, std::vector<float>& X, std::vector<float>& P)
{
    const auto frames = n / hop;
    std::vector<float> narrow;
    spectra(audio, n, frames, P, narrow);
    X = stack(P, narrow, frames);
    pcen(X, frames);
    standardise(X, frames);
}

std::vector<float> drumFeatures(const std::vector<float>& audio44k, const std::vector<float>& audio16k, int& frames)
{
    static const auto lowBands = melBands(16000, 512, 128, 20.0, 7800.0);
    static const auto highBands = melBands(44100, 1411, 32, 7800.0, 20000.0);
    double energy = 0;
    for (const auto v : audio44k) energy += static_cast<double>(v) * v;
    const auto gain = static_cast<float>(std::pow(10.0, -18.0 / 20.0) / (std::sqrt(energy / std::max<size_t>(1, audio44k.size())) + 1e-9));
    std::vector<float> lo16(audio16k), hi44(audio44k);
    for (auto& v : lo16) v *= gain;
    for (auto& v : hi44) v *= gain;
    const auto n16 = static_cast<int>(lo16.size()), n44 = static_cast<int>(hi44.size());
    frames = std::min({ n16 / 160, n16 / 160 + 1, n44 / 441 + 1 });
    const auto lo = applyBands(lowBands, 128, stftPower(lo16.data(), n16, 512, 160, frames), frames, 257);
    const auto hi = applyBands(highBands, 32, stftPower(hi44.data(), n44, 1411, 441, frames), frames, 706);
    std::vector<float> out(static_cast<size_t>(frames) * 160);
    for (int t = 0; t < frames; ++t)
    {
        // features() returns float16
        for (int b = 0; b < 128; ++b) out[static_cast<size_t>(t) * 160 + b] = static_cast<float>(static_cast<_Float16>(std::log(lo[static_cast<size_t>(b * frames + t)] + logFloor)));
        for (int b = 0; b < 32; ++b) out[static_cast<size_t>(t) * 160 + 128 + b] = static_cast<float>(static_cast<_Float16>(std::log(hi[static_cast<size_t>(b * frames + t)] + logFloor)));
    }
    return out;
}

Tuning estimateTuning(const std::vector<float>& y)
{
    constexpr int n = 8192, hopSize = 1024, harmonics = 6;
    constexpr double stepCents = 5.0, rel = 0.5, minCents = 10.0, minStrength = 0.12;
    Tuning result;
    if (y.size() < static_cast<size_t>(n)) return result;
    std::vector<double> cents;
    const auto lowest = 1200.0 * std::log2(65.0 / 440.0), highest = 1200.0 * std::log2(1000.0 / 440.0);
    for (int i = 0; i < static_cast<int>(std::ceil((highest - lowest) / stepCents)); ++i) cents.push_back(lowest + i * stepCents); // np.arange
    const auto count = static_cast<int>(cents.size());
    const auto frames = 1 + static_cast<int>((y.size() - n) / hopSize);
    std::vector<float> window(static_cast<size_t>(n)), frame(static_cast<size_t>(n)), power(n / 2 + 1);
    for (int i = 0; i < n; ++i) window[static_cast<size_t>(i)] = static_cast<float>(0.5 - 0.5 * std::cos(2.0 * pi * i / (n - 1)));
    std::vector<float> salience(static_cast<size_t>(count));
    std::complex<double> z;
    double weights = 0;
    for (int f = 0; f < frames; ++f)
    {
        for (int i = 0; i < n; ++i) frame[static_cast<size_t>(i)] = y[static_cast<size_t>(f * hopSize + i)] * window[static_cast<size_t>(i)];
        powerSpectrum(n).framesToPower(frame.data(), 1, power.data());
        for (auto& p : power) p = std::sqrt(std::sqrt(p)); // |X| ** 0.5
        std::fill(salience.begin(), salience.end(), 0.0f);
        for (int h = 1; h <= harmonics; ++h)
            for (int j = 0; j < count; ++j)
            {
                const auto f0 = 440.0 * std::pow(2.0, cents[static_cast<size_t>(j)] / 1200.0);
                const auto bin = h * f0 * n / sampleRate;
                if (bin >= n / 2 + 1 - 2) continue;
                const auto i0 = static_cast<int>(std::floor(bin));
                const auto w = static_cast<float>(bin - i0);
                salience[static_cast<size_t>(j)] += static_cast<float>(std::pow(0.85, h - 1)) * ((1 - w) * power[static_cast<size_t>(i0)] + w * power[static_cast<size_t>(i0 + 1)]);
            }
        const auto peak = *std::max_element(salience.begin(), salience.end());
        if (peak <= 0) continue;
        for (int j = 1; j + 1 < count; ++j)
        {
            const double a = salience[static_cast<size_t>(j - 1)], b = salience[static_cast<size_t>(j)], c = salience[static_cast<size_t>(j + 1)];
            if (!(b > a && b >= c && b > rel * peak)) continue;
            const auto d = std::clamp(0.5 * (a - c) / (a - 2 * b + c - 1e-12), -1.0, 1.0);
            const auto offset = std::fmod(cents[static_cast<size_t>(j)] + d * stepCents + 50.0, 100.0);
            const auto wrapped = (offset < 0 ? offset + 100.0 : offset) - 50.0;
            z += b * std::polar(1.0, 2.0 * pi * wrapped / 100.0);
            weights += b;
        }
    }
    if (weights <= 0) return result;
    z /= weights;
    result.cents = std::arg(z) * 100.0 / (2.0 * pi);
    result.strength = std::abs(z);
    result.shift = std::abs(result.cents) >= minCents && result.strength >= minStrength ? -result.cents : 0.0;
    result.ratio = std::pow(2.0, result.shift / 1200.0);
    return result;
}
}
