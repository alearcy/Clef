# D104 — Slip editing: slide a part's content inside fixed edges

Status: approved 2026-11-14 (composer interview). No mockup: the composer waived it for this task ("per questo
task non c'è bisogno del mockup"); the cursor and chip reuse existing kit visuals.

Slip editing moves what a part plays without moving the part: its start, end, track and fades stay put while the
audio or the notes slide under them. The use is aligning a recorded attack or a phrase to the grid after the part
has been trimmed to its place. For audio it changes the clip offset only, the same value the D05 left trim and
the D71 stretch already maintain; for MIDI it moves the content in the part's own beats (see MIDI below).

## Behaviour

- **Gesture**: **Cmd + Option + drag** on the body of a part (not on an edge band or a D70 fade handle) slides
  its content horizontally. No tool, no new command: Option alone stays the D70 fade-shape drag, Control the D71
  stretch, Cmd the audio snap. With Cmd + Option held the pointer over a part body shows the slip cursor.
- **Parts**: audio and MIDI parts, same gesture.
  - Audio: the offset into the file changes by the drag, in the part's stretched time (D71), so a stretched part
    slides by what the listener hears.
  - MIDI: notes, controllers, takes and comp boundaries (D66), articulation directions (D63) and region
    automation (D61.2) all move by the drag in beats; pitch, length and velocity stay. The editor and the previews
    read a MIDI part's content from its start, not its clip offset, so the content itself moves (as the D37 trims
    do) and the offset is untouched. Notes slipped past the part's end are hidden, not deleted (also when the project is saved and opened), and come back
    when slipped back.
- **Snap**: free by default. Adding **Shift** while dragging snaps the grabbed point of the content (the beat or
  sample under the pointer at mouse-down, as it moves) to the nearest line of the adaptive arrangement grid
  (D39); releasing Shift frees it again mid-drag.
- **Limits**: audio content stops at the file: it never slides past the file's start or end, so the part never
  plays silence that the file does not contain. MIDI slides later freely; earlier it stops when its first event
  (a note, a controller, a parked take's event) reaches the part's start, because Tracktion clamps a part's events
  to its own start and a note pushed before it would be lost (found in implementation, 2026-11-14).
- **Selection**: Cmd + Option + drag on a selected part slips every selected part by the same delta in beats (an
  audio part converts it to seconds at the tempo at its start); the tightest limit stops all of them.
  On an unselected part it slips that part only and does not change the selection.
- **Feedback**: while dragging, the content inside the part's edges follows the pointer and a readout shows the delta
  (bars.beats.ticks for MIDI; seconds and bars.beats.ticks for audio). Escape cancels and restores the content.
  A Cmd + Option-click without moving is the Cmd-click it was before (toggles the part's selection).
- **Undo**: release commits one undo step for all slipped parts; a cancelled or zero drag leaves no history.

## Invariants

- Tracktion model and undo only; the part's position, length, track, fades, crossfades, stretch ratio, gain,
  reverse state (D72) and routing never change. A reversed audio part slips in the direction the user drags
  (the offset mirrors into the reversed file as D72 defines).
- Message thread only; playback keeps running through the drag (D04), the change lands as a normal edit.
- Projects keep loading unchanged: no new persistent property.

## Acceptance

Automatic:

- Slipping an audio part by +0.5 s and −0.5 s changes only its offset; start, end and fades are unchanged; one
  undo restores it.
- An audio slip past the file's start or end clamps at the file's edge; a selection of two audio parts stops at
  the tighter limit, both by the same delta.
- A stretched audio part (125 %) slips in its stretched time: the file offset changes by delta ÷ 1.25.
- A MIDI slip by one beat moves notes, controllers, directions, region automation, takes and comp boundaries by
  one beat, the edges unchanged; pitch, length and velocity stay; a note slipped past the end and back
  reappears unchanged; an earlier slip stops at the first event.
- The Shift snap puts the grabbed content point on the nearest grid line for a given grid and grab position.

GUI (recorded separately): the Cmd + Option cursor over a part body and not over edges or fade handles; a live
drag with the readout; Shift snapping and releasing mid-drag; Escape cancels; playback continues
during the drag. Listening: a slipped audio part plays the expected material from the part's start.

Evidence (2026-11-14): ctest 31/31 including `SlipSession` and `SlipUI`; the composer tried it in the app
("funziona") and asked for the ghost to go, which it did.

## Notes

- AGENTS.md asks every new user action to be a registry command with an assignable keystroke. The composer chose
  gesture only (no Slip Left/Right or Reset Slip commands); slip editing is a drag modifier like the D70 shape
  drag and the D71 stretch, which are also not commands.
- No ghost beyond the edges: built first, then removed at the composer's request on 2026-11-14 ("eliminerei il
  ghost dietro perché non mi piace e crea sovrapposizione con altre parti"). The cursor and chip reuse kit visuals;
  `UI/Library/views/arrangement.md` documents them.

## Evidence

[History and evidence](../Evidence/D104-Slip-Editing.md).
