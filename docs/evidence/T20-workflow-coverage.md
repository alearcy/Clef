# T20 coverage against the historical manual inventory

The [approved inventory](../specs/T20-regression-harness.md#historical-manual-check-inventory)
defines 72 rows, with 16 candidates for full automation and 56 with approved
manual remainders. The [P04 baseline](reports/P04/coverage-baseline.json) groups
reusable cases. It identified no whole-session PCM reference workflow and no
external command endpoint. Historical manual acceptance is preserved in the
original task records.

The current review accounts for all 72 rows. As of 2026-12-09 it identifies **51 complete**
workflows, **15 with partial T20 evidence**, **5 with baseline evidence only**,
and **1 unmeasured**. Partial evidence includes selected baseline egui tests now
explicitly executed by T20. Each row is counted once. The last column records
the still-open dimensions relevant to that row. An existing accepted manual result
or a component test does not establish a newly automated workflow.

- **Native PCM, history and routing** use the single exact session-render test and
  its named checkpoints. **Worker failure** uses a controlled fixture worker exit.
- **Audio capture and recovery** use the device-free recording tests and a
  force-terminated disposable child. **MIDI capture** uses real TestSynth workers.
- **GUI smoke** is the launched-app command and screenshot report. **egui timeline
  or mixer** refers to explicit raw-input cases selected in the same runner.
- **Manual readiness** exercises missing worker packets and a controlled delay in
  an isolated fixture process. It measures the manual engine's deadline and recovery.
- **Baseline** entries refer to reusable tests identified in P04 and the local
  workspace suite. These entries are evidence at the component or session level.

| ID | Coverage | Evidence path | Open dimensions |
| --- | --- | --- | --- |
| M01 | Complete | MIDI capture, user listening/hardware check 2026-12-09 | — |
| M02 | Complete | MIDI capture, user listening/hardware check 2026-12-09 | — |
| M03 | Complete | MIDI capture, user listening/hardware check 2026-12-09 | — |
| M04 | Complete | Native PCM, user listening/hardware check 2026-12-09 | — |
| M05 | Complete | GUI smoke, user listening/hardware check 2026-12-09 | — |
| M06 | Complete | MIDI capture, GUI smoke, user listening/hardware check 2026-12-09 | — |
| M07 | Complete | MIDI capture, user listening/hardware check 2026-12-09 | — |
| M08 | T20 partial | Worker failure | Audible continuity with production plugins |
| M09 | Complete | Native PCM, GUI smoke, user listening/hardware check 2026-12-09 | — |
| M10 | Complete | GUI smoke, agent run and user confirmation 2026-12-09 | — |
| M11 | Complete | egui timeline, agent run and user confirmation 2026-12-09 | — |
| M12 | Complete | GUI Stop modes with playhead assertions | — |
| M13 | T20 partial | Audio capture | Pointer-operated locators and exact playback-loop boundaries |
| M14 | T20 partial | Session timeline settings | Tempo Map dialog and playback across edited changes |
| M15 | Complete | Audio capture, MIDI capture, user listening/hardware check 2026-12-09 | — |
| M16 | Complete | Session timeline round-trip and GUI Stop mode after reopen | — |
| M17 | Complete | MIDI capture, user recording check, user listening/hardware check 2026-12-09 | — |
| M18 | T20 partial | MIDI capture | Live visual overlays across all modes |
| M19 | Complete | Native history, GUI smoke, agent run and user confirmation 2026-12-09 | — |
| M20 | Complete | egui timeline, native history, agent run and user confirmation 2026-12-09 | — |
| M21 | Complete | Agent run and user confirmation 2026-12-09 | — |
| M22 | Complete | Agent run and user confirmation 2026-12-09 | — |
| M23 | Complete | GUI smoke, user editor check (2026-12-09) | — |
| M24 | Complete | Native PCM, user listening/hardware check 2026-12-09 | — |
| M25 | T20 partial | GUI smoke | Pro-Q 4 analyzer feedback |
| M26 | Complete | Native routing, user listening/hardware check 2026-12-09 | — |
| M27 | Complete | Native history, user listening/hardware check 2026-12-09 | — |
| M28 | T20 partial | MIDI capture, egui timeline | MIDI lane comp plus Edit Take in a single workflow |
| M29 | Baseline evidence | Baseline session | Automated offline-template workflow (listening and all tracks confirmed by user 2026-12-09) |
| M30 | Baseline evidence | Baseline session | Automated bypass with simultaneous audio and worker observation (listening confirmed by user 2026-12-09) |
| M31 | Complete | Native TestSynth state preservation and GUI offline/reopen/reactivate | — |
| M32 | Complete | GUI smoke, user listening/hardware check 2026-12-09 | — |
| M33 | T20 partial | Native history, baseline egui | Fader drag survives Play during the gesture |
| M34 | T20 partial | Native history, baseline session | Quit prompt after Save with a loaded instrument fixed and checked in the app on 2026-12-09. Pointer scroll/zoom followed by quit remains. |
| M35 | Complete | Native routing, user listening/hardware check 2026-12-09 | — |
| M36 | T20 partial | Manual readiness | Live Late status and production recovery under load |
| M37 | Complete | Native history, user listening/hardware check 2026-12-09 | — |
| M38 | Complete | Agent run and user confirmation 2026-12-09 | User would prefer Settings under Edit > Settings (open product question, not a T20 blocker) |
| M39 | Complete | GUI smoke, user listening/hardware check 2026-12-09 | — |
| M40 | Complete | Native routing, egui mixer, agent run and user confirmation 2026-12-09 | — |
| M41 | Complete | Native routing, egui mixer, user listening check, user listening/hardware check 2026-12-09 | — |
| M42 | Complete | Native routing, user listening/hardware check 2026-12-09 | — |
| M43 | Complete | GUI smoke, native routing, user listening check, user listening/hardware check 2026-12-09 | — |
| M44 | T20 partial | GUI smoke, native history | Change a parameter in the stopped native editor and reopen |
| M45 | T20 partial | egui mixer, baseline session | Agent run 2026-12-09: send drag then Mute in sequence; true concurrency not producible by synthetic input; manual remainder |
| M46 | Complete | Native routing, user listening/hardware check 2026-12-09 | — |
| M47 | Complete | Native routing, user listening/hardware check 2026-12-09 | — |
| M48 | Complete | Baseline gallery, agent run and user confirmation 2026-12-09 | — |
| M49 | Complete | Baseline gallery, agent run and user confirmation 2026-12-09 | — |
| M50 | T20 partial | egui timeline | Both surfaces and physical wheel/trackpad feel |
| M51 | Complete | Agent run and user confirmation 2026-12-09 | — |
| M52 | Complete | Audio capture, user listening/hardware check 2026-12-09 | — |
| M53 | Complete | Audio capture, user recording check, user listening/hardware check 2026-12-09 | — |
| M54 | Complete | Audio capture, user recording check, user listening/hardware check 2026-12-09 | — |
| M55 | Complete | Audio capture, user listening/hardware check 2026-12-09 | — |
| M56 | Unmeasured | Unmeasured | Deterministic drift path not automated (physical split-device check confirmed by user 2026-12-09) |
| M57 | Baseline evidence | Baseline session | All four import formats plus edit/undo in one run |
| M58 | Baseline evidence | Baseline session | Full app relink and conversion workflow |
| M59 | T20 partial | Audio recovery | Arranged waveform display in the launched application |
| M60 | Complete | Baseline egui, agent run and user confirmation 2026-12-09 | — |
| M61 | Complete | Audio capture, egui timeline, user listening/hardware check 2026-12-09 | — |
| M62 | Complete | Audio capture, egui timeline, user listening/hardware check 2026-12-09 | — |
| M63 | Baseline evidence | Baseline session | Slip, gain, Solo Take and persistence in one automated workflow (listening confirmed by user 2026-12-09) |
| M64 | Complete | Audio capture, egui timeline, user listening/hardware check 2026-12-09 | — |
| M65 | Complete | Audio capture, user listening/hardware check 2026-12-09 | — |
| M66 | T20 partial | Audio capture, baseline session | Take to New Track and Delete Take in one automated run (listening confirmed by user 2026-12-09) |
| M67 | Complete | Audio capture, user listening/hardware check 2026-12-09 | — |
| M68 | T20 partial | Audio capture, egui timeline | Live gain and fade previews plus autosave validation |
| M69 | Complete | Baseline gallery, agent run and user confirmation 2026-12-09 | — |
| M70 | Complete | Baseline gallery, agent run and user confirmation 2026-12-09 | — |
| M71 | Complete | GUI smoke | — |
| M72 | Complete | GUI smoke, user confirmation of visible editor content 2026-12-09 | — |
