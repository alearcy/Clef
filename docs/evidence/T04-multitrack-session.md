# T04 — History and Verification

Historical record from [T04-multitrack-session.md](../specs/T04-multitrack-session.md), archived by P02 on 2026-11-29.
Read the specification for current requirements, decisions and status; earlier checkpoints may be superseded.

## Source Investigation — 2026-11-17

- Updated the existing code graph with `rtk proxy graphify update .` and queried the
  `src/session.rs`, `src/live.rs`, and `src/project.rs` seeds. Verified the source directly.
- `session.rs` owns one `Instrument`, `Live`, saved state, and async backend; extend
  this ownership to stable-ID track runtimes rather than creating a second session path.
- `live.rs` already separates the callback from synchronous worker exchange with bounded
  queues and generation-tagged output. Extend this for independent track scheduling;
  a serial loop of blocking worker RPCs cannot satisfy failure isolation.
- `graph.rs` owns compensated sums but currently copies the same input to every Input
  node. It needs distinct track inputs to implement a real multitrack sum; do not
  misrepresent the parallel-delay fixture as multiple independent instruments.
- `project.rs` owns bounded v1 decoding and atomic save; extend its format/version
  boundary. `catalog.rs` owns canonicalized plugin identities but no quarantine registry.
- `app.rs` owns shared commands and the T03 surface. Reuse its dispatch/picker/settings
  paths and extract only shared row/control behavior needed by T04.
- Graphify reported partial extraction in 28 vendor C++ files and 52 files without
  extracted symbols; it is a navigation aid, not exhaustive evidence. The code graph
  contains 10,972 nodes; HTML uses the aggregated community view. Planning documents
  are not semantically indexed by the code-only updater.

## Implementation Record — 2026-11-18

- `project.rs`: version-2 ordered tracks, stable project-local IDs, length-table/raw-blob
  persistence, strict validation and v1 migration. Safety ceilings remain 128 tracks,
  1 MiB metadata, 64 MiB per state and 512 MiB total state.
- `session.rs`: stable-ID runtimes, cancellable asynchronous load jobs, activation
  continuation when audio starts during loading, one editor, coherent capture and
  version-specific loss consent. Inactive project-open loads restore without activating
  DSP, retaining T03's byte-exact changed-state restoration proof.
- `multitrack.rs`: independent brokers/queues, one stereo callback, per-path compensation,
  selection-bound MIDI ownership, safe generation changes, final-output clipping protection,
  and per-path diagnostics. The existing graph delay primitive is shared; the old T02
  single-input `Plan` remains available for diagnostics rather than being expanded into
  the future routing task. `Mix` owns the sum of actual independent worker paths.
- MIDI timestamps interpolate from a consistent atomic device-clock anchor. Stream startup
  wall time is not treated as device sample time. Source catch-up subtracts the transport
  lead before deciding a deadline was missed; completed packets are not counted as stale.
- `quarantine.rs` and catalog/session integration: persistent identity-level blocking,
  quarantine-safe scanning, explicit reactivation, retained states and registry failures.
- `app.rs`: functional multitrack commands, list/details, diagnostics and recovery flow.
  Actual egui screenshots/accessibility trees were inspected. The later UI contract marks
  this inline implementation provisional until the shared primitive/gallery batch lands.
- No new DSP/hosting dependency or application-window technology was adopted.

## User Acceptance and Measurement Boundaries

- The original T04 specification and written UI proposal were approved on 2026-11-17;
  their approval is not pending again.
- The new [UI contract](../UI/contract.md) requires shared primitives, SF Pro/theme tokens,
  gallery cases and committed goldens. It explicitly keeps the T04 surface functional but
  provisional until the first batch lands. [T18 Phase 1](../specs/T18-ui-foundation.md) is registered
  separately and still awaits its own approval; T04 cannot claim final visual acceptance.
