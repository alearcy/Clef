---
name: Colour picker
kind: component
kit: none (JUCE ColourSelector lives in juce_gui_extra, which the kit does not link)
status: app-local
source: [Source/ColourPicker.h] (hosted by Arrangement::chooseColour for every surface)
tokens: [panel, field, text]
used-in: [track-header, arrangement, track-lanes, fx-rack, mixer]
snapshot: snapshots/colour-picker.png
---

# Colour picker

## Purpose
The one way to choose any colour: tracks, folders, markers, arrangement blocks, automation lanes,
articulation rows.

## Behaviour
OK commits once (one undo step); Cancel or Escape discards. The context menu of a coloured item
offers "Use track colour" (or the owner's default) to clear its own colour.

## Favourites
A row of 20-pixel swatches under the selector holds the composer's own favourite colours (at most 16, for every
project on this computer). "+" first saves the shown colour (disabled when it is already a favourite or the row is
full); a click on a swatch previews it in the selector (OK still applies); right-click removes it. The shown colour's
swatch has a 2-pixel `accent` ring, others a `divider` edge (`text` on hover). Composer request 2026-12-21: a colour
was otherwise reused by copying its hex value.

## Do / Don't
- Never a fixed swatch list (the favourites are the composer's own) or a second picker.

Since UI10.3 the picker content is its own component, `composer::ColourPicker` (`onApply`, `onCancel`), in `Source/ColourPicker.h`; `Arrangement::chooseColour` hosts it in one dialog window for every surface.
