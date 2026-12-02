# T18 — History and Verification

Historical record from [T18-ui-foundation.md](../specs/T18-ui-foundation.md), archived by P02 on 2026-11-29.
Read the specification for current requirements, decisions and status; earlier checkpoints may be superseded.

## Documentation normalization (2026-11-17)

Planning work completed before implementation, so the task has an unambiguous starting point:

- `docs/UI/README.md` no longer names C++ as authority. `crates/ui/src/theme.rs` and
  `crates/ui/src/primitives/` are the target authority; `docs/UI/foundations.md` holds the values;
  `crates/ui/src/lib.rs` is explicitly interim until T18 lands.
- `docs/UI/contract.md` defines the four layers (tokens, primitives, surfaces, evidence), the
  required sections of a primitive and a surface document, the gallery and golden policy, the
  rules for agents, and a worked text-button contract.
- `docs/UI/foundations.md` keeps every token value but is Rust-first: Rust constant names, egui
  text styles, system SF Pro loading, no JUCE units.
- All 63 component and view files were normalized: `kit:` became `reference:`, legacy paths became
  `reference-source:`, and every file gained `impl: planned | app | gallery`. 61 files carry a
  reference-only banner.
- `docs/UI/index.md` states that `status` is design ownership and `impl` is availability; no
  component is `gallery` yet.

