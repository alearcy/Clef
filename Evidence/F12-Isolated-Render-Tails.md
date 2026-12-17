# F12 — Tail reproduction

[Specification](../Specs/F12-Isolated-Render-Tails.md)

On 6b307a8 (2026-12-17) the first marker ended at 3.0 s and an unrelated 880 Hz clip started at 3.1 s. The first 48 kHz WAV with a 0.5 s tail had 168,000 frames. Its left channel was silent at 3.01–3.09 s and contained the second tone at amplitude 0.600 at 3.2–3.4 s. No decay effect was used.
