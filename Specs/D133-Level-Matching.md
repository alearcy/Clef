# D133 — Level matching per articulation

Status: spec and mockup approved by Arcy 2026-12-15; implemented, automated checks green; awaiting the composer's GUI check and CI. [Mockup](https://claude.ai/artifact/JuDFjcEHUyWgpuBw7hcsgL) (sources in `UI/Mockups/D133/`). History: [Evidence/D133-Level-Matching.md](../Evidence/D133-Level-Matching.md).

## Purpose

Part of the Suno stems → articulated MIDI feature ([D126](D126-Articulation-Map-Schema.md)–[D132](D132-Articulation-Classifier.md), then D134). A library's articulations rarely sound equally loud at the same dynamic: a staccato at `mf` may be 6 dB louder than the legato at `mf`. Write Dynamics (D132) puts the same level on both; this task evens them out so a `pp` legato followed by an `ff` staccato still gets louder, and a `p` is a `p` whatever the articulation.

## User decisions (interview 2026-12-15)

- The offset of each articulation is stored **in the library**, per articulation, and travels with it. The composer can type it; D134 will measure it.
- It is applied **inside Write Dynamics**, in the same undo step: one command, one result, editable by hand afterwards like every other value. Nothing is recalculated during playback.
- Where the articulation changes, the CC7 value steps at the attack of the first note of the new articulation (a hard step, no ramp).

## Offset

- `gain_compensation.offsets_db.<articulation>` (D126, already in the schema): how many dB louder (positive) or quieter (negative) the articulation sounds than the reference articulation at equal dynamics. The reference (default `sustain`) is 0. `null` means not set and counts as 0.
- D126 said the block was never typed by the composer; that is relaxed: Settings can edit the offsets, and `source` becomes `manual` when the composer edits a value (D134 will write `measured`).

## CC7 in Write Dynamics

- CC7 value of an articulation = 100 × 10^(−its offset / 40), rounded and limited to 1–127. The reference articulation sits at 100 (the MIDI default), so a quieter articulation can be raised (up to 127, about +4 dB) as well as a louder one lowered; the 40 is the MIDI volume curve (dB = 40 log10(value / 127)) that instruments such as Kontakt follow.
- Example: legato 0 dB, staccato +6 dB, spiccato −4 dB → legato 100, staccato 71, spiccato 126.
- Per part, Write Dynamics rewrites the part's CC7 points: one point at the start of the part and one at each change of the articulation in force (the generated and hand-made directions of D129), thinned so consecutive equal values collapse. A step is drawn as a step: the old value holds up to 1/64 beat before the change, so the lane shows no ramp. A part with a single articulation gets one point.
- If every offset is 0 or unset, no CC7 is written and the existing CC7 points of the part are left alone.
- The lane of CC7 opens. The hand-edit warning of D132 (Replace / Cancel) also covers CC7; its fingerprint includes it.
- CC7 stays the track volume the composer may already ride by hand: Write Dynamics replaces only the points it wrote when the part carries its fingerprint, otherwise it asks Replace or Cancel as for any hand-edited controller.

## Settings

Settings › Articulation Libraries (D127): each enabled articulation row gets a **Level** field, a number of dB from −24 to +24 with one decimal, right after the Dynamics menu; the reference row shows 0 and is not editable. Empty means not set. Saved in the library file. The caption under the list gains one sentence on the offsets.

## Commands

No new command: Write Dynamics (D132) does it.

## Engine and safety

Message thread only. The schema is unchanged (`gain_compensation` exists since D126); a library without it, or with `null`s, behaves as today. Older projects load unchanged.

## UI contract

Authority `UI/Library/` and `UI/ComposerStyleKit`: one numeric field per row in the D127 form, built from the existing text-field component; `UI/Library/views/settings.md` is updated in the same change. Because the change is one column in an approved view, the layout is shown in a mockup before implementation.

## Acceptance

- A library with offsets legato 0, staccato +6 writes CC7 127 under legato and about 64 under staccato, stepping at the first staccato note; undo removes it in the same step as the velocities.
- Offsets all 0 or unset: no CC7 written, existing CC7 untouched.
- The Level field accepts and saves values, rejects out-of-range input, and the reference row is read-only.
- Automated tests for the formula, the stepping with the articulation directions, the fingerprint and the form; full suite and CI green.
- Manual check by Arcy in the app on a stem-derived part.
