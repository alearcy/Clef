# D127 evidence

## 2026-12-16
- Mockup approved by Arcy in the project thread ("approvo mockup").
- Part 1 implemented. Local, build-release: `ctest -R "^(MergePlayback|MergeUI|BounceUI|ProjectSession|Assistant|TrackKinds)$"` passed.
- Snapshot `UI/Library/snapshots/merge-dialog.png` compared with board 1: matches.
- Not done: manual app run and listening.

## 2026-12-17
- Part 2 implemented (track inputs, Resample offline and online, In menu, dialog).
- Found while testing online resample: several track inputs are captured by parallel graph threads, and the D106
  record queue was single-producer (hang on Stop, later a false overflow). The queue is now a lock-free
  multi-producer ring; `AudioRecordingChecks` pushes from four threads. 20 of 20 runs of `--track-input` passed after
  the fix.
- Snapshots `resample-dialog.png` and `track-sources.png`: match boards 2 and 3, except that the exclusive choices
  are checkboxes (kit) where the board drew radio dots, and each menu click makes one change.
- Not done: manual app run, listening, a high-reasoning review of the queue change.
- Arcy asked in the project thread why Resample offered no Post/Pre, range or tail choice: the three fields of board 3
  became controls (Pre fader also offline). `resample-dialog.png` updated.
- CI run 50027718358: `TrackInput` failed on a JUCE assertion (Debug build). A track feeding an input can arrive
  mono; the recording device then kept the previous block on the second channel. Fixed in the Tracktion patch; the
  test now checks both channels. Passed locally in a Debug build configured as in CI.
- Arcy tried it in the app and asked for the merge ("fai merge tutto ok").
