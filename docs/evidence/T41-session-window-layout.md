# T41 — History and Verification

Historical record from [T41-session-window-layout.md](../specs/T41-session-window-layout.md), archived by P02 on 2026-11-29.
Read the specification for current requirements, decisions and status; earlier checkpoints may be superseded.

## Progress

- 2026-11-21 — Interview with the user; draft specification written.
- 2026-11-21 — Specification approved; Editor and Mixer status buttons added.
- 2026-11-21 — Monitor deferred to T14 (user decision). Implementation complete; awaiting the
  user's GUI check.

- 2026-11-22 — GUI review (15 comments), round 2 interview and approval; round 2 implemented;
  awaiting the user's GUI check.
- 2026-11-22 — GUI review round 3 (15 comments on four screenshots): interview, round 3 drafted
  (S1–S12) and approved by the user with the proposed defaults; implemented; awaiting the user's
  GUI check.
- 2026-11-22 — Round 3 committed (`bed495a`). GUI review round 4 (seven comments): red outlines
  traced to egui's ID-change check and fixed, New Tracks not reproduced (audio-start hazard
  found), interview; round 4 drafted (Q1–Q7) and approved.

## Round 2 implementation notes

- R1 the transport sits in the window's 12-point side margins; R2 Snap after the counters
  (`push_id("transport-snap")`, the roll keeps its own); R3 `tool_button::create_button`
  (`Icon::Plus`, `CREATE`), fits right-aligned.
- R4 `Icon::Drawer` + `ToggleLeftDrawer` (`view.left-drawer`); R5 `tabs::toggle_tabs`.
- R6 the inspector's measured content height sizes the drawer's top part (≤ 60 %); R7
  `App::selected_strips` draws the selected strip and its output's (bus or Master); R8 inspector
  buttons removed, header context menu added; R9 the session no longer sets "Audio active.".
- R10 `ArrangementUi::renaming` + `RenameEnd`; Rename Track starts it.
- R11 `RowLayout` animates each track block's top relative to the scrolled origin (scrolling
  never lags); the dragged block draws last with `paint::lift_shadow`; `dropped` holds the new
  order until the session's matches (or nothing is in flight); `Action::MoveTrack`.
- R12 `MixerUi::paint` / `paint_lamp` / `finish_paint`; session `Action::CommitMixBatch` records
  one `Edit::MixBatch`.
- R13 session `Action::AddTracks` checks the limit before adding anything; UI `NewTracks`
  dialog (`track.new`).
- R14–R16 model `ProjectFormat` (`BitDepth`, `SecondCounter`, `smpte_fps`), project version 7;
  `Timeline::nanos`; `second_counter_text`; session `Action::SetFormat`; Project Format dialog
  sends `Action::Settings { project: true }` for the rate (`transport.project-format`).

## Round 3 implementation notes

- S1/S2 `App::editing_column` docks the lower panel (`App::lower_panel`: the mixer or the roll)
  under the arrangement with the existing resize gutter; `App::panel`
  (`primitives::panel_controls::PanelState`, window session) holds Detach and Full. Full skips the
  tool row and arrangement and disables clip commands. `App::detached_panel` draws the panel in an
  immediate egui viewport (`panel_viewport()`); closing that window closes the panel.
  `finish_paint` waits for the pointer in either viewport. New commands `view.panel-full`,
  `view.panel-detach` (View menu). Opening the mixer closes the roll and the reverse.
- S3/S4 the mixer and roll headings are gone; `Event::AddBus` and the mixer's "+ Bus" are removed.
  "Show Mixer" reads "Hide Mixer" while open.
- S5 the roll's tool row is a fixed row: tools left, fits right before `panel_controls::at_right`.
- S6 `PianoRoll::functions_drawer` (208 points, `panel`) left of the keyboard; sections use the new
  `primitives::accordion::section` (120 ms ease-out); `PianoRoll::sections` holds the open state.
- S7 velocity heads `ROLL_VELOCITY_HEAD`; S8 `paint_front_shade` with `KEY_FRONT_SHADE` and a
  layered black-key shadow.
- S9 `primitives::empty_state` with `Icon::Keys`, `Icon::Faders`, `Icon::Lanes`.
- S10 `ArrangementUi::track_column`, `transport::header_width(width, column)`,
  `MAXIMUM_HEADER_WIDTH` (400) in foundations; divider drag in `timeline_surface`; commands
  `view.track-column-wider` / `-narrower`.
- S11 `ProjectFormat::second_ruler` (project version 8; version 7 loads hidden);
  `timeline::ruler_labels` and `Viewport::unit_ruler` with `unit_step`.
- S12 `segment_display::two_row_readout`; `transport::rate_digits`, `bit_digits`.

## Round 4 implementation notes

- Q1: `ToolWindow` without an explicit `position` uses pivot `CENTER_CENTER` at the centre of
  `ctx.content_rect()`; `egui::Modal` dialogs were already centred.
- Q2: `paint::Depth::Flat` (`field` fill, 1-point `divider` edge) is used by `Segmented`;
  foundations › Depth names raised, recessed and flat.
- Q3: `Session::poll` starts audio automatically only while no track runtime is loading;
  `audio_pending` stays set until then.
- Q4: `timeline::loop_label` paints "Loop" in the header column beside the loop band.
- Q5: `scroll_zoom_bars::vertical_to` lets the piano roll's pitch bar keep its track beside the
  grid and place its −/+ at the corner (grid bottom plus the measured controller lanes height).
