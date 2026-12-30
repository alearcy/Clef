---
name: Value bar
kind: component
kit: composer::style::ValueBar
status: kit
source: [Source/OrchestraView.cpp]
tokens: [field, peacock, text, disabled, accent]
used-in: [orchestra]
snapshot: snapshots/orchestra-audio.png
---

# Value bar

## Purpose
One value of a narrow panel, on a single line: the name and the value sit inside the bar that sets it (D154). Where there is room
for a label column, use the [value slider](fader.md#value-slider).

## Metrics
As wide as its panel, 26 high, `controlRadius`; text inset 8.

## States
- The `peacock` fill goes from the minimum to the value; over or dragged it is slightly lighter.
- "Custom" replaces the value when it was set elsewhere to something the bar cannot name; the fill is at the nearest value.
- Disabled: the fill is faint and the text `disabled`. Keyboard focus: an `accent` edge.

## Behaviour
A click sets the value there and a drag follows the pointer, finely with Shift. A double-click on the value types it
(Return or a click elsewhere keeps it, Escape does not); elsewhere on the bar it returns to the default. The arrow keys step. The scroll wheel does nothing, so scrolling a panel never changes a value. A drag is one undo step for its host.
