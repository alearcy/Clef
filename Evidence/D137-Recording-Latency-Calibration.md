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
