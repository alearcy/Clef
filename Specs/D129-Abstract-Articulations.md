# D129 — Abstract articulations over D63 directions

Status: spec and mockup approved by Arcy 2026-12-14. Implemented, automated checks green; GUI check done; awaiting comparison with the mockup and CI. History: [Evidence/D129-Abstract-Articulations.md](../Evidence/D129-Abstract-Articulations.md).

## Purpose

Part of the Suno stems → articulated MIDI feature ([D126](D126-Articulation-Map-Schema.md), [D127](D127-Articulation-Libraries-Settings.md), [D128](D128-Articulation-Split-Loads-Library.md), then D130–D134 in `TASKS.md`). A direction says "staccato", not "row 3 of this node", so a part keeps its meaning when the track's library changes, and the classifier (D132) has something library-independent to write.

## User decisions (interview 2026-12-14)

- The six abstract articulations are `sustain`, `legato`, `staccato`, `spiccato`, `marcato`, `pizzicato` (D126).
- A direction keeps its abstract articulation; each track translates it into its own row. Moving a part to a track with another library keeps staccato as staccato.
- Directions are assigned with the existing D63 lanes, plus a command that applies an articulation to the selected notes in the piano roll.
- A library without that articulation plays Sustain, the lane marks it, and the stored direction is kept.
- Rows made by hand, without a library, behave as today; they can be linked by hand to one of the six.
- Directions the composer drew by hand are never merged with generated ones: a generator asks Replace or Cancel first (D132).
- The "Classify Articulations" button belongs to the piano-roll editor (D132), not here. D129 has no classifier and stays a separate task.

## Behaviour

- **Row link**: each row of an Articulation Split may carry one abstract articulation. Loading a library (D128) sets it from the library's articulation; typing or choosing it by hand is a menu on the row (None, then the six). Two rows of one node cannot hold the same one.
- **Direction data**: a direction stores, besides its row reference, the abstract articulation it was made for (new optional field, absent in older projects). A direction made on a hand-named row with no link has none.
- **Resolution** (per direction, when the track's Split is known): its own row wins when it exists and still stands for the same articulation (or for none); otherwise the row linked to the direction's abstract articulation; otherwise Sustain's row; otherwise the node's default row. A direction resolved by the last two steps is drawn as unavailable in the lane (the existing D63 style) with a tooltip "No Staccato in <library>: playing Sustain". The stored data is not changed by resolution. A direction drawn on this split hides one carried from another split at the same beat.
- **Editing**: moving a direction in time keeps what it was made with; moving it to another row retargets it and takes that row's link.
- **Apply to selection**: with notes selected in the piano roll, the command "Apply Articulation" with one entry per articulation (Sustain … Pizzicato) writes directions for the selection's time span: it starts at the first selected note, ends where the previous articulation was restored after the last selected note, and then returns to the one that was in force before. Overlaps are resolved by the D63 rule: one articulation in force at a time; a conflicting edit is refused with its reason and nothing changes.
- One articulation is in force at a time (D63), so notes that start together with a selected note follow it.
- All edits are one undo step. Lane drawing, chase, folding and part move/copy/loop work as in D63.

## Commands

"Apply Articulation: Sustain / Legato / Staccato / Spiccato / Marcato / Pizzicato" and "Link Row to Articulation" go through the shared command registry, Actions and Commands search, with assignable keys and context-aware availability (notes selected; an Articulation Split on the track). Menus and tooltips show the live bindings.

## Engine and safety

No audio-thread change: directions are resolved on the message thread into the existing timeline spans. Project persistence changes (one optional field per direction, one optional property per row), so D129 goes in its own pull request with a load test of a D63-era project.

## Acceptance

- A project saved before D129 loads and plays identically.
- A part with staccato directions moved to a track whose library has Staccato on another row plays on that row; to a track without it, plays Sustain and the lane shows the marker; moving it back restores the original row.
- Apply Articulation on a selection creates the expected spans, undoes in one step and refuses a conflict.
- Automated checks and GUI checks reported separately; CI green on the merged commit.

## UI contract

Authority `UI/Library/` and `UI/ComposerStyleKit`. No new component: a menu on the row, entries in the piano roll's note context menu and the Commands list, the existing unavailable style in the lane. Mockup (2026-12-14, approved): [Claude Design canvas](https://claude.ai/artifact/8zFcA7PJ2Qwc8Ucj4dYx4y); the real components are compared with it before visual acceptance, and `UI/Library` is updated in the same change.

## Open points

- None.
