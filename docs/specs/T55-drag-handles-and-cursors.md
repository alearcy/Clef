# T55 — Drag Handles and Pointer Cursors

- **Status** — Draft — 2026-12-09. Raised by the user during T20 manual checks; no interview yet.
- **Priority** — To agree.
- **Task** — [T55](../../TASKS.md)

## Goal

Make draggable elements easier to grab: MIDI notes, timeline selections and other movable or
resizable segments get clearer hit areas and a pointer cursor that shows the available gesture
(move, resize start/end) before the drag starts.

## Open Questions

1. Which surfaces are in scope: piano roll notes, arrangement clips/parts, timeline and loop
   selections, take-lane comp ranges, fades, lane seams, mixer controls?
2. Which cursor per gesture (move, horizontal resize, vertical resize, fade), and do handles
   also get a visible hover highlight?
3. Minimum hit width for edges at small zoom levels, and which gesture wins when handles overlap?

## Decisions

None yet. Interview the user, then propose the design under `docs/UI/` per its approval
rules before implementation. Current cursor use is limited to a few widgets
(`arrangement/takes.rs`, `audio_parts.rs`, `primitives/piano_roll.rs`).
