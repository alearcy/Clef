# T32 — History and Verification

Historical record from [T32-piano-roll-lane-id-stability.md](../specs/T32-piano-roll-lane-id-stability.md), archived by P02 on 2026-11-29.
Read the specification for current requirements, decisions and status; earlier checkpoints may be superseded.

## Verification — 2026-11-19

- New app-level regression `switching_arrangement_clip_does_not_flash_a_widget_rect_warning`
  renders the full surface, locates both arrangement clips from their painted rects,
  clicks A, B, A with real pointer events, and asserts that no 2-pixel red warning shape is
  painted. It fails when the lane uses `clip.id()` and passes with the slot id.
- `cargo fmt --all --check`, `cargo check --locked`, `cargo test --locked` (128 passed,
  12 ignored), and `cargo clippy --all-targets --locked -- -D warnings` passed.
- Not exercised by hand in the running app after the change; the regression reproduces the
  click sequence and the one-frame shape.
- Debug instrumentation used during the investigation (logging, extra egui options, clip
  prints, temporary tests, dev dependency) was removed.

## Implementation — 2026-11-19

- `PianoRoll::show` uses `ui.push_id(("piano-roll-lane", index))` for the lane slot.
- `note_focus` takes the clip id and includes it in its widget id.
- `point_id` takes the clip id; `ValueFocus` carries it for velocity and controller points.
