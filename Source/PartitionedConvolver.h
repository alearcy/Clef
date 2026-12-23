#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <tuple>
#include <vector>

// D141: stereo convolution without latency that costs the same in every block. JUCE's does the work of 512 samples (or of
// its whole tail partition) in one block: with a 10 s response at a 64-sample buffer that block took 88 % of its time.
//
// The first 64 taps are summed directly. The rest is cut into partitions of 64, 512 and 4096 samples, each multiplied in
// the frequency domain (overlap-save). A partition of 64 is computed at once. Those of 512 and 4096 begin two partitions
// into the response, so a result is due one whole partition after its input is complete: the work is done a slice at a
// time over those samples. Everything is allocated in the constructor; process() and reset() are for the audio thread.
namespace composer
{
class PartitionedConvolver
{
public:
    static constexpr int base = 64;

    // `response` at the session's rate. Two channels: left to left, right to right. Four: LL, LR, RL, RR.
    explicit PartitionedConvolver(const juce::AudioBuffer<float>& response)
        : paths(response.getNumChannels()), taps(juce::jmin(base, response.getNumSamples()))
    {
        jassert(paths == 2 || paths == 4);
        const int length = response.getNumSamples();
        for (int p = 0; p < paths; ++p) direct[index(p)].assign(response.getReadPointer(p), response.getReadPointer(p) + taps);
        int from = base;
        for (const auto& [size, until, spread] : { std::tuple { 64, 1024, false }, std::tuple { 512, 8192, true }, std::tuple { 4096, length, true } })
        {
            const int to = juce::jmin(until, length);
            if (to > from) levels.push_back(std::make_unique<Level>(response, size, from, to, spread));
            from = until;
        }
    }

    // Two channels, in place, any number of samples.
    void process(float* const* io, int numSamples) noexcept
    {
        for (int done = 0; done < numSamples;)
        {
            const int num = juce::jmin(numSamples - done, base - phase); // levels only ever meet a partition's end at a slice's end
            Slice out {};
            for (int c = 0; c < 2; ++c) std::copy_n(io[c] + done, num, history[index(c)].data() + base - 1);
            for (int p = 0; p < paths; ++p)
            {
                const auto* in = history[index(inputOf(p, paths))].data() + base - 1;
                auto* sum = out[index(outputOf(p, paths))].data();
                for (int t = 0; t < taps; ++t) juce::FloatVectorOperations::addWithMultiply(sum, in - t, direct[index(p)][index(t)], num);
            }
            for (auto& level : levels) level->process(io, done, out, num);
            for (int c = 0; c < 2; ++c)
            {
                auto& kept = history[index(c)];
                std::copy(kept.begin() + num, kept.begin() + num + base - 1, kept.begin());
                std::copy_n(out[index(c)].data(), num, io[c] + done);
            }
            phase = (phase + num) % base;
            done += num;
        }
    }

    // Forgets what was played.
    void reset() noexcept
    {
        phase = 0;
        for (auto& h : history) h.fill(0.0f);
        for (auto& level : levels) level->reset();
    }

private:
    using Slice = std::array<std::array<float, base>, 2>;
    static size_t index(int i) noexcept { return static_cast<size_t>(i); }
    static int inputOf(int path, int paths) noexcept { return paths == 4 ? path / 2 : path; }
    static int outputOf(int path, int paths) noexcept { return paths == 4 ? path % 2 : path; }

    class Level
    {
    public:
        Level(const juce::AudioBuffer<float>& source, int partition, int from, int to, bool spreadWork)
            : size(partition), bins(partition + 1), count((to - from + partition - 1) / partition), paths(source.getNumChannels()),
              total(4 * transformCost + count * paths), spread(spreadWork), fft(juce::roundToInt(std::log2(2 * partition)))
        {
            work.resize(index(4 * size));
            response.resize(index(paths * count) * spectrum());
            for (int p = 0; p < paths; ++p)
                for (int k = 0; k < count; ++k)
                {
                    const int at = from + k * size;
                    std::fill(work.begin(), work.end(), 0.0f);
                    std::copy_n(source.getReadPointer(p, at), juce::jmin(size, to - at), work.data());
                    transform(responseAt(p, k));
                }
            for (auto& i : inputs) i.assign(index(count) * spectrum(), 0.0f);
            for (auto* frames : { &frame, &pending }) for (auto& f : *frames) f.assign(index(2 * size), 0.0f);
            for (auto* results : { &ready, &next }) for (auto& r : *results) r.assign(index(size), 0.0f);
            for (auto& s : sum) s.assign(spectrum(), 0.0f);
            reset();
        }

