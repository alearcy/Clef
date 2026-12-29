# D68 — Split a chord into one track per note

Status: specified and approved 2026-11-12 (composer interview); implemented and accepted 2026-11-12. Builds on [D06 — Chords](D06-Chords.md) (voicing,
Write chords to track) and reuses the track insertion of D66 *Take to new track*.

## Goal

Turn a block of chords into separate lines, one track per voice, so each line can be given its own
instrument (violin I, violin II, viola, cello…).

## Behaviour

- **Two entries, one engine.**
  - **Notes → tracks.** Command *Split chord into tracks*: the selected notes of the open piano roll,
    else every note of the selected MIDI parts. All sources must lie on one track.
  - **Chord track → tracks.** The *Write chords to track* dialog gains a **One track per voice**
    checkbox (kit checkbox, remembered with the last-used write settings). The chords are voiced and
    rhythmed exactly as today, then the rendered notes go through the same split instead of into one
    track. The conflict question does not apply (the targets are new). Works with no MIDI track
    selected.
- **Notes → tracks follows the lines** ([D154](D154-Orchestra-View.md), Follow lines): N voices = the most notes
  sounding at once, short legato overlaps left out; each voice goes on from its own last note. Notes that start within
  25 ms are one chord.
- **Chord track → tracks follows polyphony, top-down.** N voices = the maximum number of notes sounding at once.
  Notes are taken in onset order (ties: higher pitch first); a note goes to voice *r*, its rank from the
  top among the notes sounding at its onset (1 = highest). If voice *r* is still sounding, it takes the
  nearest free voice, below first, then above. Notes are never cut, so a voice never overlaps itself.
  A three-note chord after a four-note chord leaves the lowest voice silent.
- **New tracks.** N new MIDI tracks inserted directly below the source track (below the selected track,
  else at the end, for the chord-track entry), in its folder, top voice first, named
  `<source> Voice 1…N` (`Chords Voice 1…N` without a source). **No instrument.** Each receives a part
  per source part with the same position, length and name; notes keep pitch, start, length, velocity
  and their per-note data. Controllers, pitch bend and articulation lanes stay on the source.
- **Originals (notes entry only).** Before writing, ask **Keep** / **Delete** / Cancel with the existing
  alert (`juce::AlertWindow::showScopedAsync`, as the instrument and chord-conflict questions).
  Delete removes exactly the split notes; empty parts are kept.
- **Refusals** (status message, no history): no notes; fewer than two voices ("Nothing to split: the
  notes are one voice."); sources on several tracks; while recording.
- **One undo step** per split, named *Split chord into tracks*; Cancel leaves no history.
- **Command** (registry, Actions list, Commands search, user-assignable, no default key): *Split chord
  into tracks*, category Chords, available when the piano roll has selected notes or MIDI parts are
  selected and the notes make at least two voices, so the command and its menu entries are disabled
  otherwise instead of failing. It also appears in the part menu, after Duplicate, with its live binding. (The piano
  roll has no note context menu; adding one is new UI, so the notes entry is the command there.
  Resolved 2026-11-12 during implementation.)

## Invariants

- Tracktion model and undo; the split assignment is a pure function (`composer::chord`) unit-tested
  apart from the session.
- No audio-thread work; no schema change (new tracks and parts are ordinary).

## UI

No new component: one kit checkbox in the existing Write chords dialog and an existing alert. The
library file for the chord write dialog is updated in the same change.

## Acceptance

Automatic: assignment for equal chords, triad → seventh (lowest voice silent), held bass under moving
upper voices, an entering top voice while others hold, ties; Keep vs Delete; refusals; one undo restores
tracks and notes; chord-track entry writes N tracks with the dialog voicing; command registered.
GUI (dialog checkbox, menus, alert) and listening checks are recorded separately.

## Evidence

[History and evidence](../Evidence/D68-Split-Chord-To-Tracks.md).
