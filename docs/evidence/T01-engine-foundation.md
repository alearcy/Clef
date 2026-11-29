# T01 — History and Verification

Historical record from [T01-engine-foundation.md](../specs/T01-engine-foundation.md), archived by P02 on 2026-11-29.
Read the specification for current requirements, decisions and status; earlier checkpoints may be superseded.

## Evaluation Record — 2026-11-16

- Initial source review: Maolan engine `7e7694a915fe7f4f6b927363af68af924a2547bb` (0.4.22), its application `1ec0ea0c4072d15d05ce972b12016eb0e954a9ed`, and SoundCraft `648ed9db9a0e98cc55643babffac381521a556c8` (workspace 0.20.1). Covered latency/PDC, hosting, rendering, routing, macOS portability, licensing, integration, and focused external components.
- Extended review: pinned library sources and Maolan helper `19da7755824aca87f43f9a3d32e040bcb7316e5d` (0.1.3). Native macOS VST3/CLAP editors are missing in the inspected helper; truce-rack 1.1.5 has critical host omissions. See the linked extended evaluation for evidence and ownership tradeoffs.
- The extended evaluation supersedes the initial Maolan-first validation recommendation. Conditionally validate a Clef-owned core using Clack, a deliberately selected VST3 backend, CPAL output, and only required support libraries; compare total ownership against Maolan reuse. This is a research recommendation, not dependency or foundation adoption.
- Evidence: read-only primary-source and pinned-code inspection. Configured upstream tests were inspected, not run locally. Document links and requirement coverage were checked locally.
- Limits: no local build, automated runtime tests, GUI/editor checks, listening checks, or hardware measurements. No dependencies were added. T02 remains subject to its interview and specification agreement; its results will inform the final T01 decision.

## Additional T02 Candidate Evidence — 2026-11-16

The user approved the general T02 plan and requested evaluation of `rust-vst3-host` as a VST3 alternative. The [candidate report](reports/T02%20rust-vst3-host%20evaluation.md) records pinned source review, 238 passing unit tests, isolated TestSynth/ZebraHZ/Pianoverse smoke checks, assisted Pianoverse AA Y7 editor loading, and a verified local fix for stale editor values corrupting fresh-worker realtime restoration. The patched VST3 backend remains a proposed T02 amendment awaiting agreement. This is additional evidence, not final foundation adoption or completed T02 acceptance.

## T02 Validation Evidence — 2026-11-17

The user approved T02 and then the SDK bridge amendment after measured contention
in the Rust VST3 backend. Implementation now exists; earlier no-prototype/no-source
statements describe the evaluation date only. Current evidence, failed attempts,
and remaining acceptance gates are consolidated in the
[T02 verification](T02-engine-validation.md#completion--2026-11-17). Physical MIDI,
state restoration, actual format-latency fixtures and controlled failure recovery
have evidence; scheduled/editor and final export/listening gates remain open.
Final foundation adoption still requires the user's explicit agreement and is not
implied by approval to implement and complete T02.

## Completed T02 Evidence — 2026-11-17

T02 completed the agreed acceptance matrix, including three ten-minute scheduled
runs, three five-minute physical MIDI runs, original editor/state/resize checks,
format-specific changing latency, deterministic PDC, explicit crash/hang recovery
and final offline exports accepted by the user. The
[T02 verification](T02-engine-validation.md#completion--2026-11-17) records configuration,
raw reports, failures, final checks, native-bridge ownership and limits. This is
positive end-to-end evidence for the Clef-owned Rust/egui path in that configuration.
T01 remains pending the user's separate final foundation decision; no additional
implementation scope or general compatibility is inferred.
