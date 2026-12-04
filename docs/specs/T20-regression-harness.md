# T20 — Automated App Regression Harness

**Status:** In Progress since 2026-12-02 (M1, M2 and M3 completed; M4 implemented, awaiting PR and CI); specification approved on 2026-11-29.
**Priority:** P1, immediately after P03; P04 is the specification gate.
**Updated:** 2026-12-04.
**Depends on:** P03 (completed); existing session, engine, worker and P01 CI foundations.
**Evidence:** [T20 implementation evidence](../evidence/T20-regression-harness.md);
[P04 inventory and baseline](../evidence/P04-advance-t20.md).

## Goal and Boundaries

Make previously manual application workflows reproducible through the real session and
engine paths, with deterministic audio reference comparisons and external agent control
of an isolated running app. Preserve all product behavior. T20 implements the harness;
P04 only inventories coverage, interviews the user and obtains approval of this specification.

Reuse the existing Rust + egui app, command registry/dispatch, session actions/snapshots,
engine processing, isolated plugin workers, fixture plugins and macOS arm64 CI.
No new DSP, hosting foundation, public remote service or export/bounce product feature is
selected here. Commercial compatibility, physical timing, listening and aesthetic acceptance
remain separate evidence. The existing T02 single-instrument renderer is useful prior art,
not a whole-session renderer. T13 remains the product export task.

## Approved Interview Decisions — 2026-11-29

The user accepted all three proposals in the Italian interview ("accetto proposte"):

1. Include render, undo/redo, routing, migration, recording, comping and recovery in T20.
2. External control is limited to explicitly launched, isolated test instances using
   temporary projects and support roots. Normal user sessions are out of scope.
3. Deterministic and native fixture tests are mandatory on each PR. Run full GUI checks
   where supported and provide an equivalent local command. The added suite has a ten-minute
   warm-cache execution budget, measured separately from compilation. Listening, physical
   hardware and aesthetic judgments remain separate evidence.

These decisions approve this specification and its inventory classification. P04 only
prepares T20; implementation remains the next separately selected task.

## Implementation Decisions — 2026-12-02

Agreed with the user in Italian before implementation:

1. **Deterministic engine driver (engine foundation).** `Engine` gains an alternative clock
   source used only by explicitly launched test instances: a manual driver that advances the
   existing `Mix::fill` path at an explicit sample position and waits, with bounded timeouts
   and outside the callback, for broker readiness. Mixing, routing, latency and transport
   code are shared with the device path, which remains unchanged. New driver code lives in
   its own module because `multitrack.rs` is close to the source-size limit.
2. **External control transport.** A Unix domain socket in a private (0700) temporary
   directory owned by the test instance, authenticated by a per-instance random token, with
   a small CLI client so scripts and agents can send commands from separate shell calls.
   No TCP listener and no attachment to normal sessions.
3. **Delivery.** One pull request per milestone, each with green CI. T20 stays In Progress
   until the last milestone and the required local full-GUI evidence pass.

| Milestone | Scope |
| --- | --- |
| M1 | Manual driver, synthetic MIDI/audio sources, WAV comparison and report writer, single run entry point, first whole-session multitrack reference render |
| M2 | Undo/redo/save/reopen with audio oracles; routing (pre/post, send bypass tail, mute/solo, bus gain, PDC, worker failure, injected lateness) |
| M3 | Versioned legacy migration fixtures and failure preservation |
| M4 | Synthetic recording, comping and forced-termination recovery |
| M5 | Test launch mode, socket protocol, command discovery/outcomes, observations, screenshots, agent CLI and launched-app scenarios |
| M6 | CI integration, budget measurement, deliberate bad-expectation evidence, before/after coverage and closeout |

### M1 Decisions — 2026-12-02

Taken during M1 implementation. Verification is recorded in the
[evidence](../evidence/T20-regression-harness.md).

- **Harness location.** The workspace crate `crates/regress` (binary `clef-regress`) is
  never part of the app. `scripts/t20_regress.sh` is the single build/run entry point. It
  builds Clef, the harness and the pinned fixtures, then runs `clef-regress run` with the
  optional `--scenario` and `--report-dir` arguments. Exit 0 passes, 1 means a scenario
  failed and 2 means the run could not start.
- **Test instance.** `Session::test_instance(support, executable, rate, buffer)` keeps
  quarantine, preferences and history in `support` and starts audio on the manual driver,
  never on a device. It rejects audio Settings changes. Scenarios wait on two predicates.
  `Session::pending_work` covers background work: audio start, instrument loads and imports.
  The harness waits for it without advancing the driver. `Session::engine_waiting` covers
  unacknowledged transport commands, latency alignment and a deferred Play. The harness
  resolves it with idle full-buffer callbacks, as a running device would. A deferred Play
  fails a scenario, because its start would depend on load timing.
- **References.** References are stereo 32-bit float WAV files in `fixtures/t20/references/`,
  compared bit for bit with no tolerance. Variants that differ only in callback partition
  share one reference, so partition dependence fails the run. A missing or different
  reference writes the actual audio to the run report. The harness never writes references.
- **Fixture rate.** The T02/T12 CLAP fixture now activates at 44.1 kHz as well as 48 kHz,
  because workers run at the device rate. The main-thread and 128-frame checks are unchanged.
  Scenarios keep renders, including the engine lead, below the fixtures' 48 000-frame
  latency switch. Latency changes belong to M2.
- **CI.** The `fixtures` job runs all scenarios after the selected ignored tests and
  uploads the reports as the `t20-reports` artifact, also on failure. Budget measurement
  and the rest of the CI work remain in M6.

M1 status: completed on 2026-12-02. PR #6 merged as `5ba7625` with green CI on `c62ce8c`
(both jobs; the `fixtures` job ran the scenarios on macOS 15 and matched the references).

### M2 Requirements — History, Reopen and Routing (approved 2026-12-02)

This section covers Deterministic Integration Acceptance items 3 and 4. The user approved
it on 2026-12-02 ("approvo") and asked to hold implementation until told to start. The user chose the
following in the Italian interview on 2026-12-02. Each choice was the recommended option.
Items 2 and 3 are as amended by the M2 decisions below.

1. **Deterministic PDC.** A test-only build variant of the repository CLAP fixture reports a
   fixed latency of 257 samples from activation and never requests a restart. PDC scenarios
   use it for exact references. The dynamic 0→257 switch stays covered by the existing
   native tests and is not a T20 reference.
2. **Injected lateness.** A test-only variant of the insert fixture sleeps past the worker
   budget on one chosen block and processes normally otherwise. An effect receives no MIDI,
   so the block is the one where its processed-frame count first reaches a value fixed at
   build time. The manual driver's worker budget becomes configurable per test instance.
   The lateness scenario uses a budget of 400 ms and the late block sleeps 600 ms
   (amended on 2026-12-02; see the M2 decisions).
