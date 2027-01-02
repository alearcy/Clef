# D62 — Automation record modes: Read, Touch, Latch, Write · evidence

[Specification](../Specs/D62-Automation-Record-Modes.md)

## Implementation

Implemented 2026-11-06 (`Source/ProjectSessionAutomation.cpp`, `ProjectSession.h`, `AutomationControls.h`,
`Arrangement.cpp`, `Mixer.cpp`, `ChannelStrip.cpp`, `MainCommands.cpp`, `MainComponent.cpp`; kit
`paintAutomationModeChip`).

- Touch release: a channel gesture's end (`endChannelGesture`), a plugin window's gesture end (listeners on
  the touched channels' parameters for the pass), else 500 ms after the last move. A still hand between
  moves holds its value (a point is added before a move after 60 ms).
- A run's start keeps the curve's value there; its end glides back over the Touch glide (Settings,
  `automationGlideMs`, 0–2000 ms, an application setting) to the value the curve has there (straight
  segments; a bend is not followed). Without a curve the value before the pass comes back.
- Write starts every open lane and every parameter with a curve at the value that plays at the start.
- A loop wrap or a locate closes each open run where the playhead left (the loop end) and opens a new one
  where it lands; runs land in order, so a later pass overwrites the earlier.
- Region lane: each part under a run gets the run's span inside it, part-local, cut at its edges; spans
  outside parts are dropped with one status line per pass.
- Header chip only from a 240 px column (default 260); a narrower header reaches the mode through the strip,
  the inspector and the commands. The Touch glide is a dialog (Settings › Automation…), as Timecode
  settings. The Write status reads "Write pass ended: <channels> now in Latch". Board 16 aligned to these
  three on 2026-11-06.

Evidence:
- Automatic: `Tests/AutomationChecks.h` `runRecordModes` — mode default, undo, cycle, all to Read, glide
  bounds; Read writes nothing; Touch opens the lane, lands at stop, follows the hand, glides back 250 ms, one
  undo step, a later touch keeps the earlier run, glide 0 jumps; Latch holds to stop then resumes; a wrap
  overwrites; Write flattens an untouched lane at its start value, follows the moved one, drops to Latch,
  undoes with the curves; R back on; global read off writes nothing with its message; Region lane writes
  the part and refuses outside; a rack macro writes its lane; Touch without gesture releases after 500 ms;
  save/reopen keeps the mode, schema 3. `AutomationLaneChecks::runRecordModes` — header chip Touch, writing
  dot and "· writing" during a drag, dot gone at stop; `CommandChecks` — seven actions in Commands search
  (command count 289), mode through the registry, header, inspector and mixer chips. ProjectSessionTests
  3/3 runs, CTest 5/5, style kit 1/1.
- Snapshot of the real arrangement, mixer and inspector (`D62-Arrangement-Writing.png`, `D62-Mixer.png`,
  `D62-Inspector.png`, `COMPOSER_NODE_SNAPSHOTS`) compared with board 16: chip after A n with dot and accent
  word, `danger` stroke behind the playhead and dashed guide ahead, "· writing" value; strip chip above pan;
  inspector Automation and Lanes rows.
- GUI: app launched and stayed up; gestures by hand (Touch, Latch, Write), the mode menu and the settings dialog
  tried by the composer, 2026-11-06: all work.
- Listening (the glide back to the curve included), a CC controller on a macro and a plugin window's gestures: tried by
  the composer, 2026-11-06: all work.

## Start value of Write — 2027-01-02

- Found by the full Debug `ctest` before 0.2.3: "Write flattens an untouched lane" failed once. At play start Clef set the
  parameter to its curve and read it back, while the audio thread could move it in between; the run then began at a wrong
  value. It is now read from the Track or Region curve itself.
- With a 15 ms pause forced between the two steps the check failed 20 times out of 20 before, 0 out of 20 after; without
  the pause 60 of 60 pass (`ProjectSessionTests --record-modes`, four at a time). New check for a Region lane. Full Debug
  `ctest` without `LoadTemplate`: 132 of 132. Not tried by hand.
