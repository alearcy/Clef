# T53 — History and Verification

Record of [T53-multi-track-midi-recording.md](../specs/T53-multi-track-midi-recording.md).
Read the specification for current requirements, decisions and status.

## History

- 2026-12-04 — interview (two rounds) and specification; engine design and reorganization map
  approved by the user ("approvo"), commit `650b42f`.
- 2026-12-04 — branch `t53-multi-midi-recording`, from `t52-record-pass-undo` (T52, PR #10,
  still open), because T53 builds on the one-step record pass.
- 2026-12-04 — reorganization only, `9993c00`: `multitrack/clock.rs` (`TrackStats`, `Clock`)
  and `multitrack/routing.rs` (`RoutingPacket`, `RoutingInput`, `BusWorker`,
  `RoutingBroker`) moved out of `engine/src/multitrack.rs` with no behavior or interface
  change; test paths unchanged; engine `AGENTS.md` map updated.
- 2026-12-04 — implementation, `f986745`.
- 2026-12-05 — T20 `multi-midi` scenario and reference, `a11063d`.
- 2026-12-05 — T53 gallery stage, snapshots and UI documentation.

## Implementation

- **Model** (`crates/model/src/project.rs`): `AudioSettings::midi` is a list of at most
  `MAX_MIDI_INPUTS` (8) device ids; the single device string stored before T53 reads as a
  one-item list. `Track::midi_input` is a `MidiRoute { device, channel }` (`None` = All).
  `PROJECT_VERSION` is 10; version 9 projects open with every track on All inputs · All
  channels. Validation rejects duplicate or too many inputs and channels outside 1–16.
- **Audio I/O**: a missing enabled MIDI device no longer fails validation; it is reported as
  unavailable and the other inputs open.
- **Engine** (`multitrack/midi_input.rs`, `clock.rs`, `recording.rs`): one `MidiRouter` shared
  by every CoreMIDI connection through a mutex only MIDI threads take. Each connection tags its
  messages with its input index. A seqlock listener table (track, input filter, channel)
  selects the tracks a message reaches; per-track SPSC queues carry it to the callback. A
  per-input, per-channel, per-key owner bitmask sends each Note Off to the tracks that received
  its Note On, across route and arm changes. Per-input controller state gives each capturing
  track its baseline. The capture ring tags each message with its track; at most
  `MAX_CAPTURE_TRACKS` (4) tracks capture per pass.
- **Session**: every armed instrument track captures in one pass with its own record mode;
  live MIDI reaches the armed tracks, else the selected one through its own route. The pass
  commits one `Record MIDI` step (`Record` with audio, T52). A failure (instrument, lost input,
  overflow) stops the whole pass and keeps what was reliably recorded in that one step.
  `Action::SetMidiInput` is one `Change MIDI Input` step on instrument tracks only.
- **UI**: Settings › MIDI inputs list (`app/dialogs.rs`), the inspector's MIDI INPUT section and
  the MIDI Input… command and window (`midi_route.rs`), the route on the header detail line,
  several MIDI arms at once and per-track growing notes while recording (`transport.rs`).

## Verification — 2026-12-05 (local, macOS arm64)

Automated, at the working tree on `t53-multi-midi-recording` (HEAD `a11063d` plus the gallery
and documentation changes):

- `cargo fmt --all --check`: clean.
- `cargo clippy --all-targets --locked -- -D warnings`: no issues.
- `cargo test --locked`: 417 passed, 36 ignored, in 18 suites. T53 tests:
  - engine `multitrack/tests.rs`:
    `t53_live_midi_reaches_every_listening_track_whose_route_accepts_it`,
    `t53_note_offs_follow_their_note_ons_across_route_and_arm_changes`,
    `t53_a_capture_records_each_capturing_track_and_its_controller_baseline`;
  - engine `callback_proof.rs`: `t53_routing_to_several_armed_tracks_does_not_allocate`
    (routing one message to several listening and capturing tracks, and releasing it, does
    not allocate);
  - model: `t53_midi_routes_round_trip_and_version_9_projects_open_on_all_inputs`,
    `t53_invalid_midi_routes_and_input_lists_are_rejected`;
  - session `tests/multi_midi.rs`: `t53_live_midi_reaches_every_armed_track_else_the_selected_one`,
    `t53_a_track_midi_input_is_one_undoable_step_on_instrument_tracks_only`,
    `t53_a_pass_on_several_midi_tracks_is_one_record_midi_step`.
