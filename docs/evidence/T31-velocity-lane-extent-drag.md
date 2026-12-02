# T31 — History and Verification

Historical record from [T31-velocity-lane-extent-drag.md](../specs/T31-velocity-lane-extent-drag.md), archived by P02 on 2026-11-29.
Read the specification for current requirements, decisions and status; earlier checkpoints may be superseded.

## Verification — 2026-11-19

- `velocity_extent_runs_from_the_note_start_to_its_projected_end` checks that the
  extent starts at the note tick, ends at the projected note end, stays at the velocity
  height, and clips at the lane edge.
- `velocity_drag_keeps_the_grabbed_value_until_the_pointer_moves` checks that grabbing
  below the tip does not change the value, that a 10-point move changes it by the
  pointer delta, and that it clamps to the MIDI range.
- `velocity_drag_previews_relative_to_the_grab_and_edits_once_on_release` drives the
  real lane with egui pointer events: no action is dispatched while dragging, and the
  release edit moves velocity 83 to 103 after a 10-point upward drag from a mid-stem
  grab, proving the value follows the grab offset instead of the pointer height.
- `cargo fmt --all --check`, `cargo check --locked`, `cargo test --locked` (127 passed,
  12 ignored), and `cargo clippy --all-targets --locked -- -D warnings` passed.
- The T10 gallery was regenerated at 760 and 1024 points; the velocity snapshots show
  the extent lines.
- Not exercised by hand in the running app: the drag feel and the first-drag behavior
  remain a user acceptance check.

## Implementation — 2026-11-19

- `paint_values` draws a one-pixel extent line from the note start to `event.end` for
  velocity only, in the bar color, clipped by the lane painter.
- `Gesture::Value` stores the press height; `velocity_dragged` turns the vertical pointer
  delta into a value anchored at the grabbed value. CC points use the same relative
  value path while keeping their absolute tick movement.
- The lane paints once per frame: the preview replaces the bar set instead of drawing
  over it. An active gesture requests a repaint.

## Completion — 2026-11-19

The user asked for a note-extent line in the velocity lane and for a smoother velocity
drag after reporting the first-drag jump and jitter. Both landed with three focused
tests, regenerated snapshots, and the documentation update.
