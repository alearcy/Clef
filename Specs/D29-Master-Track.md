# D29 — Master track

Status: implemented and automatically checked on 2026-10-27. Waiting for the composer's GUI and listening acceptance. No GUI gesture, listening, latency/PDC or hardware check was performed here.

## Scope

The composer asked for a master track plus pinned output channels in the sequencer:

- Add a master track.
- Pin the master track and the FX tracks at the bottom of the sequencer.
- The master has no record button.
- The master has no sends, only outputs.
- The master hosts effect plugins but no virtual instrument.
- The master has a MONO button to listen in mono.

Interview decisions (2026-10-27, all confirmed before implementation):

1. The master is a real Tracktion channel with role `master`, not a plugin chain on Tracktion's master volume plugin, so identity, plugins, undo and persistence stay in the document (`1a`).
2. A document without a master gains one when it opens, together with routes into it, in one step and marked modified until saved (`2a`).
3. Channels with an explicit audio-interface output bypass the master; only routed channels are summed (`3a`).
4. The pinned rows are a fixed block at the bottom of the sequencer, always visible while the music scrolls (`4a`): the music scrolls under it, its headers and parts hidden there, and the block takes the clicks. Only a view too short to leave the music as much room as the block lets the block follow the content instead. Pinned channels are outside folders.
5. Bus channels are pinned before the FX returns; a folder's bus channel stays where its folder is; folders themselves keep their place (`5`).
6. Master row keeps panic-free mute, pan/width/trim, fader, meter, effects and output, and the composer can colour it; its MASTER chip names it, so it shows no track name and cannot be renamed; no record, monitor, MIDI input, sends or instrument slot (`6`).
7. MONO is an equal-gain fold `(L+R)/2`, applied after the master fader and before the master meter, saved with the document and undoable (`7a`). It is an audition switch: no render, freeze, bounce or glue is folded ([F11](F11-Mono-Monitoring.md)).
8. The master has mute only: no solo (`8`).
9. The master cannot be deleted, is excluded from `Traccia N` numbering, and remains a selectable identity (`9`).
10. The D25 channel strip shows the master limits (`10`).
11. Names and undo transaction labels are English (`11`).
12. Unsupported master actions are inhibited rather than offered with an error (`12`).

## Manual acceptance

1. Open or create a composition: the pinned block sits at the bottom with `FX` rows and `MASTER` last; scroll the music and confirm the block and its playhead do not move.
2. Confirm the master row has no record dot, no monitor, no sends and no VI slot; open its colour picker; confirm its header shows only the MASTER chip and Rename is unavailable.
3. Load an audio effect on the master and confirm it is audible after the fader; try to load an instrument and confirm the option is not offered.
4. Route a channel to a bus and a bus to the master, then delete the bus and confirm the explicit disconnect returns to the master.
5. Press MONO and confirm the master folds to mono and the meter shows the folded level; save, reopen and confirm it comes back.
6. Confirm `Delete` and the context menu never delete the master, and that `Toggle master mono` is listed in Actions with an assignable keystroke.

## Known limitation to carry forward

Because Tracktion stores a channel output as a position (`track N`), a *hand-edited* or externally truncated document can still point a route at a channel number that now belongs to another channel. Routes the app writes carry an identity record and are re-resolved, and deleting a routed bus/FX return requires the explicit disconnect, so this stays an import-corruption case rather than a normal workflow.

## Fix 2026-10-27 — the first pinned row was not pinned

Composer report: a new composition showed the master immediately under the musical channel, and `Examples/Tracks.composer` showed only one of its two FX returns in the pinned block — yet clicking the empty bottom area already selected the master.

- **Cause:** `Timeline::top()` treated the first pinned row as a scrolling row (`row <= pinnedStart` returned its content position). The block's first row was therefore painted and its controls placed at the end of the music list while hit testing used the sticky geometry, so the block looked shifted by one row and hit targets disagreed with the drawing.
- **Fix:** only rows before `pinnedStart` use content coordinates; every pinned row, the first included, is offset from the pinned block top.
- **Resize seam:** the last musical row's bottom seam keeps its resize handle at the content end even when the pinned block floats below it, and loses it only when scrolled content puts the block over that edge.
- **Regression test:** `checkMasterPinnedLayout` builds a real 1240×864 window and asserts, for a fresh composition and for `Examples/Tracks.composer`, that every pinned channel is a contiguous row at the end of the list in bus → FX → master order, that the block ends exactly at the visible bottom, that no pinned row falls outside it, that no scrolling row is drawn inside it, and that both example FX returns are pinned with the folder bus left in the music list. Full CTest 4/4; `d26-channels.png` re-rendered and inspected.

## Later decisions

Decisions taken during feedback. Where they differ from the text above, they win.

- The master strip has no input or trim section and a plain Pan knob without width. Every pinned row, the first included, stays in the pinned block.

## Evidence

[History and evidence](../Evidence/D29-Master-Track.md).
