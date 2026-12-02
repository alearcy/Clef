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
