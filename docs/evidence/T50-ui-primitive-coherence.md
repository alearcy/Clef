# T50 — History and Verification

Historical record from [T50-ui-primitive-coherence.md](../specs/T50-ui-primitive-coherence.md), archived by P02 on 2026-11-29.
Read the specification for current requirements, decisions and status; earlier checkpoints may be superseded.

## Implementation — 2026-11-24

- **Guard.** `raw_widgets_and_literals_stay_out_of_surfaces` (`theme.rs`) started at 68 offending
  lines and ends at none, with no allow-list.
- **New primitives.** `tap_button` (P1, icons `SendPre`, `SendPost`), `window_frame::Modal` (P2),
  `sweep_bar` (P3), `readout` (P4), `tooltip` (P5); icon `More`; text roles `accent`, `value`,
  `body_truncated`; `text_field::is_editing`; theme `shade`, `light`, `text::mono`, `lane`
  metrics and the mixer block heights.
- **Surfaces.** `lib.rs`: labels, sweep bars, accordion for scan failures, modal confirmation,
  truncating command titles. `palette.rs` and `NoticeBox` on the shared modal. `transport.rs`:
  record-mode chips are menu buttons; the header menu uses the menu primitive; tooltips.
  `mixer.rs`: tap button; Output and send destination through the strip's `field_button`.
  `piano_roll.rs`, `audio_parts.rs`, `startup.rs`: text role, readout chip, theme metrics.
- **Take lanes (D3).** Every lane paint moved to `primitives::timeline::take` (header fill and
  stripe, name, captions, link mark, body, section, preview, cut, cut handle, slip anchor, note
  and waveform ink, zero mark, drag readout, menu button, hint). `arrangement.rs` keeps state,
  hit-testing, gestures and actions; the rename is a `TextField`.
- **Docs and gallery.** Six new specimen cases (`tap-button`, `sweep-bar`, `readout`,
  `accordion`, `empty-state`, `panel-controls`); component docs for the readout chip and the
  tooltip; tap button and sweep bar moved to `impl: gallery`; view docs and `README.md`
  corrected; index updated; every snapshot regenerated at 1024 and 760.

### Reported exceptions (D5) — accepted by the user on 2026-11-24 ("commit as it is")

- E1. **Mixer strip fields.** The standard menu button (24 high, 13-point text, content width)
  does not fit a 92-point strip: the send destination has 32 points. Output and the send
  destination are now one strip primitive (`mixer::field_button`, `field` fill, `divider`
  edge). The destination's text went from a one-off 7.5 points to the `TINY` (9) token and gained
  the edge; Output is unchanged.
- E2. **Insert slot activity.** The sweep bar does not fit the slot row; the small spinner stays
  inside `primitives/inserts.rs`.
- E3. **Confirmation dialog.** It has up to three buttons and a list, which `NoticeBox` does not
  offer; it uses the shared modal with text roles instead. Its look is unchanged.
- E4. **Record-mode chips.** As menu buttons they read "MIDI REC Merge ▾" with the standard body
  instead of text with a kebab. The accessible name is now "MIDI REC: New take" (the test string
  changed accordingly), and the combined chip's tooltip no longer lists both modes; the menu
  ticks show them.
- E5. **Take-lane rename.** The standard field is 24 points high with 13-point text, larger than
  the 11-point lane name it replaces while editing.
- E6. **Tooltip** has no gallery image (hover only): `impl: app`.
- Left as it is: the piano roll's one `gamma_multiply` tint on a note colour (dense-surface
  painter path, D4).

## Verification — 2026-11-24

- Automated: the static guard; the T49 ID sweep (quick and every gallery case); new unit tests
  for the sweep phase, readout placement and tooltip text; all existing take-lane tests pass
  with their assertions untouched. `cargo test --locked`, `cargo clippy --all-targets --locked
  -- -D warnings`, `cargo fmt --all --check` pass.
- GUI evidence: snapshots regenerated with the thirteen gallery examples. Compared before and
  after: the transport band (record chips) on every main-surface case, the mixer send rows, the
  take lanes (unchanged apart from the menu glyph). The other differences in `t07`, `t14` and
  `t27-settings` come from snapshots that were already older than the code.
- Not verified: by hand in the running app (hover tooltips, the sweep bar in motion, the rename
  field, the record-mode menus); left to the user's check; the user approved the commit on 2026-11-24.

## Audit findings (2026-11-23)

Line numbers are from the audit and predate the T49 reformatting of `mixer.rs` and
`transport.rs`.

### Raw egui controls in surfaces (contract rule 2)

1. `mixer.rs` `output_button`: `egui::Button` with its own size, fill and stroke.
2. `mixer.rs` send PRE/POST switch: `egui::Button`, `RichText::size(6.5)`; the tap button is
   `impl: planned`.
3. `mixer.rs` send destination: `egui::Button`, `RichText::size(7.5)`.
4. `transport.rs` record-mode chips: `ui.button` with padded text.
5. `arrangement.rs` take-lane rename: raw `egui::TextEdit` over a painted well.
6. `lib.rs` confirmation dialog: raw `egui::Modal` with `ui.label` rows.
7. `palette.rs`: raw `egui::Modal` (no modal primitive exists).
8. `lib.rs` scan failures: `ui.collapsing`.
9. `lib.rs` command window: `egui::Label::new(..).truncate()` with a literal width.
10. `transport.rs`: raw `response.context_menu`.

### Raw text (contract: text is never styled ad hoc)

11. `ui.label` in `lib.rs` (quarantine, plugin picker, settings) and `transport.rs`.
12. `ui.colored_label` in `piano_roll.rs` and `palette.rs`.
13. `arrangement.rs` take-gain readout: `RichText` with `FontId::monospace(10.0)`.
14. `ui.spinner()` in `lib.rs` (four places) and `primitives/inserts.rs`: no primitive.

### Hand-painted controls and literals, mostly the take-lane code in `arrangement.rs`

15. Kebab menu button (`paint_kebab`).
16. `FontId::proportional(11.0 / 10.0)` literals.
17. Two readout chips with different padding (`arrangement.rs`, `audio_parts.rs`).
18. Ad-hoc `gamma_multiply` tints and literal radii or strokes.
19. Pixel constants outside the theme (`mixer.rs`, `arrangement.rs`, `audio_parts.rs`,
    `startup.rs`, `piano_roll.rs`).

### Inside primitives

20. `primitives/piano_roll.rs`: `from_black_alpha` / `from_white_alpha` literals (the literal test
    only catches `from_rgb` and `from_gray`).
21. `primitives/timeline.rs`: `FontId::proportional` literals.

### Docs and gallery

22. `detach-button.md` is `impl: gallery` without a specimen.
23. `accordion` and `empty_state` have no per-state specimen.
24. View docs for arrangement, track-header, settings and quarantine-notice still say
    `impl: planned`; `README.md` still says the primitives do not exist.

Checked and fine: `menus.rs`, `audio_import.rs`, `audio_takes.rs`, `startup.rs`; no `from_rgb`,
`from_gray` or named colours in any view; every tool window uses `ToolWindow`; every primitive
has a component doc and index entry.
