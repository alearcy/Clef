# D79 — Glue tool: MIDI to MIDI, audio to bounce, hybrid to audio · evidence

[Specification](../Specs/D79-Glue-Tool.md)

## UI to design (Claude Design, before implementation)

Glue glyph and pointer, the tool-row placement, the stroke highlight of crossed parts across tracks, the hybrid
confirmation, the render progress notice, part menu and Edit menu entries. Done: see the mockup link above.

## Implementation — 2026-11-19

- **Render path (the probe's outcome)**: the live Edit's track is rendered, not a scratch Edit. Copying the Plugin
  slot into a scratch Edit would lose what the live track plays around it (the D78 transposition node, the D63
  articulation output, rack modulators, PDC through D100's audio tap), so the spec's fallback became the design:
  `ProjectSession::renderGlue` frees the playback graph (`AraGraphRelease`), switches off every plugin of the channel
  except the Plugin slot when MIDI is rendered (Tracktion's render leaves a plugin that is off out), clears mute and
  solo, sets solo-isolate, sends the track straight to the default device (a bus or folder output would leave it out
  of a one-track render) and renders with `tracksToDo` = the track and `allowedClips` = the glued parts (plus a take
  host's segments), master plugins off, 32-bit float at the device rate, mono only when every source is mono.
  Every change is written outside the undo history and restored in reverse order (`StateRestore`) before the graph
  comes back. Tracktion drops the graph's latency itself (`NodeRenderContext`), so the file is timeline aligned.
- Rebuilding the graph makes Tracktion write the plugins' own state through the Edit's undo manager; those writes go
  into a transaction of their own that is taken back after the renders (as `setUpAra` does), so a cancelled glue
  leaves no history (found as a 1-in-4 flaky test).
- `Source/ProjectSessionGlue.cpp`: `glueGroups` (per track, two or more parts, by start, the kind and the Plugin
  slot's name), `glueRefusal`, `renderGlue`, `glueParts` (every file first; then one transaction "Glue": MIDI groups
  through `joinParts`, audio and hybrid groups as one new wave clip with the first part's name and colour, the outer
  D70 crossfades carried as fades, the originals removed, `reconcileCrossfades`, the glued parts selected).
- `joinParts` (D66) now also merges region automation (`mergeRegionAutomation`, ProjectSessionAutomation.cpp).
- UI: `Icon::glue` and its cursor (kit), `Arrangement::Tool::glue` with the stroke, its span bands, outlines and chips
  (`paintGlue`), the part menu rows, `MainComponent::glueParts`/`runGlue` (refusal in the status row, the question,
  `GlueRenderBar.h` while rendering, commands suspended), the registry entries `arrangementGlue` (J) and `glueParts`
  (Cmd+J, category Arrangement as the board shows), the Edit menu rows. `UI/Library` updated: icons, tool row,
  arrangement (new Glue section), notice box; snapshots `glue-stroke.png`, `glue-question.png`, `glue-tool-row.png`.
- D78 follow-up (2026-11-19): `renderGlue` sets the track's `transpose::excludedID` outside the history, refreshes the
  transposition (the node's snapshot and the audio copies) and waits, with Cancel, until every glued audio part plays
  its unshifted copy; after the render the flag goes and the shifted copies (still on disk) play again. The property
  moved from ProjectSessionTransposition.cpp to `Transposition.h` so both files name it once.
- No schema bump.

Resolved differences from the approved text and boards:

- **Part name**: the glued audio part keeps the first part's name (the spec); the board's "… Glue" labels are the
  file's name ("<first part name> Glue.wav").
- **Edit menu** gains Split at Playhead beside Glue Parts, as board 3 draws it (it was only in Commands search).
- **A press off every part** with the Glue tool acts as Select (marquee); the board shows only presses on parts.
- **A refused group refuses the whole gesture** (one notice, nothing changes), rather than gluing the other tracks.
- The span band is painted over the parts at 12 % (the board draws it behind them); the outlines and chips match.

## Evidence — 2026-11-19

- `TransportTests --glue` (ctest `GluePlayback`): pass, 15 of 15 repeated runs after the history fix — MIDI: three
  parts with a gap, a duplicate note, region automation; every note keeps its project time, region points move to
  bars 13/15, one undo restores, a single part glues to nothing with no history. Audio: three pieces with part gains,
  fades, a gain curve and a gap, through a delaying insert and a −6 dB fader: the glued part renders to a residual of
  −194 dB against the originals (the insert and fader are not in the file); undo plays as before (< −120 dB); cancel
  leaves no file and no history; progress never goes back; a crossfade with a part outside the glue stays a fade on
  the new edge and still renders at −194 dB. Hybrid: refused without an instrument (no history); with an impulse
  instrument of 0 and 300 samples latency plus an insert and the fader, the glued part plays every impulse at the same
  sample and level.
- D78 follow-up, in `GluePlayback`: two 220 Hz pieces under +3 glue to a part that sounds 261.6 Hz (+3 once) and,
  with the track played as written, 220 Hz (the file is at written pitch); a hybrid A4 note through a sine instrument
  plus the 220 Hz tone under +3 sound +3 before and after the glue. With the fix switched off the same check measured
  312.5 Hz (+6: applied twice), so the test catches the defect.
- `ProjectSessionTests --glue-ui` (ctest `GlueUI`): pass — registry, default keys, availability, J arms the tool, the
  four-track stroke (snapshot), the refused release changes nothing, Glue Parts through the render bar, the hybrid
  question's heading and primary, Cancel, Glue to Audio.
- `ChromeAndToolsChecks` (ctest `ProjectSession`): the stroke, the click to the next part, the last part's click.
- Full `ctest` in `build-tracktion-matched`: 50/50 passed (registry count 512, Edit menu, part menus, seven tools).
  Style kit `ctest` in `build-style-kit`: 1/1 (the glue glyph stays inside its target).
- Known, not caused by D79: undoing the removal of a part with region automation meets a Tracktion assertion
  (`ValueTreeObjectList` in `tracktion_ValueTreeUtilities.h:162`); a plain Delete then Undo shows it too. The
  GluePlayback test therefore does not fail on assertions.
- Not verified: the GUI by hand, listening, a real hosted instrument and a real ARA/plug-in setup (TEST_GUI.md, Colla).

## Overlapping parts — 2026-12-30

Composer: "fai in modo che se ci sono più parti sovrapposte della stessa misura, io posso con lo strumento colla
unirle per formarne una sola".

- Cause: the tool hit-tested only the topmost part, so covered parts were never collected, and a click skipped parts
  that start together (it looks for a later start).
- `Timeline::collectGlue` collects every unmuted part under the pointer, the visible one first. `joinParts` keeps the
  notes of both parts playing where their comps play different takes.
- Debug `ctest`, passed: ProjectSession (a pile of three plus a covered muted part, clicked; overlapping takes; undo),
  GlueUI, GluePlayback, AudioTakes, AudioTakesUI, AudioFadesSession, AudioFadesUI, BounceUI, FreezeUI, RenderUI. The full suite
  was not run.
- The composer tried it in the app: "ok funziona". Listening is not recorded separately.
