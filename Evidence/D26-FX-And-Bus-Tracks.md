# D26 — Dedicated FX and bus tracks · evidence

[Specification](../Specs/D26-FX-And-Bus-Tracks.md)

## Validation

Record automated tests, native GUI launch/gestures, listening and physical hardware separately. Implementation and validation have not started. Delegate focused DSP, latency/PDC, sample-accurate or critical real-time validation to the configured DSP specialist only when relevant.

## Implementation (2026-10-26)

- **Roles are Tracktion track state.** `Source/TrackRouting.h` defines `composerTrackRole` (`hybrid`, `fx`, `bus`); an absent value reads as hybrid, so older projects need no migration. `ProjectSession::insertChannel` writes the role and the name before insertion, so one undo removes a whole channel. `addTrack` keeps its command and now writes `hybrid` explicitly; `addFxTrack`/`addBusTrack` are separate commands with distinct default names (`FX 1`, `Bus 1`) and a rust `FX` / green `BUS` header badge.
- **FX returns** are ordinary Tracktion audio tracks that own an `AuxReturnPlugin` on the lowest free aux bus plus the default fader/pan/meter. `Edit::setAuxBusName` follows the channel name, including renames. **Buses** are ordinary audio tracks that receive explicit `TrackOutput::setOutputToTrack` routes. Neither role accepts clips, MIDI input, monitoring, record arming or an instrument; those guards live in the session (`addPart`, `movePart`, `pastePart`, `loadInstrument`, `toggleRecordArm`, `record`, `setMidiInput`, `setMonitoring`) and in the command `enabled()` predicates, so the model rejects the action even when a UI path is missed.
- **Sends** are `AuxSendPlugin`s. Level (`setGainDb`), enable (`setEnabled`) and destination bus are plugin state. Pre/post fader is *placement in the serial chain*: before or after the track's `VolumeAndPanPlugin`, moved with a ValueTree child move inside the undo transaction. FX returns cannot send into another return, which removes the only realistic aux feedback path; send levels validate −100…+24 dB.
- **Outputs** route to a bus or back to the master/default device. `setTrackOutput` rejects self routes, direct and indirect cycles by walking the destination chain, and re-resolves the destination explicitly (Tracktion caches the resolved track ID, so reselecting a previously unresolved bus needed `TrackOutput::updateOutput`). `trackOutputUnresolved` compares the saved `track N` destination with the resolved track, so a missing destination stays visibly unresolved on reopen and is reported by `pluginWarnings()` instead of being silently rewritten.
- **Deletion** of a bus or FX return that still receives routes fails with the incoming source names. `deleteTracks(targets, disconnectIncoming=true)` is the explicit path: it sets routed tracks back to the master output (or removes the aux sends) in the same undo transaction as the deletion. The arrangement offers this as a “Disconnect and delete?” confirmation; nothing reroutes silently.
- **Channel-strip primitives** for D25: `trackGainDb`/`setTrackGainDb`, `trackPan`/`setTrackPan`. Tracktion's volume/pan parameters are automatable values outside the edit undo history, so the shared setters record their own reversible `UndoableAction`, keeping one-undo semantics for musical changes. Meters stay Tracktion's own `LevelMeterPlugin` on every channel (already present by default) and are consumed by D25; no second meter state was added.
- **Effect inserts** are hosted external VST3/AU audio effects placed before the fader; `effects()`, `loadEffect`, `effectNames`, `showEffectEditor` and `removeEffect` share one slot enumeration. FX 1 on a hybrid track remains the instrument slot (hybrid tracks must load the instrument first).
- **Commands** (appended IDs, no renumbering): Add FX return, Add bus, Choose bus or master output, Edit track sends, Track audio effects. All appear in Actions/Commands search, accept user-assigned keystrokes, and their menus show live bindings. Send level, pre/post fader, enable/mute and removal are parameter choices inside the *Edit track sends* surface, matching the existing colour/output menu precedent.
- **Mono/stereo and solo semantics** are Tracktion-owned and documented rather than reimplemented: every channel is stereo, mono sources are upmixed by the default channel strip, a soloed bus makes its input tracks audible through `AudioTrack::isSolo(true)`/`isTrackAudible`, and sends follow `EngineBehaviour::shouldProcessAuxSendWhenTrackIsMuted` (default: still processed, so a muted source does not stop its send).

## Acceptance and evidence (2026-10-26)

### Automated

Debug macOS arm64, local Tracktion 3.5.0 / its JUCE 9.0.5 submodule:

```sh
cmake --build build-tracktion-matched --parallel 8
ctest --test-dir build-tracktion-matched --output-on-failure
```

