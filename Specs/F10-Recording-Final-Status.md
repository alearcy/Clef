# F10 — Report recording failures through Stop

Extends [D106](D106-Audio-Recording.md), [D76](D76-Audio-Takes.md) and [D108](D108-Session-Recovery.md). [Evidence](../Evidence/F10-Recording-Final-Status.md).

## Contract

An interrupted or incomplete recording must remain distinguishable from a clean take even if Stop wins the race with the UI poll. Cover manual Stop, transport stops, save, close, device loss and mixed audio/MIDI takes.

1. Trace AudioRecordQueue, ProjectSession::stop, finishAudioTake and checkAudioRecording. Stop capture, drain outstanding writes and observe final status before clearing track and writer state. Include failures that arrive during drain. Never drain, allocate or present UI in a callback.
2. Preserve the first failure for the take until reported exactly once. Keep the existing overflow, full disk and write failure distinctions. Identify device interruption and partial files. Use the actual valid extent per input. Do not promise data beyond the last verified frame. Preserve other inputs, MIDI, punch, loop passes, recovery and one undo transaction.
3. Ensure the next take cannot erase an outstanding failure or inherit its status. Check writer and thumbnail lifetime under concurrent Stop. Reuse the existing notice and its owning thread.

## Final status and delivery

Use the [D106 approved stopped notice](https://claude.ai/artifact/Fog4bUWpYRKwRA6v371uyw), board 3,
and the [notice box](../UI/Library/components/notice-box.md). Close and Quit present pending interruptions
before reviewing changes or releasing the document. Each session keeps its completed notices in order.
Only the UI thread consumes them. A new recording resets only the live queue.

Bound each input by successful contiguous writes and the complete frames present in the finalized WAV.
Report the placed range after punch and loop selection, before a comp can extend it with older audio.
The heading uses the last placed audio bar when available. Each input has its own frame count or an explicit
empty result. A MIDI row never infers note coverage from audio duration. Online resampling rolls back its
temporary tracks and reports through the existing resample result.

## Acceptance

Inject a failing writer before the poll and during drain. Run Stop first, poll first and repeated Stop. Verify one notice, exact contiguous samples, no false success, no duplicate clips and a clean following take. Test two inputs with unequal failure points, disk full, overflow and disconnect. Run AudioRecording, TrackInput, AudioTakes and SessionRecovery. Review concurrency and repeat on the EVO 16 before claiming physical acceptance.
