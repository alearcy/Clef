# T53 — Recording Several MIDI Tracks at Once

- **Status** — Done — completed 2026-12-09. Interview held on 2026-12-04; specification,
  engine design and reorganization map approved by the user on 2026-12-04 ("approvo").
  Implemented 2026-12-05 on main, ported with T52 onto the T20 branch; the user passed the
  twelve manual GUI checks on 2026-12-09 and CI is green on `60bc1df` ([PR #16](https://github.com/alearcy/Clef/pull/16)).
- **Evidence** — [T53 history and verification](../evidence/T53-multi-track-midi-recording.md).
- **Priority** — To agree with the user.
- **Task** — [T53](../../TASKS.md)
- **Extends** — [T06](T06-midi-recording.md) ("Arm one instrument track at a time").
- **Related** — [T52](T52-one-record-pass-one-undo-step.md): one pass, one undo step;
  [T14](T14-audio-recording.md): one pass on several armed audio tracks;
  [T26](T26-midi-comping.md): per-track record mode; [T20](T20-regression-harness.md).

## Problem

The user records several MIDI tracks at the same time, for example with two controllers, or
with an electronic drum kit and a keyboard. T06 allows one armed instrument track at a time.
Live MIDI from the one project MIDI input follows that armed track, or the selected track when
none is armed. Audio recording (T14) already records every armed audio track in one pass.

Baseline from the source (revision `5351562`):

- `AudioSettings.midi` holds one MIDI input device. `Engine::start` opens one CoreMIDI
  connection, and `MidiRouter` (`engine/src/multitrack/midi_input.rs`) routes it to one track,
  `Clock::selected`, and captures it for one track, `Clock::capture_target`.
- `Snapshot::armed` is `Option<u64>`; `Session::live_target` is the armed track or the selected
  one. The session holds one `Capture` with one `target`. `RecordPass::midi` holds one
  `ClipChange`.
- `engine/src/multitrack.rs` has 2,455 lines, close to the 2,500-line limit of AGENTS.md.

## Decisions (interview on 2026-12-04)

1. **Input per track.** Each instrument track chooses a MIDI input, which is one enabled
   device or *All inputs*, and a channel, which is 1–16 or *All channels*.
2. **Enabled inputs in Settings.** The MIDI input setting becomes a list of enabled devices
   (multiple selection). It stays where it is today: the global audio preferences, or the
   project override (T39). Tracks choose among the enabled devices.
3. **Live play-through.** Every armed instrument track plays its own input. When no
   instrument track is armed, live MIDI goes to the selected track, as today. The selected
   track also applies its own input and channel filter.
4. **One shared pass, as T14.** One Record starts one pass for every armed track, MIDI and
   audio: one count-in and one loop. Each MIDI track uses its effective record mode, which is
   the track override (T26) or the project mode. No MIDI punch. The pass is one undo step (T52).
5. **Defaults.** A new instrument track, and every track of an existing project, opens on
   *All inputs* and *All channels*, so existing projects behave as today. With several tracks
   armed on these defaults, every track receives the same notes and they play as layers. The
   single MIDI input saved today becomes the only enabled input of the list.
6. **Failures stop the whole pass.** When an armed instrument fails, a MIDI input device is
   lost, or a capture overflows, the pass stops for every track, as in T06 and T14. The
   reliable material of every track is kept as one undo step and the cause is shown.

## Requirements

### Inputs and routing

- R1. **Enabled inputs.** Settings › MIDI input lets the user enable several MIDI input
  devices, at most 8. Audio start opens a connection for each enabled device that is present.
  A missing enabled device is reported in the start notice, and the other inputs open.
- R2. **Track input.** Each instrument track stores a MIDI input route, made of a device and a
  channel. The device is a saved device ID or *All inputs*, and the channel is 1–16 or
  *All channels*. A track whose device is enabled but not present, or not enabled, receives
  nothing, and its header and inspector show it as unavailable, as T14 R13 does for audio.
- R3. **Listening tracks.** A message from input *d* on channel *c* reaches every listening
  track whose route accepts *d* and *c*. The listening tracks are the armed instrument tracks.
  When none is armed, the listening track is the selected instrument track.
- R4. **Note ownership.** A Note Off reaches the tracks that received its Note On, per input,
  channel and key, even if the routes or the arm state changed in between. This extends the
  ownership rule of `belongs_to_selection`. Controller state (sustain, modulation, pitch bend)
  is tracked per input and channel. A track's capture baseline comes from the inputs and
  channel its route accepts.

### Arming and the pass

- R5. **Arm.** Instrument tracks arm independently, any number at once, like audio tracks.
  The command `Arm` toggles one track and no longer disarms the previous MIDI arm. Arming
  still requires an instrument, and loads it when needed. Projects still open disarmed.
- R6. **Record.** Record captures every armed instrument track in the same pass as the armed
  audio tracks. Each track's effective mode applies to its own material. Merge plays the
  track's existing material during the pass; Replace and New take suppress it in the capture
  range, per track (T06).
- R7. **One step.** The pass commits one history entry (T52): `Record MIDI` when only MIDI
  tracks kept material, `Record Audio` when only audio, `Record` for both. One Undo restores
  every track; one Redo restores the whole pass.
- R8. **Failure.** R6 of the Decisions applies. A track that kept nothing contributes nothing
  to the step; when no track kept anything, no step is added (T52 R4).
- R9. **Guards.** During a pass, the guards T06 gives the armed track apply to every armed
  track: no disarm, instrument change, removal or restart.

### Persistence and Settings

- R10. **Format.** The project format moves to version 10. Each instrument track saves its
  MIDI input route; the audio settings save the list of enabled MIDI inputs. Version 9
  projects and earlier, and older global preferences, open with *All inputs* / *All channels*
  on every track and their single saved input, if any, as the list.
- R11. **History.** Changing a track's input route is an undoable project change, like the
  audio input of T14. Changing the enabled inputs is an audio setting: it restarts audio, as
  every Apply does, and is not in the history.

### Realtime

- R12. The CoreMIDI callbacks and the router keep the T06 contract: no allocation, no I/O, no
  formatting, and bounded work per message, at most one queue push per listening track plus
  one capture push per armed track. The audio device callback is unchanged by T53 except for
  reading per-track listening state.

### UI

- R13. Settings › MIDI input: the menu button becomes a list of the present devices with a
  [checkbox](../UI/components/checkbox.md) each, and a caption: "Tracks choose among the
  enabled inputs. Applying restarts audio." A device that is enabled but absent keeps its row,
  marked "Unavailable", so it can be disabled.
- R14. Track header and inspector: the `In: MIDI <input>` route slot and the
  **MIDI Input…** command of the context menu show and change the route. Both are drawn in
  [track header](../UI/views/track-header.md) but not yet implemented in egui. Labels: "All inputs · All
  channels", "<device> · Ch 10", "<device> · Unavailable". The menu lists *All inputs*, the
  enabled devices, a separator and the channels.
- R15. The MIDI arm column behaves like the audio arm column of D106: any number at once. The
  sentence "a MIDI arm still replaces only the previous MIDI arm" is removed from the UI docs.
- R16. Every new command has an accessible name, a tooltip and shared command dispatch.

## Engine design (approved 2026-12-04)

- **One router for all inputs.** The CoreMIDI connections share one `MidiRouter`, so the
  per-track queues and the capture ring keep a single producer each. Each connection tags its
  messages with its input index, from 0 to 7. The connections share the router through a
  `Mutex` that only MIDI input threads take. The audio device callback and the manual driver's
  fill never take it. CoreMIDI delivers input on its own threads, so contention between two
  devices is the only wait. It is bounded by one routed message.
- **Per-track route state** in `TrackStats`: `listening`, `input` (an index or *All*) and
  `channel` (a channel or *All*), stored as atomics and published by the session. This
  replaces `Clock::selected`. The armed set replaces `Clock::capture_target`. `Captured` gains
  the track ID, and the session splits the drained ring per track.
- **Note owners** become a `[8][16 * 128]` table of per-track bit sets or owner lists,
  bounded by `MAX_TRACKS`. The exact layout is an implementation decision recorded here.
- **The capture ring** stays one ring. Its capacity scales with the number of armed tracks, up
  to a fixed limit, so a pass on several tracks does not overflow sooner than T06 does.

## Reorganization first (approved 2026-12-04)

`engine/src/multitrack.rs` would exceed 2,500 lines. Before any T53 code, a reorganization-only
commit moves, without changing behavior or public interfaces:

| New module | Content moved from `multitrack.rs` | Lines (approx.) |
| --- | --- | --- |
| `multitrack/clock.rs` | `TrackStats`, `Clock` and their `impl` blocks | 44–330 |
| `multitrack/routing.rs` | `RoutingPacket`, `RoutingInput`, `BusWorker`, `RoutingBroker` and its `Drop` | 352–697 |

Test paths do not change. The engine `AGENTS.md` module map is updated in the same commit.

## Verification

- **Unit tests** cover:
  - routing (R3), with several armed tracks on distinct inputs and channels, *All*
    routes, the selected fallback and an unavailable device;
  - note ownership across a route or arm change (R4);
  - per-track capture splitting and per-track modes in one pass (R6), and one step (R7);
  - a failure on one track (R8);
  - version 9 projects and older preferences (R10).
- **Callback proof.** `callback_proof.rs` adds a proof that routing one message to several
  armed tracks does not allocate. The router has no such proof today.
- **T20.** The manual driver's scheduled MIDI gains an input index. A new `multi-midi` scenario
  records two tracks from two synthetic inputs in one pass. It asserts each track's
  captured notes, one `Record MIDI` step, Undo and Redo, and a whole-session reference render.
  The existing references are unchanged.
- **Default gates.** Default `cargo test`, Clippy, fmt and the T20 scenarios pass in CI.
- **Manual checks.**
  - GUI evidence of the Settings list and the track route at 1024 and 760 points. The gallery
    stage `t53` renders them; the `In: MIDI <input>` header slot of large rows is still not
    drawn in egui, so the route shows on the header detail line, in the inspector's MIDI INPUT
    section and in the MIDI Input… window.
  - A physical check with two MIDI devices, or one device on two channels: two tracks
    recorded in one pass, each with its own notes.

## Open questions

None at this time.