Decisions taken on 2026-11-17 (recorded in
[contract.md](../UI/contract.md#decisions-2026-11-17)): Rust tokens with a doc-parity test;
eframe screenshots for the gallery; the eight T04 primitives first; primitives before the T04
surface; the theme keeps the name Composer Dark.

## Phase 1 progress and evidence (2026-11-21)

Done: implemented, look accepted and checked in the running app by the user on 2026-11-21.

**What changed**

- `theme.rs` holds every colour role (29), the window/chrome and roll metric tables, the six text
  styles, `track::COLOURS`, `foreground_on` and `install_fonts`. The former `colors` module in
  `lib.rs` is gone; `MIX_MUTE`/`MIX_SOLO` became `OXBLOOD`/`SOLO`. Five metrics the primitives
  needed were added to foundations: `controlBodyInset`, `controlPadding`, `chipHeight`,
  `selectionEdge`, `scrollBar`.
- SF Pro is now the first proportional face app-wide and egui's Heading/Body/Button/Small styles
  map to 16/13/13/11; before, only the startup panel used SF Pro and the rest used egui's default.
- `paint.rs`: `control_body` (raised/recessed), `hover_fill`, `under_shadow`, `selection_edge`, and
  the shared keyboard-navigation flag that gates focus edges. `routing_accent` and the lift shadow
  are not built: nothing needs them yet.
- Primitives: `text_button`, `tool_button` (moved from `transport`), `chip`, `menu_button`,
  `text_field`, `text` (caption and heading), `list_row`, `notice_box`, `window_frame`,
  `scroll_zoom_bars`; gallery stage `primitives::specimens`.
- Adoption: command buttons, dialog buttons, the track details panel, the quarantine notice, the
  instrument/effect pickers, the file window, Audio/MIDI settings, commands window, Edit History,
  tempo/transport windows, the take-lane chip, the snap/record-mode/beat-unit/controller menus, the
  startup chooser and recovery rows, and the arrangement/roll Scroll/Zoom sliders (now the
  horizontal scroll and zoom bar).
- Not adopted (owned by components outside this batch): context and Edit menus (menus), Applies to
  (segmented control), tempo/bar/tick numbers and the history revision slider (value slider),
  mixer slot, tap and output buttons, the inline take-lane rename, the roll's Lowest pitch/Rows
  fields (removed by T40).

**Findings**

- Track-colour labels: with Clef's `TEXT`/`BACKGROUND` labels the weakest hue (Peacock #2E7D6E)
  reaches 3.96:1, not the 4.9:1 foundations quoted from the legacy kit. Open accessibility item.
- Allocating a primitive inside a child `Ui` (`add_enabled_ui`, `push_id`) breaks wrapping in
  `horizontal_wrapped` rows; primitives allocate in the caller's `Ui` through `add_enabled`.
- The gallery window never holds OS keyboard focus, so text-field focus is proven by a frame test.

**Evidence**

- Automated: `rtk cargo test --locked` (workspace): 238 passed, 26 ignored on 2026-11-21; UI crate 70
  tests including `theme::tests` (colour, text-style and metric parity, colour-literal check,
  `foreground_on`) and primitive tests (text button accessibility and width, text field focus edge
  and label, scroll bar zoom button).
- `rtk cargo clippy --all-targets --locked -- -D warnings` and `rtk cargo fmt --all --check` clean.
- Gallery: `docs/UI/snapshots/egui/t18-*-{1024,760}.png`, 12 cases; two consecutive runs at
  1024 produce byte-identical PNGs, also identical to the committed files.
- Surface snapshots T07–T34 regenerated at 1024 and 760 after adoption.
- Visual acceptance: the user accepted the T18 gallery and regenerated snapshots as the base for
  T40 on 2026-11-21, and checked the running app together with T40 the same day.

## Phase 2 progress and evidence (2026-11-21)

Done: implemented on 2026-11-21; the user reviewed the gallery, the regenerated surface snapshots
and the running app, and accepted them the same day.

**What changed**

- `crates/ui/src/commands.rs`: the registry (`Command`, `SPECS` with stable id, title, default
  shortcut and context), `Keymap` (live shortcuts, conflict check, exact matching, saved form),
  `captured` (⌘ on macOS and Ctrl elsewhere both become Command). `lib.rs` keeps `dispatch` and
  `enabled`; the old `Binding` list is gone. Contexts are Global, Arrangement, PianoRoll and Mixer;
  the planned `TextFree` context was not needed: the text guard applies to every binding without
  Command/Control/Option.
- Dispatcher (`App::shortcuts`): most specific context first; PianoRoll commands are consumed by
  the focused roll lane; Arrangement commands need arrangement focus; unmodified bindings never
  fire while a text field has focus or IME is composing; Undo/Redo yield to text fields; Play /
  Stop yields to mixer activation focus; nothing fires while the palette is open or a shortcut is
  being captured. Matching is exact, with two rules: roll step commands (move, resize, add note)
  match with or without Option (Option turns snap off), and an unmodified Backspace binding also
  accepts forward Delete.
- Piano roll: select all, delete, copy, paste, duplicate, add/audition note and the arrow steps
  (keybed cursor included) are registry commands (`roll.*`). ⌘C/⌘V keep working through the Copy
  and Paste events while they keep their default keys. The Insert key alias for adding a note was
  dropped (no Insert key on Mac keyboards). Space still auditions on the focused keybed (widget
  activation, not a command).
- Persistence: `crates/session/src/shortcuts.rs` reads and atomically writes `shortcuts.json`
  beside `audio.json` (version 1, 64 KiB cap, opaque id → shortcut text); `Action::SetShortcuts`
  and `Snapshot::shortcuts`. Unknown ids, unreadable shortcuts and clashing entries are skipped and
  reported once in the status line; a corrupt file loads the defaults and is replaced on the next
  change. A change sent while the session is busy is retried when it is idle.
- Commands / Keyboard Shortcuts is remap-only: Set, Clear, Restore Defaults, Replace / Cancel on
  a clash. The command palette (`crates/ui/src/palette.rs`, ⇧⌘P) runs commands.
- Primitives: `menu` (frame, `Item`, separator, caption), `menu_bar`, `segmented`,
  `value_slider`; `ListRow::trailing`. New metrics `menuRow`, `menuSeparator`, `menuCaption`,
  `menuTick`, `menuPadding` in foundations and `theme::metric` (parity test covers them).
- Adoption: menu bar replaces the command-button row (`crates/ui/src/menus.rs`); the Edit menu
  primitive in `history.rs` is gone; clip context menu, take-lane menu, insert/instrument slot
  menus, send destination, add-send and output menus, REC mode popup and every `menu_button`
  popup use the menu primitive; Settings › Applies to uses the segmented control; tempo, bar,
  beats, tick fields, MIDI function numbers and the history revision slider use the value slider.

**Deviations from the approved draft**

- Submenus (Open Recent ▸, Record Mode ▸, Stop Mode ▸, Track Record Mode ▸) became captioned,
  ticked sections: the menus primitive has no submenus. Open Recent and Recovery are not in File:
  they are unavailable with a project open and stay on the startup chooser.
- Mixer Sections and Settings › Startup do not exist in Clef, so they were not adopted.
- The palette highlights with the list row's selected state (field and selection edge), not
  `peacock`.
- The value slider's track form follows the pointer from the press and has no typing or reset;
  menu captions are regular weight (one SF Pro weight is loaded).

**Evidence**

- Automated: `rtk cargo test --locked` (workspace) 257 passed, 26 ignored on 2026-11-21; new tests
  `commands::tests::*` (unique ids, no default clashes, context overlap, saved-form round trip,
  partial/bad saved form, matching rules), `palette::tests::*`, `primitives::menu_bar::tests::*`,
  `primitives::segmented::tests::*`, `primitives::value_slider::tests::*`,
  `tests::unmodified_shortcuts_wait_while_text_is_typed`,
  `tests::palette_shortcut_opens_it_and_a_clashing_assignment_asks_first`,
  `shortcuts::tests::saved_shortcuts_round_trip_and_bad_files_fall_back` (session); existing
  `history_slider_previews_then_commits_on_release_and_supports_cancel` and
  `redo_shortcut_never_falls_through_to_undo` pass on the new widgets and dispatcher.
- `rtk cargo clippy --all-targets --locked -- -D warnings` and `rtk cargo fmt --all --check` clean.
- Gallery: `docs/UI/snapshots/egui/t18-{menu,menu-bar,segmented,value-slider,command-palette}-{1024,760}.png`;
  a second run at 1024 is byte-identical for all 17 T18 cases.
- Surface snapshots T07–T40 regenerated at 1024 and 760 (menu bar, menus, value sliders).
- Visual acceptance: the user accepted the T18 Phase 2 gallery, the regenerated snapshots and the
  running app on 2026-11-21. No listening or hardware evidence applies.

## Phase 3 progress and evidence (2026-11-21)

Done: implemented on 2026-11-21; the user accepted the gallery, the regenerated snapshots and the
raised-shadow change the same day.

**What changed**

- Contrast: `theme::contrast`, `theme::Requirement` and the `theme::CONTRAST` pair table, mirrored
  by the new [Contrast](../UI/foundations.md#contrast) table in foundations (parity test included).
  Every text pair already met AA; the only failures were five track hues.
- Track hues: Peacock #2E7D6E → #217264 and Slate blue #4A6BA8 → #4466A3 (darker, light label);
  Ochre #A8703A → #AE763F, Lavender #8B6FA8 → #9377B0 and Dusty rose #B06A7C → #B46E80 (lighter,
  dark label). The weakest label is now 4.60:1; minimum pairwise CIELAB distance 21.7.
  `theme::track::COLOURS` is now built from `clef_model::project::TRACK_COLOURS`, so the two can
  never disagree. Loading a project maps the five retired T40 values exactly to their replacement;
  other stored colours are kept.
- Accessible names: `gallery::tests::every_gallery_control_has_an_accessible_name` walks the
  accesskit tree of every case of every gallery stage (97 cases). It found and fixed unnamed menu
  popups (now role Menu, named by their menu-bar title or "Menu") and a double interaction in the
  new tabs. The segment display sets its name explicitly (egui exposes a label's text only as value).
- Retina: the gallery takes a scale argument (`… <width> 2`) and writes `…-1024@2x.png` through the
  zoom factor; the T18, T09, T10 and T34 stages are rendered at 2.0.
- Resize: `gallery::tests::resizing_to_the_minimum_width_and_back_keeps_controls_in_the_window`
  alternates 1024 and 760 on the arrangement.
- Primitives: `icons` (from `tool_button::Glyph`, plus Search, Close, Check, Triplet, Dotted),
  `checkbox`, `tabs`, `glyph_toggle`, `track_state::record_arm`, `search_field::SearchField` (the
  text field's search form), `segment_display`, `range_overlay`, `fader`, `knob`, `level_meter`,
  `mute_solo`, `power_button`, `slot_button`. The mixer gesture stays one implementation
  (`mixer::Slider`) shared by fader and knobs.
- Mixer gesture: Shift drag at a quarter speed with an origin re-based on Shift changes (no jump);
  double-click opens an inline value field (Return commits, Escape or click-away cancels; units and
  "-inf" parsed by `mixer::parse_value`); arrows 0.5 dB / 1 and Shift-arrows 3 dB / 10; Option-click
  resets; double-click no longer resets.
- Adoption: search field in Choose Instrument, Commands / Keyboard Shortcuts and the palette; segment
  display for the transport counter (with a Count-in caption); range overlay for the arrangement and
  piano-roll marquees; track-state button for record arm.

- Raised depth (user request after reviewing the gallery, 2026-11-21: the outer shadow looked
  dated): a shadow study of five variants was rendered and the user chose "C". `paint::under_shadow`
  is now a tight blurred drop shadow (black 35 %, 1 point down, 3-point blur, epaint `Shadow`)
  instead of two hard lines (black 55 % and 24 %), and the top light drops from white 9 % to 5 %.
  Every raised control changes; all snapshots were regenerated.

**Deviations from the approved draft**

- Pixel snapping needed no Clef helper: epaint's tessellator already rounds lines, rectangles and
  text to physical pixels by default; the 2.0 gallery is the check.
- Glyph toggle has no adoption: Clef has no triplet/dotted feel, and the Follow and MIDI Functions
  toggles are words, which the glyph-toggle rule keeps as words.
- Range overlay replaces the marquee, not the loop band: the loop band keeps `LOOP_ACTIVE` per the
  lamp rules. The marquee edge changed from 100 % to 80 % `accent`.
- `CONTROL_EDGE` (1.56–1.99:1) is recorded as exempt (decorative), by user decision on 2026-11-21:
  controls are identified by their label or glyph, which meet AA.
- Hue direction: the decision was "darken"; darkening the three dark-labelled hues would have needed
  about −9 L* and broken the distance floor (18.9 < 19), so each hue moved toward its own label
  (user delegated the choice on 2026-11-21).
- egui's own ScrollArea bars have no accessible name; the walk exempts the ScrollBar role.
- The width knob is the `Control::Width` variant of the knob primitive, not a separate module.
- The resize test covers the arrangement only; the mixer's strips scroll by design and its docked
  Master is covered by `mixer_master_stays_docked_and_track_meters_line_up_at_both_widths`.

**Evidence**

- Automated: `rtk cargo test --locked` (workspace) 271 passed, 26 ignored on 2026-11-21. New tests:
  `theme::tests::{every_drawn_pair_meets_wcag_aa, contrast_table_matches_the_foundations_table,
  track_hues_stay_distinct}`, `project::tests::retired_default_hues_load_as_their_replacement_and_custom_colours_stay`,
  `gallery::tests::{every_gallery_control_has_an_accessible_name,
  resizing_to_the_minimum_width_and_back_keeps_controls_in_the_window}`,
  `primitives::mixer::tests::{shift_drag_moves_a_quarter_as_far_without_a_jump,
  double_click_types_a_value_and_option_click_resets, arrows_step_and_shift_arrows_take_the_large_step,
  typed_values_parse_back_in_each_unit}`, `primitives::specimens::tests::*` (tabs, checkbox,
  search field, segment display).
- `rtk cargo clippy --all-targets --locked -- -D warnings` and `rtk cargo fmt --all --check` clean.
- Gallery: 14 new T18 cases (`t18-{icons,checkbox,tabs,glyph-toggle,track-state,search-field,
  segment-display,range-overlay,fader,knob,level-meter,mute-solo,power-button,slot-button}`) at 1024
  and 760, every T18 case at 1024@2x; a second run of all 62 T18 images (1024 and @2x) is
  byte-identical to the committed files.
- Surface snapshots T07–T40 regenerated at 1024 and 760; T09, T10 and T34 also at 1024@2x.
- Visual acceptance: the user accepted the Phase 3 gallery, the snapshots and shadow "C" on
  2026-11-21, and checked the debug primitive gallery in the running app.
- Not done: manual VoiceOver session (out of scope by decision).
