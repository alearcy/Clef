# D119 — MIDI files dropped on the arrangement

Status: approved. Evidence: [Evidence/D119-MIDI-File-Drop.md](../Evidence/D119-MIDI-File-Drop.md).

Extends the Finder drag of [D05](D05-Audio-Editing.md) to `.mid` and `.midi` files. The drop adds to the
current project. File > Import MIDI (a new project) does not change.

## Behaviour

- **Parts.** One part per file track and channel with events, named as Import MIDI names them. Each starts
  at the drop position, on the grid (Alt frees it), and ends at the end of its last bar.
- **Targets**, as for audio. Over a MIDI-capable track, the first part goes on it and the others on new
  tracks directly below, in file order. Below the tracks, every part gets a new track. FX, bus, folder,
  master and marker rows refuse the drop with the reason. New tracks have no instrument.
- **Preview.** The D05 ghosts, one per part, labelled with the length in bars.
- **Several files** start at the same position; their parts follow each other downwards in drop order.
- **Mixed drops** of MIDI and audio files are refused: "Drop MIDI and audio files separately."
- **Question.** On release, if a file carries tempo, time signatures or markers, a dialog asks what to
  import, with one checkbox per kind present. Cancel and Escape import nothing. All boxes start checked when
  the project has no parts and the drop is at the start, unchecked otherwise. With several files, tempo and
  time signatures come from the first file that has them; markers come from every file. A file with none of
  the three imports without a dialog.
- **Tempo** is written from the drop position, replacing the project's tempo changes over the length of the
  file; the project's own tempo resumes after it.
- **Time signatures** follow the same rule. They need the drop position to be a bar line; otherwise the box
  is disabled and says so.
- **Markers** go on a new marker lane named after the file, offset by the drop position.
- **Undo.** The whole drop is one step.
- **Errors.** The files are fully read and validated before the project changes (same limits as Import
  MIDI). A rejected file is named with its reason and the others import.
- **Overlapping notes** on one pitch and channel do not reject a file (also in Import MIDI): a note ends where
  the next one on its pitch starts, the last of them holds to the last note-off, and two starting together are
  one note. A note of zero length is skipped. The status line says how many were adjusted or skipped.
- **Command.** "Import MIDI into Project…" (File menu, Actions, Commands search, assignable, no default key)
  does the same from a file chooser, on the selected track at the playhead.

## Out of scope

Choosing which file tracks to import; the Browser; dropping on the piano roll.

## Acceptance

- Session tests: targets, channel split, offset, each dialog choice, one undo step, rejected file leaves
  the project unchanged.
- UI test: ghosts, refusals, dialog.
- Manual: a Finder drag of a multitrack file.
