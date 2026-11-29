# P01 — macOS CI

**Status:** In progress. Approved on 2026-11-29.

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
| Version-controlled Actions workflows for Clef | 0 | One workflow with a default job and a separate job for selected tests |
| Ignored tests in Cargo's default members | 36 source attributes | Record default-suite ignored count, separately executed count, and manual-only count |
| Remote verification and cache | No workflow baseline | Record green and red PR URLs, `main` run, per-job cold/warm durations and cache hits |
| Context for this task | 5,811 whitespace-separated words across the planning documents read (repository rules, original task index, UI index, T20 draft, fixture instructions, toolchain and submodule files, and RTK rules). Source excerpts, skill text, and other tool output are outside this count. | Report implementation words read by the same method, or measured tokens with their scope |

## Ignored-Test Inventory

The baseline covers the Clef default members and root integration tests. The vendored upstream host's test suites are outside those default members. The reasons below are the current source annotations. Runner eligibility is verified during implementation.

### [`crates/audio-io/src/lib.rs`](../../crates/audio-io/src/lib.rs)

- `native_t14_lists_input_devices` — lists the audio hardware of this machine.

### [`crates/engine/src/input.rs`](../../crates/engine/src/input.rs)

- `native_t14_captures_from_the_input_device` — requires an audio input device (an interface with inputs).

### [`crates/engine/src/inserts.rs`](../../crates/engine/src/inserts.rs)

- `serial_effects_run_in_order_and_bypass_skips_only_its_own_stage` — requires the built Clef worker, CLAP insert fixture and macOS WindowServer.
- `bypass_crossfades_instead_of_stepping_between_wet_and_dry` — requires the built Clef worker and macOS WindowServer.
- `bypass_and_an_effect_crash_keep_the_dry_path_aligned_and_later_effects_running` — requires the built Clef worker, CLAP insert fixture and macOS WindowServer.
- `a_late_block_outputs_dry_and_keeps_the_effect_running` — requires the built Clef worker and macOS WindowServer.
- `a_restart_request_is_served_off_the_processing_thread` — requires the built Clef worker and macOS WindowServer.
- `capture_saves_state_while_the_effect_stays_attached` — requires the built Clef worker and macOS WindowServer.

### [`crates/engine/src/restart.rs`](../../crates/engine/src/restart.rs)

- `an_instrument_restart_runs_on_a_helper_while_the_broker_keeps_going` — requires the built Clef worker and macOS WindowServer.

### [`crates/session/src/inserts.rs`](../../crates/session/src/inserts.rs)

- `nine_inserts_and_master_survive_ordered_edits_undo_and_reopen` — requires the bundled CLAP insert fixture and macOS WindowServer.

### [`crates/session/src/instruments.rs`](../../crates/session/src/instruments.rs)

- `offline_releases_the_instrument_worker_and_keeps_its_state` — requires built Clef, TestSynth and macOS WindowServer.

### [`crates/session/src/lib.rs`](../../crates/session/src/lib.rs)

- `native_t43_failed_loads_are_reported_per_track` — requires built Clef (the plugin worker).
- `native_t43_multi_bus_fixtures_play_their_main_output` — requires built Clef and the bundled T43 fixtures (scripts/t43_bundle_multi_bus_fixtures.py).
- `native_t43_installed_multi_bus_instruments_load` — requires built Clef, installed commercial VST3 instruments, an audio output and WindowServer.
- `native_new_tracks_loads_the_chosen_instrument_on_each_track` — requires built Clef, TestSynth and native worker WindowServer access.
- `native_t08_replacement_restores_an_isolated_workers_captured_state` — requires built Clef, TestSynth and native worker WindowServer access.
- `native_t10_delivers_mapped_and_raw_cc_to_isolated_instruments` — requires built Clef with the VST3 TestSynth and CLAP MIDI test fixtures.
- `native_t14_audio_track_plays_its_part_from_disk` — requires an audio output device.
- `native_t14_drift_correction_holds_a_separate_input_against_the_real_output` — requires an audio input device separate from the default output.
- `native_t14_records_an_armed_audio_track_from_the_input` — requires an audio device with inputs as the default output.
- `native_nth_capture_failure_preserves_disk_and_previous_successful_capture` — requires built Clef, two owned deterministic fixture workers and WindowServer.
- `commercial_changed_state_survives_multitrack_save_and_lazy_reopen` — requires saved commercial T03 projects, T02 state fixtures, built Clef and WindowServer.
- `native_multitrack_latency_notifications_rebuild_compensation_without_worker_failure` — requires explicitly rebuilt/bundled VST3/CLAP latency fixtures, saved EVO output and WindowServer.
- `native_eight_commercial_instruments_process_independently` — requires generated T04-Review.clef, eight commercial workers, saved output device, virtual MIDI and WindowServer.
- `native_t06_records_routes_reopens_and_plays_an_instrument_clip` — requires rebuilt Clef and TestSynth, a CoreAudio output and CoreMIDI virtual source.
- `native_multitrack_fixture_routing_and_failure_isolation` — opens saved T03 audio output, creates owned virtual MIDI and eight fixture workers; build Clef first.
- `native_t12_first_play_starts_on_an_aligned_graph` — requires local validation-output/T12-listening-v2.clef, its plugins, the saved output device and WindowServer.
- `native_audio_starts_by_itself_and_settings_scope_global_or_project` — opens the macOS default audio output and WindowServer.

### [`crates/ui/src/gallery.rs`](../../crates/ui/src/gallery.rs)

- `state_changes_keep_widget_ids_in_every_gallery_case` — slow: run after changing layout scopes, lists or panels.

### [`tests/editor_lifecycle.rs`](../../tests/editor_lifecycle.rs)

- `an_unavailable_editor_reply_does_not_terminate_the_worker` — requires the built Clef worker and macOS WindowServer.
- `test_synth_editor_opens_and_its_worker_keeps_processing` — requires built Clef, bundled TestSynth and macOS WindowServer.

### [`tests/insert_effects.rs`](../../tests/insert_effects.rs)

- `stereo_effect_workers_scan_process_restart_and_restore` — requires explicitly bundled T12 insert fixtures and macOS WindowServer.

### [`tests/t02_native.rs`](../../tests/t02_native.rs)

- `isolated_eframe_fixture_renders_exact_aligned_pcm24_without_overwriting` — requires macOS WindowServer and permission for local Unix sockets.
- `sdk_fixture_preserves_state_across_a_fresh_worker_and_renders_nonzero_audio` — requires rebuilt/bundled TestSynth, macOS WindowServer and local Unix sockets.

### [`tests/t03_native.rs`](../../tests/t03_native.rs)

- `scanner_returns_stable_instrument_identity_and_rejects_a_broken_bundle` — requires explicitly rebuilt/bundled TestSynth and native VST3 loading.
- `each_instrument_in_one_bundle_loads_by_id_and_restores_at_selected_sample_rate` — requires rebuilt/bundled TestSynth, WindowServer and local Unix sockets.
