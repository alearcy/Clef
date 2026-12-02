# T46 — History and Verification

Historical record from [T46-arrangement-bus-rows.md](../specs/T46-arrangement-bus-rows.md), archived by P02 on 2026-11-29.
Read the specification for current requirements, decisions and status; earlier checkpoints may be superseded.

## Implementation

- `crates/ui/src/transport.rs` (`timeline_surface`): the buses matching the search are listed
  beside the instrument tracks; the track rows lose `buses × row height` to the dock, and the
  wheel surface and vertical bar reach over it. The dock's space is allocated after the rows'
  scope, before the Master row. Bus rows are drawn by the same header loop as tracks, with
  the dock's clip rect and their own `RowLayout` (so a drag reorders only within its group, and
  a pending drop is applied to its own group). For a bus the loop skips the arm, uses
  `Target::Bus` for Mute/Solo, draws only the lane grid (no `Lane`, clips or recording), and
  does not scroll to a focused bus. Fit Height shares the height between tracks and buses.
- After the frame, rename Tab and Shift ranges use the order of the clicked row's group; the
  header menu leaves out Choose Instrument for a bus.
- The dock rows keep this frame's pre-zoom height during a height-zoom frame.
- UI documentation: [arrangement view](../UI/views/arrangement.md#bus-dock-t46).

## Verification

Automated (2026-11-22):

- `t46_buses_dock_above_the_master_row_and_stay_while_tracks_scroll` (gallery tests, rendered
  through `main_surface` with AccessKit): buses placed anywhere in the project order sit below
  every instrument track, in project order, above the Master row (R1); the dock does not move
  when the tracks scroll (R1); the search hides non-matching buses (R8). It caught a first
  version where the Master row was drawn over the dock.
- The removal, rename and reorder actions reuse the T41/T44 session paths and their tests.
- `cargo fmt --all --check`, `cargo clippy --all-targets --locked -- -D warnings` and
  `cargo test --locked`: all pass.

GUI: confirmed by the user in the app on 2026-11-22 (A1–A7).
