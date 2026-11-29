# P01 — macOS CI

**Status:** Completed on 2026-11-29. **Approved:** 2026-11-29.

## Goal

Run Clef's existing automated checks in GitHub Actions on every pull request and push to `main`, with a separate job for tests requiring additional setup.

## Constraints

- Use GitHub-hosted `macos-15` ([runner reference](https://docs.github.com/en/actions/reference/runners/github-hosted-runners)) and verify `arm64` in the run. Use the Rust channel and components from `rust-toolchain.toml`. Check out `vendor/vst3sdk` recursively at its recorded revision.
- Cache Cargo downloads and `target/`, keyed by architecture, resolved Rust version, dependency inputs, and SDK revision. Use direct `cargo fmt --all --check`, `cargo clippy --all-targets --locked -- -D warnings`, and `cargo test --locked` because CI does not provide `rtk`.
- Build and bundle TestSynth using the existing repository procedure. Run eligible ignored tests by exact name in the separate job. Start with the T03 TestSynth scan and the extended gallery sweep. Verify fixture setup, worker launch, local sockets, and WindowServer on the hosted runner before admitting other cases. Require each selected command to run its intended test and fail on a missing fixture, missing test, or failed assertion.
- Preserve app behavior and the default Cargo test selection. Keep a specific `#[ignore = "reason"]` on each ignored case, and record which cases run in the separate job and why each remaining case needs local verification.
- Update root `AGENTS.md` to require green CI on the task revision and completion of the manual checks in its specification. Add closeout reporting for commands and results, CI status, context words read or saved (or tokens when measured), and remaining manual checks. Match existing Conventional Commits with the task ID, for example `ci(P01): add macOS checks`. Create a sibling `CLAUDE.md` containing only `@AGENTS.md` in every repository-owned directory with an `AGENTS.md`, including the root.

## Acceptance

- Link a green PR with both jobs passing and a separate red test PR with an intentional, reversible failure in an existing check. Keep the failing change off `main`. Record the failing step and verify the workflow also runs on a push to `main`.
- Link verified runner and cache results, name every test that ran in the separate job, and account for all 36 Clef cases below. Commercial plugins, physical devices, listening, and any unsupported graphical checks remain manual where specified.

## Before and After

| Measure | Before | After |
| --- | --- | --- |
| Version-controlled Actions workflows for Clef | 0 | One workflow with a default job and a separate fixture job |
| Ignored tests in Cargo's default members | 36 source attributes | 36 still ignored by default, 23 executed by exact name in the fixture job, 13 local-only |
| Remote verification and cache | No workflow baseline | Green and red PRs below. Job durations, cache results and push verification are recorded in the implementation PR. |
| Context for this task | 5,811 whitespace-separated words across the planning documents read (repository rules, original task index, UI index, T20 draft, fixture instructions, toolchain and submodule files, and RTK rules). | 1,695 words measured across a subset of fixture/build files and source excerpts read during implementation. Tool output, skill text, and other excerpts are outside these counts. |

## Verification

- [Implementation PR](https://github.com/alearcy/Clef/pull/1). The initial green run passed format, Clippy and the 379 default tests, plus 23 additional cases for the VST3 and CLAP fixtures, workers, native editors and egui gallery. The runner resolved Rust 1.100.0 for `aarch64-apple-darwin` and checked out the recursive SDK at `3cdf9ca5d1f5b1b21e0a86832aa4abe55607bd96`. See the [green attempt](https://github.com/alearcy/Clef/actions/runs/46265418905/attempts/1).
- [Negative-control PR](https://github.com/alearcy/Clef/pull/2). Its [formatting step failed on intentional whitespace](https://github.com/alearcy/Clef/actions/runs/46264920938/job/141352660419) and the fixture job passed. The PR was closed without merging.
- The first green attempt took 4m 23s for checks with an empty cache and 4m 59s for fixtures after restoring a cache from an earlier PR revision. The [same-commit rerun](https://github.com/alearcy/Clef/actions/runs/46265418905/attempts/2) verifies reuse of the exact cache keys. See the [main push history](https://github.com/alearcy/Clef/actions/workflows/macos-ci.yml?query=branch%3Amain+event%3Apush) and the implementation PR for the first push result.
- Local `rtk cargo check --locked`, `rtk cargo fmt --all --check`, `rtk cargo clippy --all-targets --locked -- -D warnings`, `rtk cargo test --locked`, and `rtk cargo build --locked` passed. The default test run passed 379 tests and ignored 36. The corrected restart test passed three focused runs with local socket and WindowServer access.
- Clippy 1.100 required equivalent edits to an engine test loop and a single-command UI loop. The insert restart regression now checks the existing dry-to-wet transition when a fixture restarts at the same latency. These changes preserve application behavior.
- The 13 local-only cases depend on a specific local project, an installed plugin or audio hardware. Physical hardware, listening and human visual assessment stay in the task-specific acceptance checks.

## Ignored-Test Inventory

The baseline covers the Clef default members and root integration tests. The vendored upstream host's test suites are outside those default members. The reasons below are the source annotations. **CI** marks the 23 cases run in the fixture job. The other 13 run locally when their prerequisites are available.

### [`crates/audio-io/src/lib.rs`](../../crates/audio-io/src/lib.rs)

- `native_t14_lists_input_devices` — lists the audio hardware of this machine.

### [`crates/engine/src/input.rs`](../../crates/engine/src/input.rs)

- `native_t14_captures_from_the_input_device` — requires an audio input device (an interface with inputs).

### [`crates/engine/src/inserts.rs`](../../crates/engine/src/inserts.rs)

- `serial_effects_run_in_order_and_bypass_skips_only_its_own_stage` — **CI.** requires the built Clef worker, CLAP insert fixture and macOS WindowServer.
- `bypass_crossfades_instead_of_stepping_between_wet_and_dry` — **CI.** requires the built Clef worker and macOS WindowServer.
- `bypass_and_an_effect_crash_keep_the_dry_path_aligned_and_later_effects_running` — **CI.** requires the built Clef worker, CLAP insert fixture and macOS WindowServer.
- `a_late_block_outputs_dry_and_keeps_the_effect_running` — **CI.** requires the built Clef worker and macOS WindowServer.
- `a_restart_request_is_served_off_the_processing_thread` — **CI.** requires the built Clef worker and macOS WindowServer.
- `capture_saves_state_while_the_effect_stays_attached` — **CI.** requires the built Clef worker and macOS WindowServer.

### [`crates/engine/src/restart.rs`](../../crates/engine/src/restart.rs)

- `an_instrument_restart_runs_on_a_helper_while_the_broker_keeps_going` — **CI.** requires the built Clef worker and macOS WindowServer.

### [`crates/session/src/inserts.rs`](../../crates/session/src/inserts.rs)

- `nine_inserts_and_master_survive_ordered_edits_undo_and_reopen` — **CI.** requires the bundled CLAP insert fixture and macOS WindowServer.

### [`crates/session/src/instruments.rs`](../../crates/session/src/instruments.rs)

- `offline_releases_the_instrument_worker_and_keeps_its_state` — **CI.** requires built Clef, TestSynth and macOS WindowServer.

### [`crates/session/src/lib.rs`](../../crates/session/src/lib.rs)

- `native_t43_failed_loads_are_reported_per_track` — **CI.** requires built Clef (the plugin worker).
- `native_t43_multi_bus_fixtures_play_their_main_output` — **CI.** requires built Clef and the bundled T43 fixtures (scripts/t43_bundle_multi_bus_fixtures.py).
- `native_t43_installed_multi_bus_instruments_load` — requires built Clef, installed commercial VST3 instruments, an audio output and WindowServer.
- `native_new_tracks_loads_the_chosen_instrument_on_each_track` — **CI.** requires built Clef, TestSynth and native worker WindowServer access.
- `native_t08_replacement_restores_an_isolated_workers_captured_state` — **CI.** requires built Clef, TestSynth and native worker WindowServer access.
- `native_t10_delivers_mapped_and_raw_cc_to_isolated_instruments` — **CI.** requires built Clef with the VST3 TestSynth and CLAP MIDI test fixtures.
- `native_t14_audio_track_plays_its_part_from_disk` — requires an audio output device.
- `native_t14_drift_correction_holds_a_separate_input_against_the_real_output` — requires an audio input device separate from the default output.
- `native_t14_records_an_armed_audio_track_from_the_input` — requires an audio device with inputs as the default output.
- `native_nth_capture_failure_preserves_disk_and_previous_successful_capture` — **CI.** requires built Clef, two owned deterministic fixture workers and WindowServer.
- `commercial_changed_state_survives_multitrack_save_and_lazy_reopen` — requires saved commercial T03 projects, T02 state fixtures, built Clef and WindowServer.
- `native_multitrack_latency_notifications_rebuild_compensation_without_worker_failure` — requires explicitly rebuilt/bundled VST3/CLAP latency fixtures, saved EVO output and WindowServer.
- `native_eight_commercial_instruments_process_independently` — requires generated T04-Review.clef, eight commercial workers, saved output device, virtual MIDI and WindowServer.
- `native_t06_records_routes_reopens_and_plays_an_instrument_clip` — requires rebuilt Clef and TestSynth, a CoreAudio output and CoreMIDI virtual source.
- `native_multitrack_fixture_routing_and_failure_isolation` — opens saved T03 audio output, creates owned virtual MIDI and eight fixture workers; build Clef first.
- `native_t12_first_play_starts_on_an_aligned_graph` — requires local validation-output/T12-listening-v2.clef, its plugins, the saved output device and WindowServer.
- `native_audio_starts_by_itself_and_settings_scope_global_or_project` — opens the macOS default audio output and WindowServer.

### [`crates/ui/src/gallery.rs`](../../crates/ui/src/gallery.rs)

- `state_changes_keep_widget_ids_in_every_gallery_case` — **CI.** slow: run after changing layout scopes, lists or panels.

### [`tests/editor_lifecycle.rs`](../../tests/editor_lifecycle.rs)

- `an_unavailable_editor_reply_does_not_terminate_the_worker` — **CI.** requires the built Clef worker and macOS WindowServer.
- `test_synth_editor_opens_and_its_worker_keeps_processing` — **CI.** requires built Clef, bundled TestSynth and macOS WindowServer.

### [`tests/insert_effects.rs`](../../tests/insert_effects.rs)

- `stereo_effect_workers_scan_process_restart_and_restore` — **CI.** requires explicitly bundled T12 insert fixtures and macOS WindowServer.

### [`tests/t02_native.rs`](../../tests/t02_native.rs)

- `isolated_eframe_fixture_renders_exact_aligned_pcm24_without_overwriting` — **CI.** requires macOS WindowServer and permission for local Unix sockets.
- `sdk_fixture_preserves_state_across_a_fresh_worker_and_renders_nonzero_audio` — **CI.** requires rebuilt/bundled TestSynth, macOS WindowServer and local Unix sockets.

### [`tests/t03_native.rs`](../../tests/t03_native.rs)

- `scanner_returns_stable_instrument_identity_and_rejects_a_broken_bundle` — **CI.** requires explicitly rebuilt/bundled TestSynth and native VST3 loading.
- `each_instrument_in_one_bundle_loads_by_id_and_restores_at_selected_sample_rate` — **CI.** requires rebuilt/bundled TestSynth, WindowServer and local Unix sockets.
