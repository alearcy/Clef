# F16 — Remove DC bias from PCM quantization and dither

[Specification](../Specs/F16-PCM-Dither.md)

On 6b307a8 (2026-12-17) a silent right channel over 168,000 frames with dither had mean −0.49881 LSB and RMS 0.70626 at 16 bits, mean −0.49672 and RMS 0.70478 at 24 bits. The existing amplitude-only test passed.
