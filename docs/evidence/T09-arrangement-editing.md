# T09 — History and Verification

Historical record from [T09-arrangement-editing.md](../specs/T09-arrangement-editing.md), archived by P02 on 2026-11-29.
Read the specification for current requirements, decisions and status; earlier checkpoints may be superseded.

## Implementation

The arrangement stores clip precedence, trims and repeats in the optional MIDI
metadata of the existing project format. Clip edits are validated as a group
before publishing the playback plan and recording one T08 entry. Snap and
viewport preferences are persisted separately from clip history. Playback
projects foreground intervals before handing plans to the isolated instrument
workers. Lower clips retain their content, and resumed foreground intervals
chase active notes and controllers.

## Verification

- On 2026-11-19, `cargo check --locked`, `cargo build --locked`, `cargo test
  --locked`, `cargo fmt --all --check`, and `cargo clippy --all-targets --locked
  -- -D warnings` passed. The default test run reported 103 passes and 11
  ignored tests.
- Model and engine tests cover group move rollback, stacking, overlap
  playback boundaries and controller chase, each recording mode over an
  existing overlap, non-destructive trim, repetition, split confirmation,
  inactive takes, repeat phase, and persistence.
- Session tests cover one history entry for a cross-track edit, stale edit
  rejection, undo and redo, and reopening project view preferences. egui
  input tests cover both right-edge targets, Option bypass, and cross-track
  drag through the shared viewport.
- The native egui gallery rendered nine states at 760 and 1024 points.
  Inspect the [context menu](../UI/snapshots/egui/t09-arrangement-menu-760.png),
  [loop extent](../UI/snapshots/egui/t09-arrangement-repeat-760.png),
  [free preview](../UI/snapshots/egui/t09-arrangement-free-preview-1024.png),
  [refusal](../UI/snapshots/egui/t09-arrangement-refused-760.png), and
  [split confirmation](../UI/snapshots/egui/t09-arrangement-split-confirm-1024.png).
  Regenerate these states with the `t09_gallery` example in `clef-ui`.
- The explicitly selected native session test
  `native_t06_records_routes_reopens_and_plays_an_instrument_clip` passed with
  a rebuilt TestSynth, CoreAudio, and a temporary CoreMIDI source. After
  moving a captured clip to the other instrument track and extending its
  loop, the test located into the repeated segment and observed nonzero
  output from the destination worker. Undo restored the original
  arrangement. This measured worker output; no acoustic measurement was
  performed.

## Completion — 2026-11-19

The approved arrangement commands, provisional UI, project persistence, and
playback checks are complete. T10 can use the resulting clip editing model.

## Loop Length Correction — 2026-11-19

The first Loop gesture uses the visible clip length after an ordinary resize
or trim. The repeated material fills the added interval, and undo restores
the previous source. The upper handle and the keyboard loop commands resolve
to cycle boundaries. Arrangement snap and Option still control ordinary
resizing.

The reported resize, trim, and loop sequence failed the regression test
before the fix. The model regression, pointer tests with snap and Option,
and 104 default tests passed after the fix. The native TestSynth playback
test passed separately. The loop gallery was reviewed at 760 and 1024 points.
Build, check, formatting, and Clippy passed.

The user accepted the correction and requested closure on 2026-11-19.

## Loop Tail Correction — 2026-11-19

T10 found that a repeated clip could be lengthened past its repetition, leaving played
material outside the repeat that the piano roll neither shows nor edits. The user decided
that a repeated clip has no tail: the lower edge rounds up to whole cycles and repeats the
source into the new interval. A clip stored with a tail by an earlier build still plays as
before, and splitting inside that tail turns the remainder into an ordinary clip instead of
an empty cycle. Snap, Option bypass, and the keyboard resize commands keep their rules for
clips that are not repeated. The model regression
`a_looped_clip_lengthened_from_its_lower_edge_adds_whole_cycles` and
`splitting_a_legacy_repeat_tail_keeps_the_tail_editable` cover the new behavior.

## Split State Correction — 2026-11-19

T10 found two defects in the split and repetition path.

- `split_boundary` treated any zero-valued controller as neutral, so a clip whose last
  CC7 or CC11 value was 0 lost that state at the split, and switch controllers such as the
  sustain pedal were never carried. The split now carries the last value of every
  controller below CC120, including switch controllers and real zero values. Channel-mode
  commands (CC120–127) stay out of the carried state, and pitch bend at its centre value
  is still dropped as neutral.
- Extending a repetition whose start sits mid-cycle mapped only events beginning at or
  after the phase, so a note that crossed the seam was missing from the first partial
  cycle. Crossing notes are now clipped at the seam instead of vanishing. The no-tail
  decision above keeps the model from producing that phase in normal editing; the fix
  covers cyclic data written by earlier builds.

The regressions `a_split_carries_switch_and_zero_valued_controllers` and
`extending_a_cycle_from_a_mid_cycle_phase_keeps_a_crossing_note` cover both cases. The
model suite, the workspace gates, and the native delivery test passed afterwards.