- Q6/Q7: `editing_column` draws the lower panel in `UiBuilder::new().id("clef-lower-panel")`, a
  global scope whose IDs do not depend on what the column drew before; the mixer strip, insert rows and send rows use positional IDs instead of track,
  slot and send IDs (their drag and drop carries the IDs in payloads, not in widget IDs).

## Implementation notes

- `arrangement::FitToggle` holds the view saved by a fit and the fitted value; arrangement and
  piano roll both use it.
- Header: `primitives::mute_solo::lamp` for Mute and Solo dispatches `MixerMute` / `MixerSolo`
  on the track's target through `run_mixer_command`; the header owns the selection edge and
  `ListRow::header()` no longer paints one.
- `primitives::transport::band` replaces the boxed bar; `paint::region_shadow` paints the falloff.
- `App::tool_row` (transport.rs) holds + Track, the track search (`ArrangementUi::track_search`),
  Snap, and the fit toggles; the timeline no longer draws them.
- `App::workspace` lays out the body with child UIs on fixed rectangles (left column, editing
  column, or mixer) and then the status row; `App::selected_strip` reuses the mixer strip.
- Engine `diagnostics()` / `rate()` split the summary; `SessionView::rate` carries the rate.
- New registry commands: `view.editor` (Show Editor, ⌘⇧E) and `window.track-diagnostics`.

## Verification

Automated (2026-11-21):

- `cargo fmt --all --check`, `cargo clippy --all-targets --locked -- -D warnings`: clean.
- `cargo test --locked`: 277 passed, 26 ignored. New tests:
  `a_fit_toggles_back_and_a_manual_zoom_ends_it`, `track_search_filters_by_name_ignoring_case`,
  `the_rate_readout_shows_kilohertz_and_hides_while_audio_is_off`,
  `the_editor_toggle_opens_the_selected_roll_from_the_mixer_and_closes_it_again`,
  `the_status_row_puts_errors_before_recording_and_messages`; the accessibility walk covers the
  new `t41` stage.
- Goldens: `docs/UI/snapshots/egui/t41-{session,editor,mixer,search,fit}-{1024,760}.png`
  (`cargo run -p clef-ui --example t41_gallery -- docs/UI/snapshots/egui <1024|760>`); the
  t08–t40 project-window goldens were re-rendered for the new layout.

Round 2 automated (2026-11-22): fmt, clippy clean; `cargo test --locked` 282 passed, 26 ignored.
New tests: `new_tracks_adds_numbered_tracks_of_one_kind_and_refuses_past_the_limit`,
`a_reorder_drag_opens_a_gap_at_the_drop_slot_and_drops_before_that_track`,
`second_counters_read_time_samples_and_smpte`, `nanos_follow_the_tempo_map`,
`the_project_format_round_trips_and_version_6_projects_get_the_default`; the accessibility walk
covers the new counter and format controls. All project-window and primitive goldens
re-rendered (t08–t41).

Not covered by automated tests: drag-paint, drag-to-reorder and its animation, inline rename
keys, the two dialogs' layout, and a real device's response to a sample-rate change.

GUI: pending the user's check of round 2 in the running app.

Round 3 automated (2026-11-22): `cargo fmt --all --check`, `cargo clippy --all-targets --locked
-- -D warnings` clean; `cargo test --locked` 286 passed, 26 ignored. New tests:
`the_lower_panel_docks_one_view_and_full_height_hides_the_arrangement`,
`the_track_column_keeps_its_range_and_leaves_room_for_the_lanes`,
`the_second_ruler_marks_round_values_of_its_unit`,
`the_format_readout_reads_kilohertz_and_bits_as_digits`; the version 7 format load is covered in
`the_project_format_round_trips_and_version_6_projects_get_the_default`. The t15 add-bus check
became `t15_mixer_exposes_bus_sends_output_and_panel_controls_at_both_widths`. New goldens
`t41-{mixer-full,functions,no-clip,rulers,empty}-{1024,760}.png`; t08–t41 project-window goldens
and t18 primitive goldens re-rendered (the t11/t12/t15 mixer stages show the full-height mixer
without the drawer).

Not covered by automated tests: the detached window on a real display or second monitor, the
accordion animation, the column divider drag, and the shading as seen on a Retina screen.

GUI: pending the user's check of round 3 in the running app.

Round 4 automated (2026-11-22): `cargo fmt --all --check`, `cargo clippy --all-targets --locked
-- -D warnings` clean; `cargo test --locked` 289 passed, 27 ignored. New tests:
`full_height_and_track_selection_keep_widget_ids` (fails without the lower panel's global scope),
`new_tracks_keeps_the_chosen_instrument`, `automatic_audio_start_waits_for_instrument_loads`, and
the ignored native `native_new_tracks_loads_the_chosen_instrument_on_each_track` (passed with the
bundled TestSynth, two tracks). Project-window and t18 goldens re-rendered (loop label, flat
segmented control, piano roll −/+ at the corner).

Not covered by automated tests: centring on a real window (egui places it), the cause of audio not
starting by itself in the user's session, and red outlines in transitions the test does not drive.

GUI: pending the user's check of round 4 in the running app.

Rounds 5 and 6 (2026-11-22): `cargo fmt --all --check` and clippy are clean, and `cargo test --locked` reports
292 passed and 30 ignored. New tests: `arrows_skip_disabled_matches_and_return_picks_the_highlight`
(search list); `new_tracks_keeps_the_chosen_instrument` now also drives the menu from the
keyboard. New golden `t18-search-list-{1024,760}.png`; t12, t15 and t18 goldens re-rendered.
GUI: the user checked New Tracks while scanning and the search lists in the running app and
confirmed they work (2026-11-22).
