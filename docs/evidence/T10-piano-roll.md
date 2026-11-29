# T10 — History and Verification

Historical record from [T10-piano-roll.md](../specs/T10-piano-roll.md), archived by P02 on 2026-11-29.
Read the specification for current requirements, decisions and status; earlier checkpoints may be superseded.

## Implementation

The piano roll is a lower dock of the multitrack surface. It reads the arrangement
selection, sorts the selected clips by track order, start and layer, and gives every clip
its own pitch lane, keybed and grid inside one vertical scroll region. Lane names show the
track and start bar and append an ordinal when two lanes would otherwise read the same, so
co-located clips stay distinguishable on screen and to accessibility.

Note and controller edits are built as `EventChange` batches against the clip's editable
source and sent as one `ClipEdit::EditEvents` transaction: the session checks the expected
arrangement revision, validates a candidate, publishes the playback plan and records one
history entry. Rejected or cancelled gestures restore the committed events and report the
reason. The piano roll keeps a pending batch until the session answers it.

Pointers add, delete, move, resize, marquee-select and audition events. Option resolves to
a free grid for pointer and keyboard gestures. Double-click or Enter opens the dock and
moves keyboard focus to the active grid, so arrangement commands stop firing as soon as
the editor is open. Tab reaches notes, the keybed, both grids and the value lanes; focused
surfaces paint a focus ring.

MIDI functions offer strength-limited quantize, transpose and humanized timing and
velocity, each dispatched as one undoable edit, and each disabled when it cannot change
anything. Velocity and every CC lane are part of the same editor. Continuous segments
default to a linear interpolation; selecting a point loads its curvature into the control,
and the bend handle, Curvature, Linear and Apply Curvature all write the same value.

Playback uses prepared event edges: authored curves expand into bounded value edges, legacy
recorded points keep their held value, and a curved lane is not reset to neutral at an
internal repeat seam. The isolated scheduler panic path reuses a preallocated buffer, so an
event overflow on a worker does not allocate.

## Verification

- On 2026-11-19, `cargo check --locked`, `cargo build --locked`, `cargo test --locked`,
  `cargo fmt --all --check`, and `cargo clippy --all-targets --locked -- -D warnings`
  passed. The default run reported 123 passes and 12 ignored tests.
- Model and engine tests cover curved and legacy CC replay, repeat seams, all-CC capture,
  split and repeat edits, whole-cycle loop extension, legacy tail splits, trim hiding, and
  the one-step piano-roll transaction. UI tests
  cover pointer selection and audition, keyboard movement, Option bypass, quantize
  strength, source and MIDI bounds, trimmed-note resizing, and co-located lane names.
- The explicitly selected native regression
  `native_t10_delivers_mapped_and_raw_cc_to_isolated_instruments` passed with the rebuilt
  TestSynth and the CLAP fixture. It compares VST3 mapped controller output at two values
  and drives the CLAP input, so controller delivery is measured rather than assumed.
- Eleven gallery states are rendered at 760 and 1024 points: docked arrangement, one clip,
  several clips, selection, snap preview, Velocity, linear CC, curved CC, switch CC, empty
  clip, and disabled MIDI functions. Inspect the
  [docked arrangement](../UI/snapshots/egui/t10-dock-760.png),
  [several clips](../UI/snapshots/egui/t10-multiple-1024.png),
  [curved CC](../UI/snapshots/egui/t10-curved-cc-1024.png),
  [switch CC](../UI/snapshots/egui/t10-switch-cc-760.png), and
  [disabled functions](../UI/snapshots/egui/t10-unavailable-1024.png). Regenerate them
  with the `t10_gallery` example in `clef-ui` at each width.

## Accessibility — 2026-11-19

The two gaps recorded when the task was first closed are fixed.

- Every controller and velocity point is focusable. Tab reaches the points, the focused
  point becomes the selection and paints a focus ring, arrows move or change the selected
  points, and Delete removes them. With the lane focused, Enter or Insert adds a point at
  the playhead holding the value in force there, on the lane's channel and controller.
- The keybed keeps a per-clip pitch cursor while it has focus. Arrows move the cursor, a
  30 % accent band marks it, and Enter or Space auditions it on the clip channel, matching
  the pointer audition. Clicking the keybed also focuses it.

The regressions `the_value_lane_inserts_a_point_at_the_playhead_from_the_keyboard` and
`the_keybed_auditions_the_focused_pitch_from_the_keyboard` cover both paths.

## Known Cross-Task Gaps

Both were fixed on 2026-11-19 and are recorded in the
[T09 correction](T09-arrangement-editing.md#split-state-correction--2026-11-19):
the split now carries switch and zero-valued controllers, and a note crossing a mid-cycle
seam is clipped instead of vanishing.

## Progress — 2026-11-19

Implementation, automated verification, the two product decisions and the two
accessibility follow-ups above are complete. The approved behavior, the docked UI, project
persistence, undo/redo, controller playback and the ignored native delivery test pass.

## Completion — 2026-11-19

The user asked to recover and finish the task after the previous agent stopped, then chose
the two product decisions recorded above: repeated clips carry no tail, and channel-mode
messages stay protective. Every defect the verification passes found in the T10 surface was
fixed with a focused test; the two defects that belong to the T09 split and loop path are
recorded under Known Cross-Task Gaps and need a separate task, as do the two accessibility
gaps under Open Questions.

Evidence categories: automated model, engine, session and egui tests, plus the ignored
native VST3/CLAP delivery test and gallery snapshots. The pointer and keyboard workflows
were exercised in egui tests and through the gallery states, not by hand in the running
app, and no acoustic or listening check was performed; both remain user acceptance.

On 2026-11-19 the user asked for the T09 split defects and the accessibility gaps to be
fixed. Both T09 corrections landed with regressions, the controller points and the keybed
gained their keyboard paths with egui regressions, and the workspace gates and the native
delivery test passed again.

## Follow-up — 2026-11-19

A repeated clip's projected points shared one egui focus id, so debug builds painted the
id-clash overlay in the velocity lane and keyboard focus could not distinguish repeats.
Fixed under [T30](../specs/T30-piano-roll-repeat-focus.md) by adding the projected tick to the
point focus id, with a regression for repeated projections.

Later on 2026-11-19 the velocity lane gained a horizontal note-extent line and a
grab-relative drag, recorded in [T31](../specs/T31-velocity-lane-extent-drag.md).

The one-frame red border when switching clips was traced to an unstable lane `Ui` id and
fixed under [T32](../specs/T32-piano-roll-lane-id-stability.md).

Switching the arrangement selection now brings the new edit target's start into view;
recorded in [T33](../specs/T33-piano-roll-selection-reveals-clip.md).
