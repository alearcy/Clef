# T07 — History and Verification

Historical record from [T07-autosave-recovery.md](../specs/T07-autosave-recovery.md), archived by P02 on 2026-11-29.
Read the specification for current requirements, decisions and status; earlier checkpoints may be superseded.

## Decisions and Implementation

On 2026-11-19 the user approved the 60-second and take-finalization triggers, retention,
use of retained plugin state, and the proposed startup, recovery and recent-project flow.

Recovery data lives in `~/Library/Application Support/Clef/Recovery/`. Checkpoints reuse the
existing `.clef` project format and atomic publication mechanism. Each open session owns its
journal through a file lock. Concurrent sessions for the same project keep separate recovery
copies so one session cannot retire the other's work. A worker serializes one checkpoint at a
time from committed session data. If a take completes during a write, its checkpoint becomes
eligible as soon as the writer is free. A process terminated before publication leaves the
previous generation available. Startup reconciles an interrupted rotation when there are
extra copies. Journal retirement happens after successful Save or on confirmed discard.

Recent projects use an atomic local index of canonical paths, with inspection on launch.
Startup, recovery, and discard use the [Clef startup view](../UI/views/startup.md) and the
[project dialog](../UI/components/project-dialog.md). Recovery leaves the original available
and suggests a separate file name in Save As.

## Verification — 2026-11-19

- The recovery tests terminated an isolated child process while it was writing an unpublished
  checkpoint. Sessions with and without an original file recovered the finalized MIDI; the
  original remained unchanged. Tests also exercised an injected publication failure, rotation,
  interrupted rotation, fallback, unusable copies and exclusion of a live journal.
- Session and UI tests exercised the 60-second schedule, immediate take trigger, retained plugin
  state, failed open and Save, explicit Save As, discard before close, Cancel, Later and read-only
  Save As. The recent-path test verified ordering, deduplication, the ten-entry limit, restart,
  and missing, relinked, removed, incompatible and read-only entries.
- The explicitly selected `native_t06_records_routes_reopens_and_plays_an_instrument_clip`
  check passed with the rebuilt TestSynth VST3, CoreAudio and a virtual CoreMIDI source.
  With the original TestSynth editor open during an active take, a periodic checkpoint was
  queued and recording continued. The next checkpoint included the finalized takes and the
  editor and audio remained active. This verified native operation through the session, with
  virtual MIDI input and a single test plugin.
- The startup gallery produced 22 [renders](../UI/snapshots/egui/) at 1024 × 640 and 760 × 640.
  The UI tests checked AccessKit names, disabled controls, bounds at both widths, and arrow and
  Return operation. The [startup view](../UI/views/startup.md) lists the rendered states.
- `cargo check`, `cargo build`, `cargo test`, formatting and Clippy passed with the locked
  offline dependencies. The default suite passed 86 tests and left 10 native checks ignored.
  The selected CoreMIDI/CoreAudio check was run separately.
