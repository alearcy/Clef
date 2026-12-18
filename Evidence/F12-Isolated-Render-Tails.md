# F12 — Tail reproduction

[Specification](../Specs/F12-Isolated-Render-Tails.md)

On 6b307a8 (2026-12-17) the first marker ended at 3.0 s and an unrelated 880 Hz clip started at 3.1 s. The first 48 kHz WAV with a 0.5 s tail had 168,000 frames. Its left channel was silent at 3.01–3.09 s and contained the second tone at amplitude 0.600 at 3.2–3.4 s. No decay effect was used.

## 2026-12-18 — implementation

`TransportTests --render` (build-tracktion-matched): F12 isolated tail PASS at 44.1/48/96 kHz, each with a latency-reporting (compensated) and a non-reporting (audible echo) bus delay; tempo change, boundary inside a block, crossing audio clip, held and pedalled notes, notes at and after the boundary, mix equal to the sum of the stems. With the boundary disabled the same test fails on the crossing clip.

Listening check (2026-12-18, Arcy): Glass Strings through a CSR Hall bus, tempo change 120 to 90 bpm before the boundary, pedalled and held notes, notes at and after the boundary, crossing and later audio clips, loop range, offline and real-time. Result: OK.

Pending: CI.
