# T06 — History and Verification

Historical record from [T06-midi-recording.md](../specs/T06-midi-recording.md), archived by P02 on 2026-11-29.
Read the specification for current requirements, decisions and status; earlier checkpoints may be superseded.

## Implementation

The project stores MIDI as an optional v2 metadata extension. Track IDs own sorted clips,
and stable take IDs own each section's events. Edits validate the candidate before it replaces
the arrangement. Interrupted capture adds separate takes and preserves existing active
material. Capture is bounded to 16,384 incoming messages per recording, with a separate bound
on generated loop material. Placement and the project format also enforce independent limits.

The transport publishes an absolute presentation start and its musical projection without
allocating on the audio callback. The start allows the existing worker lead and compensation
to deliver clip events at the same presentation samples as the click. Capture correlates the
incoming arrival with the device anchor and output latency. Brokers schedule and release MIDI
for their own instruments. A new playback generation invalidates stale buffered audio after
transport discontinuities. Capture assembly and plan construction run off the callback.

## Verification — 2026-11-19

- Deterministic tests cover both sample rates, tempo transitions, ordered note/controller
  capture, compensated sample positions, clipped held notes, sustain chase, loop wrap,
  stale packet rejection, allocation-free callback transitions, all three recording modes,
  interrupted take placement, persistence, and legacy defaults.
- The native T06 test uses the configured CoreAudio stereo output, an owned virtual CoreMIDI
  source, and the rebuilt TestSynth VST3. It verifies arm routing independently of selection,
  cancelling count-in, capture, disarm routing, Save/Open, lazy loading, scheduled clip
  events, and nonzero audio output from the reopened track. Removing the owned input
  during Replace stops audio and retains the interrupted performance as an inactive take
  while preserving the original active events.
- Locked check, build, format, Clippy and tests passed. The default suite ran 74 tests
  and skipped 10 explicitly selected native cases. The T06 native case and four T02/T03
  TestSynth regression cases passed when selected explicitly.
- The egui test checks control and clip labels, bounds, and focus and activation actions
  at 760 and 1024 points for stopped, count-in, and recording states. The initial
  automated validation used virtual MIDI. The user subsequently confirmed that the
  delivered recording behavior worked in their setup.

### Note preview verification

- The session builds note previews from the capture's note pairing and loop projection.
  Preview data is transient. The egui painter uses the audible position to extend held
  marks and renders committed active notes from the project.
- The locked suite passed 77 tests. Focused tests cover immediate Note On, closing on
  Note Off, wrap with a quiet or controller-only pass, growth over the previous pass
  at the same pitch, and clipping and take selection on committed parts.
- The native CoreMIDI/TestSynth test passed with two loop passes. It observed the first
  pass in the background while the second note was held and released, then verified
  both takes on disk and playback after reopening.
- Check, build, format, Clippy, and bundle binary comparison passed.

The user accepted live note feedback and the New take overlay, and requested the same overlay
in Merge and Replace. The three modes share the preview path. The native CoreMIDI/TestSynth
regression passed and observed the previous pass after wrap in all three modes.

## Completion — 2026-11-19

The user accepted the delivered workflow and requested closure after receiving the
updated build with the previous-pass overlay in Merge, Replace, and New take. T06 was
removed from the open task index.
