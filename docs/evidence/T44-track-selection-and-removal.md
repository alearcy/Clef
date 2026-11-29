# T44 — History and Verification

Historical record from [T44-track-selection-and-removal.md](../specs/T44-track-selection-and-removal.md), archived by P02 on 2026-11-29.
Read the specification for current requirements, decisions and status; earlier checkpoints may be superseded.

## Implementation (2026-11-22)

- Session: `Action::RemoveTrack(u64)` became `Action::RemoveTracks(Vec<u64>)`; the history entry
  `Edit::Tracks { slots, added }` holds one slot per track (removal order, descending index), and
  history seeks release and check every affected instrument worker (`workers_to_release`).
- UI: the header multi-selection lives in `ArrangementUi` (`track_selection`, `selection_anchor`,
  `selection_dropping`) and resets with the project. `App::selected_tracks` is the single source
  for commands, the context menu and the selection edge. Backspace/Delete are consumed by a
  focused header; the clip-area binding is unchanged.
- Window: `ViewportBuilder::with_maximized(true)`.
- Dialog keys: `primitives::window_frame::dialog_key` consumes plain Return/Escape unless a popup
  is open; each dialog maps them to its primary button and Cancel.
- Text inputs: `TextField` paints `Depth::Flat`; the take-lane rename and the value slider's typed
  entry paint the same flat body under a frameless editor.

## Verification

Automated (2026-11-22): `cargo fmt --all --check`, `cargo clippy --all-targets --locked -- -D
warnings` and `cargo test --locked` (300 passed, 30 ignored) pass. New tests:

- `removing_several_tracks_is_one_undo_step_that_restores_order_and_clips` (A3, R5);
- `a_bus_is_removed_with_its_sources_but_not_without_them` (R5);
- `t44_cmd_and_shift_clicks_build_the_track_selection` (A2, R3 labels and disabled commands);
- `t44_removal_asks_only_when_a_removed_track_holds_clips` (A1);
- `t44_backspace_on_a_focused_header_removes_the_track` (A4; fails with any other key);
- `text_field_body_is_flat` (R7);
- `t44_return_confirms_and_escape_cancels_a_confirmation` and
  `t44_escape_closes_the_new_tracks_dialog` (A7).

Gallery (A6): `t18-text-field`, `t18-search-field`, `t18-search-list` and `t18-command-palette`
snapshots regenerated in `docs/UI/snapshots/egui/` at 1024, 760 and 1024@2x.

GUI (user, 2026-11-22): R1–R7 confirmed working in the app, then R8 (dialog keys).
The unrelated clippy lint in `primitives/specimens.rs` (`push_str("o")`) was fixed to keep the
gate green.
