# P03 — Split Large Source Files

**Status:** Completed on 2026-11-29. **Approved:** 2026-11-29. **Depends on:** P02 (completed).

## Goal and Constraints

Reduce the source an agent needs to read by splitting along existing responsibilities. Start with `crates/session/src/lib.rs`, then `crates/ui/src/lib.rs`. Consider `arrangement.rs`, `multitrack.rs`, `gallery.rs`, `piano_roll.rs`, and `transport.rs` above approximately 2,500 lines only where the boundaries are clear. Use Graphify and verify the resulting ownership and callers in source. Obtain approval of the module map before moving code.

Keep the changes to moves and the declarations and re-exports needed to preserve the crate API. Turn the two `lib.rs` files into indexes of modules and re-exports. Preserve application behavior and existing tests. Use one module per commit. Update each affected crate's `AGENTS.md` with its module map. Add the root rule that a source file above approximately 2,500 lines must be split at existing boundaries in a reorganization-only task before more code is added to it.

## Acceptance and Before/After Metrics

For every commit, record green local Cargo formatting, Clippy and tests, and green CI for that revision. Compare discovered test sets and the crates' public exports before and after. Provide a before/after table of physical line counts per affected file and the count of files above 2,500 lines. Measure the baseline before the first move.

## Approved Module Map — 2026-11-29

Approved by the user on 2026-11-29, including the additional large UI files. This map keeps
existing modules and adds no dependencies, features, or public API. Internal visibility may
change only where required to connect extracted modules; public paths remain available
through the original crate-root re-exports. Each extraction is a separate buildable commit. Private module declarations may use a local
alias to avoid shadowing existing model/engine/command-registry namespaces while preserving
file destinations and executable code.

### Session crate (first)

| Destination | Responsibility moved from `lib.rs` |
| --- | --- |
| `actions.rs` | `Action`, `SendEdit`, `TransportAction` and their implementations |
| `snapshot.rs` | `Snapshot`, `TrackView`, `LoadFailure`, snapshot projection and queries |
| `backend.rs` | `Backend`, background coordination thread, notification and shutdown |
| `coordinator/mod.rs` | `Session`, private runtime state, construction, action dispatch, poll/refresh and teardown |
| `coordinator/project.rs` | Project installation, capture, recents, checkpoint/autosave, rename, view-only persistence |
| `coordinator/history.rs` | Edit recording, state capture and history seeking/playback publication |
| `coordinator/tracks.rs` | Track creation/removal/selection, bus/output/send edits and worker attachment |
| `coordinator/plugins.rs` | Instrument load/editor jobs, quarantine and completion handling |
| `coordinator/transport.rs` | Playback preparation, transport commands and audio start |
| `coordinator/recording.rs` | MIDI recording completion and polling, live target and clip/comp edits |
| `coordinator/audio_tracks.rs` | Audio-track synchronization, input configuration, monitoring latency and missing media |
| `coordinator/cache.rs` | Existing volatile diagnostics and plugin-path caches |
| `tests/mod.rs`, `tests/history.rs`, `tests/project.rs`, `tests/audio.rs`, `tests/plugins.rs`, `tests/recording.rs` | Existing tests grouped by responsibility, with shared test fixtures in `mod.rs` |

Keep existing `audio`, `audio_take`, `editing`, `edit_history`, `import`, `inserts`,
`instruments`, `mixer`, `recovery` and `shortcuts` modules. Verify their access to `Session`
fields and methods before each move. Keep public `Session`, `Backend`, action and snapshot
paths at the crate root. The root becomes module declarations and re-exports.

### UI crate (second)

| Destination | Responsibility moved from `lib.rs` |
| --- | --- |
| `primitives/mod.rs` | Existing inline primitive module declarations and exports |
| `app/mod.rs` | `App` state, initialization, polling and eframe lifecycle |
| `app/commands.rs` | Availability, dispatch, shortcuts, palette and command windows |
| `app/project.rs` | Project transitions, save/close confirmations and project rename |
| `app/tracks.rs` | New Tracks state/dialog and track selection/removal |
| `app/workspace.rs` | Main surface, columns, inspector, lower/detached panel and status row |
| `app/dialogs.rs` | Format, settings, quarantine/load notices, diagnostics and plugin picker |
| `app/files.rs` | File-picker state, directory listing and file dialogs |
| `launch.rs` | Public `run`, quit gate and existing platform glue |
| `tests.rs` | Existing root UI tests, preserving their existing `tests::` paths where feasible |

Keep the existing surface and command-registry modules. Preserve `run` and public `gallery`
entry points. Update the UI implementation-location documentation and index without changing
layout, widget identifiers, labels, keyboard handling or accessibility behavior.

### Approved additional large files

- `arrangement.rs`: extract the existing take-lane/comp rendering and interaction section into
  `arrangement/takes.rs`; move its existing test block into `arrangement/tests.rs`.
- `gallery.rs`: extract existing fixture builders into `gallery/fixtures.rs` and tests into
  `gallery/tests.rs`; retain case identifiers and rendering entry points.
- `piano_roll.rs`: move the existing test block into `piano_roll/tests.rs`, leaving the
  production implementation below the approximate threshold.
- `transport.rs`: move existing audio-part drawing helpers into `transport/audio_parts.rs`
  and tests into `transport/tests.rs`.
- `engine/multitrack.rs`: extract its existing `tests` and `callback_proof` blocks into
  `multitrack/tests.rs` and `multitrack/callback_proof.rs`, preserving module/test names.
  Correction approved by the user on 2026-11-29: the file has 3,228 lines, including
  approximately 901 test lines; the initial map incorrectly described it as below threshold.
  Production callback, brokers and engine code stay together and unchanged.

## Verification and Acceptance

Record baseline revision, physical line counts across first-party Rust sources, public exports
and discovered tests before the first move. Repeat the same measurements after extraction.
Compare test identifiers, ignore flags and counts; explicitly account for any grouping-only
path changes rather than silently dropping tests. Preserve public signatures and document any
unavoidable internal visibility changes. Do not add tests that merely mirror file structure.

For each module commit, run formatting, Clippy and the existing test suite and obtain green
CI on that revision. Refresh and consult Graphify after changes. At the end, build the runnable
app and report its location. The approved manual acceptance covers app launch, project open/save,
transport, track selection, plugin editor opening and the existing UI gallery/state checks.
Record observed manual results separately from automated GUI and native tests. This reorganization introduces no new
DSP or plugin-hosting foundation.

The user approved the module map, scope, constraints and proposed manual acceptance on
2026-11-29. Progress and raw measurements are recorded in
`docs/evidence/P03-source-module-split.md` and `docs/evidence/reports/`.


## Implementation Status and Evidence

Implementation and automated verification are complete. Both library roots are indexes,
and all seven originally large first-party Rust files are below the approximate threshold.
Public APIs and the 415-test inventory are preserved, with 64 explicitly recorded session
test namespace changes. Native editor and full gallery ID checks pass. All 37 module
revisions have green macOS CI. Module maps, per-file measurements, command records, CI
and manual observations are in the [P03 evidence archive](../evidence/P03-source-module-split.md).

Manual launch, project open/save/reopen, track selection and transport checks passed on the
final app. The user confirmed on 2026-11-29 that the original TestSynth editor opens. All approved
manual checks passed. CI for the closing documentation revision is linked from the evidence
archive and must be green before final handoff.
Runnable app: target/Clef.app.
