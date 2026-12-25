// D146: see Demucs.h. The Python it follows: demucs/htdemucs.py (_spec, _ispec, _magnitude, _mask), demucs/spec.py,
// demucs/apply.py (apply_model with split) and demucs/api.py (separate_tensor) at v4.1.0.
#include "Demucs.h"
#include <Accelerate/Accelerate.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <numeric>
#include <stdexcept>

namespace composer::demucs
{
namespace
{
constexpr int size = 4096, hop = 1024;
// The first kept frame starts 1536 samples before the window: Demucs pads by 1536 and drops two frames each side,
// and torch centres its frames.
constexpr int lead = hop / 2 * 3;
constexpr int padded = lead + frames * hop + lead;
constexpr float envelope = 1.5f; // the summed squares of a periodic Hann window at a quarter hop
}

struct Spectrum::Impl
{
    vDSP_DFT_Setup ahead = vDSP_DFT_zrop_CreateSetup(nullptr, size, vDSP_DFT_FORWARD);
    vDSP_DFT_Setup back = vDSP_DFT_zrop_CreateSetup(ahead, size, vDSP_DFT_INVERSE);
    std::vector<float> hann = std::vector<float>(size), line = std::vector<float>(padded), frame = std::vector<float>(size);
    std::array<std::vector<float>, 4> split;
    Impl()
    {
        if (ahead == nullptr || back == nullptr) throw std::runtime_error("no Fourier transform of 4096 samples");
        for (int i = 0; i < size; ++i)
            hann[static_cast<size_t>(i)] = static_cast<float>(0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * i / size));
        for (auto& half : split) half.resize(size / 2);
    }
    ~Impl()
    {
        if (ahead != nullptr) vDSP_DFT_DestroySetup(ahead);
        if (back != nullptr) vDSP_DFT_DestroySetup(back);
    }
};

Spectrum::Spectrum() : impl(std::make_unique<Impl>()) {}
Spectrum::~Spectrum() = default;

void Spectrum::forward(const float* samples, float* spectrum)
{
    auto& k = *impl;
    // Normalised as torch does (1 / sqrt(size)); vDSP's real transform gives twice the values.
    const float scale = 0.5f / std::sqrt(static_cast<float>(size));
    for (int side = 0; side < sides; ++side)
    {
        const auto* x = samples + static_cast<size_t>(side) * window;
        for (int i = 0; i < padded; ++i)
        {
            auto at = i - lead; // mirrored past either end
            if (at < 0) at = -at;
            else if (at >= window) at = 2 * (window - 1) - at;
            k.line[static_cast<size_t>(i)] = x[at];
        }
        auto* re = spectrum + static_cast<size_t>(2 * side) * bins * frames;
        auto* im = re + static_cast<size_t>(bins) * frames;
        for (int f = 0; f < frames; ++f)
        {
            vDSP_vmul(k.line.data() + f * hop, 1, k.hann.data(), 1, k.frame.data(), 1, size);
            DSPSplitComplex in { k.split[0].data(), k.split[1].data() };
            vDSP_ctoz(reinterpret_cast<const DSPComplex*>(k.frame.data()), 2, &in, 1, size / 2);
            vDSP_DFT_Execute(k.ahead, in.realp, in.imagp, k.split[2].data(), k.split[3].data());
            k.split[3][0] = 0; // the packed Nyquist bin, which Demucs drops
            vDSP_vsmul(k.split[2].data(), 1, &scale, re + f, frames, bins);
            vDSP_vsmul(k.split[3].data(), 1, &scale, im + f, frames, bins);
        }
    }
}

void Spectrum::inverse(const float* spectrum, float* samples)
{
    auto& k = *impl;
    const float scale = 1.0f / (std::sqrt(static_cast<float>(size)) * envelope);
    for (int side = 0; side < sides; ++side)
    {
        const auto* re = spectrum + static_cast<size_t>(2 * side) * bins * frames;
        const auto* im = re + static_cast<size_t>(bins) * frames;
        std::fill(k.line.begin(), k.line.end(), 0.0f);
        for (int f = 0; f < frames; ++f)
        {
            cblas_scopy(bins, re + f, frames, k.split[0].data(), 1);
            cblas_scopy(bins, im + f, frames, k.split[1].data(), 1);
            k.split[1][0] = 0; // no Nyquist bin
            vDSP_DFT_Execute(k.back, k.split[0].data(), k.split[1].data(), k.split[2].data(), k.split[3].data());
            const DSPSplitComplex out { k.split[2].data(), k.split[3].data() };
            vDSP_ztoc(&out, 1, reinterpret_cast<DSPComplex*>(k.frame.data()), 2, size / 2);
            vDSP_vma(k.frame.data(), 1, k.hann.data(), 1, k.line.data() + f * hop, 1, k.line.data() + f * hop, 1, size);
        }
        vDSP_vsmul(k.line.data() + lead, 1, &scale, samples + static_cast<size_t>(side) * window, 1, window);
    }
}

