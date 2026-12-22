# D106 — Audio recording to disk · evidence

[Specification](../Specs/D106-Audio-Recording.md)

## Implementation — 2026-11-14

- `Source/AudioRecordQueue.h`: the capture/writing split. A pool of blocks sized at each take's start for 6 s of the
  armed inputs, in blocks of the device's buffer size (about 2.3 MB per input at 48 kHz, whatever the buffer); two
  lock-free single-producer/single-consumer index FIFOs between the device thread and a writer thread; one stop
  reason per take (overflow, disk full, write failed), first cause wins, nothing queued after it.
- `cmake/TracktionMidiSafety.cmake` (D106 block): the generated `ComposerWaveInputDevice.cpp` hands Tracktion's
  recorded blocks to the queue, takes the file-writer lock with `try_lock`, queues the start silence without
  Tracktion's scratch buffer, preallocates the input buffer (2 × 8192), takes the context lock with
  `try_lock_shared` (a miss once a context is writing raises overflow) and turns the low-disk check into the stop
  reason. Every replacement is anchored. Clip creation, latency compensation and thumbnails stay Tracktion's.
- `Source/ProjectSessionRecording.cpp`: targets check, take preparation (WAV 24-bit, overlay merge mode, the
  package `Audio/` folder through `EngineBehaviour::getFileForNewAudioRecording`, names `<track> <n>.wav` with `/`
  `\` `:` turned into `-`), Stop placement (package reference, name, punch crop, loop pass, split and mute of
  covered pieces, D70 crossfades reconciled), the live preview from Tracktion's recording thumbnail, the stop notice
  and Mute Part. A device change stops the take only when the device, rate, buffer or active inputs differ from the
  take's start (Tracktion also broadcasts a change when a recording format is set).
- Arm: `composerRecordArm` as before; `armedTrackIdentity()` is now the armed MIDI track, `armedAudioTracks()` the
  audio ones. Record's command and button read "Record"; a MIDI-only take keeps its undo name "Record MIDI", any take
  with audio is "Record".
- Muted parts are ignored by D70's overlap and crossfade logic. Kit: `Icon::muted`, `Icon::layers`, and a NoticeBox
  with an empty secondary hides that button.
- Residual, pre-existing in Tracktion and not changed: the device callback takes `WaveInputDevice::instanceLock` and
  the instance's `consumerLock`, contended only while playback instances or the live-input graph are rebuilt, which
  a take does not do.

## Acceptance feedback — 2026-11-15

The composer's first app test reported four issues, fixed as localized changes:

1. Mono input metered on the left only: Tracktion builds the live-input node with the device's channel set; a
   mono device now feeds a stereo node (`cmake/TracktionMidiSafety.cmake`, `createLiveInputNodeForDevice`), whose
   process copies the last channel into the extra ones. Recording reads the device, not this node.
2. Arm took about a second to light: automatic low latency was on, so each arm reopened the device inside the
   click (the arm itself measured 0.1 ms). A first fix deferred the change by 40 ms; the button lit at once but
   the meters still froze. The composer chose to move automatic low latency to the take: `setTakeLowLatency()`
   from Record (before the take's buffers are sized) to Stop; arming never reopens the device. A failure
   reaches the status row (`onLowLatencyFailed`).
3. With punch on the live region grew from the record start: it is now clamped to the punch range.
4. Waveform artifacts while recording: the drawn file offset was recomputed every frame from the written length,
   which grows a disk block at a time, so the whole waveform jittered. Columns now read fixed file stretches from
   the part's start (`AudioRecordingPreview::fileStart`, from the transport; a loop pass is identified from the
   written length and the loop geometry), and unwritten columns stay empty.
5. The monitoring confirmation appeared on every enable: removed at the composer's request (D24 changed); the
   feedback warning stays in the command's description.

## Evidence — 2026-11-14

Debug macOS arm64, Tracktion 3.5.0 / JUCE 9.0.5 (`.dependencies/tracktion_engine`):

- `cmake --build build-tracktion-matched -j 8`, then `ctest --test-dir build-tracktion-matched -j 4`: **36/36 passed**,
  including the new `AudioRecording` test (`TransportTests --audio-recording`, `Tests/AudioRecordingChecks.h`, hosted
  software device, 4 in / 4 out, 48 kHz / 128). It covers: independent audio arms beside the exclusive MIDI arm, with
  undo; refusal of an armed track without input; arm refused during a take; two tracks in one pass (mono and stereo
  inputs), both with live previews; WAV 24-bit files in `Audio/` named after their tracks and referenced as imports;
  each file sample-exact against the injected ramp with no gap, and left/right kept apart; the part placed at the take
  start; undo/redo of a take, with its files kept; a second take over part of the first (split in three, the covered
  piece muted and exactly under the new part, Mute Part undoable, one undo restores the older part); punch crop; a loop
  take playing the second pass's file, the first pass kept; save and reopen; a stalled writer, where the take stops on
  overflow, the notice names the bar and the file holds 288 512 contiguous samples (6.0 s); a full disk with its own
  cause. **Allocations on the device thread: 0 while playing, 0 while recording.**
- Updated expectations: the command count (469 with Mute Part), the audio track's arm (TrackKinds), the part menus'
  rows, the Record button title.
- `TransportTests --recording` (native CoreMIDI, D15/D19/D66 MIDI recording) and `--takes`: PASS.
- Kit: `ComposerStyleTests UI/ComposerStyleKit <out>`: PASS (with the `muted` and `layers` glyphs).
- Not verified: the native GUI (arm on several audio tracks, the live waveform, the muted drawing and the notice in
  the running app, compared with the board), listening, a physical interface (recorded content and placement against
  the click, dropouts at 64/128 samples), a real disk that fills or fails, a device swap during a take, MIDI and audio
  recording together in one pass (needs CoreMIDI and the hosted device in the same test; the code path is shared), and
  a review of the real-time patch by a second model (done in the main agent only, as AGENTS asks).

## Gap in a take under engine overload (2026-12-23)

- Symptom: one `AudioRecording` failure in a parallel `ctest` run, "Everything up to the overflow, with no gap", first
  break at sample 179328. Not seen again in 36 repeated runs.
- Cause: `DeviceManager::audioDeviceIOCallbackInternal` skips the whole block when its load measure is above 98 %.
  Playback pauses for that block and the input is not read, so the take continued in time with the music but with a
  splice, and no notice. The original failure was not traced; this mechanism gives the same result.
- Reproduced by lowering the limit during a take: 48128 samples recorded instead of 50560, exactly the 2432 played
  under overload, 3 of 3 runs.
- Fix: `recording::takeActive` (set from `beginTake` to `endTake`) keeps the block from being skipped. Real-time
  renders use the same queue, so they are covered too. MIDI-only takes are not changed.
- After: 50560 contiguous samples, 4 of 4 runs; full local suite 113 tests, `LoadTemplate` skipped, the rest pass.
- Not done: a take on the EVO 16 with the processor overloaded.
