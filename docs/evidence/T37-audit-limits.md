# T37 — History and Verification

Historical record from [T37-audit-limits.md](../specs/T37-audit-limits.md), archived by P02 on 2026-11-29.
Read the specification for current requirements, decisions and status; earlier checkpoints may be superseded.

## Verification Evidence

### Automated (2026-11-20)

- L1: `inserts::tests::often_late_blocks_mark_the_effect_late_until_a_clean_window` (one late
  block and exactly 10 % are not Late; 25 % is; the state holds until a clean window clears
  it). A session-level test was not added: it needs a running effect worker; the mapping is
  covered by the gallery state.
- L2: `restart::tests::an_instrument_restart_runs_on_a_helper_while_the_broker_keeps_going`
  (fixture worker, ignored by default): `begin_restart` returns in under 50 ms, the helper
  holds the connection while the caller keeps polling, the new latency is returned and the
  connection processes again. Broker-level tests need an audio device and were not added.
- L3: `mixer::tests::a_fader_drag_survives_another_action_and_its_release_commits_when_idle`.
- L4: `tests::a_view_only_change_is_saved_silently_when_leaving_a_clean_saved_project`
  (session: untitled writes nothing, close and New write the view, a dirty project writes
  nothing) and `tests::closing_a_clean_project_with_only_view_changes_saves_without_a_prompt`
  (UI: no dialog, close waits for the session).
- Workspace: `cargo test --locked` 215 passed, 24 ignored; `cargo test -p clef-engine --lib --
  --ignored` 7 passed with the built worker; `cargo clippy --all-targets --locked -- -D
  warnings` and `cargo fmt --all --check` clean. Graphify code graph refreshed.

### GUI

- Gallery: `t12-late` at [1024](../UI/snapshots/egui/t12-late-1024.png) and
  [760](../UI/snapshots/egui/t12-late-760.png) points.

### Manual Checks (passed, reported by the user on 2026-11-20)

- GUI: drag a fader, press Play during the drag, release: the value stays and is undoable.
- GUI: scroll/zoom a saved project, quit: no prompt; reopen shows the view.
- Listening: an instrument that changes latency keeps its insert tails during the restart.
- Listening: a CPU-heavy insert shows Late and clears after lowering its load.
