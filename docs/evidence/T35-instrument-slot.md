# T35 — History and Verification

Historical record from [T35-instrument-slot.md](../specs/T35-instrument-slot.md), archived by P02 on 2026-11-29.
Read the specification for current requirements, decisions and status; earlier checkpoints may be superseded.

## Implementation and Verification (2026-11-20)

### Model and persistence

- `Track` carries `instrument_bypassed` and `instrument_offline`, both omitted when false and
  defaulted when absent. Existing version 1, 2 and 3 projects therefore open online and
  unbypassed. The flags round-trip through project save and reopen; the project state sizes and
  identity checks are unchanged.

### Engine and worker lifecycle

- `TrackStats` carries the bypass flag. The instrument broker still runs the worker and its MIDI
  and state path, then applies a 5 ms gain ramp to silence before Gain, trim and insert
  processing. Bypass does not stop the worker or close its editor. The ramp prevents the
  click that an immediate sample fill produced.
- Offline is enforced in the session before loading: project open, track selection, Enable Audio,
  playback preparation, editor open, replace and restart all skip or refuse an offline track.
  Taking a track offline closes its editor, captures the current instrument state, removes the
  worker and detaches its broker. The effect chain is published as empty while offline; the
  insert workers are retained for a later rebuild. Bringing the track online clears the flag and
  loads the saved state on explicit use.
- `Edit::InstrumentBypass` and `Edit::InstrumentOffline` are one history step each. History
  re-release and reload paths use the existing worker release rules; offline transitions also
  reset the arm state.
- Offline tracks report **Offline** in the track status and are skipped by playback loading, so a
  template with many offline instruments does not load them all at once.

### UI

- The fixed Plugin row is rendered before the effect scroll area on instrument tracks. Master
  has no Plugin row: its effects and Add effect begin directly under the Inserts caption, with
  the alignment space after them. It uses the slot primitive with role `Plugin`, the `Empty`
  and `Offline` states, the vector power glyph and the same channel naming as effects.
- Activating an online Plugin slot opens the instrument editor; an empty slot opens the
  instrument picker. The context menu and the `InstrumentBypass` / `InstrumentOffline` commands
  expose both states. The registry commands use the focused Plugin slot or the selected mixer
  channel.
- The insert area reserves the Plugin row, up to two effect rows and Add effect (four rows at
  capacity). The Plugin row stays visible while effects scroll; all strips keep their lower
  controls aligned.
- The T11/T12 gallery fixtures now include instrument names; the T12 gallery adds
  `vi-bypassed`, `vi-offline` and `vi-empty` states. Ten T12 states were rendered at 1024×768
  and 760×768, and the T11 mixer states were regenerated at 768.

### Evidence

- Locked workspace suite: **177 passed, 0 failed, 20 ignored**; build, formatter and Clippy pass.
- `project::tests::instrument_flags_round_trip_and_older_projects_default_online` covers the
  flags and old metadata.
- `instruments::tests::bypass_and_offline_flags_are_undoable_and_offline_blocks_loading` covers
  bypass/offline undo, offline redo, rejected loads and the Offline track status.
- The engine instrument path applies a 5 ms bypass ramp; the insert path crossfades wet/dry
  over the same window and does not bump the compensation epoch for a bypass-only edit.
  `stop_fades_out_and_keeps_the_requested_stop_frame` covers the transport fade and the closed
  stopped gate; live audition reopens it explicitly.
- `instruments::tests::offline_releases_the_instrument_worker_and_keeps_its_state` loads
  TestSynth through a worker, takes it offline, verifies the nonempty preserved state and the
  released runtime, then exercises history in both directions.
- `editor_lifecycle` verifies that an unavailable editor reply from a plugin leaves the
  worker and its audio connection alive, and that the bundled TestSynth VST3 editor can be
  opened, closed and reopened while processing continues.
- Two VST3 host defects were found and fixed while testing Glass Strings:
  - The RPC layer killed the child on an editor reply error. That turned "VST3 editor
    unavailable" into an exited worker and then a quarantine. Plugin reply errors are now
    returned without terminating the worker.
  - The `MessageProxy` marked itself connected only after `source->connect(this)` returned.
    JUCE plugins send their processor pointer synchronously from inside `connect`; that
    handshake message was dropped, `createView` returned null, and the editor never opened.
    The proxy now marks the connection before calling the source and forwards main-thread
    notifications synchronously.
  Glass Strings VST3 now opens its editor, processes audio and no longer quarantines.
  - The parent advanced its editor-close generation only in the generic `call` path, but
    `Instrument::editor` sends the request through `call_reply` to preserve a live worker on
    reply errors. The worker's close notification therefore never matched, `runtime.editor`
    stayed true, and activating the Plugin slot was treated as "already open" until another
    track selection closed editors. The open path now advances the generation on success,
    drains stale notifications before opening, and the session consumes a pending native close
    before deciding that an open request is redundant. `editor_close_notification_matches_the_latest_open`
    reproduces the mismatch against a fake worker; it fails without the generation update.
- Quarantine reasons now carry the broker/worker detail instead of a generic text, so a future
  fault identifies the failing block or connection.
- UI tests cover the Plugin-slot accessible label, focused-channel command availability, effect
  insertion gaps, and mixer fader/name alignment at both review widths.
- Existing T02, T03 and T12 native regressions pass: 4/4, 1/1 effect integration, 2/2 engine
  insert tests and 1/1 session insert test. `editor_lifecycle` passes 2/2 ignored editor tests.
- Gallery: [online](../UI/snapshots/egui/t12-populated-1024.png),
  [VI bypassed](../UI/snapshots/egui/t12-vi-bypassed-1024.png),
  [VI offline](../UI/snapshots/egui/t12-vi-offline-1024.png),
  [empty VI](../UI/snapshots/egui/t12-vi-empty-1024.png), and the T11 mixer states.

### Device/template setup (prepared 2026-11-20)

`validation-output/T35-template.clef` is a local, git-ignored project for the device/GUI pass.
It contains three offline instrument tracks playing the same sustained chord: **Glass Offline
A** (Glass Strings), **TestSynth Offline** (bundled TestSynth), and **Glass Offline B** (Glass
Strings). All three carry `instrument_offline`, so opening the project must not start a worker
or a load job. The Glass Strings states are copied from a saved project so bringing a track
online exercises the preserved-state path. The project was read and validated through
`Project::read`/`validate_storage`; the session reports all three tracks as Offline without
loading. A local session probe then brought Glass Offline A online (Ready), saved the project
with A online and the other two offline, and read back the nonempty preserved state.

### Completion (2026-11-20)

The task is complete. The user device/GUI pass confirmed the all-offline template, bringing
tracks online one at a time, audible VI bypass with the worker still online, save and reopen
with the offline flags and preserved states, and a click-free Stop. The Stop crackle was
traced to the stopped output gate reopening after the transport fade and unmuting the decaying
instrument tail; the gate now stays closed until Play or live audition, and the retest after
relaunching `target/debug/clef` passed.

Automated evidence at completion: **177 passed, 0 failed, 20 ignored**; build, formatter and
Clippy pass. The template project remains at `validation-output/T35-template.clef`.
