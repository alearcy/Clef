# D38 — Latency compensation and low-latency monitoring

## Agreed workflow — 2026-10-28

Extends the existing Tracktion track-owned plugin chains, routing, master, inspector and command registry. JUCE and Tracktion own device configuration, graph processing and PDC; no new dependency.

- PDC stays enabled for instruments, inserts, sends, buses and master. Plugin-reported latency changes rebuild through Tracktion.
- The inspector shows local plugin-chain latency and the maximum actual PDC wait across the channel's output paths, in samples and milliseconds. No allocated graph means unavailable, never an estimated zero.
- Every loaded instrument/insert has a visible declared-latency readout, not a CPU-cost claim. No warning threshold and no automatic plugin suspension.
- A signed manual track offset (-1000..1000 ms) is saved on the Tracktion track and undoable: negative plays earlier relative to other channels, positive later. It changes playback timing, never note/clip positions. Reset is zero. The offset precedes inserts/sends so all channel paths inherit it. Physical MIDI round-trip calibration is not inferred.
- Audio settings choose manual activation or automatic activation while recording (Record to Stop; arming does not reopen the device — changed 2026-11-15 by D106 acceptance, as a device reopen stalls the UI for about a second), and a dedicated buffer from the current device's supported sizes. A shared assignable command toggles manual activation; in automatic mode the take owns activation. A direct settings control reports active state and actual buffer. Every new action is registered/searchable/remappable; value fields are reached through their registered settings/offset action.
- Low latency changes the device buffer only, never disables plugins or PDC. Use the smaller of the normal and requested buffers. Restore the normal buffer on exit. Settings belong to this computer; offsets belong to the document. Device changes must not restore an old device's buffer onto another device. Failures are reported, recording blocks device reconfiguration. Small buffers may underrun; plugin latency remains.
- UI follows UI/DESIGN.md: existing inspector and Audio settings, short flat controls, spacing rather than separator rules. GUI gestures/listening are performed by the user.

## Acceptance

1. Deterministic impulse and MIDI checks prove Tracktion PDC alignment with unequal latencies, bus/send paths and bypass, plus signed offset behavior across sample rates/block sizes.
2. Chain/plugin/PDC reporting handles graph absence, latency changes, sample-rate changes and disabled plugins without confusing intrinsic latency with CPU use.
3. Offset validation, undo/redo and save/reopen preserve music and identities.
4. Manual/automatic buffer transitions, supported-size validation, restoration and settings persistence have automated coverage; failures preserve recoverable state and plugin enablement.
5. Build and focused regression checks pass. GUI, listening, hardware and specialist validation are recorded separately; missing evidence leaves the task open.

## Live recording preview with large plugin latency — 2026-10-28

- User verification with VirtualExternal's latency compensation enabled showed a 196,204-sample / 4,087.58-ms local chain, zero additional PDC wait, delayed recording startup and notes displaced during capture that moved into place at Stop. The local chain latency is still present when the channel's additional PDC wait is zero. Startup fill remains the previously accepted native policy; lowering the device buffer does not remove plugin-declared latency.
- Cause: Tracktion queues live MIDI with processing-timeline timestamps. Its native `MidiInputDeviceInstanceBase::applyRecording` applies the input's manual adjustment and subtracts the playback graph latency before committing. `ProjectSession::updateRecordingPreview` converted the unadjusted timestamps directly to beats, putting previews ahead of the audible cursor and shortening held-note previews to their minimum duration.
- Fix: apply the same native input adjustment and graph-latency subtraction to preview timestamps in seconds before tempo conversion. Native capture/commit, musical model/history, PDC, device-buffer policy and startup fill are unchanged. No new user action or dependency.
- Regression: hosted native graph, 48 kHz / 128 frames, 196,204 samples of actual/reported master-plugin delay, Any MIDI input, 90 BPM and an eight-beat recording origin. A held note must grow behind the audible cursor; after release, its preview and native committed note must agree in absolute start and duration within 0.002 beat. The completed fixture fails against the original source (local start 7.192094 beats while cursor is at 9.464625 absolute beats; held duration pinned to 1/960 beat), and passes with the correction. The timestamp discrepancy is 6.131375 beats / 4.087583 seconds at this tempo. The fixture pumps the message loop after manually rendering callbacks so the transport position is current.
- Build: `rtk proxy cmake --build build-tracktion-matched --target ComposerDAWApp ProjectSessionTests TransportTests -j 4` — PASS, Debug. Application rebuilt, not restarted.
- Checks: `rtk proxy ctest --test-dir build-tracktion-matched -R '^(MidiEditing|ProjectSession|Transport|PlaybackStartup)$' --output-on-failure` — PASS, 4/4, 28.75 s (0.01 / 11.13 / 12.11 / 5.50 s). Existing ProjectSession Debug assertion diagnostics persist; this is not an assertion-free whole-project claim.
- Additional check: `rtk proxy build-tracktion-matched/TransportTests_artefacts/Debug/TransportTests --recording` — PASS, including native virtual-MIDI recording/monitoring/persistence, Any-input previews and the new large-PDC fixture. No GUI gestures, listening, VirtualExternal instance control or physical MIDI/audio latency measurements were performed. D38 stays in TODO pending user verification in the rebuilt application.

## Later decisions

Decisions taken during feedback. Where they differ from the text above, they win.

- Effect inserts load on a hybrid track without an instrument. The Play status reports the graph's PDC startup delay; Stop keeps the audible position.
- The latency fill at Play is retained: no anticipative prefill (2026-10-28).

- What is played on a MIDI track with a live input never waits for another channel's negative time offset (2027-01-01). Its parts
  wait before the instrument instead of its audio after it, so parts, recording positions and the start wait are
  unchanged. This holds for every MIDI track with a connected input, monitored or not, so turning its monitoring on or
  off moves nothing. Still subject to the wait: a monitored audio input, notes auditioned on a track without an input, a
  track with an Articulation Split, and latency declared by plugins. The PDC wait shown for a MIDI track with an input
  is the one its live notes meet.
- When the graph is rebuilt during playback with another latency, each balancing delay goes on with what it held
  (2027-01-01): a plugin that declares latency costs at most a gap as long as that latency, once, never a silence as
  long as the largest wait in the project.

## Evidence

[History and evidence](../Evidence/D38-Latency-Compensation.md).
