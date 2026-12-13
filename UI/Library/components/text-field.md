---
name: Text field
kind: component
kit: LookAndFeel (TextEditor colours); app AmountField, inline rename editors
status: mixed
source: [Source/RackEditorDisplays.h (AmountField), Source/Arrangement*.cpp, Source/PianoRoll*, Source/MarkerList.cpp]
tokens: [field, text, accent, controlEdge]
used-in: [track-header, track-lanes, fx-rack, settings, transport-bar, channel-strip, command-palette]
snapshot: snapshots/kit-gallery.png
---

# Text field

## Purpose
Typing a name or an exact value: inline renames (tracks, parts, lanes, takes, racks), the position
counter, typed knob values, node fields, search fields.

## Anatomy
A native `juce::TextEditor` with a `field` fill and `controlEdge` edge; focus shows the `accent` edge.
Search fields carry the `search` glyph at the left.

## Behaviour
- Native editing is kept: selection, clipboard, IME, undo inside the field.
- Return commits, Escape restores the previous value; an invalid value is rejected, the previous
  complete value restored and the reason sent to the status line.
- Inline rename opens on double-click over the name, with the name's own font and position; Tab and
  Shift-Tab walk the next names in row order.
- A typed value replaces a readout in place (knob value line, counter); no popup, no second field.

## Do / Don't
- Don't open a dialog to rename.
- Don't restyle a text field with a track colour.
- Don't use a text field to enter a numeric parameter: every number is a [value slider](fader.md#value-slider), whose value text is typed in place on double-click (composer, 2026-11-13, global rule).

Use the shared flat body and states from [foundations](../foundations.md#depth).
