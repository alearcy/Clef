---
name: Project overview
kind: component
kit: none
status: app-local
source: [Source/ProjectOverview.h]
tokens: [canvas, divider, accent, secondary, text, danger]
used-in: [window]
snapshot: pending
---

# Project overview

## Purpose
An always-visible horizontal minimap in the bottom footer strip, between the left `i` status-info toggle and the right `ASSISTANT` / `BROWSER` controls. It lets the composer orient across the arrangement, pan horizontally, zoom by dragging viewport edges, and fit the whole project on double-click.

## Anatomy
- Flat `canvas` rounded bar (`controlRadius` corners, 26 px tall) with a 1 px `divider` border.
- **Loop band**: when loop is enabled, a subtle `accent` translucent fill across the loop span with a 2 px `accent` top accent bar.
- **Part bars**: 1–3 px horizontal bars in each track's colour, distributed vertically by musical track order (muted parts at 28 % alpha).
- **Viewport window**: a translucent `text`-tinted rectangle with a 1 px `secondary` border (turning `accent` on edge hover or active drag), clamped to a minimum 12 px grab width at deep zoom.
- **Playhead**: a 1.5 px vertical line in `text` (`danger` while recording) tracking the live playhead.

## Behaviour
- Click outside the viewport window centres the arrangement on the clicked beat and begins a pan drag immediately.
- Drag inside the viewport window pans horizontally.
- Drag the left or right edge (5 px hit zone, `LeftRightResizeCursor`) zooms horizontally.
- Double-click fits the whole project width.
