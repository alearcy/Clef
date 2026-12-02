# T36 — History and Verification

Historical record from [T36-audit-fixes.md](../specs/T36-audit-fixes.md), archived by P02 on 2026-11-29.
Read the specification for current requirements, decisions and status; earlier checkpoints may be superseded.

## Verification Evidence

### Engine (2026-11-20)

- E1: `bus_sum_restarts_every_block_when_a_callback_spans_several_blocks` (callbacks of 400,
  256 and 73 frames; impulse heard once, no callback allocation). Before the fix the same
  setup produced the impulse at frames 37, 165 and 293. The accumulator is now one frame per
  bus, cleared before each sample.
- E2: `every_block_of_a_long_callback_gets_its_own_routing_packet` (one 384-frame callback
  yields packets at 0, 128, 256; the impulse appears only in the first packet).
- E3: `bus_gain_applies_without_bus_inserts`. Additionally, bus Gain/fader changes on the
  callback path are now ramped per bus id (5 ms, same as channels) instead of stepping.
- E4/E5: track, live and routing brokers wait `idle_wait` (half a block, ~1.3 ms at 48 kHz)
  instead of 100 µs; the routing worker waits 8× that while it has no chains, and now requests
  audio thread priority. Wake-ups drop from ~10,000/s to ~750/s per broker.
- E6: `republishing_an_arrangement_keeps_the_plans_of_unchanged_tracks`; brokers call
  `replace_plan` only when their plan `Arc` changed. Cost: the engine keeps one copy of the
  published clips to detect unchanged tracks.
- `cargo test -p clef-engine`: 52 passed, 3 ignored (native fixtures);
  `cargo clippy -p clef-engine --all-targets -- -D warnings`: clean.

### Plugin hosting (2026-11-20)

