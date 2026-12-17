# F16 — Remove DC bias from PCM quantization and dither

Extends [D80](D80-Render-Mixdown-Stems.md) and [F09](F09-Safe-Render-Replacement.md). [Evidence](../Evidence/F16-PCM-Dither.md).

## Scope and behaviour

Trace the complete float-to-integer conversion in RenderExport and the pinned format writers. Locate the bias before changing the quantizer. Apply centered rounding and optional triangular dither once at final word length. Avoid overflow at the signed endpoints. Preserve the existing seed, channel independence, gain staging, defaults and float path. Never compensate with a constant added to the mix.

Cover WAV, AIFF and FLAC 16/24-bit. Keep MP3 and float outside the PCM dither path.

## Acceptance

Decode integer sample words independently. For at least one million silent samples per channel with fixed seeds, require absolute mean below 0.01 LSB and RMS within 0.02 LSB of 0.5 for round-to-nearest TPDF. Check distribution, interchannel correlation, very low tones, both rails and undithered digital silence. Preserve D80 null tests and bit-transparent unity float export.
