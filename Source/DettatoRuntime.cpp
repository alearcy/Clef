// D139: Dettato's networks in ONNX Runtime. See DettatoRuntime.h.
#include "DettatoRuntime.h"
#include "DettatoFrontEnd.h"
#include <onnxruntime_cxx_api.h>
#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <unordered_map>

namespace composer::dettato
{
namespace
{
const char* const graphs[] = { "transcriber.onnx", "repairer.onnx", "grouper.onnx", "drum_embed.onnx", "drum_trunk.onnx" };
constexpr const char* headFile = "grouper_track_head.bin";
constexpr int drumChunk = 8000, drumMargin = 200; // input frames per drum-embedding run, and the context on each side

Ort::Env& environment()
{
    static Ort::Env env(ORT_LOGGING_LEVEL_ERROR, "Clef");
    return env;
}

Ort::MemoryInfo& cpu()
{
    static auto info = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
    return info;
}

template <typename T>
Ort::Value tensor(std::vector<T>& data, std::vector<int64_t> shape)
{
    return Ort::Value::CreateTensor<T>(cpu(), data.data(), data.size(), shape.data(), shape.size());
}

template <typename T>
std::vector<T> copyOut(const Ort::Value& value)
{
    const auto count = value.GetTensorTypeAndShapeInfo().GetElementCount();
    const auto* data = value.GetTensorData<T>();
    return std::vector<T>(data, data + count);
}
}

struct Runtime::Impl
{
    std::string folder, cache;
    int threads = 1;
    std::unordered_map<std::string, std::unique_ptr<Ort::Session>> sessions;
    std::vector<LinearLayer> head;

    Ort::Session& session(const char* name, bool coreML)
    {
        auto& slot = sessions[name];
        if (slot) return *slot;
        Ort::SessionOptions options;
        options.SetIntraOpNumThreads(threads);
        options.SetInterOpNumThreads(1);
        options.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
        if (coreML)
        {
            std::unordered_map<std::string, std::string> provider { { "ModelFormat", "MLProgram" }, { "MLComputeUnits", "ALL" } };
            if (!cache.empty()) provider["ModelCacheDirectory"] = cache;
            options.AppendExecutionProvider("CoreML", provider);
        }
        slot = std::make_unique<Ort::Session>(environment(), (folder + "/" + name).c_str(), options);
        return *slot;
    }

