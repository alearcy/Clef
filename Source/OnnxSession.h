#pragma once
// D139, D146: the ONNX Runtime pieces Clef's network runtimes share. Included only by them.
#include <onnxruntime_cxx_api.h>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace composer::onnx
{
inline Ort::Env& environment()
{
    static Ort::Env env(ORT_LOGGING_LEVEL_ERROR, "Clef");
    return env;
}

inline Ort::MemoryInfo& cpu()
{
    static auto info = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
    return info;
}

template <typename T>
Ort::Value tensor(std::vector<T>& data, std::vector<int64_t> shape)
{
    return Ort::Value::CreateTensor<T>(cpu(), data.data(), data.size(), shape.data(), shape.size());
}

// cache: where Core ML keeps its compiled models between runs (empty: compiled at every session).
inline std::unique_ptr<Ort::Session> open(const std::string& model, int threads, bool coreML, const std::string& cache)
{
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
    return std::make_unique<Ort::Session>(environment(), model.c_str(), options);
}
}
