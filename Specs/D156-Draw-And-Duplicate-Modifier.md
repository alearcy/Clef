# D156 — Draw and duplicate with a modifier

Status: approved 2026-12-30; implemented, manual check by the composer open.
[History and evidence](../Evidence/D156-Draw-And-Duplicate-Modifier.md).
Extends [D32](D32-Note-Entry.md) (note entry), [D46](D46-Multi-Part-Editor.md) (Cmd-drag copies parts),
[D49](D49-Inline-MIDI-Editing.md) (inline notes), [D28](D28-MIDI-Controller-Lanes.md) and
[D61](D61-Automation-Lanes.md) (lanes).

## Goal

Draw without leaving the Select tool, and duplicate notes by dragging them, with one modifier: **Cmd on empty space
draws, Cmd on an object duplicates or toggles it**.

## Behaviour

Everything here applies with the Select tool. Other tools keep their present gestures.

### Draw: Cmd + press on empty space

| Surface | Result |
|---|---|
| Editor note grid, inline notes | The Draw tool's stroke: the press places a note, the drag sets its length. Ghost, note preview and chord shaping as with Draw |
| Sequencer, empty space of a MIDI track | A new MIDI part, as a Draw press does |
| Controller lanes, automation lanes | The Draw tool's stroke: one point, or one per grid step along the drag |

- The pencil cursor and, on notes, the ghost appear as soon as Cmd is held over a place that can be drawn on, without
  waiting for a pointer move, and leave when it is released.
- On a track that cannot take a MIDI part, Cmd does what it does today.
- Cmd-click below the last track still creates an audio track. Cmd + Option on a part still slips it (D104).

### Duplicate: Cmd + drag on a note

- In the editor and inline. It drags copies of the note, or of the whole selection when the note is in it. The originals
  stay drawn in place.
- The copies follow the rules of a move: grid snap, Option for a free position, pitch, note preview, auto-scroll.
- Cmd held over a note shows the macOS copy cursor (arrow with a green plus) before the press and through the drag.
  It covers the whole note: with Cmd the resize edges are inactive.
- The press decides. Pressing or releasing Cmd during the drag changes nothing.
- On release the copies become the selection. Each copy keeps its length and velocity and goes into its original's part,
  which grows if needed (D37). One undo step, "Duplicate notes".
- Cmd-click without a drag toggles the note in the selection, as it does for parts. A drag that returns to the starting
  place adds nothing. Escape cancels.

### What changes for existing gestures

- Extending a marquee from empty space is Shift only; Cmd did it too in the sequencer and in the lanes. Shift gains it in
  the sequencer.
- Cmd-click on a part or on a lane point still toggles it.
- When Settings > Keyboard > Gestures gives Cmd to the chord gestures, the editor's note grid uses Control for this task's
  gestures instead. A right-click still opens the note menu.

## Out of scope

The audio editor (Cmd already draws gain points there), chords, markers and the tempo lane; a setting for the modifier.
As mouse gestures, these add no command: Duplicate selection and the Draw tool already have theirs.

## Acceptance

- Automated: draw on each surface; duplicate one note, a selection and notes of two parts; press-decides rule; click
  toggle; no-move drag; Escape; one undo; part growth; Shift marquee; chord setting on Cmd; cursors.
- Manual, by the composer: the gestures and cursors in the app.