3. **Worker failure.** A test-only instrument variant terminates its worker process when it
   receives a reserved trigger note. An effect variant terminates at a build-time
   processed-frame count. The failure happens at an exact timeline position, so the rest of
   the mix keeps an exact reference.
4. **History oracles.** Only the edited state has a reference on disk. The other stages are
   compared relationally: undo must reproduce the baseline render bit for bit, and redo and
   reopen must reproduce the edited render bit for bit.

Scenario requirements:

- **Mid-render actions.** The harness can apply a session action between two callbacks at
  an exact driver frame. Routing changes during playback (send bypass, mute/solo) then
  happen at deterministic positions.
- **`history-reopen`.** Build a project through actions and render the baseline. Make
  four content edits as separate undo steps: a MIDI clip edit, a committed mixer gesture, a
  routing edit and a track removal. A mixer preview that is cancelled and a view-only
  change must not add history steps or content changes; assert this. After each step,
  assert the history cursor, labels and the relevant project state. Render the edited state
  against its reference. Undo to the baseline (state and audio equal to the baseline), then
  redo to the edited state (equal to the edited render). Save the edited package, open it in
  a fresh instance with its own support root, and assert state and audio equal to the edited
  render. Variants: 48 kHz, fixed and uneven partitions; M1 already covers 44.1 kHz.
- **`routing`.** Real workers and reference renders at 44.1 and 48 kHz, fixed and uneven
  partitions, covering:
  - a pre-fader and a post-fader send from one source to two buses, with a source fader
    change that affects only the post-fader path;
  - a send disabled during playback while the bus's fixed-latency effect keeps
    sounding the delayed signal (the tail continues after the send stops);
  - mute and solo at mid-render positions, including a soloed source whose bus stays
    audible under the current return rules;
  - bus gain without inserts;
  - unequal latency: one path through the fixed-latency effect and one without, aligned
    by PDC on the Master sum;
  - a bus effect chain with the fixed-latency effect followed by the gain effect.
- **`worker-faults`.** An instrument track whose worker aborts on the trigger note and a bus
  effect that aborts at its frame count. Healthy tracks keep playing. Failed paths follow the
  engine's current failure behavior. The session must report each failure; assert the
  reported track and status. A separate variant uses the lateness fixture with the short
  budget. The late block follows the engine's current late-block behavior, and later blocks
  return to normal. Classification: native fixture; this is injected lateness, not a
  performance measurement.
- New references get the same review and README entry as M1. Every new fixture variant is
  built by `scripts/t20_regress.sh` and the CI `fixtures` job, and its identity hash is
  recorded in the run report.

M2 acceptance: every listed scenario passes locally and in CI. Each injected fault is shown
to change the audio relative to a fault-free render, so a scenario cannot pass by not
injecting anything. The default `cargo test` suite still needs no device or fixture.

### M2 Decisions — 2026-12-02

Taken during M2 implementation. Verification is recorded in the
[evidence](../evidence/T20-regression-harness.md).

- **Lateness timing (user decision, 2026-12-02).** The approved "sleep at least four times
  a budget of at least 250 ms" conflicted with the engine. An audio connection fails when a
  request has no reply for 1 s, so a sleep of 1 s or more is a failure, not lateness. The
  connection also keeps up to two requests in flight. With a sleep of two budgets or more,
  the blocks queued behind the late one miss their deadlines too, in a number that depends on
  scheduling. The user chose (recommended option, in Italian): budget 400 ms, sleep 600 ms.
  The chosen block misses its deadline by 200 ms; the next block, queued behind it, meets its
  own with 200 ms to spare. The engine's late-block behavior outputs that one block dry.
- **Fault and lateness positions.** The fault effect and the late effect count processed
  frames from the start of the first block with a nonzero input sample (16 384 frames),
  not from activation. Before Play, the routing worker may discard a different number of
  idle packets while it picks up a new chain, which moved the fault by one callback in one
  of five runs under load.
- **Termination, not abort.** The fault fixtures end their worker with `_exit`. `abort`
  raises a macOS crash report, which keeps the dying process and its socket open for a
  scheduling-dependent time, so the engine saw the failure at varying positions.
- **Steady fixtures.** History and routing renders exceed the 48 000 processed frames after
  which the T02/T12 fixtures request a latency restart. The T20 build adds steady instrument
  and effect variants that never restart, besides the fixed-latency, late and fault
  variants. `scripts/t20_build_fixtures.py` builds all six; the script and the CI
  `fixtures` job run it, and their hashes are in every `run.json`.
- **Mid-render actions.** `Instance::render_with` applies cue actions between two
  callbacks at exact render frames, building each action when applied so it names the
  current model epoch. Before each callback the driver settles and then the session is
  serviced, so workers have finished the blocks they can render and the session observes
  worker failures at a fixed position.
- **Render lengths.** Renders that share an instance are multiples of 512 frames. TestSynth
  ends voices on its 128-frame block grid; a 40 000-frame render shifted the grid by 64
  frames for the next render, and the reopened render's synth tail then differed by one
  block. This is plugin behavior, not an engine fault.
- **Variants.** `history-reopen` runs at 48 kHz (M1 covers 44.1 kHz), `routing` at 44.1 and
  48 kHz, `worker-faults` at 48 kHz with `failure` and `lateness` cases. Every scenario runs
  fixed and uneven partitions against one shared reference.
- **Product finding, not changed by T20.** After a Save with the engine running, the engine
  restart reattaches instrument brokers and `Session::attach` marks an other change, so the
  saved project is immediately dirty again. `history-reopen` records `dirty_after_save` and
  does not assert it. The user opened [T51](T51-clean-after-save.md) to fix it.

M2 status: completed on 2026-12-02. PR #7 merged as `47c4e01` with green CI on `120a062`
(both jobs; the `fixtures` job matched every reference on macOS 15).

### M3 Requirements — Legacy Migration and Failure Preservation (approved 2026-12-02)

This section covers Deterministic Integration Acceptance item 5. The user chose the following
in the Italian interview on 2026-12-02; each choice was the recommended option. The user
approved this section on 2026-12-02 ("approvo").

Baseline facts from the source and history (revision `47c4e01`):

- The current format is version 9. Version 1 (`CLEFPRJ1`, one instrument track) predates the
  repository and has no writer in its history. Versions 2–9 use `CLEFPRJ2`; versions 2–8 are
  single files, version 9 (T14) adds packages, audio tracks and media.
- The last revision writing each version: v2 `64104c0`, v3 `cf909d1`, v4 `ca03e4d` (routing,
  bus tracks), v5 `e4e9719`, v6 `7d3e92e`, v8 `bed495a`, v9 `92ebd99`. No commit wrote v7
  (`bed495a` moved from 6 to 8).
- Versions 2–8 are decoded with the current schema plus defaults: a field introduced later,
  such as a bus or audio track in a version 2 file, is accepted when the result validates.
  Version 1 rejects unknown fields. This is the open "legacy bus-shaped input" contract.
- Plugin references are absolute paths and the session has no plugin relink.
- The failure injection for the single-file conversion swap exists only in the model crate's
  unit tests.

