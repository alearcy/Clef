# T36 — Audio, CPU, and Memory Audit Fixes

Status: Done — completed on 2026-11-21 (started 2026-11-20). See [Completion](../evidence/T36-audit-fixes.md#completion-2026-11-21).

## Goal

Fix every defect found by the 2026-11-20 code audit of the realtime engine, plugin hosting,
session, and UI. The user authorized fixing all findings in one task on 2026-11-20 and left the
implementation choices to the agent; each choice below is recorded as a decision.

## Scope and Acceptance Criteria

Each item lists the defect, the fix decision, and the required proof. "Automated" means a
focused unit or integration test; items without a feasible automated test record why.

### Engine (realtime path)

- **E1 — Bus sum repeats across blocks in one callback.** `Mix::fill` cleared the per-bus block
  accumulator once per device callback, so with callbacks longer than `BLOCK` (128) samples,
  samples at the same in-block offset added up (an impulse at frame 37 was heard at 37, 165, 293).
  Decision: clear each bus sample slot at the first write for its block offset in every block.
  Proof: automated, callback > `BLOCK` with a bus-routed impulse is heard exactly once.
- **E2 — Routing packet header set once per callback.** `RoutingInput::begin` ran only at the
  callback start, so later blocks in the same callback carried a stale `at`/epoch/transport.
  Decision: begin a routing packet at every block boundary inside the sample loop.
  Proof: automated, two blocks in one callback produce two packets with consecutive `at`.
- **E3 — Bus Gain (trim) ignored without inserts.** Bus trim was applied only by the routing
  worker. Decision: apply bus trim in the callback's direct bus path and in the dry fallback
  path; the routing worker keeps applying it on the processed path.
  Proof: automated, bus trim changes the bus level with no inserts.
- **E4 — Broker polling at realtime priority.** Track brokers, the live broker, and the routing
  broker slept 100 µs in a loop (~10k wakeups/s each). Decision: wait about half a block
  between queue checks when the queue is full or empty, and longer when the routing worker has
  no chains. The lead (≥ 4 blocks) absorbs the added wake-up delay.
  Proof: automated tests unchanged; wake interval recorded in code.
- **E5 — Routing worker priority.** The routing thread ran at normal priority while feeding the
  device. Decision: request audio priority as the track brokers do.
- **E6 — A clip edit retriggers notes on every track.** `set_arrangement` replaced every track's
  plan and bumped one global revision. Decision: reuse the previous `Arc<Plan>` for tracks whose
  clips and timeline map are unchanged; brokers replace their plan only when the `Arc` differs.
  Proof: automated, editing one track leaves other tracks' plan `Arc` identical.

### Plugin hosting

- **P1 — One late insert block quarantines a healthy plugin.** A process timeout marked the
  audio connection failed, closed the socket, and the session quarantined the plugin.
  Decision: a late reply yields the delay-aligned dry signal for that block; the connection
  stays open and the late reply is discarded when it arrives (request sequence numbers). Only a
  broken connection, an invalid reply, or a sustained stall (no reply for 1 s) is a failure.
  Proof: automated where the fixture allows; otherwise protocol-level tests.
  Implemented: `Request::Process` and `Reply` carry a `sequence` that the worker echoes.
  `AudioConnection` keeps the outstanding requests in order, buffers a partially received reply
  frame and unsent request bytes across calls, and validates every reply against the expected
  sequence. A discarded late reply still hands its restart request, latency, and plugin error to
  the next delivered reply. `process_effect` returns `Ok(None)` for a late block. At most two
  blocks may be outstanding; further blocks are skipped as dry without being sent. The
  connection fails on a broken socket, an invalid or out-of-sequence reply, or no reply to the
  oldest outstanding request within the stall limit (1 s realtime, 60 s offline). Instrument
  `AudioConnection::process` keeps its signature and already waits up to the stall limit, so an
  instrument block that is late but under 1 s is not a failure; it needs no late outcome.
- **P2 — Insert reconfigure blocks the routing worker for up to ~3 s.** Decision: bound the
  reconfigure on the processing thread to the existing 1 s lifecycle limits, and output dry
  while it runs; record residual blocking as a known limit if a full off-thread restart needs
  T16.
  Implemented off the processing thread: a reply that requests a restart or reports a new
  latency outputs dry and starts a short-lived helper thread that holds the effect's audio
  connection for Suspend, Stop, and Start (1 s limit each). The stage outputs its delay-aligned
  dry signal while the helper runs; when it publishes the new latency, `Processor::process`
  returns `true` so the caller performs the structural restart. A helper failure fails the
  effect as before. Known limits: `Effect::deactivate` and `Effect::capture` on the session thread
  wait for a running helper (at most about 3 s); instrument reconfiguration in the track and live
  brokers stays synchronous and is outside this item.
- **P3 — Capturing state from an active insert always fails.** `Effect::capture` called
  `worker.save()` which rejects while audio is attached. Decision: send `Save` over the control
  connection while the effect is stopped.
  Implemented: `ControlConnection::save` sends `Save` with the 10 s limit and enforces
  `MAX_STATE`; `Effect::capture` runs it inside `with_stopped`, so the stage is dry only while
  the plugin is briefly stopped.
- **P4 — VST3 editor edits overflow while the engine is stopped.** `performEdit` filled a queue
  drained only by `process`. Decision: drain pending edits into the component on the main
  thread when audio processing is not active, so edits are applied and saved and never
  overflow while stopped.
  Implemented in `native/vst3_bridge.cpp`: `performEdit` never fails for capacity. While the
  component is inactive, or while the audio queue is full or has a backlog, edits go to a
  main-thread backlog coalesced to the latest value per parameter; every backlog edit is newer
  than every queued edit, so order per parameter is kept. The main-thread poll moves the
  backlog into the audio queue while the component is active, and `activate` forwards it so the
  first blocks receive it. While inactive the audio thread never drains the queue, so the main
  thread merges leftovers into the backlog. Before `getState`, `save` applies the backlog with the
  SDK's validated parameter flush (setupProcessing, setActive(true), setProcessing(true), a
  zero-sample process with no audio buses, then setProcessing(false) and setActive(false)) on
  the main thread while no audio thread processes, and forwards output parameter changes to the
  controller. Restore clears the backlog. Only processor-to-editor feedback can still report an
  overflow, which cannot happen while stopped.
