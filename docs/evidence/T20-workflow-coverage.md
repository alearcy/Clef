# T20 coverage against the historical manual inventory

The [approved inventory](../specs/T20-regression-harness.md#historical-manual-check-inventory)
defines 72 rows, with 16 candidates for full automation and 56 with approved
manual remainders. The [P04 baseline](reports/P04/coverage-baseline.json) groups
reusable cases. It identified no whole-session PCM reference workflow and no
external command endpoint. Historical manual acceptance is preserved in the
original task records.

The current review accounts for all 72 rows. As of 2026-12-09 it identifies **69 complete**
workflows, **3 with partial T20 evidence**, **0 with baseline evidence only**,
and **0 unmeasured**. Partial evidence includes selected baseline egui tests now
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
| M08 | Complete | Worker failure, user manual check 2026-12-09 | — |
| M09 | Complete | Native PCM, GUI smoke, user listening/hardware check 2026-12-09 | — |
| M10 | Complete | GUI smoke, agent run and user confirmation 2026-12-09 | — |
| M11 | Complete | egui timeline, agent run and user confirmation 2026-12-09 | — |
| M12 | Complete | GUI Stop modes with playhead assertions | — |
| M13 | Complete | Session loop wrap (`transport_tests`), egui locator drags (`harness_tests`), user check 2026-12-09 | — |
| M14 | T20 partial | Session tempo map (`transport_tests`) | Tempo Map dialog UI |
| M15 | Complete | Audio capture, MIDI capture, user listening/hardware check 2026-12-09 | — |
| M16 | Complete | Session timeline round-trip and GUI Stop mode after reopen | — |
| M17 | Complete | MIDI capture, user recording check, user listening/hardware check 2026-12-09 | — |
| M18 | Complete | MIDI capture, user manual check 2026-12-09 | — |
| M19 | Complete | Native history, GUI smoke, agent run and user confirmation 2026-12-09 | — |
| M20 | Complete | egui timeline, native history, agent run and user confirmation 2026-12-09 | — |
| M21 | Complete | Agent run and user confirmation 2026-12-09 | — |
| M22 | Complete | Agent run and user confirmation 2026-12-09 | — |
| M23 | Complete | GUI smoke, user editor check (2026-12-09) | — |
| M24 | Complete | Native PCM, user listening/hardware check 2026-12-09 | — |
| M25 | Complete | GUI smoke, user manual check 2026-12-09 | — |
| M26 | Complete | Native routing, user listening/hardware check 2026-12-09 | — |
| M27 | Complete | Native history, user listening/hardware check 2026-12-09 | — |
| M28 | T20 partial | Session MIDI comp and Edit Take (`take_tests`), egui timeline | Rendered audio of the comped MIDI (needs a native instrument) |
| M29 | Complete | Native offline template (`instrument_tests`), user listening check 2026-12-09 | — |
| M30 | Complete | Native instrument bypass (`instrument_tests`), user listening check 2026-12-09 | — |
| M31 | Complete | Native TestSynth state preservation and GUI offline/reopen/reactivate | — |
| M32 | Complete | GUI smoke, user listening/hardware check 2026-12-09 | — |
| M33 | Complete | Session fader gesture (`transport_tests`), user manual check 2026-12-09 | — |
| M34 | Complete | Native history, baseline session, user manual check 2026-12-09 | — |
| M35 | Complete | Native routing, user listening/hardware check 2026-12-09 | — |
| M36 | Complete | Manual readiness, user manual check 2026-12-09 | — |
| M37 | Complete | Native history, user listening/hardware check 2026-12-09 | — |
| M38 | Complete | Agent run and user confirmation 2026-12-09 | User would prefer Settings under Edit > Settings (open product question, not a T20 blocker) |
| M39 | Complete | GUI smoke, user listening/hardware check 2026-12-09 | — |
| M40 | Complete | Native routing, egui mixer, agent run and user confirmation 2026-12-09 | — |
| M41 | Complete | Native routing, egui mixer, user listening check, user listening/hardware check 2026-12-09 | — |
| M42 | Complete | Native routing, user listening/hardware check 2026-12-09 | — |
| M43 | Complete | GUI smoke, native routing, user listening check, user listening/hardware check 2026-12-09 | — |
| M44 | Complete | GUI smoke, native history, user manual check 2026-12-09 | — |
| M45 | Complete | egui mixer, baseline session, user manual check 2026-12-09 | — |
| M46 | Complete | Native routing, user listening/hardware check 2026-12-09 | — |
| M47 | Complete | Native routing, user listening/hardware check 2026-12-09 | — |
| M48 | Complete | Baseline gallery, agent run and user confirmation 2026-12-09 | — |
| M49 | Complete | Baseline gallery, agent run and user confirmation 2026-12-09 | — |
| M50 | Complete | egui timeline, user manual check 2026-12-09 | — |
| M51 | Complete | Agent run and user confirmation 2026-12-09 | — |
| M52 | Complete | Audio capture, user listening/hardware check 2026-12-09 | — |
| M53 | Complete | Audio capture, user recording check, user listening/hardware check 2026-12-09 | — |
| M54 | Complete | Audio capture, user recording check, user listening/hardware check 2026-12-09 | — |
| M55 | Complete | Audio capture, user listening/hardware check 2026-12-09 | — |
| M56 | T20 partial | Session long take with uneven input cadence (`transport_tests`); user hardware check 2026-12-09 | Real clock drift between separate devices has no device-free entry point |
| M57 | Complete | Session import of four formats with edit/undo (`media_tests`) | — |
| M58 | Complete | Session missing media, relink and conversion (`media_tests`) | — |
| M59 | Complete | Audio recovery, egui recovered waveform (`harness_tests`) | — |
| M60 | Complete | Baseline egui, agent run and user confirmation 2026-12-09 | — |
| M61 | Complete | Audio capture, egui timeline, user listening/hardware check 2026-12-09 | — |
| M62 | Complete | Audio capture, egui timeline, user listening/hardware check 2026-12-09 | — |
| M63 | Complete | Session slip, take gain, Solo Take (`take_tests`), user listening check 2026-12-09 | — |
| M64 | Complete | Audio capture, egui timeline, user listening/hardware check 2026-12-09 | — |
| M65 | Complete | Audio capture, user listening/hardware check 2026-12-09 | — |
| M66 | Complete | Session Take to New Track and Delete Take (`take_tests`), user listening check 2026-12-09 | — |
| M67 | Complete | Audio capture, user listening/hardware check 2026-12-09 | — |
| M68 | Complete | egui gain and fade previews (`harness_tests`), user manual check 2026-12-09 | The 60-second autosave timer itself is not driven |
| M69 | Complete | Baseline gallery, agent run and user confirmation 2026-12-09 | — |
| M70 | Complete | Baseline gallery, agent run and user confirmation 2026-12-09 | — |
| M71 | Complete | GUI smoke | — |
| M72 | Complete | GUI smoke, user confirmation of visible editor content 2026-12-09 | — |