- `cargo test --locked -p clef-ui gallery -- --ignored` (the full widget-ID sweep, now including
  the T53 stage and the MIDI Input command): passed.
- T20 (`target/debug/clef-regress run`, every scenario and variant): PASSED in 139.2 s.
  [Run report](reports/T53/local-t20-run.json),
  [multi-midi report](reports/T53/local-multi-midi-scenario.json).
  - `multi-midi` (new): two synthetic inputs (`keys-in`, `pads-in`) feed Keys (keys-in, all
    channels), Drums (pads-in, Ch 10, Replace), Both (all inputs, Ch 1) and Layer (not armed,
    selected). One pass records exactly the messages each route accepts at the heard ticks,
    Layer records nothing, the pass is one `Record MIDI` step, Undo empties every track and
    Redo restores the whole pass. The render matches
    `fixtures/t20/references/multi-midi/48000hz-512.wav` (SHA-256
    `72212e69c00ced34eac1365656c70f656def4eae06141c4662e8b822c0b2447b`, 192 000 frames).
  - Before adding the reference, 12 renders (6 runs × fixed and uneven partitions) were
    identical.
  - Every existing reference matched unchanged; `migration-failures` now builds its
    future-version case from `PROJECT_VERSION + 1`.

GUI evidence (gallery, not a manual check): `cargo run -p clef-ui --example t53_gallery --
<dir> <1024|760>` renders `docs/UI/snapshots/egui/t53-midi-settings-*.png`,
`t53-midi-inspector-*.png` and `t53-midi-recording-*.png` at 1024 and 760 points.

## CI and merge — 2026-12-07

Since #11 the macOS workflow runs on pushes to `main` and by hand, not on pull requests. #11
merged into `t52-record-pass-undo` after that branch had already been merged, so T53 reached
`main` through #13 (merge `1435ca0`).

- [Run 47821525667](https://github.com/alearcy/Clef/actions/runs/47821525667) on `1435ca0`:
  `macOS arm64 / fixtures` passed (native ignored tests and every T20 scenario, `multi-midi`
  included); `macOS arm64 / checks` failed at Clippy, so its default tests were skipped. The CI
  resolves the current stable Rust, 1.100.1; local verification used 1.97.0, whose Clippy
  lacks the lint. `needless_range_loop` flagged the Note Off loop in
  `multitrack/midi_input.rs`, which indexed `state.tracks` by slot.
- Fix on `t53-clippy-fix`: the loop iterates `state.tracks.iter().enumerate()`; behavior and
  the allocation-free callback path are unchanged. With Rust 1.100.1 locally:
  `cargo clippy --all-targets --locked -- -D warnings` clean, `cargo fmt --all --check`
  clean, `cargo test --locked` 417 passed, 36 ignored.

## Manual checks — 2026-12-07

Reported by the user as passed: the Settings MIDI inputs list and the track route in the
running app at 1024 and 760 points, and a physical recording of two tracks in one pass, each
with its own notes.

## Remaining

- A green CI run on `main` with the Clippy fix.

## 2026-12-09 — Manual GUI checks on the integrated branch

The user ran twelve checks on `target/Clef.app` built from `codex/t20-with-t52-t53` and
reported all twelve OK: the Settings list of MIDI inputs and its caption, the unavailable
device row, the default route `All inputs · All channels`, per-track input and channel
choice, independent arming, per-track routing, the selected-track fallback, one shared
record pass with one `Record MIDI` history step and its single Undo/Redo, layered notes on
the default route, the undoable route change, persistence after save and reopen, and the
disarm guard during a pass. CI on this branch is still to be recorded.
