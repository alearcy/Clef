# T53 — Recording Several MIDI Tracks at Once

- **Status** — Todo — draft created on 2026-12-04 at the user's request. Interview pending.
- **Priority** — To agree with the user.
- **Task** — [T53](../../TASKS.md)
- **Extends** — [T06](T06-midi-recording.md) ("Arm one instrument track at a time").
- **Related** — [T52](T52-one-record-pass-one-undo-step.md): one pass, one undo step.

## Problem

The user records several MIDI tracks at the same time, for example with two controllers, or
with an electronic drum kit and a keyboard. T06 allows one armed instrument track at a time.
Live MIDI from the project MIDI input follows that armed track, or the selected track when
none is armed. Audio recording (T14) already records every armed audio track in one pass.

## Scope (draft)

- Arm several instrument tracks and record them in one pass, with one undo step (T52).
- Decide how each armed track gets its MIDI: from which input and on which channel.

## Open questions

1. Routing: does each armed track get its own MIDI input (device) or a channel filter? Or
   does every armed track receive the same input, like stacked layers?
2. With several MIDI tracks armed, what happens to live play-through on tracks that are not
   armed? Today live MIDI follows the selected track.
3. Recording modes (Merge, Replace, New take), count-in, punch and loop: do they apply per
   pass to every armed track, as in T14?
4. Does the project MIDI input setting become a per-track setting, and what do existing
   projects open with?
5. Which T20 scenario evidence is required: synthetic MIDI on several inputs needs the
   manual driver to target an input as well as a frame.
