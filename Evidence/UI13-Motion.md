# UI13 — Motion: evidence

## 2026-12-11 — Interview

- Request: more visual effects, less rigid UI, more transitions; an animation when switching between
  sequencer and editor.
- Character chosen: sober and fast (120–250 ms), respecting macOS Reduce Motion.
- Areas chosen: panels and drawers, hover and states, editing, menus and dialogs, plus a simple
  animation of FX Racks cables when nodes move or cables connect.
- Order chosen: motion first (UI13), then the editor in place of the arrangement (D121), then FX
  Racks in place (D122).
- Reference studied: Orchestral Tools Eclectic (beta 2026-12-08), run locally. Double-clicking a lane
  turns the timeline area into a full-height piano roll with controller lanes below, keeping the track
  column, inspector and ruler; two toolbar buttons switch Timeline / Editor; the ruler zoom changes
  in an animated way on the switch. Public docs do not describe this view.
- `juce_animation` is present in the pinned JUCE (`.dependencies/tracktion_engine/modules/juce`).

## 2026-12-11 — Decisions already taken for D121 and D122 (to seed their specs)

- Editor and FX Racks replace the arrangement area in place; the Mixer stays in the lower panel.
- Selecting one or more tracks in the track column opens all their MIDI parts in the editor (D46
  active part, ghost and hidden kept); part boundaries stay visible.
- One ruler, one snap/grid and one tool row shared by sequencer and editor; on entry the horizontal
  zoom fits the open parts, on exit it returns to the arrangement's.
- The track column keeps the arrangement's headers and heights.
- Entry/exit: double-click on a part, a Sequencer/Editor toggle command with a toolbar button and an
  assignable key, and Esc back to the sequencer when nothing else is to cancel.

## 2026-12-11 — prototype approval and implementation

- The composer approved the spec ("Approvo, fai il prototipo") and the motion prototype ("Approvo").
- Implemented on branch `ui13-motion`: kit motion module (`ComposerStyleMotion`, `juce_animation`,
  Reduce Motion via NSWorkspace), drawers and lower panel glide, tab and project cross-fades, button,
  toggle, tab and focus-ring fades, width knob glide, menu and dialog fades, note and part
  arrival/removal fades, zoom command glides, FX Racks cable follow/draw/fade.
- GUI test harnesses (`ProjectSessionTests`, `TransportTests`) call `motion::setEnabled(false)`:
  they never run the message loop, so a transition would stay at its start.
- At rest the lower panel's content keeps its open geometry (closed or open), as before; it follows
  the glide only while moving (a D28 check reads the roll's layout with the editor closed).
- `ctest` in `build-tracktion-matched` (Debug): 76/76 passed without the load tests; `LoadTest100`
  alone passed in 254 s (fixture 146.6 s, spent in `ProjectSession`, which UI13 does not touch;
  baseline 163 s on 2026-12-07). Its exit reports leaked `Image`/`PathStrokeType` objects from the
  pre-existing function-static `damaskTile()`. In the parallel full run it timed out (900 s) under load.
- Kit tests (`build-style-kit`): 1/1 passed.
- GUI (Debug app, `Examples/Arrangement-D03.composer`, Reduce Motion off): Editor, Mixer and FX Racks
  open and switch; the lower panel closing was caught mid-glide and settles at the full arrangement
  height; the Browser drawer opens and closes with the arrangement resizing to it. Captures cannot
  time a 120–250 ms transition, so smoothness is the composer's to judge.
- Not yet done: Reduce Motion on (System Settings is not reachable over Remote Control); FX cables,
  note/part fades and zoom glides by eye; CI.
