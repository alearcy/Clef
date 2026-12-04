# Regression Harness (T20)

- Drive the real session through `Action`s and render through the engine's manual driver.
  Do not reimplement mixing, routing, latency, transport or session logic here; fixtures may
  prepare inputs (synthetic media, notes) but behavior under test goes through the session.
- Wait on explicit predicates (`Session::pending_work`, `Session::engine_waiting`) with
  bounded timeouts. Never sleep for a fixed time to let work finish.
- Advance the manual driver only for engine-side waits or rendering. Background work (loads,
  imports) must finish before the driver moves, so the rendered audio stays deterministic.
- Every instance uses a private temporary root. Never touch user documents, preferences,
  recents, quarantine, recovery stores or audio devices.
- References in `fixtures/t20/references/` are compared exactly. Never regenerate or
  overwrite them from the harness; a reference change is a reviewed, explained diff.
- A missing fixture or reference fails the run; nothing is skipped silently.
- Legacy fixtures in `fixtures/t20/legacy/` are read-only inputs checked against their
  manifest hashes. Stage a copy in the instance root before opening; never write the
  checked-in files, and never regenerate them to make a failure disappear.
- Before applying a mid-render action, settle the driver (`Instance::render_with` does), so
  workers have finished the blocks they can render and the change lands at a fixed frame.
- Keep render lengths a multiple of the engine buffer when several renders share an
  instance: plugins may act on their 128-frame block grid, and a shifted grid changes audio.
- Recording scenarios place input by what was heard (the click), not by the engine's record
  window, and each must prove its input reached a file or clip. A child process is killed only
  through `recovery`'s guard, which also reaps it when the scenario fails first.

## Module map

| Module | Responsibility |
| --- | --- |
| `main.rs` | CLI (`list`, `run`, `legacy-inputs`, the `recovery-child` half of `recovery`), run directory and `run.json` |
| `instance.rs` | Disposable test instance (or one attached to another's root), bounded waits, idle callbacks, synthetic input, scheduled MIDI and rendering |
| `fixtures.rs` | Fixture bundles, scanning through `clef`, identity hashes |
| `scenarios.rs` | Scenario registry, variants, reference comparison and scenario reports |
| `scenarios/steps.rs` | Session-action steps and project summaries shared by the scenarios |
| `scenarios/recording.rs` | M4 takes from the synthetic input: the click oracle (`Heard`), `begin`/`record`, and the bit-exact file and placement oracle |
| `scenarios/*.rs` | One file per scenario |
| `wav.rs` | Float WAV I/O and exact comparison with mismatch context |
| `synth.rs` | Seeded synthetic media, MIDI notes and the invertible synthetic input signal |
| `report.rs` | Environment capture, unique run directories, JSON, hashing |
| `legacy.rs` | M3 legacy fixture manifest, hash checks, staging of plugin paths, generator inputs |
