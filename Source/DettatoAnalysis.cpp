// D139: the transcriber pass and the analysis cache. See DettatoAnalysis.h.
#include "DettatoAnalysis.h"
#include "DettatoRuntime.h"
#include <algorithm>
#include <cmath>
#include <fcntl.h>
#include <filesystem>
#include <sys/mman.h>
#include <unistd.h>

namespace composer::dettato
{
StateFile::~StateFile() { close(); }

bool StateFile::create(const std::string& file, int count)
{
    close();
    path = file;
    frames = count;
    size = static_cast<size_t>(std::max(count, 1)) * 88 * stateWidth * sizeof(_Float16);
    const auto fd = ::open(file.c_str(), O_RDWR | O_CREAT | O_TRUNC, 0600);
    if (fd < 0) return false;
    auto* mapped = ::ftruncate(fd, static_cast<off_t>(size)) == 0 ? ::mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0) : MAP_FAILED;
    ::close(fd);
    if (mapped == MAP_FAILED) { std::filesystem::remove(file); size = 0; return false; }
    data = static_cast<_Float16*>(mapped);
    return true;
}

void StateFile::close()
{
    if (data != nullptr) ::munmap(data, size);
    data = nullptr;
}

Analysis::~Analysis()
{
    hidden.close();
    subHidden.close();
    subStem.close();
    std::error_code ignored;
    if (!folder.empty()) std::filesystem::remove_all(folder, ignored);
}

size_t Analysis::bytes() const
{
    size_t total = hidden.bytes() + subHidden.bytes() + subStem.bytes() + audio.size() * sizeof(float);
    for (const auto* m : { &maps, &subMaps })
        for (const auto& head : m->heads) total += head.size() * sizeof(float);
    return total + (drumOnset.size() + drumVelocity.size()) * sizeof(float);
}

namespace
{
constexpr int windowSamples = 128000, windowFrames = 400, padSamples = windowSamples / 2;

// transcriber.core._Average: Hann-weighted sums of the six maps and of some states, divided once a frame is final.
struct Average
{
    Maps* maps = nullptr;
    std::vector<StateFile*> states; // hidden, then stem when present
    std::vector<float> weights;
    int finished = 0;               // frames before this are divided

    void start(Maps& target, int frames, std::vector<StateFile*> files)
    {
        maps = &target;
        maps->frames = frames;
        for (auto& head : maps->heads) head.assign(static_cast<size_t>(frames) * keys, 0.0f);
        weights.assign(static_cast<size_t>(frames), 0.0f);
        states = std::move(files);
    }

    void add(int a, int b, int g0, const std::vector<float>& taper, const std::vector<float>& probs, const Runtime::Window& w)
    {
        for (int h = 0; h < 6; ++h)
            for (int t = a; t < b; ++t)
            {
                const auto wt = taper[static_cast<size_t>(t - g0)];
                auto* row = &maps->heads[static_cast<size_t>(h)][static_cast<size_t>(t) * keys];
                const auto* p = &probs[(static_cast<size_t>(h) * windowFrames + static_cast<size_t>(t - g0)) * keys];
                for (int k = 0; k < keys; ++k) row[k] += p[k] * wt;
            }
        for (size_t s = 0; s < states.size(); ++s)
        {
            const auto& v = s == 0 ? w.hidden : w.stem;
            const auto lanes = s == 0 ? keys : transcriberLanes;
            for (int t = a; t < b; ++t)
            {
                const auto f = static_cast<size_t>(t - g0);
                const auto wt = taper[f];
                for (int k = 0; k < keys; ++k)
                {
                    auto* out = states[s]->at(t, k);
                    for (int c = 0; c < stateWidth; ++c)
                    {
                        // (v * wt).half(), then a float16 sum, as the Python accumulates
                        const auto x = static_cast<_Float16>(v[(static_cast<size_t>(c) * windowFrames + f) * static_cast<size_t>(lanes) + static_cast<size_t>(k)] * wt);
                        out[c] = static_cast<_Float16>(static_cast<float>(out[c]) + static_cast<float>(x));
                    }
                }
            }
        }
        for (int t = a; t < b; ++t) weights[static_cast<size_t>(t)] += taper[static_cast<size_t>(t - g0)];
    }

    // Divides the frames before `upto` (no later window reaches them).
    void finish(int upto)
    {
        upto = std::min(upto, maps->frames);
        for (int t = finished; t < upto; ++t)
        {
            const auto ws = std::max(weights[static_cast<size_t>(t)], 1e-6f);
            for (auto& head : maps->heads)
                for (int k = 0; k < keys; ++k) head[static_cast<size_t>(t) * keys + static_cast<size_t>(k)] /= ws;
            const auto half = static_cast<float>(static_cast<_Float16>(ws));
            for (auto* file : states)
                for (int k = 0; k < keys; ++k)
                {
                    auto* out = file->at(t, k);
                    for (int c = 0; c < stateWidth; ++c) out[c] = static_cast<_Float16>(static_cast<float>(out[c]) / half);
                }
        }
        finished = std::max(finished, upto);
    }
};
}

