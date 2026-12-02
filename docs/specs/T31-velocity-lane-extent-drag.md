# T31 — Velocity Lane Note Extent and Drag Feel

Status: Complete
Completed: 2026-11-19
Created: 2026-11-19
Surface: T10 piano roll, velocity lane
Depends on: T10, T30

## Problem

The velocity lane draws one vertical stem per note, so a note's extent is invisible.
Dragging a velocity bar also felt wrong: the value snapped to the pointer height at
drag start, the previous bar stayed painted under the preview, and the first drag after
opening the piano roll was the worst because the grabbed value was not the pointer's.

## Interview Decisions — 2026-11-19

- The horizontal line in the velocity lane marks the **note duration**: it runs from the
  note start to the note end at the note's velocity height, like the supplied reference.
- Drag symptoms reported by the user: the value jumps as soon as the drag starts, the old
  and new bar are visible together, and the value does not follow the pointer
  continuously. The jump is worst on the first drag after opening.

## Approved Behavior

- Velocity keeps its vertical bar. Each note also paints a thin horizontal segment from
  its start to its projected end, at the velocity height, in the same color as the bar
  (accent when selected).
- The horizontal segment is clipped to the lane. It follows the note's projected end, so
  trimmed, split, and repeated notes end where they actually sound.
- Only the velocity lane gets the extent line. CC lanes keep their current curves, points,
  and steps.
- Dragging a velocity point changes the value relative to the grab point: the value does
  not change until the pointer moves, then follows the vertical pointer delta. The
  grabbed value stays under the pointer instead of jumping to the pointer height.
- During a drag the lane paints one set of values, the preview, not the old values plus
  the preview.
- The lane repaints while a drag gesture is active so the preview tracks the pointer
  continuously.
- Values clamp to MIDI bounds (velocity 1–127, controllers 0–127). One drag is still one
  undoable edit on release.

## Scope

- `paint_values` velocity rendering and the velocity drag path in the piano roll.
- Regression tests for the note extent geometry and relative drag.
- Documentation and the T10 gallery snapshots for the velocity lane.

## Out of Scope

Changing the velocity scale, colors, lane height, selection model, CC editing semantics,
or adding insertion handles.

## Acceptance Criteria

- Grabbing a velocity bar at any height leaves the value unchanged until the pointer
  moves; moving up increases and moving down decreases by the pointer delta.
- While dragging, only the preview bar and its extent line are drawn.
- Each velocity bar has a horizontal extent line ending at the note end, clipped to the
  visible lane.
- CC lanes are unchanged.
- Automated tests, workspace gates, and regenerated T10 snapshots pass.

## Decisions

- 2026-11-19: relative dragging instead of absolute pointer height; it preserves the
  grabbed point and removes the first-drag jump without changing the value mapping.

## Evidence Archive

See [T31 history and verification](../evidence/T31-velocity-lane-extent-drag.md) for progress,
commands, results, failures and verification limits.
