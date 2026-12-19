# F16 — Remove DC bias from PCM quantization and dither

[Specification](../Specs/F16-PCM-Dither.md)

On 6b307a8 (2026-12-17) a silent right channel over 168,000 frames with dither had mean −0.49881 LSB and RMS 0.70626 at 16 bits, mean −0.49672 and RMS 0.70478 at 24 bits. The existing amplitude-only test passed.

## 2026-12-18 — Centred quantization at the output word length

Cause: JUCE rounds float to 32 bits, then `WriteHelper<Int16|Int24, Int32>` (WAV, AIFF) and the FLAC writer shift right, a floor of half a step. Fix in `renderExport::finish` (see the specification).

`ctest --test-dir build-ci-debug -R '^RenderPlayback$' -V`: pass. Silent stereo source, 1,048,576 frames, seed 7, TPDF, all of WAV/AIFF/FLAC at 16 and 24 bits (identical words across formats):

- channel 0: mean −0.00017 LSB, RMS 0.49972, shares of −1/0/+1 0.1249/0.7503/0.1248
- channel 1: mean 0.00005 LSB, RMS 0.49995, shares 0.1249/0.7501/0.1250
- interchannel |r| < 0.01; undithered silence all zero; a fixed seed repeats.
- 1 kHz tone of 0.25 step: amplitude within 0.01 step of 0.25 with dither, all zeros without.
- undithered rounding ±0.4/±0.6/1.4/−1.6/±100.5 steps exact; ±1.0 and ±1.5 clamp to the rails; dithered rails never wrap.
- D80 render, dither, MP3 and null checks: pass.

Listening (2026-12-20, composer, release build of main e12d57a): pass.
