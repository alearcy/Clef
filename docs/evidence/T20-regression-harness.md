# T20 — Automated App Regression Harness: Evidence

Read the [specification](../specs/T20-regression-harness.md) for current requirements,
decisions and status.

## Start — 2026-12-02

- Baseline: `4803186` on `main`, clean tree. Branch `t20-m1-deterministic-driver`.
- `rtk proxy graphify update .` generated the missing graph: 9,258 nodes, 20,286 edges,
  394 communities (aggregated HTML above 5,000 nodes). Warnings: `native/vst3_bridge.cpp`
  partially parsed; 27 files without extracted symbols.
- Source inspection (authoritative over the graph): `Engine::start` in
  `crates/engine/src/multitrack.rs` binds the mix to a cpal output stream via
  `audio_io::timed_output_stream` and `Mix::fill`; MIDI input uses CoreMIDI and
  `Clock::origin` wall time; audio input uses cpal; bus/Master insert processing uses
  wall-clock `Instant` budgets. The session starts the engine in
  `coordinator/transport.rs`. `multitrack.rs` has 2,332 lines.
- Interview: user approved the manual driver, the Unix socket + token transport and one PR
  per milestone. Recorded in the specification.

## M1 — Deterministic driver and first reference render — 2026-12-02

Implementation (branch `t20-m1-deterministic-driver`, based on `4803186`):

- Engine: `Engine::start` split into `Core` (clock, track queues, transport, routing worker,
  `Mix`), shared by the unchanged device path and the new `Engine::start_manual`.
  `multitrack/driver.rs` holds `ManualDriver`: `settle` waits (30 s bound, outside any
  callback) until every active track queue is full and the routing worker has finished every
  packet it was sent, then `render` runs `Mix::fill`. Worker deadlines and disk reads use a
  2 s `MANUAL_BUDGET` only under the manual driver. `multitrack.rs` is 2,485 lines.
- Session: `test_instance`, `manual_driver`, `service`, `pending_work`, `engine_waiting`.
  The device rescan and the Settings action are disabled for a test instance.
- Harness: `crates/regress`, `scripts/t20_regress.sh`, `fixtures/t20/references/`.
- Fixture: `fixtures/clap-latency` accepts 44.1 kHz activation.
- CI: the `fixtures` job runs the scenarios and uploads `t20-reports`.

Findings while building the first scenario:

- A first run at 48 kHz failed with "transport is waiting for the audio device". The
  manual driver consumes transport commands only when it advances. This led to the
  `engine_waiting` predicate and idle callbacks.
- The CLAP fixture rejected 44.1 kHz activation, so the fixture rate was relaxed.
- TestSynth was silent with notes on model channel 1. Model channels are zero-based, and
  TestSynth's MIDI channel 2 plays a preset whose default level is zero. Notes now use
  channel 0.
- The onset is 2 × lead + 288 frames: 4384 at buffer 512, 2336 at buffer 256 (measured).
  The first impulse, 0.074 940 85, matches the direct path (0.0625) plus the −6 dB send
  through the bus. See `fixtures/t20/references/README.md`.

Determinism before accepting the references: fixed and uneven partitions were identical at
44.1 and 48 kHz. Two sequential runs and three concurrent runs (CPU contention) were
bit-identical to each other for all four variants: 12 of 12 comparisons.

Verification (local, macOS 26.2 arm64, rustc 1.97.0):

| Check | Result |
| --- | --- |
| `cargo fmt --all --check` | passed |
| `cargo clippy --all-targets --locked -- -D warnings` | passed |
| `cargo test --locked` | 390 passed, 0 failed (new: 7 harness, 3 engine driver, 1 session) |
| CI native selection (23 ignored tests, run as in `macos-ci.yml`) | 23 passed |
| `scripts/t20_regress.sh` | 4 of 4 variants passed in 13.4 s (scenarios only); 34 s including the warm build; [report](reports/T20/20261202T122741Z-4803186386-19954/run.json) |

Classification: `multitrack-render` is a native-fixture scenario. It uses worker processes
and local Unix sockets, and no audio or MIDI device. Not yet verified: the device path
after the `Core` split (app launch and playback on a real output), PR CI on another
machine, and the macOS version of the CI runner, where `libm`-based TestSynth output could
differ.

Graphify: `graphify update .` first rebuilt 47,582 nodes and 91,569 edges. The increase
from 9,258 nodes came from the `vendor/vst3sdk` submodule, initialized for the build in this
checkout: 33,827 nodes were under `vendor/`. With the user's approval, `vendor/vst3sdk/` was
added to `.graphifyignore`. The refreshed graph has 9,435 nodes, 20,718 edges and 406
communities.

### M1 CI and merge — 2026-12-02