Decisions:

1. **Fixture provenance.** A one-shot generator writes each fixture with the historical writer:
   it checks out each revision listed above in a temporary git worktree and saves a project
   through that revision's model API. v1 and v7 are built by hand from the historical schema
   (the v1 decoder and the `bed495a` schema with version 7). The fixtures are checked in under
   `fixtures/t20/legacy/` with a manifest: version, source revision or "hand-built", generator,
   contents and SHA-256. The generator is not part of CI; the harness checks every fixture
   against its manifest hash before use and fails on a mismatch.
2. **Plugin path portability.** Plugin paths in fixtures are a fixed absolute placeholder. The
   harness stages a copy in the run's temporary root and re-encodes its container with the
   current fixture bundle paths; the "source unchanged" checks apply to that staged copy. A
   fixture is itself a valid file of its version, so the unstaged bytes are also opened
   verbatim (plugins missing). Plugin-free fixtures are opened byte for byte as checked in.
3. **Schema contract.** M3 records and asserts the current behavior and does not change the
   decoder: v1 rejects bus-shaped input; v2–v8 accept later fields when the project
   validates. Tightening it would be a separate task.
4. **Audio oracle.** Rendering fixtures have one checked-in reference each for the edited
   state. The render after save and reopen must equal the render before saving bit for bit.
5. **Failed save.** Real filesystem conditions only, with no product change: a read-only
   destination folder, an existing destination without replace and a missing parent folder.
   The swap rollback stays covered by the existing model unit test.
6. **In-place conversion.** Besides Save As to a new package, a staged copy of a single-file
   fixture is saved to its own path, which converts it to a package. The checked-in fixture is
   never written.

Fixture set (contents are limited to what each version could store):

| Fixture | Source | Contents |
| --- | --- | --- |
| `v1` | hand-built | One instrument track with a plugin and non-empty opaque state; plus an empty-track file |
| `v2` | `64104c0` | Two instrument tracks, MIDI clips, mixer levels and per-version audio block |
| `v3` | `cf909d1` | Track and master inserts with opaque state, take lanes and record modes |
| `v4` | `ca03e4d` | Bus track, pre and post sends, track output to the bus, inserts on the bus |
| `v5`–`v8` | `e4e9719`, `7d3e92e`, hand-built v7, `bed495a` | Audio override (v5), colours and views (v6), project format (v7), second ruler (v8) |
| `v9` | `92ebd99` | Package with an audio track, a synthetic WAV in the media folder and audio parts |
| `v2-bus-shaped` | hand-built from `v2` | A bus track and send in a version 2 file (expected: accepted) |
| `v1-bus-shaped` | hand-built from `v1` | A `kind` field in a version 1 track (expected: rejected) |

Opaque plugin state comes from the pinned fixture builds, so the plugins accept it on load.

Scenario requirements:

- **`migration`.** For each fixture: open the staged copy through `Action::Open`; assert the
  version, the expected defaults introduced after the fixture's version, track identities and
  order, plugin identities and opaque state bytes (per track and insert). Make one content edit
  through session actions, Save As to a new package, reopen in a fresh instance with its own
  support root, and assert state equality and that the staged source bytes are unchanged.
  The `v2`, `v4` and `v9` fixtures render after the edit against their reference, then again
  after reopen with a bit-identical result. Variants: 44.1 kHz, fixed and uneven partitions.
- **In-place conversion.** A staged single-file fixture (`v4`) is saved to its own path; the
  result is a package, reopens with equal state and renders as before.
- **`migration-failures`.** With an open, edited and dirty project, opening each invalid input
  fails with an error and leaves the session unchanged: state, history cursor and labels,
  dirty flag, path, and the invalid file's bytes. Inputs: wrong magic, future version 10, v1
  with a version other than 1, `v1-bus-shaped`, malformed metadata JSON, truncated state,
  trailing data, orphan plugin state and a header over the size limits. Each failed save case
  returns an error, keeps the session state, path and dirty flag, and leaves the destination
  unchanged: existing bytes equal, no staging or package leftovers.
- Classification: scenarios that load fixture plugins are native fixture; checks without
  plugins or audio are deterministic. Every fixture hash and staged path mapping is in the run
  report.

M3 acceptance: every listed scenario passes locally and in CI; the default `cargo test` suite
still needs no device or fixture; new references get the same review and README entry as M1.

### M3 Decisions — 2026-12-02

Taken during M3 implementation. Verification is recorded in the
[evidence](../evidence/T20-regression-harness.md).

- **Generator.** `scripts/t20_legacy_fixtures.py` runs `scripts/t20_legacy/writer.rs` as an
  example of each historical model crate. The writer deserializes the fixture description
  into that revision's own `Project` type, which rejects unknown fields, assigns the opaque
  states and saves with that revision's writer. It replaces the `@INSERTS` and `@SAVE` lines
  per revision (no inserts before version 3, a package for version 9). The historical
  revisions build with the current stable toolchain and their own `Cargo.lock`.
- **Generator inputs.** `clef-regress legacy-inputs DIR` saves the opaque states of the four
  fixture plugins used (steady instrument and effect, fixed-latency effect, TestSynth)
  through the session, with their scanned records and the version 9 media. The CLAP states
  are 4 bytes; TestSynth's is 188 bytes.
- **Version 9 identities.** Media and audio part IDs share the project identity space
  (`92ebd99` rejects a media ID already used by a track), so the package uses media 4 and
  part 5.
- **No empty folders.** Git keeps no empty folder, so the version 9 package holds no
  `Peaks/` folder; the session opens it without one.
- **Corrupt inputs are built at run time.** Except the checked-in `v1-bus-shaped`, the
  invalid inputs are deterministic changes of the checked-in fixtures, written in the
  instance root: wrong magic, version 10, a v1 file declaring version 2, a malformed
  metadata byte, a truncated state, a trailing byte, a state without a plugin and a metadata
  length over the limit.
- **Edit and history.** Every case makes one content edit, a committed Master fader of
  −3 dB, and asserts it is the only history entry (`Fader`) with the project dirty.
- **Byte protection.** `.gitattributes` marks the legacy projects as binary
  (`*.clef` files and package contents: `-text -diff`), so no checkout converts the hashed bytes.
- **Product finding, not changed by T20.** A project with plugins is dirty right after Open
  in a test instance, before any edit; a plugin-free project is clean. Open sets
  `audio_pending`, and the audio start attaches instrument brokers. The mechanism is likely
  the T51 one. `migration` records `dirty_after_open` and does not assert it. Recorded in
  [T51](T51-clean-after-save.md), open question 3.

M3 status: completed on 2026-12-02. PR #8 merged as `fa7531b`; CI green on `fa7531b`
(both jobs; the `fixtures` job matched every reference on macOS 15).

### M4 Requirements — Recording, Comping and Recovery (approved 2026-12-03)

