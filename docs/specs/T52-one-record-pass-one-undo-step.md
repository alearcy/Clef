# T52 — One Record Pass, One Undo Step

- **Status** — Done — completed 2026-12-04. Specification approved by the user on 2026-12-04
  ("approvo"), after the interview the same day. CI green on the task revision `5d1175c`
  ([PR #10](https://github.com/alearcy/Clef/pull/10)); no manual checks are required.
- **Evidence** — [T52 history and verification](../evidence/T52-one-record-pass-one-undo-step.md).
- **Priority** — To agree with the user.
- **Task** — [T52](../../TASKS.md)
- **Found by** — [T20](T20-regression-harness.md) M4, `comping` scenario (see the M4
  decisions and the [T20 evidence](../evidence/T20-regression-harness.md)).
- **Related** — [T06](T06-midi-recording.md), [T14](T14-audio-recording.md),
  [T27](T27-audio-comping.md) R6, [T53](T53-multi-track-midi-recording.md).

## Problem

A record pass is what happens from Record to Stop. When MIDI and audio record in the same pass,
Stop commits two history entries, `Record MIDI` and `Record Audio`. They are committed
independently, and their order is not guaranteed. One Undo removes only half of the pass.
T27 R6 already requires one undo step for the whole pass, audio and MIDI.

Baseline from the source (revision `36bf8bc`):

- The MIDI capture is assembled at Stop and committed by `finish_recording`
  (`coordinator/recording.rs`) as `Record MIDI`.
- The audio take is committed when its writer finishes, by `commit_take` (`audio_take.rs`),
  as `Record Audio`. A pass on several audio tracks is already one `Record Audio` step.
- `finish_recording` clears `view.recording` unconditionally. In a mixed pass the edit history
  therefore becomes available between the MIDI commit and the audio commit;
  `history_available` only requires `!view.recording` and a stopped transport.

## Decisions (interview on 2026-12-04)

1. **Principle.** One record pass is one undo step, whatever the number and kind of tracks
   recorded. The user confirmed this is how other DAWs behave and how a take is thought of.
2. **Name by content.** A pass of audio only stays `Record Audio`, of MIDI only `Record MIDI`.
   A pass with both is `Record`. T27 R6's name `Record` applies to the mixed case.
3. **Partial failure.** If the audio stops on an error (T14 R23: write error, full disk,
   device loss) while MIDI is fine, the one step holds the audio written up to the error and
   all the MIDI. The T14 failure notice is unchanged.
4. **Timing.** Neither part of a mixed pass enters the history until both are complete. They
   are then committed together. Until then, the edit history stays unavailable, as it is
   while the audio of an audio-only pass is finishing.

## Requirements

- R1. A mixed pass commits exactly one history entry, `Record`. It holds the MIDI and the
  audio of the pass: notes and controllers, take lanes, new parts and takes, joins, comp and
  groups. One Undo restores the state before Record, and one Redo restores the whole pass.
- R2. Audio-only and MIDI-only passes keep their current single steps and names.
- R3. The edit history stays unavailable from Record until the whole pass is committed:
  `view.recording`, or an equivalent condition, does not clear until both the MIDI capture
  and the audio take are done.
- R4. When either part ends in failure, the one step holds what was kept (R1 and decision 3).
  When a part kept nothing, the step holds the other part under the name of that part's kind.
  When neither kept anything, no step is added.
- R5. Recovery is unchanged: R8 `Recover Recording` remains its own step.

## Acceptance criteria

- A unit test in `clef-session` commits a mixed pass and asserts one `Record` entry. Undo must
  restore the previous MIDI and audio state, and Redo must restore both.
- A unit test covers the window between the MIDI capture and the audio commit: the history is
  unavailable, and no entry is added yet.
- A unit test covers an audio failure in a mixed pass (R4).
- T20 `comping` asserts one `Record` step for its mixed pass, replacing the labels it records
  without asserting today. `midi-recording` and `audio-recording` still assert their single
  steps. Every T20 reference stays unchanged, since only the history changes.
- Default `cargo test`, Clippy, fmt and the T20 scenarios pass in CI.

## Implementation decisions (2026-12-04)

- The pass is one `Edit::Record` holding the MIDI and audio steps. The step of the part that
  finishes first is held, whichever part it is, and committed with the other one.
  `view.recording` clears only at that commit.
- A device stop while the take is still being written also keeps `view.recording` until the
  take is committed. This applies to an audio-only pass too: R3 extends to it, and its step
  is unchanged.

## Open questions

None at this time.
