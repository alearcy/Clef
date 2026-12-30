# D155 — Note preview in the MIDI editor and its on/off button

Status: done.
[History and evidence](../Evidence/D155-Note-Preview.md).
Extends [UI08](UI08-Keybed-Audition-And-Hover.md) (keybed audition) and
[D46](D46-Multi-Part-Editor.md) (several open parts). Mockup: `UI/Mockups/D155/Main.dc.html`,
https://claude.ai/artifact/7ZFiFZbZx4NEEyBdA2aQ9Y.

## Goal

Hear a note when it is clicked, moved in pitch or drawn in the piano roll, and be able to silence every
preview of the editor with one button.

## Behaviour

### What sounds

- **Press on a note** (body or resize handle, any tool that selects or moves): the note sounds while the button is
  held, at its own velocity. If it belongs to the selection, every selected note sounds together, whatever its
  position in time. A press that removes a note from the selection (Shift), Erase, Cut and Glue are silent.
- **Vertical drag**: each time the dragged notes change pitch, the previous pitches are released and the new ones
  sound. Moving in time and resizing do not retrigger.
- **Draw and Paint**: the new note sounds from the press; Paint sounds each note it adds. A chord shaped in the
  stroke (D06.3), Build and Strum add no sound of their own.
- Each note sounds on its own part's track, through the live-input path of UI08, so it follows the track's
  instrument, transposition, mute and monitoring. The same pitch selected twice on one track sounds once, at the
  highest velocity.
- A keybed press always plays the selected track.
- Sounding notes light their keys. A track that cannot sound stays silent, without a status message.
- Release, Escape, Stop, panic, a cancelled gesture, a part or project change and turning the preview off release
  every previewed note.

### The button

- **Note preview** sits in the key column above the keybed: the kit speaker glyph (`TrackStateButton`, `monitor`),
  with its wave when on and an X when off, 24 × 24 at the column's left end, its glyph in
  line with the lane captions, away from the articulation header so it does not read as part of it.
- The articulation header's chevron and heading start at the grid's left edge, so they never meet the button. While
  the articulation lanes are hidden, the 24-pixel row stays with the button only.
- The MIDI functions drawer starts level with that row, so no empty dark area is left above it.
- Off silences notes and keybed. Keys still light under the pointer. The chord lane and the chord editor keep
  sounding.
- The state is an application setting, on by default, and is kept between launches and projects.
- Command **Toggle note preview**: Actions, Commands search, assignable keystroke (none by default), live binding in
  the tooltip.

## Invariants

A preview never changes the document, the selection, the undo history or `isModified()`, and is never recorded. No
note can hang.

## Out of scope

Notes edited inline in the arrangement (D49), the velocity lane, keyboard nudges.

## Acceptance

- Automated: press, selection across two tracks, pitch drag, Draw, Paint, release and cancel, off state, persistence,
  command registration, document and history untouched.
- Snapshot of the real component compared with the mockup.
- Manual, by the composer: listening on a real instrument.
