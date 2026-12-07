# T52 — History and Verification

Record of [T52-one-record-pass-one-undo-step.md](../specs/T52-one-record-pass-one-undo-step.md).
Read the specification for current requirements, decisions and status.

## Implementation — 2026-12-04

Branch `t52-record-pass-undo`, from `t20-m4-recording` (T20 M4, PR #9), because the
`comping` scenario that found the defect is part of M4.

- `edit_history.rs`: `Edit::Record(Vec<Edit>)`, labelled `Record`, applies its parts in order
  and undoes them in reverse; its size is the sum of its parts. `RecordPass` holds the MIDI
  step (`ClipChange`) and the audio step (`Edit::Audio`) of the running pass. `take()` names
  the step by content: both parts give `Record`, one part keeps `Record MIDI` or
  `Record Audio`, and no part gives no step.
- `coordinator/history.rs`: `commit_record_pass` commits the held step only when neither the
  MIDI capture (`Session::recording`) nor the audio take (`Session::audio_recording`) runs.
  It then clears `view.recording`, so the history becomes available only after the whole
  pass is committed (R3).
- `coordinator/recording.rs`: `finish_recording` holds the MIDI step rather than recording
  it. It keeps `view.recording` while an audio take runs and commits the pass even when
  assembling the MIDI fails, so a held audio step is never left behind. The 64 MiB message
  is unchanged.
- `audio_take.rs`: `commit_take` holds the `Record Audio` step. The new `finish_audio_take`
  commits the pass after placing the take, also when placing failed. The T14 stopped-take
  notice is unchanged (R4, decision 3).
- `coordinator/transport.rs`: `stop` keeps `view.recording` while an audio take is still
  finishing, instead of clearing it. Before T52 the history became available after a device
  stop while the take was still being written.
- `coordinator/project.rs`: installing a project clears the held pass with the history.
- Recovery (`Recover Recording`, R5) records its own step and is not changed.

## Verification — 2026-12-04 (local, macOS)

Automated, at the working tree on `t52-record-pass-undo`:

- `cargo fmt --all --check`: clean.
- `cargo clippy --all-targets --locked -- -D warnings`: no issues.
- `cargo test --locked`: 409 passed, 36 ignored, in 18 suites. The new tests are in
  `crates/session/src/tests/record_pass.rs`:
  - `a_mixed_record_pass_is_one_record_step_undone_and_redone_whole`: the audio finishes
    while the MIDI capture still runs. No entry is added and the history is unavailable.
    Once the MIDI finishes, there is one `Record` entry. Undo restores the previous clips
    and audio parts; Redo restores both.
  - `single_kind_passes_keep_their_names` (R2).
  - `a_failed_part_of_a_mixed_pass_keeps_what_it_wrote_in_the_one_step` (R4). A take stopped
    by a full disk is one `Record` step with the written audio and the MIDI, and the T14
    notice is shown. A take that wrote nothing gives `Record MIDI`, no MIDI gives
    `Record Audio`, and neither part gives no step while the recording still ends.
  - `the_history_waits_for_the_audio_take_of_a_mixed_pass`: a real audio take from a test
    instance's manual driver and synthetic input. After Stop, the MIDI half finishes while
    the take writer has not been committed. The history is unavailable, `SeekHistory` is
    refused, and no entry is added. After the take commits there is one `Record` step, and
    Undo and Redo remove and restore both halves. It passed 20 of 20 repeated runs.
  - The MIDI half in these tests is placed the way `finish_recording` places it. A real MIDI
    capture needs a loaded instrument, so it is covered by the T20 `comping` scenario.
- T20 scenarios (`target/debug/clef-regress run`, every scenario and variant): PASSED in
  175.4 s. `comping` now asserts one `Record` step after its mixed pass. Undo returns the
  project content to its state before the pass, and Redo returns the recorded content. Its
  report's history shows `… Edit Loop Range, Record, Mute …` for both partitions.
  `midi-recording` and `audio-recording` still assert `Record MIDI` and `Record Audio`. Every
  reference matched unchanged. Reports:
  [run](reports/T52/local-t20-run.json) and
  [comping](reports/T52/local-comping-scenario.json).

The specification asks for no GUI, listening or hardware checks.

## CI — 2026-12-04

Task revision `5d1175c` (`feat(T52): commit a mixed record pass as one Record step`),
[PR #10](https://github.com/alearcy/Clef/pull/10) into `t20-m4-recording`:
[run 47342020458](https://github.com/alearcy/Clef/actions/runs/47342020458) succeeded, with
`macOS arm64 / checks` and `macOS arm64 / fixtures` passing. T52 is complete.