- PR #6, CI run [46882013051](https://github.com/alearcy/Clef/actions/runs/46882013051)
  on `ec880ac` and run [46882309965](https://github.com/alearcy/Clef/actions/runs/46882309965)
  on `3b29cd5`. The `fixtures` job passed both times: the 23 native tests and all four
  `multitrack-render` variants matched the references bit for bit on the macOS 15 runner.
  The `checks` job failed. The runner's Rust 1.100 Clippy flags `chunks_exact` with a
  constant size (`chunks_exact_to_as_chunks`, `crates/regress/src/wav.rs`), which the local
  1.97 does not report.
- Fix `c62ce8c` (`as_chunks::<2>()`): CI run
  [46883760534](https://github.com/alearcy/Clef/actions/runs/46883760534) green on both jobs.
- Merged by the user as `5ba7625`.

## M2 — History, reopen and routing — 2026-12-02

Branch `t20-m2-history-routing`, based on `5ba7625`. `graphify update .` refreshed the graph
before analysis. The user started M2 with "lavora su M2".

Implementation:

- Fixtures: `fixtures/clap-latency` gains `steady-fixture`, `fixed-latency-fixture`,
  `late-block-fixture` and `fault-fixture`, each variant with its own plugin ID.
  `scripts/t20_build_fixtures.py` builds and bundles six variants into
  `validation-output/fixtures/`; `scripts/t20_regress.sh` and the CI `fixtures` job run it.
- Engine: the manual driver's worker budget is configurable (`set_worker_budget`; the clock
  stores it). `multitrack.rs` is 2,488 lines. Session: `Session::set_manual_budget` applies it
  now and after each engine restart.
- Harness: `Instance::render_with` with `Cue`s; settle-then-service before each callback;
  `scenarios/steps.rs` (shared steps, M1 moved onto them); relational oracles
  (`expect_same`, `difference`, `expect_silent_tail`); `Variant::case`; scenarios
  `history-reopen`, `routing`, `worker-faults`; five new references.

Findings during implementation:

- The approved lateness timing (sleep ≥ 4 × a budget ≥ 250 ms) could not work: a request
  without a reply for 1 s fails the audio connection, and with two requests in flight a
  long sleep makes a scheduling-dependent number of later blocks late. Asked the user in
  Italian; the user chose budget 400 ms and sleep 600 ms. Recorded in the specification.
- Importing audio needs a saved project, as in M1.
- After Save the test instance's project is dirty again: the engine restart reattaches
  instrument brokers and `Session::attach` calls `mark_other_change`. Recorded as a product
  finding in the specification; not changed.
- Stop must be acknowledged before editing clips: `stop` now resolves the engine wait with
  idle callbacks.
- The reopened render differed from the edited render by the last 64 frames of the
  TestSynth tail. Each 40 000-frame render shifted the plugin block grid by 64 frames
  (40 000 mod 128). Undo/redo matched because they were two renders apart. History renders
  are now 40 960 frames.
- The first send-disable cue fell before the impulse entered the post bus: the impulse
  kept 39 % (48 kHz) and 14 % (44.1 kHz) of its post level in the 240/220-frame send ramp.
  The cue start was moved by 296 frames; the impulse now keeps its full post level.
- A determinism check (two sequential and three concurrent runs) found one twin render whose
  bus effect failed one callback later than in the other runs. Two causes were fixed: the
  fault positions now count from the first nonzero input instead of activation, and the
  fault fixtures `_exit` instead of `abort` (no crash report holding the socket open).

Determinism before accepting the references: two sequential and four concurrent runs of the
three M2 scenarios (16 WAV files including the twins, 6 runs) were bit-identical; fixed and
uneven partitions were identical for every reference. The run directories were temporary
and are not kept. Two later changes did not affect audio: a lint-only rewrite of the
fixture's fixed-latency constant, and writing twin WAVs only on failure; the full run below
matched every reference after them.

Verification (local, macOS 26.2 arm64, rustc 1.97.0):

| Check | Result |
| --- | --- |
| `cargo fmt --all --check` | passed |
| `cargo clippy --all-targets --locked -- -D warnings` | passed |
| `cargo clippy` of the fixture crate with the five T20 feature sets | only the existing `1..OUTPUTS` `reversed_empty_ranges` error, also present on `5ba7625`; the fixture crate is not a default member |
| `cargo test --locked` | 394 passed, 0 failed (new: 3 harness, 1 engine driver) |
| CI native selection (23 ignored tests, run as in `macos-ci.yml`) | 23 passed |
| `scripts/t20_regress.sh` | 14 of 14 variants passed in 49.6 s (scenarios only); 73 s including the warm build; [report](reports/T20/20261202T133006Z-5ba7625ed5-95231/run.json) |

Scenario results in that run (fixed and uneven identical):

- `history-reopen`: history labels `add keys note`, `Fader`, `Change Output`,
  `Remove Track` after a baseline cursor of 14. The cancelled preview and the view change
  left history and content unchanged. Undo equaled the baseline, and redo and reopen equaled
  the edited render.
- `routing`: see `fixtures/t20/references/README.md` for the per-impulse values.
- `worker-faults`: the Faulty track was reported `Quarantined` and the bus effect reported
  `worker audio connection closed`. The instrument fault changed frames 11 852–20 852
  (the four impulses from the trigger on), the effect fault frames 20 608–39 999, and the
  late block frames 18 560–18 687 only.

Classification: all three scenarios are native-fixture scenarios (worker processes, local
Unix sockets, no audio or MIDI device). The lateness is injected, not a performance
measurement. Not yet verified: PR CI on the macOS 15 runner.

Graphify: `graphify update .` after the changes: 9,540 nodes and 21,107 edges.

### M2 CI — 2026-12-02

- PR #7, CI run [46893536940](https://github.com/alearcy/Clef/actions/runs/46893536940) on
  `120a062`: both jobs green (`checks` 3 min, `fixtures` 9 min). The `fixtures` job built the
  T20 fixture variants, passed the 23 native tests and ran all four scenarios on the macOS 15
  runner: 14 of 14 variants matched the references bit for bit in 68.3 s.