        void process(float* const* io, int at, Slice& out, int num) noexcept
        {
            for (size_t c = 0; c < 2; ++c)
            {
                std::copy_n(io[c] + at, num, frame[c].data() + size + position);
                juce::FloatVectorOperations::add(out[c].data(), ready[c].data() + position, num);
            }
            position += num;
            if (spread) advance(static_cast<int>(static_cast<juce::int64>(total) * position / size));
            if (position < size) return;
            // A partition of input is complete: its products begin, and those of the one before are due.
            position = 0;
            if (spread) std::swap(ready, next);
            slot = (slot + 1) % count;
            filled = juce::jmin(filled + 1, count);
            step = done = 0;
            for (size_t c = 0; c < 2; ++c)
            {
                std::copy(frame[c].begin(), frame[c].end(), pending[c].begin());
                std::copy_n(frame[c].data() + size, size, frame[c].data());
                std::fill(sum[c].begin(), sum[c].end(), 0.0f);
            }
            if (spread) return;
            advance(total);
            std::swap(ready, next);
        }

        void reset() noexcept
        {
            position = slot = filled = 0;
            done = total; // no products under way
            for (auto* buffers : { &frame, &ready, &next })
                for (auto& b : *buffers) std::fill(b.begin(), b.end(), 0.0f);
        }

    private:
        static constexpr int transformCost = 12; // a transform takes about as long as this many products

        size_t spectrum() const noexcept { return index(2 * bins); } // real parts, then imaginary parts
        float* responseAt(int path, int k) noexcept { return response.data() + index(path * count + k) * spectrum(); }

        void transform(float* to) noexcept // `work` into `to`
        {
            fft.performRealOnlyForwardTransform(work.data(), true);
            for (int i = 0; i < bins; ++i)
            {
                to[i] = work[index(2 * i)];
                to[bins + i] = work[index(2 * i + 1)];
            }
        }

        // Works until `target` of `total` is done: the inputs' transforms, the products, the outputs' transforms.
        void advance(int target) noexcept
        {
            while (done < target)
            {
                if (step < 2)
                {
                    std::copy(pending[index(step)].begin(), pending[index(step)].end(), work.begin());
                    transform(inputs[index(step)].data() + index(slot) * spectrum());
                    done += transformCost;
                }
                else if (step < 2 + count * paths)
                {
                    multiply((step - 2) % paths, (step - 2) / paths);
                    ++done;
                }
                else
                {
                    finish(index(step - 2 - count * paths));
                    done += transformCost;
                }
                ++step;
            }
        }

        void multiply(int path, int k) noexcept
        {
            if (k >= filled) return; // nothing was played that long ago
            using Ops = juce::FloatVectorOperations;
            const auto* in = inputs[index(inputOf(path, paths))].data() + index(slot >= k ? slot - k : slot - k + count) * spectrum();
            const auto* h = responseAt(path, k);
            auto* out = sum[index(outputOf(path, paths))].data();
            Ops::addWithMultiply(out, in, h, bins);
            Ops::subtractWithMultiply(out, in + bins, h + bins, bins);
            Ops::addWithMultiply(out + bins, in, h + bins, bins);
            Ops::addWithMultiply(out + bins, in + bins, h, bins);
        }

        void finish(size_t channel) noexcept
        {
            const auto* from = sum[channel].data();
            for (int i = 0; i < bins; ++i)
            {
                work[index(2 * i)] = from[i];
                work[index(2 * i + 1)] = from[bins + i];
            }
            for (int i = 1; i < size; ++i) // the negative frequencies mirror the positive ones
            {
                work[index(2 * (2 * size - i))] = from[i];
                work[index(2 * (2 * size - i) + 1)] = -from[bins + i];
            }
            fft.performRealOnlyInverseTransform(work.data());
            std::copy_n(work.data() + size, size, next[channel].data());
        }

        const int size, bins, count, paths, total;
        const bool spread;
        const juce::dsp::FFT fft;
        std::vector<float> work, response;
        std::array<std::vector<float>, 2> inputs, frame, pending, ready, next, sum;
        int position = 0, slot = 0, filled = 0, step = 0, done = 0;
    };

    const int paths, taps;
    int phase = 0;
    std::array<std::vector<float>, 4> direct;
    std::array<std::array<float, 2 * base>, 2> history {};
    std::vector<std::unique_ptr<Level>> levels;
};
}
