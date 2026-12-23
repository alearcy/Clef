# E11 — Validate sample-rate conversion, LUFS and true peak

Extends [D80](D80-Render-Mixdown-Stems.md), [D75](D75-Audio-Stretch-Algorithms.md) and [F16](F16-PCM-Dither.md). [Evidence](../Evidence/E11-Conversion-And-Metering.md).

## Scope and behaviour

Characterize the exact paths used by imported audio, playback and export. Distinguish a render at a new engine rate from a conversion of existing PCM. Cover 44.1, 48, 88.2 and 96 kHz in both directions. Use independent impulse, swept sine, high-frequency, multitone, silence and stereo reference signals. Measure passband ripple, alias images, stopband rejection, delay, frame count and channel coherence.

Cross-check integrated loudness, gating, sample and intersample peaks, short files and long silence using independent reference vectors or a second validated meter. Check peak and LUFS modes, common gain and per-file gain, including a target constrained by the true-peak ceiling.

## Acceptance

Publish reproducible inputs, meter and tool versions, numeric results and tolerances in evidence. Measure delivered files. Require D80 accuracy of 0.1 LU or dB where the target is reachable, no unexplained channel skew or length drift, and no ceiling violation outside measurement tolerance. Set SRC limits from the reference and intended quality before judging results. Isolate any confirmed defect with a failing fixture.

## Paths

- Rendering at another rate renders the graph at that rate: instruments and effects run at the new rate; nothing already in PCM is converted except audio parts.
- An audio part whose file has another rate than the graph is converted in real time, in playback and in renders alike, by Tracktion's `WaveNodeRealTime` at libsamplerate sinc best quality, whatever the part's `resamplingQuality` (Clef does not expose it). A part at the graph's rate, or one that needs a time-stretched proxy, keeps its path (`WaveNode`, or the proxy). The choice is patched into the generated `EditNodeBuilder` TU (`cmake/TracktionMidiSafety.cmake`). Import converts the file's format only, never its rate. A converted part that is neither stretched, transposed nor warped does not go through a time stretcher, whatever algorithm is chosen for it: at 1:1 it returns the same sound but costs a whole block's time at the start of the part and at every jump.
- Measuring: `renderExport::measure` runs Tracktion's `LoudnessMeter` (BS.1770 K-weighting and gating, sample peak, 4x oversampled true peak) on the rendered float file; gains are applied to the delivered file from those readings.

## Defect found and fixed

Tracktion's proxy path (`WaveNode`), which plain parts took by default, recomputed its 4-point Lagrange ratio every block from rounded file positions (e.g. 470 or 471 source frames per 512), so the conversion jittered at block rate, and it had no anti-alias filter. Measured on the rendered output: in-band error up to the tone's own level at 20 kHz (−31 dB at 1 kHz for 44.1 → 48 kHz), a tone above the target Nyquist kept at 0 dB when downsampling, and the part's `resamplingQuality` ignored. `Tests/ConversionMeteringChecks.h` (`TransportTests --conversion`, ctest `ConversionMetering`) failed on it and passes with the fix. The cost is about 2.5% of one core per stereo part being converted (Debug build), nothing for parts at the graph's rate.

## Limits (set before measuring)

Conversion of an audio part between 44.1, 48, 88.2 and 96 kHz, both directions, measured on the rendered float output:

- passband 20 Hz–20 kHz: gain within ±0.1 dB;
- tones up to 20 kHz: everything other than the tone (aliases, images, interpolation error) at least 90 dB below it — the noise floor of a 16-bit delivery;
- downsampling: a tone between 22.5 kHz and the source Nyquist attenuated by at least 90 dB;
- an impulse lands within one sample of its position, the same on both channels; identical channels stay identical; a part's converted length within one sample of its length times the rate ratio.

Metering, against analytic references (EBU Tech 3341 and 3342 style signals synthesised in the test): integrated loudness within 0.1 LU; sample peak within 0.01 dB; true peak within −0.4/+0.2 dB of the analytic intersample peak; silence and files shorter than one 400 ms gating block report the silence floor and are left at their level by normalisation.
