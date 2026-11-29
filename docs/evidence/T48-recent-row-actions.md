# T48 — History and Verification

Historical record from [T48-recent-row-actions.md](../specs/T48-recent-row-actions.md), archived by P02 on 2026-11-29.
Read the specification for current requirements, decisions and status; earlier checkpoints may be superseded.

## Evidence

- Automated:
  - `selected_recent_row_carries_open_and_remove_and_the_chooser_keeps_open_other` (ui):
    only the selected row exposes Open, "Open…" is gone, "Open Other…" exists, and clicking
    the in-row Open and Remove runs one command each on the selected project.
  - `startup_accessible_controls_fit_both_review_widths` (ui), updated: at 760 and 1024 the
    missing case exposes Locate…, Remove, Open Other… and New Project inside the window; the
    incompatible case exposes Open disabled.
  - `chooser_keyboard_selects_and_opens_the_selected_recent_project` (ui) unchanged and passing.
  - Running `record_with_armed_audio_asks_only_for_an_untitled_project` no longer changes the
    modification time of the user's `recent-projects.json` (checked by hand before and after).
  - 2026-11-23: `cargo test --locked` 345 passed, 35 ignored (17 suites); `clef-ui` 127
    passed after the last edit; `cargo clippy --all-targets --locked -- -D warnings` clean;
    `cargo fmt --all --check` clean.
- GUI: the T07 gallery was re-rendered at 1024 and 760; the `t07-startup-*` and
  `t07-recovery-later-*` snapshots in `docs/UI/snapshots/egui/` show the new row. Not checked
  by eye in the running app.
