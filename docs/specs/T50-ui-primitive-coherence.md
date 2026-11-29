# T50 — UI Primitive Coherence

Status: Complete
Completed: 2026-11-24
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

## Open questions

- None before approval. Places where a standard primitive does not fit will be listed here as
  they are found.

## Current Decisions and Verification Boundaries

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

## Evidence Archive

See [T50 history and verification](../evidence/T50-ui-primitive-coherence.md) for progress,
commands, results, failures and verification limits.
