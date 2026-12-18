# F16 — Remove DC bias from PCM quantization and dither

Extends [D80](D80-Render-Mixdown-Stems.md) and [F09](F09-Safe-Render-Replacement.md). [Evidence](../Evidence/F16-PCM-Dither.md).

## Scope and behaviour

Trace the complete float-to-integer conversion in RenderExport and the pinned format writers. Locate the bias before changing the quantizer. Apply centered rounding and optional triangular dither once at final word length. Avoid overflow at the signed endpoints. Preserve the existing seed, channel independence, gain staging, defaults and float path. Never compensate with a constant added to the mix.

Cover WAV, AIFF and FLAC 16/24-bit. Keep MP3 and float outside the PCM dither path.

## Cause and implementation

JUCE's `writeFromAudioSampleBuffer` rounds each float to a 32-bit word; its WAV and AIFF writers then shift that word to 16 or 24 bits, a floor that biased every sample by half a step (FLAC drops the same bits). `renderExport::finish` now quantizes 16 and 24-bit PCM itself: the gained float sample is scaled to steps of the output word (1.0 = 2^(bits−1)), TPDF dither (two uniform draws of one step, same seed and draw order as before) is added, the value is rounded to the nearest step (ties to even), clamped to the signed range (NaN becomes 0) and handed to the writer left-aligned in 32 bits, so the writer drops only zero bits. Float and MP3 keep JUCE's float path.

## Acceptance

Decode integer sample words independently. For at least one million silent samples per channel with fixed seeds, require absolute mean below 0.01 LSB and RMS within 0.02 LSB of 0.5 for round-to-nearest TPDF. Check distribution, interchannel correlation, very low tones, both rails and undithered digital silence. Preserve D80 null tests and bit-transparent unity float export.

`PcmQuantizationChecks.h` (run by ctest `RenderPlayback`) decodes WAV and AIFF words from their bytes and FLAC through libFLAC's integer read, and checks silence (2^20 samples per channel), distribution, correlation, a quarter-step tone, rounding, both rails and undithered silence for all six formats.
