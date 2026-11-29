# T49 — History and Verification

Historical record from [T49-widget-id-stability.md](../specs/T49-widget-id-stability.md), archived by P02 on 2026-11-29.
Read the specification for current requirements, decisions and status; earlier checkpoints may be superseded.

## Verification — 2026-11-24

- Automated: `state_changes_keep_widget_ids` renders the whole app (`App::surface`: main surface
  plus every window and dialog) for ten gallery cases and, for each, dispatches 42 commands twice
  with Escape between, toggles take lanes and selection per track, toggles recording, clears and
  adds inserts, and removes tracks; it fails on a red outline or an ID-clash text. Before the
  fixes the full sweep reported 169 transitions (drawer 132, Editor→Mixer 18, track selection 11,
  bus removal 4, take lanes 4) and, once extended, 62 track removals; after them, none.
- Automated: the ignored `state_changes_keep_widget_ids_in_every_gallery_case` (all 70 cases,
  the startup cases and the history window) passes.
- `cargo test --locked`, `cargo clippy --all-targets --locked -- -D warnings` and
  `cargo fmt --all --check` pass.
- Not covered: pointer-driven transitions the sweep does not script (drags, menus opened by
  click, plugin editor windows, the detached panel's own viewport), and a hand check in the
  running app.