- Eight commercial instruments have been measured with native output and virtual MIDI,
  including a zero-miss observed interval after the catch-up correction. This is not a
  general performance budget. See [implementation verification](#implementation-verification-and-scope-confirmation--2026-11-18) for the measured configuration.
- The physical keyboard trial confirmed playback on all eight tracks, selected-track-only
  routing, and held-note and sustain release with tails. On 2026-11-18, the user
  accepted the audio continuity check, including healthy-track continuation during
  another worker's failure. The user also confirmed by listening that the instrument
  sound was restored after saving and reopening the project.

## Implementation Verification and Scope Confirmation — 2026-11-18

The user explicitly chose: “Mantieni T04 funzionale e provvisorio; T18 resta separato”.
This retains the functional T04 UI and defers theme/primitive/gallery conformance to T18;
it is not visual acceptance of the unfinished design system. No T18 implementation
was started under T04.

The user confirmed playing each of the eight MIDI tracks with a virtual instrument in
the review project using a physical MIDI keyboard. The user also confirmed that only
the selected track received new notes and that held notes and sustain released while
preserving release tails. The listening results are recorded in
[User Acceptance and Measurement Boundaries](#user-acceptance-and-measurement-boundaries).

Verification completed: 53 default automated tests passed, 9 native tests passed when
explicitly selected, locked check/build, fmt check and warning-free clippy passed.
Actual GUI/AccessKit inspection covered normal and minimum window sizes, lazy loading,
keyboard selection/scrolling, missing/quarantined plugins, retained-state Save, and
quarantine persistence/reactivation. The virtual-MIDI trial and actual device output are separate from physical keyboard and listening acceptance.

| Evidence | Result |
| --- | --- |
| Model, persistence and lifecycle tests | Stable IDs and lazy Open, bounded v1/v2 decoding, atomic Save, retained-state consent scoped to the current failure, and rejection of obsolete load completions. A second-track capture failure preserved the disk file and the earlier successful capture. |
| Mixer and callback proof | Two/three unequal-latency paths aligned across 1/73/128/511-frame partitions. Healthy paths continued through failure. The counting allocator observed zero allocations and frees on exercised fills. Source inspection found bounded drains and no callback locks, I/O, RPC or worker teardown. |
| [Eight fixture workers](reports/T04-native-fixture-2026-11-18.json) | Selected-track MIDI, isolation of one hung worker with seven healthy workers continuing, and audio stop on removal of the owned virtual MIDI source. |
| [Commercial state round trip](reports/T04-commercial-roundtrip-2026-11-18.json) | Fresh-worker lazy reopen and original editor lifecycle for Pianoverse VST3 and ZebraHZ VST3/CLAP. |
| [Eight commercial instruments](reports/T04-eight-commercial-2026-11-18.json) | One Pianoverse and seven ZebraHZ instances on EVO16 1–2 at 44.1 kHz and actual 256-frame callbacks. With 1,024 transport samples, maximum plugin latency 16 samples and a 500 ms warm-up, every path produced nonzero audio with zero observed misses and no clipping. |
| [Actual latency notifications](reports/T04-latency-notifications-2026-11-18.json) | VST3 and CLAP fixtures changed from 0 to 257 samples at 48 kHz/128 frames. Compensation rebuilt, valid impulses continued and neither worker failed. |

TestSynth and both latency fixtures were rebuilt and bundled before the native validation.
The selected checks ran with `rtk cargo test -p clef --locked -- --ignored --test-threads=1 --nocapture`.
The actual GUI confirmed cancellation of retained-state Save and explicit reactivation
after reopening. The fixture quarantine entry was cleared through the UI after the check.

Implementation and automated/native verification are complete for the agreed
functional/provisional scope. Playback with a physical keyboard is confirmed on all
eight tracks, and the user confirmed restored instrument sound after save/reopen.
Performance observations remain bounded to the recorded runs and presets. Gallery goldens and full UI contract
conformance belong to T18.

### Empty editor window at worker startup (2026-11-18)

With audio stopped, both Zebra2 and ZebraHZ VST3 workers showed a visible
640×480 window before receiving an editor request. The eframe first-paint path
orders the root window onscreen. Queueing a hide command during setup applies
it after that paint. The before/after probe sampled window visibility, size and
attached subviews on the worker main thread. With the fix, both workers stayed
hidden before the first request, attached their original views and logged
painting on both opens, and hid on both closes. This probe measured view
lifecycle and plugin paint callbacks.

The rebuilt bundle completed two open/close cycles with verified paint
callbacks for Zebra2 VST3 and ZebraHZ in both VST3 and CLAP. The default
suite passed 53 tests. Locked check/build, formatting and Clippy also passed.

### Separate worker icons in the macOS Dock (2026-11-18)

macOS reported regular activation policy for the running Clef app and both
loaded instrument workers. The worker's eframe event loop now selects the
macOS accessory policy through the already locked winit version. The main
application retains its existing activation policy. The isolated Zebra2 CLAP
and Pocket Strings VST3 workers reported accessory policy before, during,
and after two editor open/close cycles each. Zebra2 also logged its paint
callback on both opens.

The user confirmed that the updated build showed a single Dock icon and
accepted the editor and Dock checks as complete.
