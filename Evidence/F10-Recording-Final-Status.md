# F10 — Recording failure reproduction

[Specification](../Specs/F10-Recording-Final-Status.md)

On 6b307a8 (2026-12-17) a hosted recording wrote 0.3 s normally. After drain, a writer returning false received 0.1 s of input. The queue reported writeFailed while recording was still active. Calling stop before checkAudioRecording returned no notice. This was an injected error, not a physical disk failure.

## Implementation and concurrency review, 2026-12-18

- Before editing ProjectSession.h, moved its remaining public data types to the existing ProjectSessionTypes header. The inherited names and their members are unchanged.
- Tracktion prepares all inputs to stop before applying recordings. The generated wave context detaches the writer under its existing lock, retaining the writer, thumbnail and per-input state while the message thread drains. Only the consumer modifies the frame counter and failure flag. The ring publishes each slot with release/acquire ordering. The consumer publishes its completed ticket after the write and thumbnail access. The message thread observes that ticket before closing and checking the WAV. The audio path only passes an extra pointer. A failed append retires subsequent tickets for that input without writing across the hole.
- The low-space job raises the atomic first reason directly. A pending async UI callback could previously disappear with the context. Device list rebuilding takes the normal joint MIDI/audio stop path before clearNodes can discard an active wave recording. The audio device start callback already defers this rebuild to the message thread.
- Stop reads final status after Tracktion returns. Each ProjectSession retains value-only notices independently of queue reset, recovery placement and current track references. The notice describes fresh material before comp joins. Close and Quit resume after acknowledgement. No dependency checkout was edited.
- Additional reproduction found that Tracktion's normal short-take rejection discarded a valid prefix under 10 ms in an interrupted first loop pass. Interrupted takes now bypass that rejection and the half-second minimum. Loop selection checks complete frames instead of a 10 ms tolerance.

## Physical check, 2026-12-18

With the composer's permission, ran `rtk proxy build-release/TransportTests_artefacts/RelWithDebInfo/TransportTests --evo16-recording-stop` on Audient EVO16, Core Audio, 48 kHz, 512 frames, inputs 1 and 2 as separate mono tracks, monitoring off. The test reported these closed WAV extents per input.

| Pass | Input 1 | Input 2 | Notices after repeated Stop |
| --- | ---: | ---: | ---: |
| Injected write failure before Stop | 20,317 | 20,317 | 1 |
| Injected write failure during drain | 18,781 | 18,781 | 1 |
| Next clean take | 19,293 | 19,293 | 0 |

The test checked the two interrupted rows against the actual files and removed its temporary session. This run preceded the very short loop correction, which does not apply to these passes. No physical unplug, disk exhaustion, listening or loopback timing test was performed.

## Local verification, 2026-12-18

- `rtk proxy cmake --build build-release --target TransportTests ProjectSessionTests ClefApp --parallel 6` passed in RelWithDebInfo. Existing deprecation and ggml/pffft deployment target warnings remain.
- `rtk proxy ctest --test-dir build-release -R '^(AudioRecording|TrackInput|AudioTakes|SessionRecovery)$' --output-on-failure -j1` passed 4/4 in 29.68 s with macOS services. AudioRecording covered Stop before polling, repeated Stop, polling first, a pending notice across Record, native Stop with zero valid frames, short loop interruption, two different failing append positions during drain, mixed audio/MIDI and undo, save, device list teardown and hosted disconnect. The MIDI fixture uses the device's clock to avoid applying its time offset twice. The injected overflow file held 288,512 contiguous frames. The allocation probe counted zero allocations on the driving thread during both playback and capture.
- `rtk proxy ctest --test-dir build-release -R '^(SessionRecoveryUI|SessionRecoveryStorage|ProjectTabs|AudioTakesUI)$' --output-on-failure -j1` passed 4/4 in 14.86 s. ProjectTabs injected completed notices into the real component and exercised Close, Return, Quit and Escape. Compared the [component capture](../UI/Library/snapshots/recording-stopped.png) with the [notice box](../UI/Library/components/notice-box.md) and its existing reference. Both partial lengths fit the Kept column. This was an automated component check. No manual app gestures were tested.
- `rtk git diff --check` passed. CI and merge remain open.
