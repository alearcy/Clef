# T20 coverage against the historical manual inventory

The [approved inventory](../specs/T20-regression-harness.md#historical-manual-check-inventory)
defines 72 rows, with 16 candidates for full automation and 56 with approved
manual remainders. The [P04 baseline](reports/P04/coverage-baseline.json) groups
reusable cases. It identified no whole-session PCM reference workflow and no
external command endpoint. Historical manual acceptance is preserved in the
original task records.

The current review accounts for all 72 rows. It identifies **12 complete** automated
workflows, **49 with partial T20 evidence**, **7 with baseline evidence only**,
and **4 unmeasured**. Partial evidence includes selected baseline egui tests now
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
| M01 | T20 partial | MIDI capture | Physical controller and sustain/bend workflow |
| M02 | T20 partial | MIDI capture | ZebraHZ VST3 and physical controller |
| M03 | T20 partial | MIDI capture | ZebraHZ CLAP and physical controller |
| M04 | T20 partial | Native PCM | Live/export equivalence and ten-second tail |
| M05 | T20 partial | GUI smoke | Commercial state and audible equivalence |
| M06 | T20 partial | MIDI capture, GUI smoke | Eight simultaneous instruments and physical controller |
| M07 | T20 partial | MIDI capture | Held notes and sustain released on selection change |
| M08 | T20 partial | Worker failure | Audible continuity with production plugins |
| M09 | T20 partial | Native PCM, GUI smoke | Listening to the restored instrument sound |
| M10 | Complete | GUI smoke, agent run and user confirmation 2026-12-09 | — |
| M11 | Complete | egui timeline, agent run and user confirmation 2026-12-09 | — |
| M12 | Complete | GUI Stop modes with playhead assertions | — |
| M13 | T20 partial | Audio capture | Pointer-operated locators and exact playback-loop boundaries |
| M14 | T20 partial | Session timeline settings | Tempo Map dialog and playback across edited changes |
| M15 | T20 partial | Audio capture, MIDI capture | Audible count-in and live note while stopped |
| M16 | Complete | Session timeline round-trip and GUI Stop mode after reopen | — |
| M17 | T20 partial | MIDI capture, user recording check | Per-mode physical keyboard results |
| M18 | T20 partial | MIDI capture | Live visual overlays across all modes |
| M19 | Complete | Native history, GUI smoke, agent run and user confirmation 2026-12-09 | — |
| M20 | Complete | egui timeline, native history, agent run and user confirmation 2026-12-09 | — |
| M21 | Complete | Agent run and user confirmation 2026-12-09 | — |
| M22 | Complete | Agent run and user confirmation 2026-12-09 | — |
| M23 | Complete | GUI smoke, user editor check (2026-12-09) | — |
| M24 | T20 partial | Native PCM | CLAP insert and a full insert bypass/listening sequence |
| M25 | T20 partial | GUI smoke | Pro-Q 4 analyzer feedback |
| M26 | T20 partial | Native routing | Listening to unequal insert latency across the required configuration |
| M27 | T20 partial | Native history | Listening and explicit insert-setting edit/reopen |
| M28 | T20 partial | MIDI capture, egui timeline | MIDI lane comp plus Edit Take in a single workflow |
| M29 | Baseline evidence | Baseline session | Agent run 2026-12-09: Bring Instrument Online on one offline track; listening and the remaining tracks pending |
| M30 | Baseline evidence | Baseline session | Instrument bypass with simultaneous audio and worker observation |
| M31 | Complete | Native TestSynth state preservation and GUI offline/reopen/reactivate | — |
| M32 | T20 partial | GUI smoke | Audible click check with preserved tails |
| M33 | T20 partial | Native history, baseline egui | Fader drag survives Play during the gesture |
| M34 | T20 partial | Native history, baseline session | Quit prompt after Save with a loaded instrument fixed and checked in the app on 2026-12-09. Pointer scroll/zoom followed by quit remains. |
| M35 | T20 partial | Native routing | A live latency restart with an audible insert tail |
| M36 | T20 partial | Manual readiness | Live Late status and production recovery under load |
| M37 | T20 partial | Native history | Explicit first/second Play comparison on the same opened session |
| M38 | Complete | Agent run and user confirmation 2026-12-09 | User would prefer Settings under Edit > Settings (open product question, not a T20 blocker) |
| M39 | T20 partial | GUI smoke | Production audio autostart, Audient preference and fallback |
| M40 | Complete | Native routing, egui mixer, agent run and user confirmation 2026-12-09 | — |
| M41 | T20 partial | Native routing, egui mixer, user listening check | — |
| M42 | T20 partial | Native routing | Listening to pre/post, solo and compensated returns |
| M43 | T20 partial | GUI smoke, native routing, user listening check | Stop with continuing tails isolated at each stage |
| M44 | T20 partial | GUI smoke, native history | Change a parameter in the stopped native editor and reopen |
| M45 | T20 partial | egui mixer, baseline session | Agent run 2026-12-09: send drag then Mute in sequence; true concurrency not producible by synthetic input; manual remainder |
| M46 | T20 partial | Native routing | Physical device buffer above 128 frames |
| M47 | T20 partial | Native routing | Listening to bus Gain with an empty insert chain |
| M48 | Complete | Baseline gallery, agent run and user confirmation 2026-12-09 | — |
| M49 | Complete | Baseline gallery, agent run and user confirmation 2026-12-09 | — |
| M50 | T20 partial | egui timeline | Both surfaces and physical wheel/trackpad feel |
| M51 | Complete | Agent run and user confirmation 2026-12-09 | — |
| M52 | T20 partial | Audio capture | Monitor signal path and physical latency |
| M53 | T20 partial | Audio capture, user recording check | Interface and loopback alignment results by setup |
| M54 | T20 partial | Audio capture, user recording check | Physical input and count-in results reported separately |
| M55 | T20 partial | Audio capture | Muted-underneath feedback and listening |
| M56 | Unmeasured | Unmeasured | Real split-device long-clock drift |
| M57 | Baseline evidence | Baseline session | All four import formats plus edit/undo in one run |
| M58 | Baseline evidence | Baseline session | Full app relink and conversion workflow |
| M59 | T20 partial | Audio recovery | Arranged waveform display in the launched application |
| M60 | T20 partial | Baseline egui, agent run 2026-12-09 | User confirmation of the visual result |
| M61 | T20 partial | Audio capture, egui timeline | The three specific cutoff/crossfade visual and listening checks |
| M62 | T20 partial | Audio capture, egui timeline | Unlink Takes and physical input |
| M63 | Baseline evidence | Baseline session | Slip, gain, Solo Take and persistence in one workflow |
| M64 | T20 partial | Audio capture, egui timeline | All fade shapes and overlap commands; listening |
| M65 | T20 partial | Audio capture | Anti-click setting and audible assessment |
| M66 | T20 partial | Audio capture, baseline session | Take to New Track and Delete Take in one run |
| M67 | T20 partial | Audio capture | Physical input and listening |
| M68 | T20 partial | Audio capture, egui timeline | Live gain and fade previews plus autosave validation |
| M69 | T20 partial | Baseline gallery, agent run 2026-12-09 | User confirmation of the visual result |
| M70 | T20 partial | Baseline gallery, agent run 2026-12-09 | User confirmation of the visual result |
| M71 | Complete | GUI smoke | — |
| M72 | T20 partial | GUI smoke | Visible native editor content |
