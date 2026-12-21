#pragma once
// D139: Dettato's note decoders, ported from Dettato 2.0.1 (Apache-2.0, KobiMusic; modified: C++): the transcriber's
// peak picking, the repairer's inputs and edits, the drum-kit decode. No learned weights here: the networks run in
// DettatoBackend. Each function matches its Python original (Tests/DettatoChecks.h).
#include <array>
#include <cstdint>
#include <vector>

namespace composer::dettato
{
inline constexpr double frameSeconds = 0.02; // the transcriber's output frames
inline constexpr int stateWidth = 368;       // the transcriber's hidden-state and stem channels

// The six probability maps of the transcriber, each [frame][key].
struct Maps
{
    int frames = 0;
    std::array<std::vector<float>, 6> heads; // onset, frame, offset, onset2, frame2, offset2
    const float* head(int i) const { return heads[static_cast<size_t>(i)].data(); }
};

// One of the transcriber's internal states, [frame][key][stateWidth] float16 (in memory or memory-mapped).
struct States
{
    int frames = 0;
    const _Float16* data = nullptr;
    const _Float16* at(int frame, int key) const { return data + (static_cast<size_t>(frame) * 88 + static_cast<size_t>(key)) * stateWidth; }
};

struct Thresholds
{
    double onset = 0.25, offset = 0.3, frame = 0.4, secondVoice = 0.3; // secondVoice <= 0: one voice per key
    int lowFrames = 2, suppression = 3;
    double minDuration = 0.02;
    int offsetStart = 2;
};

struct RawNote
{
    double onset = 0, offset = 0; // seconds
    int pitch = 0;
    float confidence = 0;         // the voice's onset probability at the onset frame
    int slot = 1;                 // voice 1 or 2
};

// transcriber.Transcriber.notes: both voices, sorted by (onset, offset, pitch).
std::vector<RawNote> decodeNotes(const Maps&, const Thresholds&);

// evidence.features.evidence_from_run: 769 numbers per note, row-aligned with `notes`.
inline constexpr int evidenceWidth = 769;
std::vector<float> evidence(const Maps&, const States& hidden, const std::vector<RawNote>& notes);

// ---------------------------------------------------------------------------------------------------- repairer
inline constexpr double repairWindow = 8.0;
inline constexpr int contextWidth = 8, gridWidth = 28;
inline constexpr int onsetBins = 201, ratioBins = 161, insertWidth = 1 + 49 + 401 + 128, insertSlots = 2;

struct RepairNote
{
    int pitch = 0, velocity = 0;
    float onset = 0, offset = 0;
};
// evidence.repair.input_notes: sorted by (onset, pitch), with the sort order (index into the decoded notes).
std::vector<RepairNote> repairInputs(const std::vector<RawNote>&, std::vector<int>& order);

// One window's network inputs (B = 1, n notes). Everything is [note] or [note][width].
struct RepairBatch
{
    double start = 0;
    int first = 0, count = 0;  // the window's notes in the sorted input
    std::vector<int64_t> instrument, pitch, velocity;
    std::vector<float> onset, duration, evidence, context, grid;
    std::vector<uint8_t> mask;
};
// The windows the repairer runs (windows with no note or more than 4096 pass through unchanged).
std::vector<RepairBatch> repairBatches(const std::vector<RepairNote>&, const std::vector<float>& sortedEvidence);

// The network's outputs for one window: keep [n], onset logits [n][201], ratio logits [n][161], insertions [n][2][579].
struct RepairOutput
{
    std::vector<float> keep, onset, ratio, insert;
};
// Per input note P(keep) and its corrected times (NaN: passed through), plus the insertion proposals.
struct RepairEdits
{
    std::vector<double> keep, onset, offset;
    struct Insert { double onset, offset; int pitch; double score; };
    std::vector<Insert> inserts;
};
RepairEdits repairEdits(const std::vector<RepairNote>&, const std::vector<RepairBatch>&, const std::vector<RepairOutput>&);

struct Note
{
    double onset = 0, offset = 0;
    int pitch = 0;
    double score = 1;
    bool inserted = false;
};
// evidence.repair.EvidenceRepairer.apply: the repaired notes, sorted by onset and pitch.
std::vector<Note> applyRepairs(const std::vector<RepairNote>&, const RepairEdits&, double keepThreshold, double insertThreshold);

// ---------------------------------------------------------------------------------------------------- drums
inline constexpr int drumKeys = 61; // GM keys 27 ... 87
struct DrumHit
{
    double onset = 0;
    int key = 0;
    double velocity = 0; // 0.05 ... 1
};
// drums.infer: onset and velocity logits [frame][61] at 50 fps -> hits, `gap` frames apart per key at least (3).
std::vector<DrumHit> decodeDrums(const std::vector<float>& onsetLogits, const std::vector<float>& velocityLogits, int frames,
                                 double threshold, int gap = 3);
}
