# D137 evidence

## 2026-12-19 — interview (Italian, summarised)

Draft written from the E14 loopback measurement (EVO16, 48 kHz: −56 samples at 256, −37 at 128, −38 at 64). Arcy's answers:

- Coverage: one pass over the usual buffer sizes at the current rate; other rates by repeating the pass.
- Inputs: one correction per device, applied to all inputs.
- Uncalibrated buffer: no correction plus a warning (not nearest, not interpolated).
- Existing recordings: left as they are.
- Test signal: −20 dBFS, at most about 3 s per buffer, chosen output only; default first output, remembered.
- Results: Audio settings only.
- Manual offset: yes, per buffer size.
- Acceptance: Arcy has only the EVO16, so "device change" is verified by switching to the Mac's built-in device and back; add a physical check at a second rate (44.1 or 96 kHz). A second input was not requested. Automated tests stay as required project verification.

Arcy asked whether calibration is EVO16-only; answer: no, corrections are keyed by device name, so a new interface starts uncalibrated (today's behaviour) and is calibrated once per rate. The defaults chosen by the agent (table rows, warning only for previously calibrated devices, acceptance criteria of a measurement, ±2,400-sample manual range, app-level storage, transport stop and buffer restore) were presented with the spec. Arcy approved the spec on 2026-12-19; next step is the Claude Design mockup.

## 2026-12-19 — scope check during the mockup review

Arcy noted he had never seen this calibration in a DAW. Discussed (from memory, not verified): most DAWs offer a manual record offset (Logic Recording Delay, Ableton Driver Error Compensation, Reaper offsets, Studio One additional latency) that the user measures by hand with a loopback; Ardour/Mixbus measure it automatically. The EVO16 error (≤1.2 ms) matters mainly for phase-sensitive work. Options offered: automatic measurement plus manual values (the approved spec), manual values only, or postpone to `TECH_DEBT.md`. Arcy chose to keep the automatic measurement as specified.
Arcy approved the mockup (https://claude.ai/artifact/95mTrfDJScFZ8DS8UX4BCq, sources in `UI/Mockups/D137/`) on 2026-12-19.

## 2026-12-19 — implementation (branch `claude/d137-latency-calibration`)

- New: `Source/RecordingLatency.{h,cpp}` (table, analysis, probe, corrections, calibration pass), `Source/RecordingLatencyViews.h` (settings table, dialog steps), `Source/MainComponentRecordingLatency.cpp`; commands `calibrateRecordingLatency` and `resetRecordingLatency` (hidden from the Assistant's tools); Audio settings entry "Recording latency".
- Automated: `RecordingLatency` (rows, storage per device/rate/buffer and reload, limits, analysis with a known delay, missing, clipped, inverted, not repeatable, probe against a simulated device with a 300-sample loopback, Stop) and `RecordingLatencyUI` (commands, search, table edits and refusal, warning, three dialog steps) pass locally.
- Real-component snapshots (`--recording-latency-ui <dir>`) compared with the mockup: table, uncalibrated warning, setup, measuring and results match; differences resolved in the spec (warning under the table, not beside the JUCE buffer field; buffer list above the channel choices).

## 2026-12-19 — EVO16 calibration and loopback verification (failed)

Arcy approved playback through the EVO16 for this session; loopback cable Output 3 → Input 1, 48 kHz.

Calibration in the app (Settings › Audio › Calibrate Recording Latency…, Output 3, Input 1): all five buffers measured,
spread 0 — 64: +35, 128: +34, 256: +35, 512: +34, 1024: +35 samples. Applied; stored in RecordingLatency.json.

Verification: `ProjectSessionTests --recording-latency-device 3 1 48000 64 128 256` (Clef quit first). It records a
12-s train of 10 single-sample impulses at −20 dBFS (received at −47.6 dBFS) through Tracktion's recording path, a
warm-up take, a take with the manual adjustment at 0 and two with the D137 correction. Offset of the recorded impulse
against where it played (negative = early), every impulse identical within a take:

| Buffer | Reported in + out | Without correction | With correction |
|---|---|---|---|
| 64 | 199 + 92 | −56, −56 | −56, −56 |
| 128 | 263 + 156 | −56, −56 | −38, −38 |
| 256 | 391 + 284 | −38, −38 | −38, −38 |

Earlier runs of the same check gave 64: −55/−120 (first take of the process), 128: −37, 256: −37. Result: **not within
±1 sample**. Takes land 37–56 samples early; the value depends on the order of takes and buffer changes, and the
manual adjustment that D137 sets (`setRecordAdjustmentMs`, −0.729 ms at 64) does not move the take as expected. The
probe's round trip (reported − ~35) is consistent, so the remaining error is in how Tracktion places the recorded
take, not in the measurement. Acceptance stays open until that is understood.
