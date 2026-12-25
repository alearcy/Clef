# UI02 — Piano roll rendering pack

## Scope

Extend `UI/ComposerStyleKit` with the piano-roll surface the kit was missing: semitone keybed, ruler, tiered grid, playhead, note states, a velocity lane and user-addable MIDI controller lanes — as rendering primitives and a design contract, not as application behavior.

In scope:

- `roll` metrics: keybed width, ruler height, pitch-row heights, resize handle, upper-velocity bar width, playhead width, lane heights, lane gutter, minimum grid spacing.
- Painters: `paintKeybed`, `paintPitchRows`, `paintRollGrid`, `paintRollRuler`, `paintPlayhead`, `paintNote` state overload, `paintVelocityLane`, `paintControllerLane`, `paintLaneHeader`.
- Geometry: `pitchRowBounds`, `rollGridLevels`, `layoutLaneHeader`, `layoutLaneStack`.
- A MIDI controller catalogue used for lane naming and switch/continuous shape selection.
- Gallery section that renders the pack with illustrative data, a taller native preview render, and new automatic checks.
- Design contract, tokens (portable + Impeccable sidecar), integration map.

Out of scope, and owned by other tasks:

- Adding, removing, collapsing, reordering, resizing and persisting controller lanes; reading Tracktion controller data; command registry entries, Actions/search/shortcut wiring (registered as [D28](D28-MIDI-Controller-Lanes.md)).
- Applying the pack to `Source/PianoRoll.cpp`; that is the adoption task.
- Recording preview capture, chords/scales (D06), triplet grids, MPE lanes, pitch bend and channel pressure lanes.

## Invariants

- One Tracktion model/history, one application command registry. The kit paints; it never captures, stores or mutates MIDI.
- Values crossing the kit API are normalised (`0…1` for velocity and controller levels) with the host owning MIDI 0…127 conversion, gain laws and smoothing.
- Velocity is the lowest lane and is always present. Controller lanes stack above it; one lane shows exactly one controller.
- Lane content keeps the part's track colour; the accent is reserved for control state, never for lane identity.
- Grid tiers are suppressed, never aliased: no subdivision or beat line may be painted below the minimum spacing; bar lines always survive.
- Every non-finite or out-of-range input is ignored rather than painted.
- No dark/light inversion, no raster assets, no new colour roles beyond those already in the contract.

## Design decisions

- The keybed is a **semitone-row** keybed: one horizontal strip per pitch, black-key rows recessed, `C` labels only. A piano silhouette is not painted, because at 12 logical pixels per row the silhouette degenerates into noise and its key geometry would not match the editable row. *(Superseded 2026-10-28 by the composer's REAPER reference: [UI06](UI06-Piano-Roll-Keybed.md) now paints a real piano keybed and carries the pitch class on the rows instead.)*
- Note selection has three levels: `selected` (selection fill and outline), `primary` (selection fill, outline plus resize handle) and `hovered` (fill lift); unselected notes keep their track colour. This updates the original outline-only selection on 2026-10-28 ([D35](D35-Multi-Selection-Fill.md)).
- A recording preview is a transient oxblood note with a danger outline; committed Tracktion notes take over afterwards.
- Controller lanes use shape, not hue, to distinguish meaning: `continuous` (filled curve plus points) and `steps` (held switch levels). Pedal-style controllers 64–69 are switches.
- Lane headers live in the same fixed-width column as the keybed so lane content stays aligned with the grid.

## Evidence

[History and evidence](../Evidence/UI02-Piano-Roll-Pack.md).
