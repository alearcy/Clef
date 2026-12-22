#pragma once
// D139: the audio front ends of the Dettato networks, ported from Dettato 2.0.1 (Apache-2.0, KobiMusic; modified:
// C++ with Accelerate instead of PyTorch). Every function matches its Python original within float rounding
// (Tests/DettatoChecks.h compares them with reference values written by Tools/dettato/make_fixtures.py).
#include <vector>

namespace composer::dettato
{
inline constexpr int sampleRate = 16000;  // the transcriber's, the repairer's and the grouper's audio
inline constexpr int hop = 160;           // 10 ms spectrogram frames
inline constexpr int bins = 288;          // 3 per semitone from A0 (27.5 Hz)
inline constexpr int channels = 9;        // harmonics 0.5, 1, 2 ... 7 of the 2048-point spectrum, then the 512-point one
inline constexpr int extendedBins = 425;  // the 2048-point log-frequency axis before the harmonic shifts
inline constexpr int keys = 88;
inline constexpr int lowestPitch = 21;

// transcriber.frontend.HCQT on one window of n samples: log power, [channel][frame][bin], frames = n / hop.
std::vector<float> harmonicSpectrum(const float* audio, int n);

// grouper.front.Front on one window: X = the spectrum above through PCEN and a per-channel standardisation
// ([channel][frame][bin]), P = linear power on the extended axis ([bin][frame], extendedBins rows).
void grouperFront(const float* audio, int n, std::vector<float>& X, std::vector<float>& P);

// drums.features without the orchestral bands: [frame][160] (128 mel bands 20 Hz–7.8 kHz from the 16 kHz audio, 32
// from 7.8–20 kHz from the 44.1 kHz audio), 100 frames per second. Both arguments are the same mono recording.
std::vector<float> drumFeatures(const std::vector<float>& audio44k, const std::vector<float>& audio16k, int& frames);

// grouper.retune: the recording's offset from A440 and, when it is clearly off, the playback ratio that fixes it.
struct Tuning
{
    double cents = 0, strength = 0, shift = 0, ratio = 1;
};
Tuning estimateTuning(const std::vector<float>& audio16k);
}
