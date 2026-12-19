# E11 — Evidence

Spec: [E11 — Validate sample-rate conversion, LUFS and true peak](../Specs/E11-Conversion-And-Metering.md).

## 2026-12-18 — automated measurements

Machine: MacBook Pro M4 Pro, macOS 26.6, Debug build (`build-ci-debug`). Command: `build-ci-debug/TransportTests_artefacts/Debug/TransportTests --conversion` (ctest `ConversionMetering`). Inputs are synthesised by the test (`Tests/ConversionMeteringChecks.h`): 32-bit float WAV, 0.5 amplitude tones, a 0.5 impulse at 0.25 s, a 0.5 constant of 0.5 s; meter is Tracktion's `LoudnessMeter` through `renderExport::measure` from the pinned `tracktion_engine` in `cmake/fetch-dependencies.sh`.

### Conversion before the fix (default part, `WaveNode` proxy path)

All four `resamplingQuality` values gave identical numbers (the setting was not used on this path).

| from → to | worst ripple (dB) | worst residual (dB re tone) | stopband (dB) |
|---|---|---|---|
| 44100 → 48000 | 5.82 | −0.61 | n/a |
| 44100 → 96000 | 6.33 | +0.42 | n/a |
| 48000 → 44100 | 4.53 | −2.24 | −3.3 |
| 88200 → 44100 | 0.00 | −153.8 (impulse lost: 11025 samples off) | 0.0 |
| 96000 → 48000 | 0.00 | −152.3 (impulse lost: 12000 samples off) | 0.0 |

At 1 kHz, 44.1 → 48 kHz: residual −30.8 dB, 100 Hz −50.9 dB (error rising 20 dB/decade: timing jitter). With the proxy disabled (`WaveNodeRealTime`): Lagrange still failed (residual up to +14.7 dB), sinc fastest −80 dB and 22.8 dB down at 20 kHz, sinc medium −115 dB and 3.25 dB down at 20 kHz, sinc best passed every limit.

### Conversion after the fix (`WaveNodeRealTime`, sinc best)

| from → to | ripple (dB) | residual (dB) | stopband (dB) | impulse / length (samples) |
|---|---|---|---|---|
| 44100 → 48000 | 1.0e-6 | −139.3 | n/a | 0 / 0 |
| 44100 → 88200 | 8.3e-7 | −140.7 | n/a | 0 / 1 |
| 44100 → 96000 | 1.0e-6 | −139.3 | n/a | 0 / 1 |
| 48000 → 44100 | 9.9e-7 | −141.0 | −150.9 | 0 / 0 |
| 48000 → 88200 | 8.9e-7 | −140.5 | n/a | 0 / 0 |
| 48000 → 96000 | 6.9e-7 | −142.6 | n/a | 0 / 1 |
| 88200 → 44100 | 8.0e-7 | −151.5 | −154.3 | 0 / 0 |
| 88200 → 48000 | 9.2e-7 | −141.3 | −149.2 | 0 / 0 |
| 88200 → 96000 | 2.6e-7 | −144.8 | n/a | 0 / 0 |
| 96000 → 44100 | 1.0e-6 | −140.6 | −151.1 | 0 / 0 |
| 96000 → 48000 | 8.1e-7 | −153.6 | −154.3 | 0 / 0 |
| 96000 → 88200 | 3.1e-7 | −144.6 | −150.4 | 0 / 0 |

Identical channels stayed identical in every case. Cost: 20 s stereo part rendered at 48 kHz in 33 ms from a 48 kHz file, 493 ms from a 44.1 kHz file.

### Metering

| case | expected | measured |
|---|---|---|
| 3341-1 1 kHz −23 dBFS 20 s | −23 LUFS | −22.993 |
| 3341-2 1 kHz −33 dBFS 20 s | −33 LUFS | −32.993 |
| 3341-3 −36/−23/−36 dBFS | −23 LUFS | −23.014 |
| 3341-4 −72/−36/−23/−36/−72 dBFS | −23 LUFS | −23.014 |
| 60 s silence + 20 s −23 dBFS | −23 LUFS | −23.026 |
| fs/4 sine at 45°, 0.5 amplitude | sample −9.031, true −6.021 dBFS | −9.031, −5.928 |
| 997 Hz −6 dBFS | sample −6, true −6 | −6, −6 |
| 2 s silence, 0.3 s tone | silence floor, gain 0 | −100, gain 0 |
| delivered: −30 dBFS tone to −16 LUFS, ceiling −1 | −16 LUFS | −16.000 LUFS, TP −16.007 |
| delivered: to −6 LUFS, ceiling −9 (limited) | TP −9 | −8.993 LUFS, TP −9.000 |

Second meter: ffmpeg 9.0.2 `ebur128=peak=true` on the 3341-1 signal (`aevalsrc` 1 kHz, 0.0707946 amplitude, stereo, 48 kHz, 20 s) reads I −23.0 LUFS, true peak −23.0 dBFS, agreeing with Clef's −22.993.

Listening (2026-12-20, composer, release build of main e12d57a): pass.
