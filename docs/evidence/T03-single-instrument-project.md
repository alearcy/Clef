# T03 — History and Verification

Historical record from [T03-single-instrument-project.md](../specs/T03-single-instrument-project.md), archived by P02 on 2026-11-29.
Read the specification for current requirements, decisions and status; earlier checkpoints may be superseded.

## Implementation Record — 2026-11-17

- `src/app.rs`: eframe workspace, staged settings, plugin/file pickers, shared commands,
  session shortcuts, accessibility and Save/Discard/Cancel decisions.
- `src/session.rs`: asynchronous owner of project, isolated instrument and live session;
  explicit stop/reconfigure/restart, stable device/port identity and failure monitoring.
- `src/project.rs`: `.clef` version 1, eight-byte `CLEFPRJ1` magic, little-endian u32
  metadata/state lengths, UTF-8 JSON metadata followed by raw state bytes. Metadata is
  capped at 64 KiB; state at 64 MiB; unknown fields, versions, invalid shapes, truncation
  and trailing data are rejected. Writes are staged in a private same-directory file,
  synced and atomically published. Existing-file changes are checked before ordinary Save.
- `src/catalog.rs`: standard-location discovery and isolated, bounded per-bundle scanning;
  preserve stable VST3 class IDs / CLAP IDs and multiple instruments in one bundle.
  Legacy VST3 factories without subcategories are classified by component buses in the
  scanner process. Ordinary support files are ignored. Shutdown cancels/kills/reaps scans.
- Existing T02 loading/worker/live paths now carry selected plugin ID and sample rate;
  requested device buffer sizes scale the preallocated transport lead. The 128-frame
  processing quantum and callback copy/atomic-only boundary remain. T02 CLI defaults
  stay at 48 kHz/128 frames. Actual callback size is reported separately.
- Enabled the installed eframe default-font and AccessKit features. No new library was added.
- `native/app_lifecycle_mac.mm` adds the missing cancellable termination hook to the
  existing winit delegate class. It creates no application UI. An initial delegate-proxy
  experiment conflicted with winit's delegate type check and was removed; it is not the fix.
- Save deliberately stops audio and closes the editor before capturing coherent state,
  reusing T02's lifecycle. Editor use/live playing conservatively dirties the document;
  Save restores a clean stopped state. Staged track-name edits are included in Save.
- Local GUI bundle: build with the required Cargo command, then run
  `rtk proxy python3 scripts/bundle-clef.py`. Launch `target/Clef.app` or run
  `rtk proxy target/debug/clef app`. The script verifies the copied executable.

See the [UI translation](../UI/views/single-instrument-project.md) and
[Completion](#completion--2026-11-17) for current verification.

## Completion — 2026-11-17

The approved single-track GUI workflow, installed-plugin discovery, single-file
project persistence, selectable device/rate/buffer setup, safe transitions and
saved-state recovery are implemented. The user explicitly confirmed
ZebraHZ VST3, ZebraHZ CLAP and Pianoverse MIDI/listening checks, including correct
AA Y7 restoration in the final GUI at 44.1 kHz / 256-frame actual callbacks.
Automated evidence includes 38 unit tests and six explicitly selected native tests.
The last GUI Save left the project clean with audio stopped.

- **Automated and native:** locked check/build, formatting and warning-free Clippy passed.
  The six native tests covered T02 render/state regressions, VST3 bundle entry selection
  and sample-rate behavior, three commercial state round trips, and virtual MIDI removal.
  Default tests covered bounded decoding, atomic saves, concurrent access, safe GUI
  transitions, and scanner timeout/cancellation.
- **GUI and recovery:** AccessKit and the actual app showed device selection, scanning,
  Save As/Open, staged-name persistence, explicit audio enable and Command+Q cancellation.
  A controlled worker hang left the UI responsive and required confirmation before restoring
  saved state. Removing a temporary CoreMIDI source stopped audio and preserved the selection.
  [Device report](reports/T03-device-disconnect.json) ·
  [Project artifacts](reports/T03-project-container-observations.json).
- **Commercial checks:** ZebraHZ VST3 and CLAP passed physical MIDI/listening at
  48 kHz/128 frames, and Pianoverse passed the final restored-piano check at 44.1 kHz/256
  frames, all on EVO16 1–2 and MIDIFACE In 1. Fresh worker recaptures after real Save/Open
  were byte-identical for all three cases. ZebraHZ CLAP emitted a preset-name diagnostic
  without a failed request. [State round-trip log](reports/T03-commercial-state-roundtrip.log).

This closes T03 for the exercised macOS configuration. No recording, piano roll,
multitrack implementation or broader compatibility is implied. Native tests retain
platform/device/fixture prerequisites; they are not default-test coverage.
