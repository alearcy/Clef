#pragma once
// D139: one network pass over a part, and what the decoders keep from it (Spec D139 › Analysis cache): the six
// probability maps averaged over every window and over every other window, the transcriber's three float16 states
// (hidden over every window; hidden and stem over every other) in memory-mapped files, the tuning, the retuned audio
// and the drum model's logits. Ported from dettato.transcriber.core.Transcriber.run (Apache-2.0, KobiMusic;
// modified: C++, states streamed to disk). Worker threads only.
#include "DettatoFrontEnd.h"
#include "DettatoNotes.h"
#include <atomic>
#include <functional>
#include <string>

namespace composer::dettato
{
class Runtime;

// [frames][88][368] float16 in a file, mapped read-write.
class StateFile
{
public:
    StateFile() = default;
    StateFile(const StateFile&) = delete;
    StateFile& operator= (const StateFile&) = delete;
    ~StateFile();
    bool create(const std::string& path, int frames); // zero-filled; false when the file cannot be made
    States view() const { return { frames, data }; }
    _Float16* at(int frame, int key) { return data + (static_cast<size_t>(frame) * 88 + static_cast<size_t>(key)) * stateWidth; }
    size_t bytes() const { return size; }
    void close();

private:
    std::string path;
    int frames = 0;
    _Float16* data = nullptr;
    size_t size = 0;
};

struct Analysis
{
    std::string folder;               // removed with the analysis
    double seconds = 0;               // of the audio as given
    Tuning tuning;
    Maps maps, subMaps;
    StateFile hidden, subHidden, subStem;
    std::vector<float> audio;         // the retuned 16 kHz audio (the grouper's input)
    bool drums = false;               // the drum model ran
    int drumFrames = 0;               // 50 per second
    std::vector<float> drumOnset, drumVelocity; // logits [frame][61]
    ~Analysis();
    size_t bytes() const;
};

// audio16k: the part's audio; audio44k: the same at 44.1 kHz when the drum model should run, else null; resample:
// band-limited resampling (from rate, to rate). Returns false when cancelled. Runtime failures throw.
bool analyse(Runtime&, const std::vector<float>& audio16k, const std::vector<float>* audio44k, const std::string& folder,
             const std::function<std::vector<float>(const std::vector<float>&, double, double)>& resample,
             const std::atomic<bool>& cancel, const std::function<void(float)>& progress, Analysis&);
}
