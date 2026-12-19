# E12 — Evidence

Spec: [E12 — Measure summing, automation timing and stereo coherence](../Specs/E12-Mix-And-Automation-Accuracy.md).

## 2026-12-18 — automated measurements

MacBook Pro M4 Pro, macOS 26.6, Debug build. Command: `build-ci-debug/TransportTests_artefacts/Debug/TransportTests --mix-accuracy` (ctest `MixAccuracy`). Fixtures are synthesised by `Tests/MixAccuracyChecks.h` (32-bit float stereo WAV, identical channels). 50 ms at each part edge are left out of the summing comparison (D70 anti-click fade).

### Summing (48 kHz, 512-sample blocks, 1 s)

Channel k: sine at 50 + 97.3·k Hz, level 0.4/√N, fader −((7k) mod 25) dB, pan ((37k) mod 21 − 10)/10. Reference: double-precision sum of file samples × Tracktion pan-law gains × master channel gains.

| case | residual RMS (dB re reference) | worst sample error (dBFS) |
|---|---|---|
| 2 channels | −151.3 | −150.0 |
| 16 channels | −141.2 | −137.4 |
| 16 stems rendered alone and summed, against the mix | −141.4 | |
| 128 channels | −133.7 | −123.6 |
| 441.7 Hz tone and its inverse, both −3.7 dB, centred | peak −300 dBFS (exact zero) | |
| one centred channel | left and right bit-identical | |

### Automation steps (breakpoint at 1.00031 s; midpoint expected at +7.5 ms from the 15 ms fader ramp)

Before the change, Tracktion's 128-sample automation sub-block, fader 0 → −12 dB at 44.1 kHz: midpoint 1.034 ms late at blocks 64, 256, 512 and 1024, 0.217 ms at block 997 (the sub-block grid starts at each block).

After the change (32-sample sub-block, 64 at 96 kHz), midpoint error in ms:

| step | rate | 64 | 256 | 512 | 997 | 1024 |
|---|---|---|---|---|---|---|
| fader 0 → −12 dB | 44.1 kHz | 0.308 | 0.308 | 0.308 | 0.217 | 0.308 |
| | 48 kHz | 0.336 | 0.336 | 0.336 | 0.003 | 0.336 |
| | 96 kHz | 0.357 | 0.357 | 0.357 | 0.023 | 0.357 |
| pan centre → 60% left (right channel) | 44.1 kHz | 0.308 | 0.308 | 0.308 | 0.217 | 0.308 |
| | 48 kHz | 0.357 | 0.357 | 0.357 | 0.023 | 0.357 |
| | 96 kHz | 0.346 | 0.346 | 0.346 | 0.013 | 0.346 |

At +20 ms every case was at the new value (0.000 dB). A render starting 0.1 s after the step was at the new value at sample 40 (after the 40-sample de-click of a jump) at every rate.

### Tempo maps, loops, hosted plugin, live graph (48 kHz unless stated)

Fader step written through `setAutomationPoints` at beat 9.37; tempo maps set with `setTempoPoints`. Loop 0.9–1.2 s played by the transport's player (`TracktionNodePlayer`, which splits blocks at the loop end) over a step at 1.00031 s. Hosted effect: a test plugin applying its Gain parameter once per `processBlock`, step 1.0 → 0.25 at 1.00031 s.

```
tempo 120 bpm block 256: step on beat 9.37 at 4.685 s, midpoint 0.3125 ms from expected, point still on its beat 1
tempo 120 bpm block 997: step on beat 9.37 at 4.685 s, midpoint 0.416667 ms from expected, point still on its beat 1
tempo 120 then 90 bpm at beat 4 block 256: step on beat 9.37 at 5.58 s, midpoint 0.645833 ms from expected, point still on its beat 1
tempo 120 then 90 bpm at beat 4 block 997: step on beat 9.37 at 5.58 s, midpoint 0.5625 ms from expected, point still on its beat 1
tempo 120 ramping to 70 bpm over beats 2-8 block 256: step on beat 9.37 at 6.30427 s, midpoint 0.373623 ms from expected, point still on its beat 1
tempo 120 ramping to 70 bpm over beats 2-8 block 997: step on beat 9.37 at 6.30427 s, midpoint 0.60279 ms from expected, point still on its beat 1
loop block 256 pass 0: midpoint 0.335833 ms from expected
loop block 256 pass 1: midpoint 0.335833 ms from expected
loop block 256 pass 2: midpoint 0.335833 ms from expected
loop block 256 pass 3: midpoint 0.335833 ms from expected
loop block 256 pass 4: midpoint 0.335833 ms from expected
loop block 997 pass 0: midpoint 0.0858333 ms from expected
loop block 997 pass 1: midpoint 0.315 ms from expected
loop block 997 pass 2: midpoint 0.44 ms from expected
loop block 997 pass 3: midpoint 0.0025 ms from expected
loop block 997 pass 4: midpoint 0.1275 ms from expected
hosted Gain step 44100 Hz block 64: applied 1.05054 ms after its breakpoint (sub-block 2.90249 ms)
hosted Gain step 44100 Hz block 256: applied 1.05054 ms after its breakpoint (sub-block 2.90249 ms)
hosted Gain step 44100 Hz block 512: applied 1.05054 ms after its breakpoint (sub-block 2.90249 ms)
hosted Gain step 44100 Hz block 997: applied 0.234218 ms after its breakpoint (sub-block 2.90249 ms)
hosted Gain step 44100 Hz block 1024: applied 1.05054 ms after its breakpoint (sub-block 2.90249 ms)
hosted Gain step 48000 Hz block 64: applied 1.02333 ms after its breakpoint (sub-block 2.66667 ms)
hosted Gain step 48000 Hz block 256: applied 2.35667 ms after its breakpoint (sub-block 2.66667 ms)
hosted Gain step 48000 Hz block 512: applied 2.35667 ms after its breakpoint (sub-block 2.66667 ms)
hosted Gain step 48000 Hz block 997: applied 2.02333 ms after its breakpoint (sub-block 2.66667 ms)
hosted Gain step 48000 Hz block 1024: applied 2.35667 ms after its breakpoint (sub-block 2.66667 ms)
hosted Gain step 96000 Hz block 64: applied 0.356667 ms after its breakpoint (sub-block 2.66667 ms)
hosted Gain step 96000 Hz block 256: applied 2.35667 ms after its breakpoint (sub-block 2.66667 ms)
hosted Gain step 96000 Hz block 512: applied 2.35667 ms after its breakpoint (sub-block 2.66667 ms)
hosted Gain step 96000 Hz block 997: applied 2.02333 ms after its breakpoint (sub-block 2.66667 ms)
hosted Gain step 96000 Hz block 1024: applied 2.35667 ms after its breakpoint (sub-block 2.66667 ms)
```

Live graph (transport player, 512-sample blocks) against the offline render with the fader step: the live output ramps in over the first 719 samples (transport start de-click), then the two are bit-identical (difference −300 dBFS).

Listening (2026-12-20, composer, release build of main e12d57a): pass.
