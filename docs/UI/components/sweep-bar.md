---
name: Sweep bar
kind: component
reference: composer::style::paintSweepBar, composer::style::sweepSeconds
status: shared
impl: gallery
tokens: [field, accent]
used-in: [startup, ara-editor, multitrack-session, settings]
snapshot: snapshots/egui/t18-sweep-bar-1024.png
api: ui::primitives::sweep_bar::sweep_bar
evidence: [t18-sweep-bar, the_highlight_crosses_once_per_sweep_and_eases_at_both_ends]
---

> **Legacy reference (C++).** The symbols and code here describe the original Composer
> implementation; they are not in this repository and are not an API. Clef builds this in
> Rust + egui. See [README](../README.md) and the [UI contract](../contract.md).

# Sweep bar

## Purpose
Indeterminate progress for work whose length is not known: the session loading at launch (D97) and Render ARA to
Audio (D87).

## Anatomy
A 4-px `field` track with 2-px corners; a highlight 30 % of its width, `accent` fading to nothing at both ends,
crosses it left to right once every 1.6 s (`sweepSeconds`), eased at both ends.

## Behaviour
The owner repaints only the bar, 60 times a second, and passes the phase (0…1 through one sweep). It pauses while
the message thread is blocked.

## Do / Don't
- Don't use it where a proportion is known (an import, a stretch being prepared): show that proportion.

## Code
```cpp
style::paintSweepBar(g, bar, std::fmod(seconds, style::sweepSeconds) / style::sweepSeconds);
```

## Clef Rust/egui — T50

**API**

```rust
pub fn sweep_bar(ui: &mut egui::Ui, width: f32, name: &str) -> egui::Response;
pub fn phase(seconds: f64) -> f32; // the highlight's place, 0…1, eased at both ends
```

The one busy indicator; Clef has no spinner. 4 points high (`HEIGHT`), `WIDTH` (48) beside a
caption or any width the owner gives. The bar repaints itself while visible. `name` is the
accessible name ("Scanning plugins"), exposed as a progress indicator. Used for the plugin scan
(New Tracks, Choose Instrument), the project title's "Working…" and the device refresh in
Settings. The insert slot keeps its own small activity mark inside `primitives/inserts.rs`: the
bar does not fit a 20-point slot row (T50 exception).
