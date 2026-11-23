---
name: Readout chip
kind: component
reference: none (Clef, T50)
status: shared
impl: gallery
tokens: [field, text]
used-in: [arrangement, track-lanes]
snapshot: snapshots/egui/t18-readout-1024.png
api: ui::primitives::readout::readout
evidence: [t18-readout, the_chip_stays_inside_its_bounds]
---

# Readout chip

## Purpose
The value a drag is changing, shown beside the pointer or the handle: a comp range's end, a cut's
position, a slip amount, a fade length or a trim.

## Anatomy
`field` fill, 2-point corners, no edge; caption text (10) in `text`; padding 4 × 2. Not
interactive and never a control.

## Behaviour
The owner gives the left-centre anchor and the bounds; the chip moves to stay inside the bounds.
It is drawn only while the drag is in progress.

## Do / Don't
- Don't give it another fill: one look for every drag readout (the audio-part chip was `peacock`
  before T50).
- Don't use it for a value at rest; that is a caption or a value slider.

## Clef Rust/egui — T50

```rust
pub fn readout(painter: &egui::Painter, anchor: egui::Pos2, label: &str, bounds: egui::Rect)
    -> egui::Rect;
pub fn place(anchor: egui::Pos2, size: egui::Vec2, bounds: egui::Rect) -> egui::Rect;
```

Take lanes call it through `timeline::take::drag_readout` (beside the pointer); audio parts
draw it on the tooltip layer above the handle.