- P1: protocol tests in `crates/plugin-host/src/rpc.rs`:
  `late_effect_block_is_dry_and_its_reply_resumes_mid_frame_then_is_discarded` (a late reply
  split mid-frame returns `None` in under 30 ms, then the next block receives its own reply;
  the discarded reply's restart request is carried), and
  `outstanding_blocks_are_bounded_and_only_a_sustained_stall_fails` (six late blocks send only
  two requests; the connection fails only after the stall limit). Also
  `out_of_sequence_audio_reply_fails_the_connection`. Native fixture test (ignored, run):
  `a_late_block_outputs_dry_and_keeps_the_effect_running` (30 ms worker delay with a 2 ms
  budget gives the dry block, the next block is wet, no effect error, worker alive).
- P2: native fixture test (ignored, run): `a_restart_request_is_served_off_the_processing_thread`
  (every block returns in under 50 ms and stays dry until the helper finishes, then
  `process` requests the structural restart and the effect processes again without an error).
- P3: native fixture test (ignored, run): `capture_saves_state_while_the_effect_stays_attached`
  (an active insert captures its edited state and keeps processing).
- P4: no automated test: no available fixture calls `performEdit` without user input. Evidence:
  the bridge builds with `-Wall -Wextra` (no new warnings); `tests/insert_effects.rs`
  (VST3 and CLAP insert fixtures, ignored, run) and the native session tests below pass through
  the new save path. GUI evidence (edit an open VST3 editor while stopped, then save and
  reopen) is pending.
- P5: `control_timeout_terminates_the_worker_so_a_stale_reply_is_never_read` (the child is
  reaped right after the timeout; a later call fails instead of reading the stale reply).
- P6: `audio_waits_do_not_round_up_to_whole_milliseconds` (fastest of ten 300 µs waits measured
  339 µs; the previous poll waited at least 1 ms).
- P7: `only_load_editor_open_and_restore_keep_long_control_limits`.
- `cargo test -p clef-plugin-host`: 21 passed (the existing quarantine test
  `quarantine_survives_reopen_and_keeps_other_entries_and_formats_independent` failed in 2 of
  about 15 runs with "registry busy" and passed on rerun. The likely cause is a test that spawns
  a child process (`sleep`) while the lock file is open, so the child briefly holds the lock.
  The existing editor test already did this, and the new P5 test spawns one too; the quarantine
  code is unchanged). `cargo test -p clef-engine`: 53 passed, 6 ignored; all 6 ignored insert tests
  passed with `--ignored`. Native session tests passed with `--ignored`:
  `native_t08_replacement_restores_an_isolated_workers_captured_state`,
  `offline_releases_the_instrument_worker_and_keeps_its_state`, and
  `nine_inserts_and_master_survive_ordered_edits_undo_and_reopen`; and
  `tests/insert_effects.rs`. `cargo clippy --all-targets -- -D warnings`: clean.

### Session and UI (2026-11-20)

- S1: `volatile_diagnostics_refresh_at_most_once_per_second` (a changing engine-like counter
  is republished only after 1 s) and `idle_polls_inside_one_second_publish_no_new_view`.
  The existing `unchanged_idle_snapshots_do_not_repaint_but_commands_still_complete` passes.
- S2: `send_level_previews_are_transient_and_the_commit_is_one_edit` (session: previews leave
  the project, dirty state and history alone, and the commit is one undo step; cancel and New
  clear the preview) and `send_drags_preview_without_busy_state_and_the_release_always_commits`
  (UI: drags never set busy; a release during another action commits once the session is idle).
  GUI evidence pending.
- S3: `live_preview_matches_a_full_rebuild_for_every_poll` (looped and linear windows,
  irregular polls, controllers, packets before the window, and a late packet after a wrap).
- S4: no automated test. Without audio, reconciling inserts cannot fail, and with the
  fixtures it does not fail. Evidence: code order, and the native history tests listed below.
- Native session tests: all 10 ignored session tests passed with `--ignored`
  (`--test-threads=1`, 47 s), including `native_t06_records_routes_reopens_and_plays_an_instrument_clip`
  (live preview while recording), `native_t08_replacement_restores_an_isolated_workers_captured_state`,
  `nine_inserts_and_master_survive_ordered_edits_undo_and_reopen` and the commercial-instrument
  state tests (shared instrument state).
- S5: `plugin_paths_are_cached_and_rechecked_on_the_rescan_cadence` (a bundle created after the
  first check stays Missing until the next rescan).
- S6: `file_picker_lists_a_folder_once_until_navigation`.
- S7: `shared_instrument_state_keeps_the_container_byte_identical` (exact container bytes,
  shared bytes after clone, and the same state payload when re-encoding local
  `validation-output/*.clef` projects).
- S8: `arrangement_scroll_and_zoom_never_start_an_autosave` (no checkpoint while only the view
  changed; the next real autosave contains the view). The existing arrangement view
  save/reopen test passes.
- S9: `a_one_note_clip_edit_stores_only_the_changed_clip_and_round_trips` (a one-note edit in
  a 16-clip track costs two clips, under a quarter of the track; undo and redo restore
  the exact lists; a stale redo is rejected).
- Workspace: `cargo test --locked` passed (session 38 passed, 10 ignored; UI 55; model 44;
  engine 53, 6 ignored). `cargo clippy --all-targets --locked -- -D warnings` and
  `cargo fmt --all --check` are clean.

### Integration (2026-11-20)

- The quarantine "registry busy" flake was fixed: `update_kind` now retries the registry lock
  for up to 0.5 s (a child spawned by another thread briefly shares the lock descriptor between
  fork and exec). `cargo test -p clef-plugin-host` then passed 15 of 15 consecutive runs.
- Whole workspace after all three parts: `cargo test --locked` 211 passed, 23 ignored;
  `cargo clippy --all-targets --locked -- -D warnings` and `cargo fmt --all --check` clean.
  Graphify code graph refreshed.

### Known Limits and Remaining Evidence

- A plugin that is often late alternates wet and dry blocks instead of being quarantined (P1);
  T37 keeps this by decision and adds a Late warning. See [T37](../specs/T37-audit-limits.md).
- Instrument reconfigure in the track and live brokers stays synchronous (outside P2); moved
  off the broker thread by [T37](../specs/T37-audit-limits.md).
- A fader drag was cancelled, not committed, when another action started during the drag;
  [T37](../specs/T37-audit-limits.md) makes the release always commit.
- With S8, closing after only scrolling or zooming did not prompt, so that view change was lost;
  [T37](../specs/T37-audit-limits.md) saves it silently when leaving a clean, saved project.

## Completion (2026-11-21)

The user confirmed on 2026-11-21 the remaining GUI evidence, P4 (edit an open VST3 editor
while stopped, save, reopen) and S2 (send drag during another action), and the listening
evidence, E1/E2 (bus routing with a device buffer above 128 frames) and E3 (bus Gain without
inserts). Workspace at closure: `cargo test --locked` 227 passed, 26 ignored; clippy and
`cargo fmt --all --check` clean.
