#pragma once
// D139: Dettato's grouper around its network, ported from Dettato 2.0.1 (Apache-2.0, KobiMusic; modified: C++):
// the per-note features from the transcriber's pass, the 24 s windows, the averaging of the network's predictions and
// the "cluster, then name" decode into instrument tracks (scipy's average linkage and assignment reproduced).
#include "DettatoNotes.h"
#include <string>

namespace composer::dettato
{
inline constexpr int instrumentCount = 73;
inline constexpr int groupBatch = 4;          // windows per network call (grouper.onnx takes four)
inline constexpr int maxGroupNotes = 768;
inline constexpr double groupWindow = 24.0, groupHop = 12.0, groupPadBefore = 0.5, groupPadAfter = 1.0;
inline constexpr int groupWindowSamples = 408000; // (0.5 + 24 + 1) s at 16 kHz

struct Instrument
{
    const char* name;  // Dettato's name, e.g. "string_ensemble"
    int program;       // the General MIDI program a track of it is written with (0-based)
};
const Instrument& instrument(int index);

// Per-note inputs: meta [note][12] (onset, offset, pitch, voice slot and eight probabilities) and the three
// transcriber taps [note][3][368], quantised to int8 steps and scaled back to float16 as the Python feeds them.
struct NoteFeatures
{
    std::vector<float> meta;
    std::vector<_Float16> taps;
    size_t count() const { return meta.size() / 12; }
};
// pipeline.MIN_END_S + grouper.core.assign_slots + gather. notes: the repaired notes; subMaps / subHidden / subStem:
// the transcriber's average over every other window. The features are sorted by (onset, pitch).
NoteFeatures noteFeatures(const std::vector<Note>& notes, const Maps& subMaps, const States& subHidden, const States& subStem,
                          const Thresholds&);

// One window of the network's inputs before batching.
struct GroupWindow
{
    double start = 0;
    std::vector<int> notes;      // indices into the features
    std::vector<float> audio;    // groupWindowSamples
    std::vector<float> meta;     // [max(n, 4)][12], times relative to the window (fewer than 4 notes: repeated)
    std::vector<_Float16> taps;  // [max(n, 4)][3][368]
    size_t rows() const { return meta.size() / 12; }
};
// grouper.core.song_windows + _Song.window; audio16k: the (retuned) recording.
std::vector<GroupWindow> groupWindows(const NoteFeatures&, const std::vector<float>& audio16k);

// The network's outputs for one window, per note: instrument logits [n][73], track embedding [n][32] (unit),
// note state [n][176].
struct GroupOutput
{
    std::vector<float> logits, embedding, state;
};

struct TrackNote
{
    double onset = 0, offset = 0;
    int pitch = 0, velocity = 0;
};
struct Track
{
    int instrument = 0;
    std::vector<TrackNote> notes; // sorted by onset
};
// grouper.core.Grouper.predict (the averaging) + decode.decode + Grouper._tracks: the tracks, the largest first, on
// the original time axis (times x ratio, the retune ratio). trackHead: the network's track head, linear layers as
// (weights [out][in], bias [out]). smallestTrack: decode.min_notes (30).
struct LinearLayer
{
    int out = 0, in = 0;
    std::vector<double> weights, bias;
};
std::vector<Track> groupTracks(const NoteFeatures&, const std::vector<GroupWindow>&, const std::vector<GroupOutput>&,
                               const std::vector<LinearLayer>& trackHead, double ratio, int smallestTrack = 30);
}
