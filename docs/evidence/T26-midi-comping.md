# T26 — History and Verification

Historical record from [T26-midi-comping.md](../specs/T26-midi-comping.md), archived by P02 on 2026-11-29.
Read the specification for current requirements, decisions and status; earlier checkpoints may be superseded.

## Implementation — 2026-11-19

- Schema v3 in `crates/model/src/project.rs`: project global mode, per-track mode, per-track
  take-lane view state, v2/v1 migration to v3, and validation of lane heights and names. The
  legacy `Arrangement::mode` stays readable for v2 files but is no longer written.
- `crates/model/src/midi/comp.rs` owns the virtual comp edit: track-wide use-whole-take, range
  selection, delete with the previous/next fallback, flatten, cut move, loop-source regeneration,
  and copying a take lane to standalone clips. Take IDs stay stable per clip; copied clips get new
  identities.
- `crates/session/src/lib.rs` captures the effective mode at Record, adds
  `SetTrackRecordMode`, `TrackView`, `CompEdit`, and `TakeToNewTrack`, records one history entry
  for each comp and mode action, keeps lane view state out of history, and shifts or clears lane
  state when a take is deleted or flattened. Comp edits are accepted while the transport plays
  and are refused during capture, count-in, pending transitions, or instrument loading.
- Commands add the global and track record modes, Show/Hide Take Lanes, Use Whole Take, Delete
  Take, Flatten Comp, Take to New Track, Rename Take, and Edit Take. None has a default shortcut.
- The arrangement adds the `T n` chip, lane rows with names and `Plays …` summaries, lane
  painting, comp-by-selection, cut dragging, seam resizing, inline rename, the lane menu, and
  double-click Edit Take. The inspector adds the track `Record mode` row; the transport chip
  keeps the global mode.
- The piano roll adds the Edit Take banner, the comp strip, dimmed out-of-comp events, and
  take-targeted edits. Take events are listed through `roll_take_events`; the comp is unchanged
  by an edit.

## Verification — 2026-11-19

Automated:

- `rtk cargo check --locked`, `rtk cargo build --locked`, `rtk cargo test --locked`,
  `rtk cargo fmt --all --check`, and
  `rtk cargo clippy --all-targets --locked -- -D warnings` all pass.
- The locked suite reports 153 passed and 12 explicitly selected native cases skipped.
- Model tests cover the attack rule, controller placement, multi-clip comp selection, delete
  fallback, flatten, cut clamping, take-to-new-track copying, loop-source regeneration, v2
  migration with default lanes, and lane height/name validation.
- Session tests cover track-mode precedence and undo/redo, one-step comp actions, take-to-track
  undo, comping while the transport plays, lane view state saved but absent from history, and
  save/reopen.
- The egui tests exercise a take-lane comp drag, a cut drag, the take note marks and their
  active/dimmed states, double-click opening the take, the take-lane menu, the take-view event
  listing, the T chip and both lane headers through AccessKit at 760 and 1024 points, command
  availability with no default shortcuts, and the global borderless button hover.

Not verified: live GUI gestures in the running app (double-click timing, seam hover cursor,
scroll behavior), listening, physical-keyboard timing, and real-component snapshots. Those stay
separate user evidence and are not claimed here.

## Completion — 2026-11-19

The user reviewed the delivered take lanes, take notes, three-dot menus, uniform borderless button
hover, and double-click Edit Take, then accepted the result and asked to close the task. T26 is
removed from the open task index; this specification is its completion record.

Final state: schema v3 with v2 migration, virtual comp and take editing, track record-mode
overrides, commands without default shortcuts, lane view state outside history, Take to New Track,
and the piano-roll Edit Take mode. The locked suite reports 153 passed and 12 explicitly selected
native cases skipped; check, build, format, and Clippy pass. GUI evidence is the user's accepted
session; listening and physical-keyboard timing were not separately recorded because T26 added no
new audio path.
