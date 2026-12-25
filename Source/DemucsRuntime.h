#pragma once
// D146: Demucs's six-stem network in ONNX Runtime, on Core ML with the CPU as the fallback. Worker threads only, one
// at a time. Failures throw std::runtime_error.
#include "Demucs.h"
#include <string>

namespace composer::demucs
{
inline constexpr const char* modelFile = "htdemucs_6s.onnx"; // exported by Tools/demucs/export.py

class Runtime
{
public:
    // The first session on a Mac compiles the network, which takes seconds; coreMLCache keeps the result.
    Runtime(const std::string& model, int threads, const std::string& coreMLCache);
    ~Runtime();
    void run(const std::vector<float>& mix, std::vector<float>& stems); // a Model
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
}
