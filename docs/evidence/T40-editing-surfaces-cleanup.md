# T40 — History and Verification

Historical record from [T40-editing-surfaces-cleanup.md](../specs/T40-editing-surfaces-cleanup.md), archived by P02 on 2026-11-29.
Read the specification for current requirements, decisions and status; earlier checkpoints may be superseded.

## Progress and evidence (2026-11-21)

Implemented and verified. The user checked the running app on 2026-11-21 (wheel, trackpad and
zoom gestures, both surfaces) and reported everything working.

**Model and session**

- Project format 6: `Track::colour`, `ArrangementView::track_height` (24–320, default 44),
  `Project::piano_roll_view` (`zoom_milli`, `row_height` 6–24, default 12). Version 2–5 files load
  with default views and colours in track order. New tracks, buses and takes-to-new-track take
  `next_track_colour(track count)`.
- `Action::PianoRollView` is view state like `Action::ArrangementView`: validated, never dirty,
  saved silently when leaving a clean saved project.

**Arrangement** (`transport.rs::timeline_surface`)

- Rows are laid out on one geometry with zero spacing inside a clipped region scrolled by
  `ArrangementUi::v_offset`; no egui `ScrollArea`. Header: 4-point colour stripe, then name row,
  take chip, arm and meter in visual and focus order, the meter on the edge.
- Wheel, ⌘-wheel/pinch and ⌘⇧-wheel through `scroll_zoom_bars::wheel`; vertical bar beside the
  rows, horizontal bar under the Master lane; Fit buttons and the four Fit commands.
- One playhead via `Viewport::playhead` from the ruler top to the Master bottom; the ruler only
  reports the tick it shows (drag preview included).
- Clips, edit previews and recording backgrounds use the track colour; clip titles hide under
  32 points of height.

**Piano roll** (`piano_roll.rs`)

- `PitchGrid` maps all 128 pitches with `row` and `scroll`; `pitch_editor` allocates one keybed
  and one grid, paints every selected clip (inactive clips at 45 %) and edits the active one; a
  click on an inactive clip's note activates it. `Lowest pitch` and `Rows` are gone.
- Real keybed (`paint_keybed`, `keybed_key`): seven equal white keys per octave, black keys 57 %
  wide over them with a faint shadow, C names from 9-point rows; clicking moves the keybed cursor.
- Opening, the first selected clip and the clip chips centre the notes vertically (C4 when empty),
  re-centred once after the controller block is measured.
- The grid fills the height left after the ruler, MIDI functions and controller lanes (measured
  on the previous frame); horizontal bar at the bottom, vertical bar beside the grid; one
  playhead from the ruler to the last controller lane. The comp strip and value lanes no longer
  paint their own playhead.

**Deviation recorded**

- Take lanes were not added to the gallery cases (their fixture needs recorded takes); the
  take-lane layout is covered by the existing T26 tests, which pass.

**Evidence**

- Automated: `rtk cargo test --workspace --locked` — 575 passed, 124 ignored. New tests:
  `version_5_projects_get_colours_in_order_and_default_views`, `new_tracks_cycle_the_nine_hues`,
  `new_tracks_take_cycling_colours_and_the_roll_view_is_view_state`,
  `zoom_keeps_the_anchored_tick_and_scroll_moves_by_points`,
  `rows_map_pitches_and_back_through_the_scroll`,
  `keybed_hits_black_keys_where_drawn_and_white_keys_by_their_wide_body`,
  `arrangement_and_roll_each_paint_one_continuous_playhead`; existing roll tests now drive the
  one-grid `pitch_editor`.
- `rtk cargo clippy --all-targets --locked -- -D warnings` and `rtk cargo fmt --all --check` clean.
- Gallery: `docs/UI/snapshots/egui/t40-{arrangement-five,arrangement-height-24,
  arrangement-height-160,roll-empty,roll-rows-6,roll-rows-24}-{1024,760}.png`; all T07–T40
  surface snapshots regenerated.
- GUI: checked by the user in the running app on 2026-11-21, no issues. Listening and hardware
  evidence not applicable.
