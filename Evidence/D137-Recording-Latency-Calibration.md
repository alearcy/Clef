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
