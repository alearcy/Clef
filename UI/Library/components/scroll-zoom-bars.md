---
name: Scroll and zoom bars
kind: component
kit: composer::style::LookAndFeel::drawScrollbar; app ZoomScrollBars (Source/ZoomScrollBars.h)
status: mixed
tokens: [field, secondary, text]
used-in: [arrangement, piano-roll, mixer]
snapshot: snapshots/waveform-zoom.png
---

# Scroll and zoom bars

## Purpose
Always-visible scroll bars on editing surfaces, carrying their zoom buttons.

## Anatomy
Horizontal bar ending with `minus`/`plus` horizontal zoom glyphs at its right; vertical bar with
vertical `minus`/`plus` stacked at its bottom. The corner between them stays empty, except in the
arrangement, where `setCorner` places the waveform zoom glyph (D05 refinement, see
[arrangement](../views/arrangement.md)).

## Metrics
24 px strips and square zoom buttons, with a 4 px gap between targets
including the corner. The actual thumb stays centred and at most 8 px
thick. The waveform uses the 18 px audio glyph at the same size as the tools.

## Behaviour
⌘-wheel zooms horizontally and ⌘⇧-wheel vertically at the pointer. A horizontal wheel zoom follows each event's
delta continuously (×1.25 per 0.05 of delta); the buttons and the vertical zoom move in whole steps. An owner
whose content is a window of a longer axis (the arrangement, D105) gives the bar the whole width and the view's
position through `horizontalAxis` and takes its moves through `onHorizontalScroll`. Fit-to-width and fit-to-height
live as glyph buttons in the [tool row](../views/tool-row.md), never zoom in a toolbar.
