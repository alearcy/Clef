#pragma once
// D139: Dettato's five networks in ONNX Runtime 1.27 (MIT): the transcriber and the drum model on Core ML, the
// repairer and the grouper on the CPU provider (Spec D139 › Engine). Each session is created when first used.
// Worker threads only; one Runtime is used by one thread at a time. Failures throw std::runtime_error.
#include "DettatoGrouper.h"
#include <memory>
#include <string>

namespace composer::dettato
{
inline constexpr int transcriberFrames = 400;   // output frames of one 8 s window (20 ms)
inline constexpr int transcriberLanes = 96;     // the stem output's lanes (the first 88 are keys)

class Runtime
{
public:
    // folder: transcriber.onnx, repairer.onnx, grouper.onnx, drum_embed.onnx, drum_trunk.onnx, grouper_track_head.bin.
    // coreMLCache: where Core ML keeps its compiled models between runs (empty: compiled at every session).
    Runtime(std::string folder, int threads, std::string coreMLCache = {});
    ~Runtime();
    static bool complete(const std::string& folder); // every file is there

    // Windows the transcriber takes per call (fixed by the graph).
    int transcriberBatch();
    // spec: batch x [9][800][288] (unused windows zero). Per window: logits [6][400][88], hidden [368][400][88],
    // stem [368][400][96].
    struct Window
    {
        std::vector<float> logits, hidden, stem;
    };
    void transcribe(const std::vector<float>& spec, std::vector<Window>& out);
    RepairOutput repair(const RepairBatch&);
    // Up to groupBatch windows; the last call pads with copies of its last window.
    std::vector<GroupOutput> group(const std::vector<const GroupWindow*>&);
    // features [frame][160] at 100 fps -> onset and velocity logits [frame / 2][61] at 50 fps.
    void drums(const std::vector<float>& features, int frames, std::vector<float>& onset, std::vector<float>& velocity, int& outFrames);
    const std::vector<LinearLayer>& trackHead();

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
}