bool separate(const Model& model, int64_t length, const Read& read, const Emit& emit, const std::function<bool(float)>& proceed)
{
    if (length <= 0) return true;
    const auto windows = static_cast<float>((length + stride - 1) / stride);
    if (!proceed(0)) return false;
    // The whole audio's level first, from its mono sum.
    std::vector<float> mix(static_cast<size_t>(sides) * window);
    auto* left = mix.data();
    auto* right = left + window;
    double sum = 0, squares = 0;
    for (int64_t at = 0; at < length; at += window)
    {
        if (!proceed(0)) return false;
        const auto count = static_cast<int>(std::min<int64_t>(window, length - at));
        read(at, count, left, right);
        for (int i = 0; i < count; ++i)
        {
            const auto mono = 0.5 * (static_cast<double>(left[i]) + right[i]);
            sum += mono;
            squares += mono * mono;
        }
    }
    const auto n = static_cast<double>(length);
    const auto mean = static_cast<float>(sum / n);
    const auto deviation = static_cast<float>(std::sqrt(std::max(0.0, squares - sum * sum / n) / std::max(1.0, n - 1.0)) + 1.0e-8);

    constexpr int lanes = sourceCount * sides;
    std::vector<float> weight(window), weights(window), stems;
    for (int i = 0; i < window; ++i) weight[static_cast<size_t>(i)] = static_cast<float>(std::min(i + 1, window - i)) / static_cast<float>(window / 2);
    std::vector<float> sums(static_cast<size_t>(lanes) * window);
    std::array<const float*, lanes> finished {};
    for (int64_t offset = 0; offset < length; offset += stride)
    {
        if (!proceed(static_cast<float>(offset / stride) / windows)) return false;
        const auto chunk = static_cast<int>(std::min<int64_t>(window, length - offset));
        const auto before = (window - chunk) / 2; // a short window is centred in the audio around it
        const auto start = offset - before;
        const auto from = std::max<int64_t>(0, start), to = std::min(length, start + window);
        std::fill(mix.begin(), mix.end(), 0.0f);
        const auto inside = static_cast<int>(to - from), skip = static_cast<int>(from - start);
        read(from, inside, left + skip, right + skip);
        for (auto* side : { left + skip, right + skip })
            for (int i = 0; i < inside; ++i) side[i] = (side[i] - mean) / deviation;
        model(mix, stems);
        if (stems.size() != static_cast<size_t>(lanes) * window) throw std::runtime_error("stems of the wrong size");

        const bool last = offset + stride >= length;
        const auto ready = last ? chunk : stride;
        vDSP_vadd(weights.data(), 1, weight.data(), 1, weights.data(), 1, static_cast<vDSP_Length>(chunk));
        for (int lane = 0; lane < lanes; ++lane)
        {
            auto* total = sums.data() + static_cast<size_t>(lane) * window;
            const auto* made = stems.data() + static_cast<size_t>(lane) * window + before;
            vDSP_vma(made, 1, weight.data(), 1, total, 1, total, 1, static_cast<vDSP_Length>(chunk));
            for (int i = 0; i < ready; ++i) total[i] = total[i] / weights[static_cast<size_t>(i)] * deviation + mean;
            finished[static_cast<size_t>(lane)] = total;
        }
        emit(offset, ready, finished.data());
        if (last) break;
        const auto shift = [](float* data)
        {
            std::copy(data + stride, data + window, data);
            std::fill(data + window - stride, data + window, 0.0f);
        };
        shift(weights.data());
        for (int lane = 0; lane < lanes; ++lane) shift(sums.data() + static_cast<size_t>(lane) * window);
    }
    return proceed(1);
}

Resampler::Resampler(int64_t fromRate, int64_t toRate)
{
    if (fromRate <= 0 || toRate <= 0) throw std::runtime_error("not a sample rate");
    const auto divisor = std::gcd(fromRate, toRate);
    up = toRate / divisor;
    down = fromRate / divisor;
    if (up == down) return;
    const auto cutoff = std::min(1.0, static_cast<double>(up) / static_cast<double>(down));
    half = static_cast<int>(std::ceil(32.0 / cutoff));
    table.resize(static_cast<size_t>(up) * static_cast<size_t>(2 * half));
    for (int64_t phase = 0; phase < up; ++phase)
        for (int tap = 0; tap < 2 * half; ++tap)
        {
            const auto x = tap - (half - 1) - static_cast<double>(phase) / static_cast<double>(up);
            const auto angle = std::numbers::pi * x * cutoff;
            const auto sinc = std::abs(angle) < 1.0e-9 ? 1.0 : std::sin(angle) / angle;
            const auto hann = std::abs(x) >= half ? 0.0 : 0.5 + 0.5 * std::cos(std::numbers::pi * x / half);
            table[static_cast<size_t>(phase) * static_cast<size_t>(2 * half) + static_cast<size_t>(tap)] = static_cast<float>(cutoff * sinc * hann);
        }
}

Resampler::Range Resampler::needed(int64_t first, int64_t count) const
{
    if (up == down) return { first, first + count };
    return { first * down / up - (half - 1), (first + count - 1) * down / up + half + 1 };
}

void Resampler::process(const float* input, int64_t first, int count, float* output) const
{
    if (up == down) { std::copy_n(input, count, output); return; }
    const auto begin = needed(first, count).begin;
    for (int i = 0; i < count; ++i)
    {
        const auto at = (first + i) * down;
        vDSP_dotpr(input + (at / up - (half - 1) - begin), 1, table.data() + static_cast<size_t>(at % up) * static_cast<size_t>(2 * half), 1,
                   output + i, static_cast<vDSP_Length>(2 * half));
    }
}
}