This section covers Deterministic Integration Acceptance item 6. The user chose the following
in the Italian interview on 2026-12-02; each choice was the recommended option. The user
approved this section on 2026-12-03 ("approvo, lavora su m4").

Baseline facts from the source (revision `c5470d5`):

- The manual driver has no input. `Engine::start_manual` starts no audio input and no MIDI
  port, so `Session::audio_record_unavailable` refuses audio recording ("No audio input is
  running") and no MIDI reaches a track.
- Live MIDI enters only through the CoreMIDI callback, an inline closure in `Engine::start`.
  It stamps each message with the wall clock (`Clock::event_position`), applies the
  selected-track and note-ownership rules, writes the capture ring while a MIDI take records
  and queues the message for the selected track's broker.
- Audio input enters only through a device stream (`input::start`). Its callback writes the
  `input::History` that the take writer reads, and the ring that `Mix::fill` reads for
  monitoring. `Engine::input_offset` places input frames on the song from the last callback's
  anchor, the output latency and the input age.
- `crates/engine/src/multitrack.rs` has 2,488 lines, just under the ~2,500-line limit.
- R8 (T14) recovery: a take is written as a hidden temporary WAV beside a JSON sidecar in the
  package's `Audio/` folder; `Action::RecoverInterrupted` repairs and adds it as one undo step.
  T07 recovery keeps checkpoint generations in the support root (`Action::Recover`). A test
  instance's `Session::service` does not autosave.
- MIDI comping uses `CompEdit` (whole take, range, delete take, Flatten, move cut); audio
  comping uses `PartEdit` (comp, move cut, cut length and shape, fades, crossfade, slip, take
  gain, delete take, Flatten, Unlink). New recording bit depth defaults to 24-bit integer.

Decisions:

1. **Synthetic input (engine foundation).** Only test instances get it. A synthetic audio
   source on the manual driver writes its samples into the `History` and the live ring on the
   driver's thread before each fill, as a same-device input (no drift resampler, input age 0).
   Synthetic MIDI is injected at explicit output frames through the same routing the CoreMIDI
   callback uses: selection, note ownership, controller state, capture and the broker queue.
   Only the timestamp source differs. The device path is unchanged.
2. **Module split within M4.** The first commit of the M4 pull request only moves the MIDI
   routing closure out of `Engine::start` into `multitrack/midi_input.rs`, with identical
   behavior, so `multitrack.rs` shrinks. The synthetic input then lives in new modules:
   approved module map (2026-12-02):

   | Module | Content |
   | --- | --- |
   | `multitrack.rs` | `Engine::start` calls the moved router; `start_manual` takes the synthetic input |
   | `multitrack/midi_input.rs` (new) | The MIDI router shared by CoreMIDI and the manual driver |
   | `multitrack/driver.rs` | Delivers scheduled synthetic audio and MIDI before each callback |
   | `input.rs` | `Capture` without a mandatory device stream |
   | `input/synthetic.rs` (new) | The synthetic `History` writer |

3. **Signals.** Synthetic audio is a seeded, per-channel sequence whose sample values are exact
   in 24-bit integer and distinct from frame to frame, so a placement error of one frame is
   detected. Synthetic MIDI is a scripted list of note and controller messages at output
   frames. Seeds and scripts are versioned with the scenarios.
4. **Oracles.** A recorded WAV is compared with the synthetic signal itself, bit for bit, at
   the song position where it must be placed: no checked-in recording. Renders of recorded and
   comped states have checked-in references (same review and README entry as M1). Captured
   MIDI is compared by tick and bytes. Variants: 48 kHz, fixed and uneven partitions.
5. **Record, do not change.** As in M2 and M3, the harness asserts the current product
   behavior. If the placement of input frames, a record boundary or a recovery result differs
   from the T14/T06/T27 specification, the scenario records it, the user decides, and a
   separate task fixes it.
6. **Forced termination.** A child `clef-regress` process runs its own test instance. It
   records take 1 to completion, forces a T07 recovery checkpoint, then starts take 2. Once it
   reports at least N frames of take 2 on disk, the parent sends `SIGKILL`. A fresh instance
   on the same support root restores the T07 generation, then runs R8 Recover on take 2.

Scenario requirements:

- **`midi-recording`.** On an instrument track with TestSynth: Merge, Replace and New take
  passes over existing clips; a two-bar count-in; a punch range; three loop passes. Assert the
  captured notes and controllers by tick, the take lanes, the record boundaries (nothing
  before the punch-in, count-in or record start, nothing after punch-out or Stop), and one
  undo step per take. Render the result against its reference.
- **`audio-recording`.** A mono audio track and a grouped pair of tracks recorded together
  from distinct synthetic channels: a plain take, a two-bar count-in, a punch range, a loop
  in New take mode (one take per pass) and Replace over an existing part. Assert each file's
  samples, the parts' positions and lengths, the take grouping and one undo step per take.
  Render the result against its reference.
- **`comping`.** On recorded audio takes and MIDI take lanes: comp ranges, cut moves, 10 ms
  and 0 ms cuts, a cut shape, fades and a crossfade, take gain, slip, Unlink Takes on the
  grouped pair, Solo Take (view state, no history), Take to New Track and Delete Take. Each
  content edit is exactly one undo step; undo and redo restore state and audio. Flatten must
  render bit-identical to the comp before Flatten. Save, reopen in a fresh instance and assert
  equal state and audio.
- **`recovery`.** After the kill: the T07 recovery entry is listed and restores the project
  with take 1 bit for bit; the interrupted take 2 is listed with its track; R8 Recover adds it
  as one undo step at its sidecar position, as a bit-exact prefix of the synthetic signal of at
  least N frames; its waveform peaks match the recovered audio. The package saved before the
  child started is unchanged on disk until the next Save. The scenario also asserts that the
  child exited by the signal and left no orphan worker process.
- Classification: `midi-recording`, `audio-recording` and `comping` are native fixture
  (TestSynth and steady CLAP workers, no device). `recovery` is native fixture and starts a
  child process. Physical interface, monitoring feel, MIDI keyboard and long-clock-drift
  checks stay manual (inventory rows M53–M56 and the P remainders).

M4 acceptance: every listed scenario passes locally and in CI; each recording scenario shows
that its synthetic input reached the file or the clip (a scenario cannot pass with silence or
no events); the default `cargo test` suite still needs no device or fixture; the module move
is a separate, behavior-preserving commit with green Cargo gates.

### M4 Decisions — 2026-12-03 and 2026-12-04

Taken during M4 implementation. Verification is recorded in the
[evidence](../evidence/T20-regression-harness.md).

- **Placement convention.** Before the fill that starts at output frame `P`, the driver
  writes the input heard at every output frame up to and including `P`. The newest history
  frame is then the one heard at the callback's first frame, so the engine's input offset is
  0 and history frame `h` is output frame `q`. `synth::input_value(seed, channel, q)` is a
  22-bit value that survives the 24-bit conversion; it is invertible, so a recorded sample
  names its frame and channel.
- **Click oracle.** A click starts exactly at the output frame where its beat plays. A take
  renders from Record until the click of the recorded downbeat (the first after the count-in
  clicks) at `q0`. The input heard at `q` belongs at song frame `s0 + (q − q0)`, wrapping
  over the loop range. The engine's record window is not used. An onset needs 1 000 silent
  frames before it, because a click crosses zero inside its 480 frames.
- **Test-instance session calls.** `Session::set_synthetic_input` (before audio starts),
  `Session::checkpoint_now` (forces a T07 generation) and `Session::audio_take_lag` exist
  only for test instances. The manual driver renders faster than real time, so
  `Instance::render_with` waits, without advancing the driver, while the take writer is
  more than half a second of input behind. Without this wait the input history (4 s, reads
  within 2 s) would overrun the writer.
- **Exception to decision 5: take stop race (user, 2026-12-03, "Correggi in M4").** The take
  writer read the Stop position before the input history. Input heard after Stop could
  therefore enter a take, one frame more in some runs. `take.rs` now reads the rendered
  position (`played`) before the stop and writes only input heard before both. Unit test
  `input_heard_after_the_rendered_position_waits_for_the_stop`.
- **Exception to decision 5: summing order (user, 2026-12-04, "Correggi in M4").** The mix
  summed tracks in the order of the engine slots, and a slot depends on which track's
  broker claimed it first. After recording, the comping project used slots 1, 2, 3, 9;
  after Save or reopen it used 1, 2, 9, 3. The same session state then rendered 1 ULP apart
  (peak 6e-8) wherever three or more tracks sounded. `Mix::fill` now sums the slots in track
  ID order (`SumOrder`, in the new `multitrack/sum_order.rs`). The order is re-sorted on the callback only when a slot's track
  changes, in place and without allocation. Unit test
  `tracks_are_summed_in_track_order_whatever_slots_they_claimed`; the callback allocation
  proofs pass; no M1–M3 reference changed.
- **MIDI recording follows T26 and T06.** MIDI takes ignore the punch range (T26 "No punch"),
  so `midi-recording` asserts the notes of the whole take, not a punched range. The last
  take is active.
- **Product finding, not changed by T20: combined MIDI and audio take.** T27 R6 says Stop
  commits the whole pass, audio and MIDI, as one undo step named `Record`. When MIDI and audio
  record together (comping), the history gets two steps, `Record MIDI` then `Record Audio`.
  The two are committed separately, and a development run saw them in the other order.
  `comping` records the labels in its report and does not assert them; it asserts one step
  for each comp edit after them. Single-kind takes are one step each (`Record MIDI`,
  `Record Audio`), and `midi-recording` and `audio-recording` assert those labels. The fix is
  [T52](T52-one-record-pass-one-undo-step.md) (user, 2026-12-04), per decision 5. Since T52,
  `comping` asserts one `Record` step for the pass and checks that Undo and Redo restore its
  content.
- **Loop passes follow T27 R4 and T06.** An audio loop in New take mode keeps one take per
  complete pass; a last pass cut short by Stop stays in the file but gets no take (T27 R4,
  which refines T14 R20a for New take). A MIDI pass cut short becomes a take (T06).
- **Recovery child.** `clef-regress recovery-child ROOT PACKAGE PARTITION` is the child half
  of `recovery`. It writes one `T20-RECOVERY <tag> <json>` line on stdout per stage (`take1`,
  `checkpoint`, `take2`), then blocks on stdin until it is killed; it exits if stdin closes.
  The parent saves the package, leaves it with `DiscardBeforeClose` (no journal of its own),
  and opens the fresh instance with `Instance::attach` on the same root. An attached
  instance does not remove that root. Take 2 is killed once `take::interrupted` reports at
  least one second (48 000 frames) of it on disk. Orphans are the child's descendants
  (`pgrep -P`) still alive 10 s after the kill.
- **References.** `audio-recording`, `midi-recording` and `comping` have one reference each
  (48 kHz, buffer 512, both partitions). `recovery` checks files, state and peaks only; its
  recovered length depends on when the kill lands.

## Existing Behavior and Coverage Baseline

Baseline revision: `4e7871c`. `cargo test --locked -- --list` discovers **415 tests**;
this is discovery, not a new execution pass. P03's source inventory records **36 ignored**
cases. The current CI explicitly selects **23** native/gallery regressions and runs the
default suite separately. The 13 remaining ignored cases require local resources; do not
silently treat an ignored case as passing. See the [raw test list](../evidence/reports/P04/test-list.txt)
and [named coverage groups](../evidence/reports/P04/coverage-baseline.json).

| Workflow | Existing reusable coverage | Missing application-level proof |
| --- | --- | --- |
| Offline audio | Two T02 native tests: exact aligned PCM24/no overwrite, fresh-worker state/nonzero audio; three engine graph tests; six engine mixer tests | Whole-session multitrack reference WAV comparison through session preparation and actual engine processing |
| Undo and reopen | 18 session history tests, including atomic gestures, edits, comp, settings and restored tracks | Scripted combined workflow with persisted state and rendered output before/after undo, redo and reopen |
| Routing | Two selected session routing/history tests; mixer solo/send tests; native insert tests | Real-worker bus-chain PDC, pre/post and bypass with exact session audio reference; previous T15 gap remains explicit |
| Migration | Ten model migration/defaulting tests plus session single-file/package conversion | Legacy fixtures opened through session, edited, saved, reopened and rendered without modifying source |
| Recording/comp/recovery | Model, session, UI and disk/input tests; hardware/CoreMIDI ignored regressions | One reproducible synthetic-input application scenario and forced-termination/recovery sequence with audio/state oracles |
| GUI | egui frame/interaction tests, gallery ID regression, native editor lifecycle | External app command endpoint, correlated completion/state and repeatable launched-app scenarios |

Counts in a row describe selected existing tests, not exclusive coverage percentages.
The baseline has **zero identified complete whole-session golden-render workflows** and
**zero external app-command endpoints** in the inspected source. This does not mean the
component behavior is untested. T20 must report reused and added tests separately.

## Ownership and Invariants

- `crates/ui/src/commands.rs` owns command identifiers. Menus, shortcuts and external
  invocation must converge on `App::dispatch` in `app/commands.rs`, including availability
  checks and confirmation flows. Dispatch currently returns early for disabled commands;
  the external adapter must expose a rejection, never report an unexecuted command as done.
- `crates/session/src/backend.rs` owns the background coordinator and UI notifications;
  `Backend::spawn_in` already isolates preferences, recents and quarantine. Reuse it.
- `Session::apply`, coordinator modules and `Snapshot` own application mutations and
  observations. Tests may prepare fixtures but must exercise real actions for behavior under
  test; they must not replace session logic with a parallel model interpreter.
- Engine multitrack/mixer/graph, disk readers, brokers and isolated workers own audio.
  A deterministic driver must advance the same processing paths with an explicit sample
  clock and bounded readiness handoffs, without a physical device. It must not reimplement
  mixing, routing, latency or transport semantics in the test harness.
- Device callbacks retain the no-allocation/no-final-release/no-lock/no-I/O contract.
  Control, reports, screenshots and preparation stay off the callback. A stopped wall-clock
  driver must not deadlock a worker; every scenario has bounded waits and teardown.
- Headless means no physical audio/MIDI device or human interaction. Mark WindowServer
  dependencies explicitly even when a scenario creates no visible window; do not call such
  a scenario portable or display-independent.

## Deterministic Integration Acceptance

1. A documented command builds pinned fixture variants and runs selected or all scenarios
   in fresh temporary roots. Seeds, sample rate, block partitions, fixture identities and
   expected outputs are versioned. No commercial plugins, user documents, real recents,
   preferences, quarantine, recovery store or default device are used.
2. Render at least two distinct instrument tracks plus an audio track through track inserts,
   a bus/send and Master processing. Use existing deterministic fixtures and synthetic media.
   Exercise 44.1/48 kHz and fixed and uneven block partitions. Compare full decoded PCM,
   channels, rate, frame count, onset and tail against checked-in reference WAVs. For integer
   deterministic fixtures require exact samples. Any floating-point tolerance must have a
   numeric justified bound recorded before accepting a reference; broad or learned tolerances
   may not hide alignment, gain, polarity or routing errors.
3. Make edits through session actions: clip/part edit, committed mixer gesture, routing edit
   and track removal. Assert history boundaries and project state, undo to the baseline,
   redo to the edited result, save/reopen, and compare both state and rendered audio at each
   expected stage. Transient previews and view-only changes must not become content edits.
4. Verify main output, pre/post send, send bypass with continuing bus tail, mute/solo return
   rules, gain without inserts and unequal-latency paths through real workers. Include a bus
   effect chain with PDC, worker failure and late-worker behavior; distinguish deterministic
   injected lateness from performance measurements.
5. Version legacy fixture files for supported migration branches (including v1/v2 and later
   defaults), with audio/media and opaque plugin-state cases where supported. Open through
   session, verify expected defaults and identity, edit/save to a new package, reopen/render,
   and verify source bytes remain unchanged. Invalid/future input and a failed save preserve
   the current session and existing disk content. Include the previously unproven legacy
   bus-shaped input rejection/default behavior according to its actual schema contract.
6. Recording, comping and recovery: feed deterministic synthetic audio/MIDI through the actual capture
   path; assert punch/count-in/loop boundaries, record modes, grouped takes, comp/fade/Flatten
   equality and one-step undo. Force-terminate a disposable child during recording, recover
   finalized/interrupted media, verify waveforms and source preservation. Keep physical
   interface, monitoring, MIDI keyboard and long-clock-drift checks separate.
7. Deliberately introduce reversible bad expectations in test-only fixtures for audio
   alignment, undo state, routing and migration; each must fail with an actionable mismatch.
   Preserve evidence, then remove the bad expectations. Do not leave intentional failures
   in the task revision or overwrite goldens to make a regression disappear.

## External App Control Acceptance

1. An explicit test launch mode starts a disposable instance with its own support/project
   roots. Control is local and opt-in, with a private endpoint and a per-instance capability;
   no network listener, arbitrary code execution or implicit attachment to a user's app.
   Select the smallest fitting local transport at implementation; protocol semantics below
   are fixed independently of that transport. Normal-session control is out of scope.
2. Discover commands and availability using stable existing command IDs. Invoke commands
   through the exact menu dispatch path, with request IDs and outcomes distinguishing
   accepted, completed, rejected, cancelled, failed and timed out. An acknowledgment that a
   command was queued is not completion. Observe async plugin loading, save and transport
   readiness through explicit state predicates, not fixed sleeps.
3. Expose read-only structured observations: project path/dirty state, selected IDs, transport
   position/phase, history cursor, routing, worker readiness/failures, modal/file-picker state,
   command availability and last result. Exclude opaque state blobs and secrets. Correlate
   observations with a monotonically increasing revision and originating request when known.
4. Agent scripts can launch, open a disposable fixture, select tracks, Play/Stop, edit,
   Undo/Redo, Save/reopen and open/close the original fixture editor. Dialog responses and
   file selection use existing UI handlers; no automation-only direct filesystem-save bypass.
   Cover disabled commands, cancellation, save failure, unknown command and child exit.
5. Capture screenshots and observable state around each step. Command-based success proves
   command wiring/state only; pointer/keyboard scenarios separately prove widgets, focus,
   selection, drag previews, menu availability and dialog behavior. Reuse egui tests for
   deterministic interactions and drive the launched app for the external-control smoke.
6. Native editors remain original plugin windows through the existing egui hosting path.
   Record lifecycle/process health separately from actual visible content. Black flashes,
   transient flicker, appearance and commercial editor behavior retain human acceptance
   unless an appropriate automated capture oracle is demonstrated.
7. A blocked or unavailable GUI environment produces an explicit unsupported result and
   actionable local reproduction command, never a green result for an unexecuted scenario.
   An unavailable full GUI environment does not block CI under the approved policy;
   deterministic/native failures remain blocking and local full-GUI evidence is required
   before closing T20.

## Fixtures, Reports and CI

Reuse TestSynth and existing VST3/CLAP latency, effect, mono and multibus fixture builders.
Record source revision, feature variant and artifact hash; do not load an unrelated stale
bundle. Provide a single documented build/run entry point with scenario selection.

Each run writes a unique directory under `docs/evidence/reports/T20/` locally, and a CI
artifact directory on the runner. Include revision, platform/toolchain, scenario and fixture
versions, seed/clock/block sizes, request/action trace, expected/actual state, WAV diff,
stdout/stderr, screenshots when applicable, and exit/timeout/cleanup results. Report a first
sample mismatch and useful neighboring frames, not just an audio hash. Never overwrite
previous runs or automatically regenerate approved references. Reference updates require
an explained reviewed diff.

Preserve the existing two-job macOS CI architecture and exact ignored-test selection checks.
Add no new default test that silently requires a device. Classify each scenario as
deterministic, native fixture, GUI, listening or hardware. The approved warm-cache budget is
at most ten minutes for the added suite, measured separately from compilation; record cold
build time too. Exceeding it is a reported acceptance failure pending an agreed adjustment,
not permission to silently drop cases. The implementation task owns maintaining fixtures
and reporting failures; no separate service or recurring maintenance system is required.

At T20 closeout run the repository Cargo gates and the agreed scenario commands, refresh
Graphify, build `target/Clef.app`, and report green CI on the task revision. Run the approved
manual remainder where applicable or keep acceptance open. Publish before/after coverage
against the inventory below without counting a component test as full workflow automation.

## Historical Manual Check Inventory

Method: inspect all reachable `main` history through baseline `4e7871c` for committed task
specifications and their manual-check/acceptance records. Use current archived evidence to
interpret relocated records. Count a named historical workflow once; merge repeated feedback
and retests, and retain explicitly numbered T14/T27 checks as one row each. Split T05's
explicit six-check summary into its six workflows. A row may contain several gestures;
this is **72 normalized workflow checks**, not 72 independent gestures or 72 new tests.
Planning-only future tasks are excluded. Previously unverified T50 checks are marked.
P03 is retained as its own refactor acceptance, even where it exercises older behavior.

Agreed automation paths: **H** = deterministic session/engine path (native worker dependency
may still apply); **G** = egui or launched-app interaction/control. Residual: **L** = listening,
**P** = physical hardware/input feel, **V** = visual/aesthetic/commercial-editor judgment,
**—** = no intrinsic manual remainder identified. Fixture substitution does not establish
commercial-plugin or physical-device equivalence.

Before interview: **72** historical checks; candidate paths included **56 H** and **56 G**
(overlap allowed), with **16 fully automatable** and **56 retaining a manual remainder**.
Residual categories overlap: **37 L**, **17 P**, **18 V**. Before the interview, none of
these paths was approved. After the interview on 2026-11-29, all **72** checks have an
**agreed automated path or subcheck**: **16** can be fully automated and **56** retain
the classified manual remainder. H/G and L/P/V totals are unchanged. T20 must deliver
and measure this coverage; approval is not a claim that these workflows are automated.

| ID | Task | Historical check | Commit | Agreed automation | Manual remainder |
| --- | --- | --- | --- | --- | --- |
| M01 | T02 | Pianoverse physical MIDI gestures, sustain, bend and modulation | [`72fc740`](https://github.com/alearcy/Clef/commit/72fc740) | H | LP |
| M02 | T02 | ZebraHZ VST3 physical MIDI gestures and continuity | [`72fc740`](https://github.com/alearcy/Clef/commit/72fc740) | H | LP |
| M03 | T02 | ZebraHZ CLAP physical MIDI gestures and continuity | [`72fc740`](https://github.com/alearcy/Clef/commit/72fc740) | H | LP |
| M04 | T02 | Live versus exported sound and ten-second tails | [`72fc740`](https://github.com/alearcy/Clef/commit/72fc740) | H | L |
| M05 | T03 | Commercial instrument save/reopen restores the selected sound | [`72fc740`](https://github.com/alearcy/Clef/commit/72fc740) | HG | LP |
| M06 | T04 | Eight instruments play; only the selected track receives new notes | [`b1d8e42`](https://github.com/alearcy/Clef/commit/b1d8e42) | HG | LP |
| M07 | T04 | Held notes and sustain release on selection changes, with tails | [`b1d8e42`](https://github.com/alearcy/Clef/commit/b1d8e42) | H | LP |
| M08 | T04 | Healthy tracks continue when another worker fails | [`b1d8e42`](https://github.com/alearcy/Clef/commit/b1d8e42) | H | L |
| M09 | T04 | Save/reopen restores multitrack instrument sound | [`b1d8e42`](https://github.com/alearcy/Clef/commit/b1d8e42) | HG | L |
| M10 | T04 | Editor startup and a single Dock icon | [`b1d8e42`](https://github.com/alearcy/Clef/commit/b1d8e42) | G | V |
| M11 | T05 | Timeline layout and navigation | [`b1d8e42`](https://github.com/alearcy/Clef/commit/b1d8e42) | G | V |
| M12 | T05 | Both Stop modes | [`b1d8e42`](https://github.com/alearcy/Clef/commit/b1d8e42) | HG | — |
| M13 | T05 | Loop locators and loop playback | [`b1d8e42`](https://github.com/alearcy/Clef/commit/b1d8e42) | HG | — |
| M14 | T05 | Tempo and meter changes | [`b1d8e42`](https://github.com/alearcy/Clef/commit/b1d8e42) | HG | — |
| M15 | T05 | Audible count-in and live MIDI while stopped | [`b1d8e42`](https://github.com/alearcy/Clef/commit/b1d8e42) | HG | LP |
| M16 | T05 | Timeline settings survive save/reopen | [`b1d8e42`](https://github.com/alearcy/Clef/commit/b1d8e42) | HG | — |
| M17 | T06 | MIDI recording in Merge, Replace and New take | [`b1d8e42`](https://github.com/alearcy/Clef/commit/b1d8e42) | HG | P |
| M18 | T06 | Live notes and previous-pass overlay in all three modes | [`b1d8e42`](https://github.com/alearcy/Clef/commit/b1d8e42) | G | V |
| M19 | T08 | Undo/redo and edit-history workflow | [`b1d8e42`](https://github.com/alearcy/Clef/commit/b1d8e42) | HG | — |
| M20 | T09 | Arrangement split correction and editing workflow | [`b1d8e42`](https://github.com/alearcy/Clef/commit/b1d8e42) | HG | — |
| M21 | T25 | Loop-range release has no visual artifact | [`b1d8e42`](https://github.com/alearcy/Clef/commit/b1d8e42) | G | V |
| M22 | T25 | Unrelated buttons, including Stop, retain brightness | [`b1d8e42`](https://github.com/alearcy/Clef/commit/b1d8e42) | G | V |
| M23 | T25 | Pocket Strings editor opens/reopens without a black flash | [`b1d8e42`](https://github.com/alearcy/Clef/commit/b1d8e42) | G | V |
| M24 | T12 | VST3 and CLAP insert processing and bypass | [`cf909d1`](https://github.com/alearcy/Clef/commit/cf909d1) | HG | L |
| M25 | T12 | Pro-Q 4 native editor analyzer feedback | [`cf909d1`](https://github.com/alearcy/Clef/commit/cf909d1) | G | V |
| M26 | T12 | Unequal insert latency aligns through delayed Master | [`cf909d1`](https://github.com/alearcy/Clef/commit/cf909d1) | H | L |
| M27 | T12 | Insert sound and settings survive reopen | [`cf909d1`](https://github.com/alearcy/Clef/commit/cf909d1) | HG | L |
| M28 | T26 | MIDI take lanes, comp and Edit Take workflow | [`cf909d1`](https://github.com/alearcy/Clef/commit/cf909d1) | HG | — |
| M29 | T35 | All-offline template; bring tracks online one at a time | [`cf909d1`](https://github.com/alearcy/Clef/commit/cf909d1) | HG | L |
| M30 | T35 | Instrument bypass mutes while worker remains online | [`cf909d1`](https://github.com/alearcy/Clef/commit/cf909d1) | HG | L |
| M31 | T35 | Offline flags and preserved states survive reopen | [`cf909d1`](https://github.com/alearcy/Clef/commit/cf909d1) | HG | — |
| M32 | T35 | Stop has no click (later Stop contract preserves tails) | [`cf909d1`](https://github.com/alearcy/Clef/commit/cf909d1) | H | L |
| M33 | T37 | Fader drag survives Play and is one undo step | [`ca03e4d`](https://github.com/alearcy/Clef/commit/ca03e4d) | HG | — |
| M34 | T37 | View-only scroll/zoom persists without a quit prompt | [`ca03e4d`](https://github.com/alearcy/Clef/commit/ca03e4d) | HG | — |
| M35 | T37 | Latency restart preserves insert tails | [`ca03e4d`](https://github.com/alearcy/Clef/commit/ca03e4d) | H | L |
| M36 | T37 | Heavy insert shows Late and recovers after load falls | [`ca03e4d`](https://github.com/alearcy/Clef/commit/ca03e4d) | HG | L |
| M37 | T38 | First and second Play after opening are clean | [`9c7f431`](https://github.com/alearcy/Clef/commit/9c7f431) | H | L |
| M38 | T39 | Settings scope, captions and removal of Enable control | [`e4e9719`](https://github.com/alearcy/Clef/commit/e4e9719) | G | V |
| M39 | T39 | Audio starts on open; global Audient settings persist; fallback works | [`e4e9719`](https://github.com/alearcy/Clef/commit/e4e9719) | HG | LP |
| M40 | T15 | Mixer, Output menu and solo states | [`22dbe68`](https://github.com/alearcy/Clef/commit/22dbe68) | HG | — |
| M41 | T15 | Send bypass stops input while bus tail decays | [`22dbe68`](https://github.com/alearcy/Clef/commit/22dbe68) | HG | L |
| M42 | T15 | Pre/post sends, solo returns and bus PDC | [`22dbe68`](https://github.com/alearcy/Clef/commit/22dbe68) | H | L |
| M43 | T15 | Stop preserves instrument, track, bus and Master tails | [`22dbe68`](https://github.com/alearcy/Clef/commit/22dbe68) | H | L |
| M44 | T36 | Edit a stopped VST3 editor, save and reopen | [`22dbe68`](https://github.com/alearcy/Clef/commit/22dbe68) | HG | V |
| M45 | T36 | Send drag during another action | [`22dbe68`](https://github.com/alearcy/Clef/commit/22dbe68) | HG | — |
| M46 | T36 | Bus routing above 128-frame device buffer | [`22dbe68`](https://github.com/alearcy/Clef/commit/22dbe68) | H | LP |
| M47 | T36 | Bus Gain without inserts | [`22dbe68`](https://github.com/alearcy/Clef/commit/22dbe68) | H | L |
| M48 | T18 | Gallery, menu bar, palette, hues, shadows and snapshots | [`7d3e92e`](https://github.com/alearcy/Clef/commit/7d3e92e) | G | V |
| M49 | T18 | Debug primitive gallery page works | [`7d3e92e`](https://github.com/alearcy/Clef/commit/7d3e92e) | G | V |
| M50 | T40 | Wheel/trackpad navigation and pointer-anchored zoom on both surfaces | [`7d3e92e`](https://github.com/alearcy/Clef/commit/7d3e92e) | G | PV |
| M51 | T41 | New Tracks while scanning and searchable plugin lists | [`72c1f2e`](https://github.com/alearcy/Clef/commit/72c1f2e) | G | V |
| M52 | T14.1 | Monitoring without/with inserts and displayed latency | [`ca2e72b`](https://github.com/alearcy/Clef/commit/ca2e72b) | HG | LP |
| M53 | T14.2 | Audient loopback click recording alignment | [`ca2e72b`](https://github.com/alearcy/Clef/commit/ca2e72b) | H | LP |
| M54 | T14.3 | Punch range and two-bar count-in | [`ca2e72b`](https://github.com/alearcy/Clef/commit/ca2e72b) | HG | LP |
| M55 | T14.4 | Three loop passes and muted-underneath feedback | [`ca2e72b`](https://github.com/alearcy/Clef/commit/ca2e72b) | HG | L |
| M56 | T14.5 | Separate Audient input/Mac output, long-take drift | [`ca2e72b`](https://github.com/alearcy/Clef/commit/ca2e72b) | H | LP |
| M57 | T14.6 | WAV/AIFF/FLAC/MP3 import, editing and undo | [`ca2e72b`](https://github.com/alearcy/Clef/commit/ca2e72b) | HG | — |
| M58 | T14.7 | Missing media, relink inside Audio folder and rate conversion | [`c78a51c`](https://github.com/alearcy/Clef/commit/c78a51c) | HG | — |
| M59 | T14.8 | Forced quit during recording; Recover and waveforms | [`064c50f`](https://github.com/alearcy/Clef/commit/064c50f) | HG | — |
| M60 | T14 | Fit Width and scrolling to end of a four-minute audio part | [`5400ad2`](https://github.com/alearcy/Clef/commit/5400ad2) | G | V |
| M61 | T27.1 | New takes, comp/cut drag, 10/0 ms cuts and cut crossfade shape | [`19a3279`](https://github.com/alearcy/Clef/commit/19a3279) | HG | L |
| M62 | T27.2 | Grouped two-track takes follow comp; Unlink Takes | [`19a3279`](https://github.com/alearcy/Clef/commit/19a3279) | HG | LP |
| M63 | T27.3 | Slip, take gain, Solo Take, save/reopen | [`19a3279`](https://github.com/alearcy/Clef/commit/19a3279) | HG | L |
| M64 | T27.4 | Fade handles/shapes, overlaps, Remove Fades and Crossfade Selected | [`19a3279`](https://github.com/alearcy/Clef/commit/19a3279) | HG | L |
| M65 | T27.5 | Anti-click setting and undoable comp crossfade | [`19a3279`](https://github.com/alearcy/Clef/commit/19a3279) | HG | L |
| M66 | T27.6 | Flatten sounds unchanged; Take to New Track; Delete Take | [`19a3279`](https://github.com/alearcy/Clef/commit/19a3279) | HG | L |
| M67 | T27.7 | Loop New take and Replace over a part | [`19a3279`](https://github.com/alearcy/Clef/commit/19a3279) | HG | LP |
| M68 | T27 | Gain slider, lane validation/autosave, comp drag and live fade preview | [`e3d69b9`](https://github.com/alearcy/Clef/commit/e3d69b9) | HG | V |
| M69 | T27 | Minimum lane height contains Solo control | [`0dee745`](https://github.com/alearcy/Clef/commit/0dee745) | G | V |
| M70 | T50 | Tooltip, sweep-bar motion, rename field and record-mode menus (unverified) | [`67b66f2`](https://github.com/alearcy/Clef/commit/67b66f2) | G | V |
| M71 | P03 | Launch, open/save/reopen, transport and track selection | [`ff770ca`](https://github.com/alearcy/Clef/commit/ff770ca) | HG | — |
| M72 | P03 | Open original TestSynth editor from Track menu | [`4e7871c`](https://github.com/alearcy/Clef/commit/4e7871c) | G | V |

## Approval and Completion Gate

The interview and specification approval passed on 2026-11-29. T20 remains Todo;
P04 implements no harness code. P04 completes once the approved specification, inventory,
agreed counts and verification have green CI on the task revision. No new app build is
needed for this documentation-only task; T20 must deliver and identify its runnable build.
