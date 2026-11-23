# T50 — UI Primitive Coherence

Status: In Progress — specification and proposals P1–P5 approved by the user on 2026-11-24
Created: 2026-11-24
Source: read-only audit of `crates/ui/src` against `docs/UI/contract.md`, requested with T49

## Goal

Every control and text in a Clef surface comes from a primitive and every colour, size and font
from `theme.rs`, as the UI contract requires; a static test keeps it so.

## Decisions (interview, 2026-11-24, all by the user)

- D1. Scope: all four audit groups (raw controls, text and spinner, take-lane code, docs and
  gallery).
- D2. New primitives need a written proposal approved before implementation (below).
- D3. The take-lane painters move from `arrangement.rs` into `primitives/timeline.rs`, as the clip
  painters did; the view keeps state, gestures and actions.
- D4. Background fills and 1-pixel drag lines painted by a surface are allowed. The contract gains
  a sentence saying so; that code is not touched.
- D5. A raw control replaced by an existing primitive takes the primitive's standard look.
  Before/after snapshots of each touched surface are shown, and any place where the standard
  size does not fit is reported instead of solved with a one-off size.
- D6. One block of work and one commit at the end, after the user's check.
- D7. Tooltips are included: one helper replaces the direct `on_hover_text` calls in views.
- D8. The literal test is extended (below).

## Mapping to existing primitives

| Finding | Becomes |
| --- | --- |
| 1 mixer `output_button`, 3 send destination, 4 record-mode chips | `menu_button` |
| 5 take-lane rename | `TextField` |
| 6 confirmation dialog | `NoticeBox` (`.question()`) |
| 8 scan failures | `accordion::section` |
| 9 command window title | `text::body`, truncating |
| 10 transport context menu | `menu::show(menu::context(..))` |
| 11–12 labels | `text::body`, `text::caption`, `text::status` |
| 13 take-gain readout, 16, 21 font literals | `theme::text` sizes; a monospace variant if `text` has none |
| 15 kebab | `tool_button` with a new `Icon::More` |
| 18 tints | named theme tokens; marquee-like fills use `range_overlay` |
| 19 pixel constants | `theme::metric` |
| 20 alpha literals | theme tokens |

## Proposed new primitives (approval required)

P1. **Tap button** (`primitives/tap_button.rs`, doc `tap-button.md`). The send PRE/POST switch as
    a glyph toggle: two new icons, `SendPre` (tap above the fader cap) and `SendPost` (below).
    On = pre-fader. 12 wide in mixer send rows, 22 in the channel strip, row height. States:
    off (`secondary` glyph), on (`accent` glyph), hover, focused, disabled. Space and Return
    toggle. Accessible name "{send} pre-fader", selected when on. Replaces finding 2.
P2. **Modal** (`window_frame::modal`). A centred modal with the window frame (`PANEL`, 1-point
    `DIVIDER` edge, 4-point corners, padding 16), a width, Escape and Return reported through the
    existing `dialog_key`. `NoticeBox` and the command palette are built on it; the look of both
    stays as it is. Replaces findings 6 and 7 and removes `egui::Modal` from views.
P3. **Busy indicator**. The documented [sweep bar](../UI/components/sweep-bar.md), not a spinner:
    a 4-point `field` track with 2-point corners and an `accent` highlight 30 % wide crossing
    once every 1.6 s. It replaces the five `ui.spinner()` uses (New Tracks scan, project title,
    plugin picker, settings, insert slot), each beside its existing caption. Where the bar does
    not fit (the insert slot row) the place is reported under D5.
P4. **Readout chip** (`primitives/readout.rs`). A non-interactive value badge while dragging:
    `FIELD` fill, 2-point corners, `text::CAPTION` in `text`, padding 4 × 2, placed by the caller
    and kept inside the clip rect. One look for the take-gain readout and the audio-part
    readout, which today differ (`FIELD` and `PEACOCK` fills). Replaces finding 17.
P5. **Tooltip** (`primitives/tooltip.rs`). `tooltip(response, title)` and
    `tooltip_command(response, title, shortcut)`, the latter producing `"{title} ({shortcut})"`
    and omitting the brackets when unbound, as the contract states. Views call these; the look
    stays egui's themed tooltip.

## Static guard (D8)

The existing literal test also fails, outside `crates/ui/src/primitives` (and outside tests and
the gallery), on: `egui::Button`, `Label`, `TextEdit`, `ComboBox`, `Modal`, `Window`,
`ui.button(`, `ui.label(`, `ui.colored_label(`, `ui.collapsing(`, `ui.spinner(`,
`.context_menu(`, `.on_hover_text(`, `RichText`; and everywhere outside `theme.rs` on
`from_black_alpha`, `from_white_alpha` and `FontId::proportional(` / `monospace(` with a numeric
literal.

## Docs and gallery

- `impl` status corrected in the arrangement, track-header, settings and quarantine-notice view
  docs and in `README.md`.
- Specimens with state cases for accordion, empty state, detach button and each new primitive;
  snapshots regenerated; `index.md` updated.

## Acceptance criteria

1. The static guard passes with no allow-list entry for a view file.
2. Every audit finding 1–24 is closed or listed here as a reported exception (D5).
3. Gallery snapshots exist for each new primitive and each touched surface, before and after.
4. `state_changes_keep_widget_ids` (T49), `cargo test --locked`, clippy and fmt pass.
5. Take-lane behaviour is unchanged: existing take-lane tests pass without edits to their
   assertions.
6. Keyboard paths and accessible names of every replaced control are kept or added.

## Out of scope

New visual design beyond P1–P5; the performance readout, callout and other `planned`
components the audit did not touch.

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

## Open questions

- None before approval. Places where a standard primitive does not fit will be listed here as
  they are found.