- **P5 — Control connection desynchronized after a timeout.** A timed-out control exchange
  left an unread reply. Decision: a control timeout terminates the worker (its state is then
  handled as an exited worker), so a stale reply can never be read as a later answer.
  Implemented: any I/O, timeout, or decode failure of a control exchange shuts down the control
  socket and kills the worker through a child handle shared by the instrument and its control
  connections (reaped under its lock, so no PID reuse). Waiting for another caller's exchange
  is not an exchange, so a lock-wait timeout returns an error without killing.
- **P6 — Deadline overshoot.** The poll timeout rounded up to whole milliseconds plus one.
  Decision: use sub-millisecond waits for audio exchanges.
  Implemented: the audio connection waits with `kevent` and a `timespec` timeout on macOS
  (`ppoll` on Linux) and re-checks its deadline after every wake. Control exchanges keep the
  millisecond poll.
- **P7 — UI waits up to 60 s on a hung worker.** Decision: keep long limits only for requests
  that legitimately take long (load, editor open, state restore) and shorten the rest; record
  the limits in the specification.
  Limits: worker startup 60 s, `Restore` 60 s, `Editor { open: true }` 60 s, `Save` 10 s (large
  plugin state), every other control request (`Start`, `Stop`, editor close, `Quit`, fixture
  controls) 5 s. Unchanged: insert lifecycle steps inside `with_stopped` 1 s each; audio stall
  limit 1 s realtime and 60 s offline.

