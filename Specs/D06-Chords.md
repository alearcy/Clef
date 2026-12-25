# D06 — Chords and composition

## Requirement (composer interview, 2026-11-12)

### Chord track and project scale

1. **One global chord track.** A single chord lane sits with the tempo and marker rows under the
   arrangement ruler, stays there while tracks scroll, collapses and resizes like them. It holds
   harmony only: chord events with a position and a length (an event lasts until the next one or its
   own end). It has no instrument of its own.
1a. **Play via an instrument track** (revised 2026-11-12, mockup comment; replaces "no dedicated
   listening"). The lane header has a *Play via* menu listing existing instrument (MIDI) tracks, None
   by default. With a track chosen, playback sends each chord event, voiced with the last write
   settings (rules 12–13, Sustain by default), into that track's instrument path beside its own parts;
   the target's mute and solo apply and nothing is written into its parts. Clicking a chord event and
   every change in the chord editor audition the chord there while stopped. Deleting the target track
   sets *Play via* back to None. The generated MIDI is prepared off the audio thread and played as a
   sample-accurate source, like a clip; no allocation or locking in the callback.
2. **Project scale with changes on the timeline.** A scale row (key + mode: major, natural/harmonic/
   melodic minor, the church modes) belongs to the chord track. A new project has one scale event, C
   major, at bar 1; adding events models modulations. Each scale event lasts until the next. Chord
   events show their roman numeral in the scale in force (non-diatonic
   chords show no numeral; secondary-dominant numerals are out of scope).
3. **Musical anchoring.** Chord and scale events keep their bar/beat when tempo or meter changes.
4. **Gestures, as arrangement parts.** Select tool clicks/Shift-clicks, drags to move, drags an
   edge handle to lengthen or shorten the event exactly as a part is resized, on the arrangement grid
   with Alt bypassing snap; the Draw tool (pencil) drags on empty lane space to draw an event over
   that range exactly as a part is drawn (a click draws one grid length); the chord (the one played on
   a MIDI input, else the tonic) is written at once and selected, and the editor opens only when the
   composer asks (double-click, Edit chord…; revised 2026-11-12); Erase removes crossed events; double-click
   opens the chord editor. Copy, cut, paste and duplicate work on chord events. Escape cancels a gesture;
   each gesture is one undo step.
5. **Arm.** The chord track has an arm button. Armed, recording writes recognised chords (rule 9).

### Chord editor

6. **Builder editor, Cubase style.** A panel with root (12 pitches, spelled by the scale), quality
   (maj, min, dim, aug, sus2, sus4, 5), seventh/extension (6, 7, maj7, 9, 11, 13, add9, …),
   alterations (b5, #5, b9, #9, #11, b13) and bass note (slash). The name reads in jazz/pop
   notation (`Cmaj7`, `Dm7b5`, `G7(b9)/B`, `F#dim7`). A row of the diatonic chords of the scale in force
   (I … vii°, triads and sevenths) fills the editor with one click.
7. **MIDI input.** While the editor is open, a chord played on the MIDI keyboard fills it (root,
   quality, extensions, bass from the lowest note). Enter commits, Escape cancels; commit is one undo
   step.

### Recognition

8. **Live display.** A chord display (transport bar or chord-track header) always shows the name of
   the chord played on the MIDI input, and in the piano roll the name of the selected notes; the piano
   roll's Selection readout shows only while notes are selected (composer, 2026-12-12). Ambiguous sets
   show the most common name; fewer than two pitch classes show nothing.
9. **Insert from MIDI.** A played chord is inserted on the chord track only when the chord track is
   armed and recording (one event per chord change, quantised to the grid), or when the chord editor
   is open (rule 7). Otherwise it is display only.
10. **Chord track from a part.** A command analyses the selected part(s) or notes and writes chord
    events on the chord track over that range, one per harmonic change at grid resolution. Existing
    events in the range: ask Replace / Cancel. One undo step.

### From chords to notes

11. **Voicing belongs to the writing, not the chord.** The chord track stores harmony only; voicing is
    chosen when notes are written into a track, so the same progression can be close for strings and
    spread for a pad.
12. **Voicing controls.** Inversion (root, 1st, 2nd, 3rd), bass separate in its own octave (on/off;
    slash chords always honour their bass), spread (close, drop-2, drop-3, drop-2+4, open), doubling
    (root octave on/off), top octave. **Voice leading** (on by default) picks, for each chord, the
    voicing of the chosen shape closest to the previous chord (least total semitone movement); a
    chord can be locked to its explicit inversion, which the next chord then leads from.
13. **Rhythm.** *Sustain* (one note per chord event, its length) or a grid value (1/1, 1/2, 1/4, 1/8,
    1/16, with triplet and dotted) repeated over each event, with a gate % and a velocity.
14. **Three ways to write.**
    - **Write chords to track** command: the selected chord events (else those in the loop range)
      into the selected MIDI track, through a dialog with rules 12–13; a new part is created over the
      range when none covers it, an existing part is extended to cover it.
    - **Drag** chord events from the chord lane onto a track: drops at the pointer's grid position,
      then the same dialog.
    - **Drag into the piano roll**: chord events dragged from the chord lane onto the open piano
      roll are written on the fly at the drop's grid position (Alt free), with the last-used voicing
      and rhythm, no dialog; a ghost previews the notes while dragging.
    - **Stamp chord** (command only, no tool; revised 2026-11-12): writes the chord in force at the
      playhead into the open part, with the last-used voicing and rhythm, one event's length.
    Whenever the written range already holds notes, ask Replace / Add / Cancel. Each write is one undo
    step.

### Piano roll

15. **Chord band in the ruler** (read-only, like markers): chord names over their ranges; a click
    locates there.
16. **Scale rows and keys.** Grid rows out of the scale in force are shaded and every in-scale key
    on the keybed carries an accent mark (one toggle, on by default). A **Fold** menu button chooses
    Off, Scale (only in-scale rows) or Used notes (only the pitches the open part holds); folded rows
    close up and the keybed shows only the kept keys. Fold is view state, saved with the document.
16a. **Build a chord from a note** (revised 2026-11-12, mockup comment), no chord track needed.
    Holding Control (⌃, a setting under Keyboard › Gestures) and dragging up from a note, with the
    Select or Draw tool, stacks the next diatonic third of the scale in force above the top note at
    each step (3 → triad → 7th → 9th → 11th → 13th); dragging down removes steps. Ghost notes show
    their interval (M3, P5, M7…) and a ladder shows the chord name and numeral. ⌃⇧ steps chromatically
    by semitone with interval names. Release writes the ghosts with the source note's start, length
    and velocity, one undo step; Escape cancels. With several notes selected, each builds its own
    stack. Notes are clamped to 0–127 (the ladder stops there).
16b. **Strum.** Holding ⌃⌥ and dragging right or left on a chord (selected notes sharing a start)
    staggers their starts: right low → high (up-strum), left high → low (down-strum). The offset is
    free, never snapped, shown in ms per note; note ends stay, so later notes shorten (a note is never
    shortened below one tick). The strum is its own undo step after the chord was built: the first
    undo restores the aligned starts, the next removes the added notes. Re-strumming a strummed chord
    is a new step that replaces the previous offsets.
17. ~~**Out-of-chord notes.**~~ Retired 2026-11-13 (see Status).

### Persistence and commands

18. **Saved with the project.** Chord and scale events, lane height, collapsed and armed state, the
    last-used voicing/rhythm and the piano-roll toggles reopen with the document. Events are children
    of the edit state written through the edit's undo manager; missing state is the default, so older
    `.composer` files open unchanged and no schema bump is needed, as D42–D45.
19. **Commands** (category Chords; registry, Actions list, Commands search, assignable keystrokes,
    live bindings in menus and the lane context menu, D17): Add chord at playhead, Edit chord,
    Delete chord, Add scale change at playhead, Chord track from selection, Write chords to track,
    Stamp chord, Play chords via selected track, Stop chord playback (Play via None), Toggle chord-track arm, Toggle scale rows, Fold off / Fold to scale / Fold to used notes, Toggle out-of-chord notes, Lock chord
    inversion. Enabled only with a document; selection-based ones only with a matching selection.

## Edge cases

- A chord event with zero length is refused; chord events never overlap: a placed (added, moved,
  resized, pasted, recorded) chord wins, an earlier chord it overlaps ends where it starts, a later one
  starts where it ends, one it covers is removed.
- Before the first scale change C major is in force (the implicit change at bar 1); a change at bar 1
  replaces it. Its label in the scale row opens the same Key/Mode menu as a change (right-click or
  double-click) and writes that bar-1 change on a choice; it cannot be deleted or moved.
- Scale change mid-chord: the numeral follows the scale at the chord's start.
- Write chords to a track that is not a MIDI track, or with no track selected: refused with a status
  message.
- Voice leading across a gap (no chord between two events) still leads from the previous chord.
- Recognition with sustain pedal: held notes count; notes released before the change do not.
- Notes above 127 or below 0 after voicing are moved by octaves into range.

## Phases

- **D06.1** Chord and scale model, chord-name parser/printer, recognition (pure, unit-tested); chord
  lane, editor, scale row, Played display, MIDI input in the editor and armed recording.
- **D06.2** Voicing and voice leading (pure, unit-tested); Write chords to track, drags to a track and
  to the piano roll, Stamp chord, the conflict prompt; Play via (rule 1a) and the editor's audition,
  which voice with the write settings.
- **D06.3** Piano-roll chord band, scale rows and keys, Fold, out-of-chord notes, the Selection
  readout (rule 8's piano-roll half), build and strum from a note (16a, 16b); Chord track from a part.

## Acceptance

- Unit: name round trips (`Cmaj7`, `Dm7b5`, `G7(b9)/B`, `F#dim7`, `Bbsus4`, `C6/9`), recognition of
  every quality in root and inverted positions, diatonic chords and numerals for each mode, voicing
  shapes (drop-2 of `Cmaj7` = G3 C4 E4 B4 from top B4), voice leading `C → F → G → C` moving ≤ 2
  semitones per voice in close position, rhythm subdivision and gate, conflict Replace/Add, range
  clamping.
- Save/reopen keeps chords, scales, lane state and settings; undo restores each gesture and write.
- GUI by hand (composer): draw a progression, edit with the builder and from the MIDI keyboard, record
  chords on the armed track, write to a strings track with voice leading, drag a chord into the piano roll, build and strum a chord with the modifiers, see
  the chord band, scale rows and out-of-chord notes. Listening is the composer's evidence.

## Later decisions

Decisions taken during feedback. Where they differ from the text above, they win.

- Approved design: https://claude.ai/artifact/QCicLZHJHyQtvGv5TrqRWb (chord track and scale row, chord editor, write chords to track, piano-roll chord band).
- CHORD TONES is retired (2026-11-13): rule 17, the chip, the out-of-chord marks and *Toggle out-of-chord notes* are gone; its command ID stays reserved; `composerRollChordTones` is not read and is dropped on save.
- Piano roll (2026-11-13, boards 5–6 of https://claude.ai/artifact/5BCECRPQKTsLA6D4ZeugKa): a Scale row above the chord band while the project has chords or scale changes; out-of-scale rows have a faint red tint and a 3-px red edge at the visible left (`outOfScale` #C75A50); selected notes keep their track colour with a white outline; inline arrangement notes are white when selected, otherwise the part's ink at 60 %; red never means "selected" on a note.
- Drawing a chord (and *Add Chord Here*) writes it at once; the editor opens only on request, and Cancel or a click outside writes nothing. A new chord starts as the chord played on a MIDI input, else the tonic triad of the scale. `maj7` is a separate toggle.
- *Add Scale Change Here* on a chord starts the change at the chord's start; on empty lane space, at the pointer.
- The chord track is hidden in a new document; *Show chord track* toggles it, and Add chord, Add scale change and Arm show it.
- Dragging chords onto a track keeps the grab offset (replaces rule 14's drop at the pointer's grid position).
- While the chord editor is open or a chord take records, the *Play via* track (else the selected MIDI track) monitors the MIDI input as a D67 Auto condition; Off or Manual stays silent.
- A chord take shows as it records, the sounding chord drawn up to the playhead.
- Dragging from the piano-roll chord band onto the grid writes the chord as notes, without a dialog; a click still locates.
- Fold sits beside the ruler's bars row. Chord build and strum work with every tool except Erase and Scissors, also inside Draw and Paint strokes (⌃ drag up stacks, ⇧ by semitone; ⌃⌥ sideways strums); one undo step per stroke.
- Bodied controls of both tool rows are `metrics::controlHeight` (24) high.

## Evidence

[History and evidence](../Evidence/D06-Chords.md).
