---
name: Hierarchy rail
kind: component
kit: composer::style::paintGroupRail
status: kit
tokens: [accent]
used-in: [track-header]
snapshot: snapshots/kit-gallery.png
---

# Hierarchy rail

In the header gutter, each enclosing folder fills its indent band with a subtle tinted canvas
recess, draws a continuous 3-pixel rail at that folder's indent in its colour (accent when
uncoloured), and closes the last visible descendant with a 2-pixel bottom bracket foot. Nested
headers step right 14 pixels per folder depth as a whole, so no control crosses the gutter. The
mixer uses no group rail.
