---
name: Tooltip
kind: component
reference: none (Clef, T50)
status: shared
impl: app
tokens: [panel, text]
used-in: [window, transport-bar, arrangement, mixer, settings]
snapshot: pending
api: ui::primitives::tooltip::{tooltip, command}
evidence: [an_unbound_command_shows_its_title_alone, raw_widgets_and_literals_stay_out_of_surfaces]
---

# Tooltip

## Purpose
The one way a surface attaches hover text to a control or a hit area.

## Behaviour
A control bound to a command reads `"{title} ({shortcut})"`; an unbound command reads its title
alone. Truncated text shows the full text. A primitive sets its own tooltip from its name; a
surface adds one only where no primitive does (a hit area, a readout it made clickable).

## Do / Don't
- Don't call `on_hover_text` in a surface; the static guard fails on it.
- Don't put a shortcut in the text by hand; pass it to `command`.

## Clef Rust/egui — T50

```rust
pub fn tooltip(response: egui::Response, text: impl Into<String>) -> egui::Response;
pub fn command(response: egui::Response, title: &str, shortcut: &str) -> egui::Response;
pub fn command_text(title: &str, shortcut: &str) -> String;
```

The look is egui's themed tooltip. It appears only on hover, so it has no gallery image
(`impl: app`).
