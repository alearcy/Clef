# T32 — Piano Roll Lane Id Stability

Status: Complete
Completed: 2026-11-19
Created: 2026-11-19
Surface: T10 piano roll, lane stack
Depends on: T10, T30, T31

## Problem

With the piano roll open, clicking one arrangement clip and then another painted a red
border around the editor for one frame. It was not an egui id clash: the border came from
egui's debug `warn_if_rect_changes_id` heuristic, which draws a 2-pixel red rectangle when
the same rect is occupied on consecutive frames by different widget ids, one of which
disappeared.

Every egui `Ui` is registered as a widget rect. The piano roll wrapped each clip lane in
`ui.push_id(clip.id())`. Switching the edited clip replaced that lane `Ui` with a new id at
the same rect, so the heuristic reported it even though the ids were intentionally
different.

## Requirement

The clip-lane slot must keep a stable id while the piano roll is open. Per-clip identity
must move into the widgets that actually edit clip data, so switching clips cannot make one
clip's note or value focus widget inherit another clip's identity.

## Approved Behavior

- A lane slot is keyed by its stack position, not by the clip id.
- Note and velocity/controller point focus ids include the clip id.
- Selection, editing, playback, and the visible layout do not change.
- The egui warning stays enabled; the instability is removed rather than suppressed.

## Acceptance Criteria

- Clicking clip A, then clip B, then clip A in the arrangement while the piano roll is open
  paints no widget-rect warning on any frame.
- Note and point focus ids are unique per clip even when two clips project the same
  `EventId` at the same tick.
- Existing piano roll tests and workspace gates pass.

## Decisions

- 2026-11-19: key the lane slot by stack position and salt data widgets with the clip id,
  instead of disabling `warn_if_rect_changes_id`.

## Evidence Archive

See [T32 history and verification](../evidence/T32-piano-roll-lane-id-stability.md) for progress,
commands, results, failures and verification limits.
