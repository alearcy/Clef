---
name: Segmented control
kind: component
kit: composer::style::SegmentedControl
status: mixed
source: [Source/AutomationControls.cpp (Region | Track), Source/RackEditor* (node modes)]
tokens: [field, peacock, text, controlEdge, accent, divider]
used-in: [side-drawers, settings, track-lanes, fx-rack]
snapshot: snapshots/shared-controls.png
---

# Segmented control

## Purpose
An exclusive choice among two to four options shown at once: Tracks | Racks | Plugins, Region |
Track, Show chooser | Reopen last | Start empty, LFO shapes, Arpeggiator modes.

## Anatomy
Flat [text buttons](text-button.md) side by side, no well: the chosen one `peacock` with a `foregroundFor`
label, the others `field` with a `text` label. Segments may be glyphs (LFO shapes) with the name in the tooltip.

## Metrics
Row height of its context (22–24). Equal-width segments, `segmentGap` (4) apart.

## States
hover adds the `controlEdge` edge, keyboard focus the `accent` edge; disabled segments are flat `panel` with a `divider` edge and are skipped by the keyboard; a segment
that applies only in another mode stays in place, dimmed, with a hint ("Notes mode only").

## Behaviour
Each segment is a registry command or a session edit with undo, as its owner defines.

## Do / Don't
- Don't use more than four segments; use a [menu button](menu-button.md).
- Keep the buttons separate with a clear gap between adjacent choices.

## Adoption
The Browser segments and Settings › Startup use the kit control since UI10.3 (Startup used to light `field` instead of peacock). The automation lane's Region | Track pair and the rack node mode rows still lay out their own TextButtons, painted by the same kit LookAndFeel colours; they move with their surfaces.

## Code
```cpp
composer::style::SegmentedControl segments { { "Tracks", "Racks", "Plugins" } };
segments.onSelect = [this](int i) { commands.invoke(segmentCommands[i]); };
segments.setSelected(shown); // the host reports the value back
```