`Tests/TrackRoutingChecks.h` (run inside ProjectSession) covers: role creation/read-back/labels and hybrid-only `canAcceptParts`; rejected parts/instrument/MIDI/record-arm on FX and bus; fader/pan roundtrip, validation and undo; send creation, level, enable, pre/post placement verified against the real plugin chain indices, missing-return rejection, FX-return-cannot-send rejection, undo; bus routing, `Bus: …` header name, direct/indirect/self cycle rejection, undo/redo; external-effect load/list/remove/undo on an FX return (injected fake VST3 instance); save/reopen of roles, routes, sends and pre-fader state with a clean document; a hand-edited project whose bus is missing (unresolved detection, visible header, `pluginWarnings`, explicit resolution); refused bus/FX deletion with named sources, explicit disconnect, and one undo restoring identity, route and sends; two sources sharing a bus and normal bus solo. `Tests/CommandChecks.h` registers the five new actions, verifies they have no default keystrokes, are discoverable in search, and that a user-assigned binding works.

Final full CTest: 4/4 passed (MidiEditing, ProjectSession, Transport, TracktionFeasibility). The app bundle also builds.

Rendered evidence: `--render-commands <dir>` writes `d26-channels.png`, showing the hybrid, `FX` and `BUS` headers at 980×420. These checks do not prove audible summing, send/return level accuracy, pre/post loudness changes or latency compensation.

### Native GUI

The rebuilt Debug app was launched with `open -n` and its process verified. The new menus, header badges, send/effect dialogs, `Disconnect and delete?` confirmation and keyboard-only navigation were not driven manually.

### Listening, latency/PDC and hardware

Not performed. No interface, external effect, instrument or listening environment was used, so dry/wet paths, pre/post audibility, mute/solo propagation by ear, PDC and real-time behaviour remain unverified.

### DSP specialist

The configured DSP specialist was not delegated: this session exposes no subagent/delegation tool, and no substitute model was used. Sample-accurate/loudness verification of the send/return graph therefore stays open.

## Follow-up 2026-10-26 — playback survives monitoring toggles

- **Symptom:** pressing a track's MIDI monitoring control during playback stopped the transport.
- **Cause:** `ProjectSession::setMonitoring` called `stop()` unconditionally, with a comment about committing a take, even though recording is already rejected earlier in that function.
- **Fix:** monitoring is now a pure live-route change: the guard still refuses while recording, and the transport keeps running while the forward/release happens.
- **Evidence:** `Tests/AudioRecoveryChecks.h` (Transport suite) drives the real `DeviceManager` with the hosted software audio device, plays, then enables and disables monitoring and re-renders: playback stays active through both toggles. Undo of a monitoring change still halts the transport, which is the pre-existing behaviour of every `undo()` and is unchanged. Listening and manual GUI use were not performed.

## User acceptance

2026-10-26: after trying the monitoring fix during playback, the user confirmed "funziona" and asked to close the task. This is manual acceptance of the follow-up fixes; listening, latency/PDC and formal gestures remain unrecorded.

## Follow-up 2026-10-26 — send level edits are live

`setSend` used to stop the transport for every change, which would halt playback on each tick of the send-level knob added in [D25](../Specs/D25-Track-Inspector.md). It now stops only for structural changes (creating a send or moving it across the fader) and treats level and enable edits as live parameter changes. `Tests/AudioRecoveryChecks.h` (Transport suite, real software audio device) covers playback continuing through a send level change and a send mute, then a pre-fader move being applied as a chain change.

## Changes during playback — 2027-01-01

- Composer: playback stops when a plugin is added to an insert or a send slot, and skips when another track is selected.
- Causes. New FX track, new send, removed insert and new rack called `stop()`. Selecting a track moved the automatic
  monitoring, which added and removed live inputs in the graph; the rebuilt graph started its delays from silence, and
  with a track 180 ms early that is a 180 ms gap on every other track. The project has offsets of -180, -180 and -100 ms.
- Measured with `TransportTests --live-changes report` (hosted silent device, 48 kHz, 128 and 256 frames, one track
  180 ms early). Before: 8640 samples wrong on selecting a track or adding an insert, transport stopped on the others.
  After: 0 samples wrong for selection, monitoring, inserts, sends, FX tracks and racks; 64 samples for an effect that
  declares 64 samples of latency. CTest `LiveChanges`.
- An empty rack is silent until it is cabled (D59), so adding one to a sounding track still mutes that track.
- Not measured: installed plugins, the physical interface and the cost of a rebuild in a large project.
- 2027-01-01, composer in the app: "funziona" for playback during track selection, inserts and sends.
