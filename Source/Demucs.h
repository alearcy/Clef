#pragma once
// D146: what Demucs 4.1.0 does around its six-stem network (htdemucs_6s), ported to C++: the spectrogram and its
// inverse, the normalisation and the overlapping windows. No JUCE, no network runtime. Checked against Demucs itself
// by Tests/DemucsTests.cpp. Demucs's random time shift is left out: the same audio always gives the same stems.
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace composer::demucs
{
inline constexpr int sampleRate = 44100, sides = 2;
inline constexpr int window = 343980, stride = 257985;       // samples: 7.8 s, a quarter of it overlapping
inline constexpr int bins = 2048, frames = 336;              // of one window's spectrogram
enum Source { drums, bass, other, vocals, guitar, piano, sourceCount }; // the network's order

// One window's short-time Fourier transform, laid out as the network takes it: [left re, left im, right re, right im]
// x [bins][frames]. One thread at a time.
class Spectrum
{
public:
    Spectrum();
    ~Spectrum();
    void forward(const float* samples, float* spectrum); // [sides][window] -> [2 * sides][bins][frames]
    void inverse(const float* spectrum, float* samples);
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

// The network with its spectrograms: a window of samples [sides][window] -> stems [sourceCount][sides][window].
using Model = std::function<void(const std::vector<float>& mix, std::vector<float>& stems)>;
// Fills `count` samples per side from sample `from`; always inside [0, length).
using Read = std::function<void(int64_t from, int count, float* left, float* right)>;
// Takes the next `count` finished samples: stems[source * sides + side].
using Emit = std::function<void(int64_t from, int count, const float* const* stems)>;

// Separates `length` samples at 44.1 kHz, a window in memory at a time. `proceed` hears the progress (0 to 1) before
// every window and stops the work by returning false. True when all of it was emitted.
bool separate(const Model&, int64_t length, const Read&, const Emit&, const std::function<bool(float)>& proceed);

// Band-limited (Hann-windowed sinc) conversion between two whole rates without delay, from any position.
class Resampler
{
public:
    Resampler(int64_t fromRate, int64_t toRate);
    int64_t outputs(int64_t inputs) const { return (inputs * up + down - 1) / down; }
    // The inputs that outputs [first, first + count) need: [begin, end), which can pass either end of the audio.
    struct Range { int64_t begin, end; };
    Range needed(int64_t first, int64_t count) const;
    // `input` holds the samples of needed(first, count), silence outside the audio.
    void process(const float* input, int64_t first, int count, float* output) const;
private:
    int64_t up = 1, down = 1; // output and input rates in lowest terms
    int half = 0;             // input samples each side of a position
    std::vector<float> table; // [phase][2 * half]
};
}
