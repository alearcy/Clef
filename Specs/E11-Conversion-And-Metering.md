# E11 — Validate sample-rate conversion, LUFS and true peak

Extends [D80](D80-Render-Mixdown-Stems.md), [D75](D75-Audio-Stretch-Algorithms.md) and [F16](F16-PCM-Dither.md).

## Scope and behaviour

Characterize the exact paths used by imported audio, playback and export. Distinguish a render at a new engine rate from a conversion of existing PCM. Cover 44.1, 48, 88.2 and 96 kHz in both directions. Use independent impulse, swept sine, high-frequency, multitone, silence and stereo reference signals. Measure passband ripple, alias images, stopband rejection, delay, frame count and channel coherence.

Cross-check integrated loudness, gating, sample and intersample peaks, short files and long silence using independent reference vectors or a second validated meter. Check peak and LUFS modes, common gain and per-file gain, including a target constrained by the true-peak ceiling.

## Acceptance

Publish reproducible inputs, meter and tool versions, numeric results and tolerances in evidence. Measure delivered files. Require D80 accuracy of 0.1 LU or dB where the target is reachable, no unexplained channel skew or length drift, and no ceiling violation outside measurement tolerance. Set SRC limits from the reference and intended quality before judging results. Isolate any confirmed defect with a failing fixture.
