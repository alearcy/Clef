---
name: Tap button
kind: component
reference: composer::style::TapButton (Icon::sendPre / sendPost)
status: shared
impl: gallery
tokens: [text, accent]
used-in: [channel-strip, mixer]
snapshot: snapshots/egui/t18-tap-button-1024.png
api: ui::primitives::tap_button::tap_button
evidence: [t18-tap-button]
---

> **Legacy reference (C++).** The symbols and code here describe the original Composer
> implementation; they are not in this repository and are not an API. Clef builds this in
> Rust + egui. See [README](../README.md) and the [UI contract](../contract.md).

# Tap button

## Purpose
A send's pre/post-fader switch as a glyph: the tap branches above the fader cap for pre, below it
for post. Toggle on = pre-fader.

## Metrics
12 wide in mixer send rows, 22 in the channel strip.

## Do / Don't

## Clef Rust/egui — T50

**API**

```rust
pub fn tap_button(ui: &mut egui::Ui, name: &str, pre: bool, width: f32, height: f32, enabled: bool)
    -> egui::Response;
```

A glyph toggle without a body: `Icon::SendPre` (the send branches above the fader cap) while
`pre`, `Icon::SendPost` otherwise. `NARROW` (12) wide in a mixer send row; the caller gives the
row height. Glyph `secondary` at rest, `text` on hover with the field hover fill, `accent`
while pre, `disabled` when disabled; a 1-point `accent` edge on keyboard focus. Space and Return
toggle. Accessible name "{name} pre-fader", exposed as selected while pre; the tooltip says what
a click does. States in the gallery: post, pre, disabled, disabled pre.