### Session and UI

- **S1 — UI redraws ~33 times/s while idle.** Per-block counters in track diagnostics and the
  engine summary changed every poll. Decision: refresh volatile diagnostics at most once per
  second.
  Proof: automated, two polls inside one second with an unchanged project produce no update.
  Implementation: broker diagnostics and the engine summary are re-read when due; a newly
  attached track is shown at once and enabling audio resets the cache.
- **S2 — Send-level drag can lose its commit.** `PreviewLevel` waited for an acknowledgement
  and disabled the strip during the drag. Decision: send previews without acknowledgement,
  like fader previews.
  Implementation: a preview reaches only the published mix; the project, dirty state and
  history are unchanged. `SendEdit::CancelPreview` ends a cancelled drag. Any send edit,
  project change, history seek or stale epoch clears the preview. The UI shows its local drag
  value. A release always commits: while another action is in flight the commit waits and is
  sent when the session is idle. A release without a commit event, for example when the strip
  was disabled mid-drag, commits the last previewed level. Escape, focus loss or a dialog
  cancels the drag. The strip still disables while another action is in flight, so the visible
  design is unchanged.
- **S3 — Live recording rebuilds the whole preview each tick.** Decision: build the preview
  incrementally from new input only.
  Implementation: `clef_engine::recording::LivePreview` processes each captured packet once,
  using the same pass rules as `note_preview`. It rebuilds when input cannot be appended:
  after a re-sort, for a packet in a pass already left, or for one before the window. Each
  change still copies the visible marks of the current pass into the view.
- **S4 — Undo publishes to the engine before inserts reconcile.** Decision: reconcile first,
  publish only after success.
  Implementation: new timing is validated first, insert chains are reconciled, then timing and
  arrangement are published. If publishing fails, the previous timing and insert chains are
  restored (best effort).
- **S5 — Plugin paths are checked on every refresh and UI frame.** Decision: cache existence,
  re-check on the existing 2 s device rescan, and expose it in the view for the UI.
  Implementation: paths are checked once when first seen and re-checked every 2 s on the
  device-rescan cadence. Deviation: the re-check also runs while audio is off, unlike the
  device rescan, so missing plugins are still reported. `TrackView::missing` feeds the
  instrument slot; `InsertView::missing` uses the same cache.
- **S6 — File picker lists its folder every frame.** Decision: cache the listing per folder and
  refresh on navigation or explicit refresh.
  Implementation: navigating to a folder or reopening the picker reads the folder again.
  Reopening is the explicit refresh; no Refresh button was added, so the visible design is
  unchanged.
- **S7 — Instrument state copied per autosave and undo.** Decision: store instrument state as
  shared immutable bytes (`Arc<[u8]>`) like insert state, without changing the file format.
  Implementation: autosave snapshots, history entries and loads share the bytes. History
  memory accounting counts the shared length.
- **S8 — Arrangement scroll/zoom triggers full autosaves.** Decision: view-only changes do not
  mark the project dirty for autosave; they are still saved with the next real save.
  Implementation: `ArrangementView` (snap, scroll offset and zoom) updates the project
  without marking it dirty. It is written by the next Save or by an autosave caused by a real
  change, consistent with T07, which checkpoints dirty content. Consequence: closing after
  only view changes does not prompt, and those view changes are not kept. Take-lane view
  state keeps the T26 rule and still marks the project dirty.
- **S9 — Clip edits store whole tracks in history.** Decision: store only the clips that changed.
  Implementation: each track change stores the differing run of its clip list and the
  lengths of the unchanged prefix and suffix. Arrangement edits, comp edits and Record MIDI
  use this. Undo and redo check the list length and the stored run before applying.

## Open Questions

None. Behavior-affecting decisions above were delegated by the user on 2026-11-20.

## Evidence Archive

See [T36 history and verification](../evidence/T36-audit-fixes.md) for progress,
commands, results, failures and verification limits.
