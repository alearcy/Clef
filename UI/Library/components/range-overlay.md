---
name: Range overlay
kind: component
kit: composer::style::paintRangeOverlay
status: kit
tokens: [accent]
used-in: [arrangement, piano-roll, mixer, track-lanes, fx-rack]
snapshot: snapshots/range-overlay.png
---

# Range overlay

The one marquee and range selection look: `accent` at 16 % with a 55 % edge when focused, 10 % and 35 %
otherwise. Used for the D112 time range, part
marquees, lane ranges, take comps, node marquees and mixer strip ranges. A readout chip (11 px,
`accent`) may ride on it ("Take 2 · 12.1.000 → 13.3.000"). Never a foreign selection hue.
