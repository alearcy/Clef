# D143 — history

## 2026-12-23 — interview and first measurements

- Composer's choices for continuous scrolling: playhead at the centre; a manual scroll pauses the following until the playhead
  reaches its fixed point, or Play or a locate; the view stays still when the whole loop is visible; Page stays the default.
- `TransportControl` refreshes its position with `startTimerHz (50)`; `MainComponent` polls it at 30 Hz.
- `build-release`, `ProjectSessionTests --ui-performance-project` on a copy of `Audio.clefproject`, 1600×1000, transport
  stopped: sideways scroll step median 3.3 / 3.2 ms, slowest 5.6 / 3.8 ms (92 steps); `timerCallback` with the playhead moving 1.5 ms.

## 2026-12-23 — approval and implementation

- Composer: "Approvo, implementa" (spec and Settings row, described in words because it uses only the kit's segmented control).
- Found while implementing: the audio editor has its own time axis and never followed the playhead; a playlist (D53) posts
  its jump to the engine ahead of the block's end, so a pending jump counts as done only for a locate; edits while playing
  past the last part shortened the timeline, which must not count as a scroll by hand.
- `PlayheadMotion` (plain): 64–2048 samples at 44.1, 48 and 96 kHz on 60, 120 and 144 Hz displays, blocks up to 2 ms late:
  every step within 10 % of a frame, within 50 ms of the engine; jumps, a stalled device, a late frame; the view's rules.
- `PlayheadUI` (real window, hosted silent device, 10 ms blocks, 144 Hz frames): Page, continuous in the Sequencer, the piano
  roll and the audio editor, pauses, zoom, loops, playlist, recording, growth past the end, Settings and the command. A
  mouse button held on the music is checked only in `PlayheadMotion`.
- `ProjectSessionTests --ui-performance-project`, `Audio.clefproject`, `build-release`, 2560×1440, headless, one playing frame:
  Sequencer 0.11 ms for the playhead alone, 5.9 ms median and 6.7 ms at the 99th percentile while scrolling; Editor 0.54 ms, 2.5 ms
  and 2.9 ms. Budget 6.9 ms. The sideways scroll step at 1600×1000 stays at 3.4–3.6 ms median.
- `ctest` in `build-release`: 113 of 114 with `-j 4`, `ProjectSession` failing only on the number of registered commands (633 → 634
  for the new one; it passes after the update); `LoadTest100` and `Transport` alone: pass; `LoadTemplate` skipped (no template given).
  `PlayheadUI` also passes in the Debug tree.
- Composer's check on the 144 Hz monitor, `build-release` app: "Fluida, chiudi" (Acceptance 4). No dropouts or other problems
  were reported; the mouse-held case was not commented on separately.
