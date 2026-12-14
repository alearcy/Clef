---
name: Project tabs
kind: component
kit: composer::style::ProjectTabRow (D111)
status: kit
tokens: [background, panel, field, text, secondary, disabled, accent, danger, peacock]
used-in: [window]
snapshot: snapshots/ui17-light.png
---

# Project tabs

## Purpose
One tab per open project, in a row of its own between the title bar and the transport. The row is always
shown. These are not the [lower-panel tabs](tabs.md).

## Metrics
Row 30 high on `background`, `workspacePadding` at the sides, 2 between tabs. Tabs are 120–240 wide with
6-pixel top corners; the front tab is the full 30 high, the others 26. 13-px (`heading`) names. Trailing slot
16 wide; the new-project and overflow glyphs are 12 pixels in a button of their own.

## States
- Front: `panel` and bold `text`. On macOS, the tab joins the transport with
  6 px concave shoulders. At the left edge, the bar continues the tab edge
  without a notch. A 2 px `danger` stripe appears while recording.
- Background: flat, name `secondary`; `field` and `text` on hover.
- Unsaved: an 8-pixel `secondary` dot in the trailing slot; recording: a `danger` dot.
- Loading: a short `peacock` bar in the trailing slot.
- Hover or front: the close glyph takes the trailing slot (never while recording or loading).
- Clean background tab: its Go to tab shortcut, 11 px `disabled`.
- Locked (the front project records): the other tabs and `+` are disabled.
- Overflow: tabs shrink to 120, then a `chevronDown` button at the right lists every open project; the
  front tab stays among those shown.
- Keyboard focus: an `accent` edge.

## Behaviour
A click selects; the close glyph closes without selecting; `+` opens a new tab with the startup chooser on
Recent. Every action is also a registry command (New project tab, Next, Previous, Go to tab 1–9, Close).
- Motion (UI13): switching or adding a project cross-fades the window content (`base`).
