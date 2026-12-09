"""Build and run the implemented T20 scenarios; never regenerate reference audio."""
import argparse
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import platform
import signal
import subprocess
import sys
import time
import uuid


ROOT = Path(__file__).resolve().parents[1]
SCENARIOS = {
    "deterministic": [
        ("clef-engine", "multitrack::manual::tests::silent_engine_advances_without_devices_at_both_rates"),
        ("clef-engine", "multitrack::manual::tests::missing_worker_packet_times_out_without_advancing_the_failed_packet"),
        ("clef-session", "regression::tests::isolated_session_history_save_and_reopen_use_the_manual_engine"),
        ("clef-session", "regression::tests::timeline_settings_survive_save_and_reopen"),
        ("clef-session", "regression::tests::pcm_oracle_rejects_alignment_gain_polarity_and_length_errors"),
        ("clef-ui", "control::tests::disabled_unknown_and_duplicate_requests_never_complete_as_executed"),
        ("clef-ui", "control::tests::file_scope_rejects_parent_escape_and_symlink_targets"),
        ("clef-ui", "control::tests::command_failure_is_correlated_only_to_its_action_tickets"),
        ("clef-ui", "control::tests::screenshot_retries_and_accepts_only_its_root_viewport_reply"),
        ("clef-engine", "take::tests::input_published_ahead_of_the_output_clock_cannot_extend_a_stopped_take"),
        ("clef-session", "regression::recording_tests::synthetic_group_recording_has_exact_media_waveforms_and_one_undo_step"),
        ("clef-session", "regression::recording_tests::count_in_loop_punch_and_record_modes_feed_grouped_comp_fades_and_flatten"),
        ("clef-session", "regression::recording_tests::forced_termination_recovers_real_capture_without_changing_the_saved_project"),
        ("clef-session", "regression::migration_tests::legacy_projects_migrate_through_session_without_rewriting_source"),
        ("clef-session", "regression::migration_tests::package_migration_preserves_exact_media_and_rejected_operations_are_atomic"),
        ("clef-session", "regression::media_tests::import_of_every_format_edits_parts_with_undo_and_renders_exact_media"),
        ("clef-session", "regression::media_tests::missing_media_relinks_inside_audio_folder_and_converts_rate"),
        ("clef-session", "regression::take_tests::audio_slip_take_gain_and_solo_take_render_exactly_and_survive_history_and_reopen"),
        ("clef-session", "regression::take_tests::audio_take_to_new_track_renders_the_take_and_delete_take_keeps_the_comp_with_undo_redo"),
        ("clef-session", "regression::take_tests::midi_lane_comp_and_edit_take_workflow_survives_undo_redo_and_reopen"),
        ("clef-session", "regression::transport_tests::loop_playback_wraps_at_the_exact_loop_end_sample_across_passes"),
        ("clef-session", "regression::transport_tests::content_after_an_edited_tempo_change_lands_on_the_tempo_map_sample"),
        ("clef-session", "regression::transport_tests::fader_gesture_survives_play_and_commits_one_undo_step"),
        ("clef-session", "regression::transport_tests::long_take_with_uneven_input_cadence_keeps_every_frame_once_and_aligned"),
    ],
    "native": [
        ("clef-session", "instruments::tests::offline_releases_the_instrument_worker_and_keeps_its_state"),
        ("clef-session", "regression::tests::native_session_audio_matches_reference_across_rates_and_partitions"),
        ("clef-session", "regression::recording_tests::native_synthetic_midi_uses_real_capture_routing_modes_history_and_reopen"),
        ("clef-session", "regression::instrument_tests::offline_template_brings_instruments_online_one_at_a_time_with_exact_audio"),
        ("clef-session", "regression::instrument_tests::instrument_bypass_mutes_its_output_while_the_worker_keeps_processing"),
    ],
    "egui": [
        ("clef-ui", "arrangement::tests::pointer_move_uses_a_shared_time_and_track_delta"),
        ("clef-ui", "gallery::tests::dragging_on_an_audio_take_lane_in_the_app_sends_a_comp"),
        ("clef-ui", "gallery::tests::chooser_keyboard_selects_and_opens_the_selected_recent_project"),
        ("clef-ui", "gallery::tests::t15_mixer_strip_click_selects_the_channel_and_reveals_it"),
        ("clef-ui", "gallery::tests::t15_send_bypass_glyph_click_reaches_the_session"),
        ("clef-ui", "gallery::tests::t15_add_send_menu_can_create_a_bus_or_pick_an_existing_one"),
        ("clef-ui", "piano_roll::tests::pointer_selection_targets_the_owning_clip_for_keyboard_edit_and_audition"),
        ("clef-ui", "piano_roll::tests::velocity_drag_previews_relative_to_the_grab_and_edits_once_on_release"),
        ("clef-ui", "primitives::menu_bar::tests::keyboard_opens_moves_between_menus_picks_and_escapes"),
        ("clef-ui", "harness_tests::t20_m13_pointer_loop_locator_drags_reach_the_session_as_one_edit_each"),
        ("clef-ui", "harness_tests::t20_m68_take_gain_and_fade_drags_preview_then_commit_one_edit"),
        ("clef-ui", "harness_tests::t20_m59_a_recovered_recording_is_arranged_with_its_waveform"),
    ],
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--scenario", choices=["all", "gui", *SCENARIOS], default="all")
    parser.add_argument("--ci", action="store_true", help="Use direct tools on CI without RTK")
    parser.add_argument("--reports", type=Path, default=ROOT / "docs/evidence/reports/T20")
    args = parser.parse_args()
    stamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    output = args.reports.resolve() / f"{stamp}-{uuid.uuid4().hex[:8]}"
    output.mkdir(parents=True, exist_ok=False)
    prefix = [] if args.ci else ["rtk", "proxy"]
    report = {
        "suite_version": 1,
        "scope": "Implemented T20 scenarios only; full T20 acceptance remains open",
        "platform": platform.platform(),
        "clock": {"rates": [44100, 48000], "partitions": [128, 73], "seed": 0},
        "commands": [], "fixtures": {}, "references": {}, "status": "failed",
        "remaining": ["full_gui_and_manual_acceptance", "historical_workflow_coverage_gaps", "final_ci"],
    }

    def run(command, phase, env=None, allowed=(0,)):
        number = len(report["commands"])
        log = output / f"{number:02d}-{phase}.log"
        started = time.monotonic()
        with log.open("w") as stream:
            try:
                process = subprocess.Popen(prefix + command, cwd=ROOT, stdout=stream,
                                           stderr=subprocess.STDOUT, start_new_session=True,
                                           env={**os.environ, **(env or {})})
                code = process.wait(timeout=300)
            except subprocess.TimeoutExpired:
                os.killpg(process.pid, signal.SIGKILL)
                process.wait()
                code = "timeout"
        report["commands"].append({"command": command, "phase": phase,
                                   "seconds": time.monotonic() - started,
                                   "exit": code, "log": log.name})
        if code not in allowed:
            raise RuntimeError(f"command failed ({code}): {command}; see {log}")
        return log.read_text()

    def digest(path):
        return hashlib.sha256(path.read_bytes()).hexdigest()

    try:
        report["revision"] = run(["git", "rev-parse", "HEAD"], "revision").strip()
        report["working_tree"] = run(["git", "status", "--short"], "working-tree")
        report["toolchain"] = run(["rustc", "-vV"], "toolchain")
        selected = [group for group in SCENARIOS if args.scenario in (group, "all")]
        want_gui = args.scenario in ("all", "gui")
        if "native" in selected or want_gui:
            for command in [
                ["cargo", "build", "--locked", "-p", "clef"],
                ["cargo", "build", "--locked", "-p", "vst3-host-testplug", "--features", "clef-latency-fixture", "--target-dir", "target/latency-vst3"],
                ["cargo", "build", "--locked", "-p", "clef-clap-latency-fixture"],
                ["cargo", "build", "--locked", "-p", "vst3-host-testplug", "--features", "clef-insert-fixture", "--target-dir", "target/t12-vst3-fixture"],
                ["cargo", "build", "--locked", "-p", "clef-clap-latency-fixture", "--features", "effect-fixture", "--target-dir", "target/t12-clap-fixture"],
                [sys.executable, "scripts/t02_bundle_latency_fixtures.py"],
                [sys.executable, "scripts/t12_bundle_insert_fixtures.py"],
            ]:
                run(command, "build")
            run(["cargo", "build", "--locked", "-p", "vst3-host-testplug"], "build")
            run(["bash", "vendor/rust-vst3-host/scripts/bundle-test-plugin.sh"], "build",
                {"CARGO_TARGET_DIR": str(ROOT / "target"), "PROFILE": "debug"})
            for name, bundle_root, extension, library, feature in [
                ("ClefLatencyVST3", "validation-output/fixtures", "vst3",
                 "latency-vst3/debug/libvst3_host_testplug.dylib", "clef-latency-fixture"),
                ("ClefInsertVST3", "validation-output/fixtures", "vst3",
                 "t12-vst3-fixture/debug/libvst3_host_testplug.dylib", "clef-insert-fixture"),
                ("ClefLatencyCLAP", "validation-output/fixtures", "clap",
                 "debug/libclef_clap_latency_fixture.dylib", "default"),
                ("ClefInsertCLAP", "validation-output/fixtures", "clap",
                 "t12-clap-fixture/debug/libclef_clap_latency_fixture.dylib", "effect-fixture"),
                ("TestSynth", "vendor/rust-vst3-host/test_plugins", "vst3",
                 "debug/libvst3_host_testplug.dylib", "default"),
            ]:
                binary = ROOT / bundle_root / f"{name}.{extension}/Contents/MacOS/{name}"
                checksum = digest(binary)
                if checksum != digest(ROOT / "target" / library):
                    raise RuntimeError(f"stale fixture: {name}")
                report["fixtures"][name] = {"sha256": checksum, "feature": feature,
                                             "source_revision": report["revision"]}
        cases = [(group, package, case) for group in selected for package, case in SCENARIOS[group]]
        executables = {}
        for package in sorted({package for _, package, _ in cases}):
            text = run(["cargo", "test", "--locked", "-p", package, "--lib", "--no-run", "--message-format=json"], "compile-tests")
            for line in text.splitlines():
                try:
                    artifact = json.loads(line)
                except json.JSONDecodeError:
                    continue
                if (artifact.get("reason") == "compiler-artifact"
                        and artifact.get("target", {}).get("name") == package.replace("-", "_")
                        and artifact.get("profile", {}).get("test")
                        and artifact.get("executable")):
                    executables[package] = artifact["executable"]
            if package not in executables:
                raise RuntimeError(f"could not discover compiled test executable: {package}")
        for reference in sorted((ROOT / "fixtures/t20").glob("*.wav")):
            report["references"][reference.name] = digest(reference)
        for fixture in sorted((ROOT / "fixtures/t20/migration").rglob("*")):
            if fixture.is_file():
                report["references"][str(fixture.relative_to(ROOT / "fixtures/t20"))] = digest(fixture)
        started = time.monotonic()
        for group, package, case in cases:
            command = [executables[package], case, "--exact", "--test-threads=1", "--nocapture"]
            if group == "native":
                command.append("--ignored")
            text = run(command, group, {"T20_REPORT_DIR": str(output)})
            if "1 passed; 0 failed" not in text or "running 1 test" not in text:
                raise RuntimeError(f"test selection did not execute exactly one case: {case}")
        if want_gui:
            command = [sys.executable, "scripts/t20_gui.py", "--reports", str(output / "gui")]
            if args.ci:
                command.append("--ci")
            run(command, "gui", allowed=(0, 77))
            gui_reports = list((output / "gui").glob("*/report.json"))
            if len(gui_reports) != 1:
                raise RuntimeError("GUI run did not write exactly one report")
            gui = json.loads(gui_reports[0].read_text())
            report["gui"] = {"status": gui["status"], "report": str(gui_reports[0].relative_to(output))}
            if gui["status"] not in ("passed", "unsupported"):
                raise RuntimeError("GUI run failed")
        report["execution_seconds"] = time.monotonic() - started
        report["compilation_seconds"] = sum(c["seconds"] for c in report["commands"] if c["phase"] in ("build", "compile-tests"))
        if report["execution_seconds"] > 600:
            raise RuntimeError("added suite exceeded its 600-second warm-cache budget")
        report["status"] = "gui_unsupported" if report.get("gui", {}).get("status") == "unsupported" else "passed"
        report["scenarios"] = [{"classification": group, "package": package, "test": case} for group, package, case in cases]
    except Exception as error:
        report["error"] = str(error)
        print(error, file=sys.stderr)
    finally:
        (output / "report.json").write_text(json.dumps(report, indent=2) + "\n")
        print(f"T20 {report['status']}: {output / 'report.json'}")
    if report["status"] == "gui_unsupported":
        return 0 if args.ci else 77
    return 0 if report["status"] == "passed" else 1


if __name__ == "__main__":
    sys.exit(main())