bool analyse(Runtime& runtime, const std::vector<float>& audio16k, const std::vector<float>* audio44k, const std::string& folder,
             const std::function<std::vector<float>(const std::vector<float>&, double, double)>& resample,
             const std::atomic<bool>& cancel, const std::function<void(float)>& progress, Analysis& out)
{
    out.folder = folder;
    out.seconds = static_cast<double>(audio16k.size()) / sampleRate;
    std::filesystem::create_directories(folder);
    out.tuning = estimateTuning(audio16k);
    out.audio = out.tuning.shift != 0 ? resample(audio16k, sampleRate, sampleRate / out.tuning.ratio) : audio16k;
    const auto& y = out.audio;
    const auto n = static_cast<long long>(y.size());

    // transcriber.core.Transcriber._layout with hop_frac 0.25 (and the sub-run at 0.5)
    const auto frames = static_cast<int>(std::ceil(static_cast<double>(n) / sampleRate / frameSeconds));
    constexpr long long step = windowSamples / 4, subStep = windowSamples / 2;
    const auto framePad = static_cast<int>(std::nearbyint(padSamples / static_cast<double>(sampleRate) / frameSeconds));
    std::vector<long long> starts;
    for (long long s0 = 0; s0 < n + padSamples; s0 += step) starts.push_back(s0);
    std::vector<float> taper(static_cast<size_t>(windowFrames));
    for (int i = 0; i < windowFrames; ++i) // np.hanning(Fw + 2)[1:-1]
        taper[static_cast<size_t>(i)] = static_cast<float>(0.5 - 0.5 * std::cos(2.0 * M_PI * (i + 1) / (windowFrames + 1)));

    if (!out.hidden.create(folder + "/hidden.f16", frames) || !out.subHidden.create(folder + "/sub-hidden.f16", frames)
        || !out.subStem.create(folder + "/sub-stem.f16", frames))
        throw std::runtime_error("The analysis could not be stored in " + folder + ".");
    Average all, sub;
    all.start(out.maps, frames, { &out.hidden });
    sub.start(out.subMaps, frames, { &out.subHidden, &out.subStem });

    const auto batch = runtime.transcriberBatch();
    const auto perWindow = static_cast<size_t>(channels) * 800 * bins;
    std::vector<float> spec(perWindow * static_cast<size_t>(batch)), window(windowSamples), probs(6u * windowFrames * keys);
    std::vector<Runtime::Window> outputs;
    const auto pieces = static_cast<float>(starts.size()) + (audio44k ? starts.size() * 0.15f + 1.0f : 0.0f);
    for (size_t first = 0; first < starts.size(); first += static_cast<size_t>(batch))
    {
        if (cancel.load()) return false;
        const auto count = std::min(starts.size() - first, static_cast<size_t>(batch));
        std::fill(spec.begin(), spec.end(), 0.0f);
        for (size_t b = 0; b < count; ++b)
        {
            const auto s0 = starts[first + b] - padSamples; // in the audio: the padded signal starts padSamples early
            for (long long i = 0; i < windowSamples; ++i)
            {
                const auto at = s0 + i;
                window[static_cast<size_t>(i)] = at >= 0 && at < n ? y[static_cast<size_t>(at)] : 0.0f;
            }
            const auto x = harmonicSpectrum(window.data(), windowSamples);
            std::copy(x.begin(), x.end(), spec.begin() + static_cast<std::ptrdiff_t>(perWindow * b));
        }
        runtime.transcribe(spec, outputs);
        for (size_t b = 0; b < count; ++b)
        {
            const auto s0 = starts[first + b];
            const auto g0 = static_cast<int>(std::nearbyint(static_cast<double>(s0) / sampleRate / frameSeconds)) - framePad;
            const auto a = std::max(0, g0), e = std::min(frames, g0 + windowFrames);
            if (e <= a) continue;
            const auto& logits = outputs[b].logits;
            for (size_t i = 0; i < probs.size(); ++i) probs[i] = 1.0f / (1.0f + std::exp(-logits[i]));
            all.finish(a);
            all.add(a, e, g0, taper, probs, outputs[b]);
            if (s0 % subStep == 0)
            {
                sub.finish(a);
                sub.add(a, e, g0, taper, probs, outputs[b]);
            }
        }
        if (progress) progress(static_cast<float>(first + count) / pieces);
    }
    all.finish(frames);
    sub.finish(frames);

    if (audio44k != nullptr)
    {
        if (cancel.load()) return false;
        int featureFrames = 0;
        const auto features = drumFeatures(*audio44k, audio16k, featureFrames);
        runtime.drums(features, featureFrames, out.drumOnset, out.drumVelocity, out.drumFrames);
        out.drums = true;
    }
    if (progress) progress(1.0f);
    return true;
}
}
