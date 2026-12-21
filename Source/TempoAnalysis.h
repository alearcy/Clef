#pragma once
// D139: the tempo of a transcribed part as pure arithmetic (Spec D139 › Tempo): an onset-strength curve from the
// detected attacks and the transcribed note onsets, a local tempo per stretch of audio (autocorrelation with a prior
// centred on 100 BPM), dynamic-programming beat tracking, the downbeat for a given meter, and the three ways of
// turning the beats into a tempo map. Clef's own code; no beat model. Times are seconds, any thread.
#include <optional>
#include "Conductor.h"
#include <string>
#include <utility>
#include <vector>

namespace composer::tempoAnalysis
{
inline constexpr double frameRate = 100; // curve frames per second

// (seconds, weight): an attack or a note onset.
using Events = std::vector<std::pair<double, float>>;

// What the job finds in one part: its beats in the part's seconds and the first downbeat among them.
struct Beats
{
    std::vector<double> times;
    int downbeat = 0;      // index into times
    int beatsPerBar = 4;   // the meter used for the downbeat
    double strength = 0;   // attack weight per second: the tempo source is the strongest part
    bool operator==(const Beats&) const = default;
};

// Gaussian bumps (20 ms) at the events, at frameRate, `seconds` long.
std::vector<float> strengthCurve(const Events&, double seconds);
// The beat period in frames for each frame (a local tempo per 8 s stretch, smoothed by a Viterbi path), 60–180 BPM.
std::vector<double> localPeriods(const std::vector<float>& curve);
// Beat times (seconds) through the curve with the local periods.
std::vector<double> trackBeats(const std::vector<float>& curve, const std::vector<double>& periods);
// The index of the first downbeat: the bar phase whose beats carry most attacks and low notes.
int downbeat(const std::vector<double>& beats, int beatsPerBar, const std::vector<float>& curve, const std::vector<float>& low);
// All of it: attacks (peak-weighted), note onsets, low-register note onsets.
Beats analyse(const Events& attacks, const Events& notes, const Events& lowNotes, double seconds, int beatsPerBar);

enum class Mode { follow, constant, sections };

struct Fit
{
    // The tempo map from the first downbeat: beats in quarter notes from it, Tracktion curves (0 ramps, 1 holds).
    std::vector<conductor::Point> points;
    double offset = 0;          // seconds from the detected downbeat to the map's beat 0
    std::vector<double> grid;   // seconds from the map's beat 0 to each detected beat from the downbeat on
    double exactBpm = 0, bpm = 0, spread = 0; // the first section's fitted and written tempo; local tempo spread (±)
    bool rounded = false;
    std::string roundingNote;   // why the exact value was kept
    int sections = 1;
};
// beats: seconds from the first downbeat on (the first is 0). quarterPerBeat: 4 / the meter's denominator.
Fit fit(const std::vector<double>& beats, Mode, bool roundWhole, int beatsPerBar, double quarterPerBeat = 1.0);
// Seconds from beat 0 to `beat` of a map whose first point is at beat 0, as Tracktion plays it (a ramp in steps of a
// quarter beat, each at the straight line's tempo at its start).
double secondsAt(const std::vector<conductor::Point>&, double beat);
// "79.6 BPM, steady within ±1.8 BPM → 80 BPM, 4/4, downbeat at 0:00.42".
std::string summary(const Fit&, Mode, int numerator, int denominator, double downbeatSeconds);
}
