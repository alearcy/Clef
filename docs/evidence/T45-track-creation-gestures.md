# T45 — History and Verification

Historical record from [T45-track-creation-gestures.md](../specs/T45-track-creation-gestures.md), archived by P02 on 2026-11-29.
Read the specification for current requirements, decisions and status; earlier checkpoints may be superseded.

## Implementation

- `crates/ui/src/transport.rs`: after the track rows, a click-sensing area spans the rows below
  the last drawn track (`content_height`, so search filtering and take lanes count) down to the
  Master row, or the whole rows area when no instrument track is shown. A double-click there
  hands its modifiers to `App::add_track_by_gesture` once the frame's borrows end.
- `crates/ui/src/lib.rs`: `add_track_by_gesture` maps no modifiers to Instrument and exactly
  Cmd-Shift to Bus, checks `enabled(Command::NewTracks)` (track limit, busy UI, dialogs) and
  sends `Action::AddTracks` with count 1, default name and no plugin. The session's existing
  `add_tracks` path adds the track as one undo step and selects it.
- The area is named for accessibility so the gallery gate passes.
- UI documentation: [arrangement view](../UI/views/arrangement.md#track-creation-gestures-t45).

## Verification

Automated (2026-11-22):

- `t45_double_click_modifiers_choose_the_new_track_kind`: none and Cmd-Shift send one action;
  Cmd, Shift, Option and Cmd-Option send none (R1–R3, R5).
- `t45_double_click_adds_nothing_at_the_track_limit` (R5).
- The session's `AddTracks` behavior (one undo step per track, bus naming) is covered by the
  existing session tests.
- `cargo fmt --all --check`, `cargo clippy --all-targets --locked -- -D warnings` and
  `cargo test --locked`: all pass.

GUI: confirmed by the user in the app on 2026-11-22 (A1–A5).
