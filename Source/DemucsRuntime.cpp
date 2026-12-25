#include "DemucsRuntime.h"
#include "OnnxSession.h"
#include <Accelerate/Accelerate.h>
#include <stdexcept>

namespace composer::demucs
{
struct Runtime::Impl
{
    std::unique_ptr<Ort::Session> session;
    Spectrum spectrum;
    std::vector<float> spec = std::vector<float>(static_cast<size_t>(2 * sides) * bins * frames);
};

Runtime::Runtime(const std::string& model, int threads, const std::string& coreMLCache) : impl(std::make_unique<Impl>())
{
    try { impl->session = onnx::open(model, threads, true, coreMLCache); }
    catch (const Ort::Exception&) { impl->session = onnx::open(model, threads, false, {}); }
}

Runtime::~Runtime() = default;

void Runtime::run(const std::vector<float>& mix, std::vector<float>& stems)
{
    constexpr size_t samples = static_cast<size_t>(sides) * window;
    if (mix.size() != samples) throw std::runtime_error("a window of the wrong size");
    impl->spectrum.forward(mix.data(), impl->spec.data());
    const std::vector<int64_t> mixShape { 1, sides, window }, specShape { 1, 2 * sides, bins, frames };
    // ONNX Runtime takes inputs as mutable memory and only reads them.
    std::vector<Ort::Value> inputs;
    inputs.push_back(Ort::Value::CreateTensor<float>(onnx::cpu(), const_cast<float*>(mix.data()), mix.size(), mixShape.data(), mixShape.size()));
    inputs.push_back(Ort::Value::CreateTensor<float>(onnx::cpu(), impl->spec.data(), impl->spec.size(), specShape.data(), specShape.size()));
    const char* const in[] { "mix", "spec" };
    const char* const out[] { "freq", "time" };
    const auto outputs = impl->session->Run(Ort::RunOptions { nullptr }, in, inputs.data(), 2, out, 2);
    const auto* freq = outputs[0].GetTensorData<float>();
    const auto* time = outputs[1].GetTensorData<float>();
    if (outputs[0].GetTensorTypeAndShapeInfo().GetElementCount() != sourceCount * impl->spec.size()
        || outputs[1].GetTensorTypeAndShapeInfo().GetElementCount() != sourceCount * samples)
        throw std::runtime_error("the network's answer has the wrong size");
    stems.resize(sourceCount * samples);
    for (size_t source = 0; source < sourceCount; ++source)
        impl->spectrum.inverse(freq + source * impl->spec.size(), stems.data() + source * samples);
    vDSP_vadd(stems.data(), 1, time, 1, stems.data(), 1, stems.size());
}
}
