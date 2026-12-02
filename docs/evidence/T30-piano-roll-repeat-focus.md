# T30 — History and Verification

Historical record from [T30-piano-roll-repeat-focus.md](../specs/T30-piano-roll-repeat-focus.md), archived by P02 on 2026-11-29.
Read the specification for current requirements, decisions and status; earlier checkpoints may be superseded.

## Verification — 2026-11-19

- Regression `repeated_clip_projections_get_distinct_point_focus_ids` in
  `crates/ui/src/piano_roll.rs` builds a clip, resizes it with `repeat: true`, confirms
  that all four projections share one source `EventId`, and asserts that their point
  focus ids are distinct. With the tick removed again the same test fails
  (one id for four projections), so it guards the exact defect.
- `cargo fmt --all --check`, `cargo check --locked`, `cargo test --locked` (124 passed,
  12 ignored), and `cargo clippy --all-targets --locked -- -D warnings` passed.
- Not verified by hand in the running app: the fix removes the egui id clash by
  construction, and the regression proves the id uniqueness the detector checks.
- The code graph was refreshed with `graphify update .`; documentation nodes were not
  re-extracted because no semantic backend key is configured.

## Completion — 2026-11-19

The user asked to verify the red overlay in the velocity lane and then to proceed with
the proposed fix. `point_id` in `crates/ui/src/primitives/piano_roll.rs` now includes
the projected tick, and both velocity and controller lanes build their focus widgets
through it. The T10 follow-up note links back here.