    static std::vector<Ort::Value> run(Ort::Session& s, const std::vector<const char*>& in, std::vector<Ort::Value>& values,
                                       const std::vector<const char*>& out)
    {
        return s.Run(Ort::RunOptions { nullptr }, in.data(), values.data(), values.size(), out.data(), out.size());
    }
};

Runtime::Runtime(std::string folder, int threads, std::string coreMLCache) : impl(std::make_unique<Impl>())
{
    impl->folder = std::move(folder);
    impl->cache = std::move(coreMLCache);
    impl->threads = std::max(1, threads);
}

Runtime::~Runtime() = default;

bool Runtime::complete(const std::string& folder)
{
    for (const auto* name : graphs)
        if (!std::ifstream(folder + "/" + name).good()) return false;
    return std::ifstream(folder + "/" + headFile).good();
}

int Runtime::transcriberBatch()
{
    const auto shape = impl->session("transcriber.onnx", true).GetInputTypeInfo(0).GetTensorTypeAndShapeInfo().GetShape();
    return shape.empty() || shape[0] <= 0 ? 1 : static_cast<int>(shape[0]);
}

void Runtime::transcribe(const std::vector<float>& spec, std::vector<Window>& out)
{
    auto& s = impl->session("transcriber.onnx", true);
    const auto batch = transcriberBatch();
    const auto perWindow = static_cast<size_t>(channels) * 800 * bins;
    if (spec.size() != perWindow * static_cast<size_t>(batch)) throw std::runtime_error("transcriber input of the wrong size");
    auto input = spec;
    std::vector<Ort::Value> values;
    values.push_back(tensor(input, { batch, channels, 800, bins }));
    const auto outputs = Impl::run(s, { "spec" }, values, { "logits", "hidden", "stem" });
    out.resize(static_cast<size_t>(batch));
    const size_t sizes[3] = { 6u * transcriberFrames * keys, static_cast<size_t>(stateWidth) * transcriberFrames * keys,
                              static_cast<size_t>(stateWidth) * transcriberFrames * transcriberLanes };
    for (int b = 0; b < batch; ++b)
    {
        auto& window = out[static_cast<size_t>(b)];
        const std::array<std::vector<float>*, 3> targets { &window.logits, &window.hidden, &window.stem };
        for (size_t k = 0; k < 3; ++k)
        {
            const auto* data = outputs[k].GetTensorData<float>() + sizes[k] * static_cast<size_t>(b);
            targets[k]->assign(data, data + sizes[k]);
        }
    }
}

RepairOutput Runtime::repair(const RepairBatch& b)
{
    auto& s = impl->session("repairer.onnx", false);
    const int64_t n = b.count;
    auto instrument = b.instrument, pitch = b.pitch, velocity = b.velocity;
    auto onset = b.onset, duration = b.duration, evidence = b.evidence, context = b.context, grid = b.grid;
    std::vector<uint8_t> maskBytes(b.mask.begin(), b.mask.end());
    std::vector<Ort::Value> values;
    values.push_back(tensor(instrument, { 1, n }));
    values.push_back(tensor(pitch, { 1, n }));
    values.push_back(tensor(velocity, { 1, n }));
    values.push_back(tensor(onset, { 1, n }));
    values.push_back(tensor(duration, { 1, n }));
    std::vector<int64_t> maskShape { 1, n };
    values.push_back(Ort::Value::CreateTensor(cpu(), maskBytes.data(), maskBytes.size(), maskShape.data(), maskShape.size(),
                                              ONNX_TENSOR_ELEMENT_DATA_TYPE_BOOL));
    values.push_back(tensor(evidence, { 1, n, evidenceWidth }));
    values.push_back(tensor(context, { 1, n, contextWidth }));
    values.push_back(tensor(grid, { 1, n, gridWidth }));
    const auto outputs = Impl::run(s, { "inst", "pitch", "vel", "on", "dur", "mask", "ev", "ctx", "grid" }, values,
                                   { "keep", "don", "dur_ratio", "ins" });
    return { copyOut<float>(outputs[0]), copyOut<float>(outputs[1]), copyOut<float>(outputs[2]), copyOut<float>(outputs[3]) };
}

std::vector<GroupOutput> Runtime::group(const std::vector<const GroupWindow*>& windows)
{
    if (windows.empty() || windows.size() > groupBatch) throw std::runtime_error("grouper batch of the wrong size");
    auto& s = impl->session("grouper.onnx", false);
    constexpr int frames = groupWindowSamples / hop;
    size_t most = 8;
    for (const auto* w : windows) most = std::max(most, w->rows());
    const auto N = std::min<size_t>(maxGroupNotes, (most + 63) / 64 * 64);
    std::vector<float> X(static_cast<size_t>(groupBatch) * channels * frames * bins), P(static_cast<size_t>(groupBatch) * extendedBins * frames);
    std::vector<float> notes(static_cast<size_t>(groupBatch) * N * 12);
    std::vector<uint8_t> mask(static_cast<size_t>(groupBatch) * N);
    std::vector<_Float16> feat(static_cast<size_t>(groupBatch) * N * 3 * stateWidth);
    std::vector<float> x, p;
    for (int b = 0; b < groupBatch; ++b)
    {
        const auto& w = *windows[std::min<size_t>(static_cast<size_t>(b), windows.size() - 1)];
        grouperFront(w.audio.data(), groupWindowSamples, x, p);
        std::copy(x.begin(), x.end(), X.begin() + static_cast<std::ptrdiff_t>(x.size()) * b);
        std::copy(p.begin(), p.end(), P.begin() + static_cast<std::ptrdiff_t>(p.size()) * b);
        const auto rows = std::min(N, w.rows());
        for (size_t r = 0; r < N; ++r)
        {
            auto* row = &notes[(static_cast<size_t>(b) * N + r) * 12];
            if (r < rows) std::copy_n(&w.meta[r * 12], 12, row);
            else row[2] = 60.0f;
            mask[static_cast<size_t>(b) * N + r] = r < rows;
        }
        std::copy_n(w.taps.begin(), rows * 3 * stateWidth, feat.begin() + static_cast<std::ptrdiff_t>(static_cast<size_t>(b) * N * 3 * stateWidth));
    }
    const auto n = static_cast<int64_t>(N);
    std::vector<Ort::Value> values;
    values.push_back(tensor(X, { groupBatch, channels, frames, bins }));
    values.push_back(tensor(P, { groupBatch, extendedBins, frames }));
    values.push_back(tensor(notes, { groupBatch, n, 12 }));
    std::vector<int64_t> maskShape { groupBatch, n }, featShape { groupBatch, n, 3, stateWidth };
    values.push_back(Ort::Value::CreateTensor(cpu(), mask.data(), mask.size(), maskShape.data(), maskShape.size(),
                                              ONNX_TENSOR_ELEMENT_DATA_TYPE_BOOL));
    values.push_back(Ort::Value::CreateTensor(cpu(), feat.data(), feat.size() * sizeof(_Float16), featShape.data(), featShape.size(),
                                              ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT16));
    const auto outputs = Impl::run(s, { "X", "P", "notes", "mask", "feat" }, values, { "inst", "emb", "h" });
    std::vector<GroupOutput> result;
    for (size_t b = 0; b < windows.size(); ++b)
    {
        const auto m = windows[b]->notes.size();
        GroupOutput o;
        const auto take = [&](const Ort::Value& v, int width, std::vector<float>& target)
        {
            const auto* data = v.GetTensorData<float>() + b * N * static_cast<size_t>(width);
            target.assign(data, data + m * static_cast<size_t>(width));
        };
        take(outputs[0], instrumentCount, o.logits);
        take(outputs[1], 32, o.embedding);
        take(outputs[2], 176, o.state);
        result.push_back(std::move(o));
    }
    return result;
}

void Runtime::drums(const std::vector<float>& features, int frames, std::vector<float>& onset, std::vector<float>& velocity, int& outFrames)
{
    frames = frames / 2 * 2;
    outFrames = frames / 2;
    onset.clear();
    velocity.clear();
    if (frames < 2) { outFrames = 0; return; }
    auto& embed = impl->session("drum_embed.onnx", true);
    std::vector<float> c;
    int width = 0;
    for (int start = 0; start < frames; start += drumChunk)
    {
        const auto lo = std::max(0, start - drumMargin), hi = std::min(frames, start + drumChunk + drumMargin);
        std::vector<float> x(features.begin() + static_cast<std::ptrdiff_t>(lo) * 160, features.begin() + static_cast<std::ptrdiff_t>(hi) * 160);
        std::vector<Ort::Value> values;
        values.push_back(tensor(x, { 1, hi - lo, 160 }));
        const auto out = Impl::run(embed, { "x" }, values, { "c" });
        const auto shape = out[0].GetTensorTypeAndShapeInfo().GetShape();
        width = static_cast<int>(shape[2]);
        const auto* data = out[0].GetTensorData<float>();
        const auto first = (start - lo) / 2, last = (std::min(frames, start + drumChunk) - lo) / 2;
        c.insert(c.end(), data + static_cast<std::ptrdiff_t>(first) * width, data + static_cast<std::ptrdiff_t>(last) * width);
    }
    auto& trunk = impl->session("drum_trunk.onnx", true);
    std::vector<Ort::Value> values;
    values.push_back(tensor(c, { 1, outFrames, width }));
    const auto out = Impl::run(trunk, { "c" }, values, { "onset", "velocity" });
    onset = copyOut<float>(out[0]);
    velocity = copyOut<float>(out[1]);
}

const std::vector<LinearLayer>& Runtime::trackHead()
{
    if (!impl->head.empty()) return impl->head;
    std::ifstream in(impl->folder + "/" + headFile, std::ios::binary);
    char magic[4] {};
    uint32_t count = 0;
    in.read(magic, 4);
    in.read(reinterpret_cast<char*>(&count), 4);
    if (!in || std::memcmp(magic, "DTH1", 4) != 0 || count == 0 || count > 8) throw std::runtime_error("unreadable grouper track head");
    std::vector<LinearLayer> layers;
    for (uint32_t i = 0; i < count; ++i)
    {
        uint32_t dims[2] {};
        in.read(reinterpret_cast<char*>(dims), 8);
        LinearLayer layer { static_cast<int>(dims[0]), static_cast<int>(dims[1]), {}, {} };
        std::vector<float> w(static_cast<size_t>(dims[0]) * dims[1]), b(dims[0]);
        in.read(reinterpret_cast<char*>(w.data()), static_cast<std::streamsize>(w.size() * 4));
        in.read(reinterpret_cast<char*>(b.data()), static_cast<std::streamsize>(b.size() * 4));
        if (!in) throw std::runtime_error("unreadable grouper track head");
        layer.weights.assign(w.begin(), w.end());
        layer.bias.assign(b.begin(), b.end());
        layers.push_back(std::move(layer));
    }
    impl->head = std::move(layers);
    return impl->head;
}
}
