# D132 — Classify articulations and write dynamics

Status: spec and mockup approved by Arcy 2026-12-15; implemented, automated checks green; awaiting the composer's GUI check and CI. [Mockup](https://claude.ai/artifact/SjzUtbr11nhFcxHAvv3pfc) (sources in `UI/Mockups/D132/`). History: [Evidence/D132-Articulation-Classifier.md](../Evidence/D132-Articulation-Classifier.md).

## Purpose

Part of the Suno stems → articulated MIDI feature ([D126](D126-Articulation-Map-Schema.md)–[D131](D131-Audio-To-MIDI-Transcription.md), then D133–D134 in `TASKS.md`). MIDI played or transcribed without regard to keyswitches becomes MIDI with articulations and dynamics the sample library understands, in a few clicks, ready for small corrections by hand. Clef does not try to be an intelligent orchestra: it applies simple, predictable rules the composer can see and undo.

## User decisions (interview 2026-12-15)

- Articulation rules work on the MIDI only. Open-source audio articulation models were reviewed (solo violin only, research grade) and are not used.
- Marcato is not inferred for now; pizzicato is never inferred (D126).
- The dynamics source is the existing notation Dynamics lane (D86): marks and hairpins, written by the transcription (D131) or by hand.
- What drives dynamics depends on the articulation, not on the library as a whole.
- Velocity and controllers are **written** once by a command and are then edited by hand like any other; nothing is translated during playback.

## Classify Articulations

- **Classify Articulations…** (piano-roll editor, registry command, also in the note menu) acts on the parts the piano roll shows, all in one undo step.
- On a track without an Articulation Split, a dialog asks which library to use (from Settings › Articulation Libraries); Clef inserts the node loaded with it (D128) in the track's instrument rack (made, or wrapped around the instrument, when there is none), between MIDI In and what MIDI In fed; an instrument added to the rack later is fed by the split. Same undo step. With no library installed, the dialog offers to open Settings › Articulation Libraries instead.
- Parts with directions drawn by hand ask **Replace** or **Cancel** first (D129). Generated directions are always replaced; a generated direction moved or set by hand counts as drawn by hand.
- Rules, on the part's notes, in this order:
  - **legato**: a note that overlaps the next one, or that the previous one still holds (the library plays the legato transition on it);
  - **spiccato**: notes no longer than a sixteenth, at least four in a row;
  - **staccato**: a note no longer than an eighth followed by a rest;
  - **sustain**: everything else.
- Chords: one articulation is in force at a time (D63); the highest voice decides.
- No flicker: an articulation lasts at least two notes or a quarter note; a shorter run takes the articulation of its neighbour.
- An articulation the track's library lacks is written anyway and plays Sustain (D129).
- The thresholds are musical values held in the engine, never in the library file and never shown.

## Write Dynamics

- Each articulation of a library declares what drives its dynamics: **Velocity**, **CC1** or **CC11** (new optional field `dynamics` in D126, never CC7). Default when absent: sustain and legato CC1; staccato, spiccato, marcato and pizzicato Velocity.
- **Write Dynamics** (piano-roll editor, registry command; also offered at the end of Classify) acts on the selected MIDI parts in one undo step. For each moment it reads the articulation in force and the dynamic level from the Dynamics lane:
  - a mark gives its level: ppp 16, pp 32, p 48, mp 64, mf 80, f 96, ff 112, fff 127; a hairpin moves from the mark before it to the mark after it along a soft S curve, weighted towards the end for a crescendo (it opens late) and towards the start for a diminuendo (it drops early, then fades); one shape for every family, no option; before the first mark the level is mf; a hairpin with no mark after it moves one level (16) and the level holds where it ends;
  - in spans of a **Velocity** articulation each note's velocity is set to the level at its start;
  - in spans of a **CC1** or **CC11** articulation the controller follows the level, thinned to editable points, and note velocities are left as they are;
  - a controller lane keeps following the level outside its own spans, so it never jumps when its articulation returns.
- Written values replace the earlier ones of the same controller in the part, and velocities of the notes it sets. Running it again after changing marks or articulations rewrites them; the composer is asked Replace or Cancel when the part's velocities, CC1 or CC11 changed since the last write. The lanes of the written controllers open.
- A "p" on a legato and a "p" on a spiccato may sound different in the instrument: evening them out is D133 (CC7) with D134's measurements.

## Settings

Settings › Articulation Libraries (D127) shows, in each articulation's row, a **Dynamics** menu (Velocity, CC1, CC11). Saved in the library file.

## Commands

"Classify Articulations…" and "Write Dynamics" go through the shared registry, Actions and Commands search, with assignable keys, no default, available with MIDI parts selected in the editor.

## Engine and safety

Message thread only; no audio-thread change. The library file gains one optional field (D126 schema version unchanged: older files load with the defaults). Project data uses existing structures (directions, notes, controller events, Articulation Split) plus two optional properties: a generated mark on a direction and the fingerprint of the last write on a part. Older projects load unchanged.

## UI contract

Authority `UI/Library/` and `UI/ComposerStyleKit`: the library choice and Replace dialogs (kit Dialog), the Dynamics menu in the D127 form. A Claude Design mockup is approved before UI implementation.

## Acceptance

- Automated: each rule on small fixtures (overlap, short runs, rests, chords, flicker), library insertion and Replace/Cancel, one undo step; dynamics from marks and hairpins into velocity, CC1 and CC11 per articulation span, continuity of a controller across spans, re-run replaces; library field load/save and defaults; command availability.
- The composer classifies and writes dynamics on transcribed Suno strings and brass and judges the result correctable with small edits.
- CI green on the merged commit.

## Open points

- None.
