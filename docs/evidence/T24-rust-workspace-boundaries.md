# T24 — History and Verification

Historical record from [T24-rust-workspace-boundaries.md](../specs/T24-rust-workspace-boundaries.md), archived by P02 on 2026-11-29.
Read the specification for current requirements, decisions and status; earlier checkpoints may be superseded.

## Implementation and verification

- The six libraries are Cargo default workspace members alongside the root
  binary. Each has a short English `AGENTS.md`. The root keeps cross-cutting rules.
  Current UI documentation and planned T18 paths reflect the new workspace.
- The executable passes its path to session and scanner launches. The plugin host
  owns the SDK build, both format adapters and eframe worker editors. The engine
  consumes host IPC types and has no direct eframe dependency. CPAL and MIDI input
  setup live in audio I/O. The root owns CLI dispatch and console orchestration.
- Locked check, build, tests, formatting check, and Clippy with warnings denied
  passed across the default workspace members. The baseline and final suites both
  record 53 ordinary passes and nine tests ignored by default. Cargo metadata
  confirms the internal dependency directions and SDK bridge path.
- After rebuilding and bundling TestSynth and both latency fixtures, the complete
  explicit native run passed nine tests. It covered the scanner, worker startup,
  original editor attachment, state round trips, eight tracks, fault isolation,
  and actual VST3/CLAP latency notifications. An initial invocation stopped at
  the two T02 tests. Both passed in a focused repeat and in the complete rerun.
  The latency-notification run reported missed and stale blocks while meeting its
  compensation and worker-lifecycle assertions.
- The rebuilt bundle matched the debug executable byte for byte. The actual
  application opened its untitled window and exposed the expected controls through
  accessibility. There was no new manual listening or physical-keyboard trial.
- Graphify was refreshed before and after the extraction. Its code graph retains
  the existing partial SDK parsing and Objective-C++ extraction limitations.
