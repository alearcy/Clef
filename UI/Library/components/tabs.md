---
name: Tabs
kind: component
kit: composer::style::TextToggle (since UI10.3; drawTabButton kept for JUCE tab bars)
status: kit
tokens: [panel, field, text, secondary, accent]
used-in: [window]
snapshot: snapshots/shared-controls.png
---

# Tabs

## Purpose
D121: switches the arrangement's area between Sequencer, Editor and FX Racks; MIXER, after a wider
(23-pixel) gap, opens or closes the lower panel. They sit at the right of the transport bar, before
Commands… and MONITOR FX.

## Metrics
Text width plus 20 pixels × 26 each, 13-px (`body`) text.

## Current (UI10.3, 2026-11-11)
The tabs become flat text like BROWSER: SEQUENCER · EDITOR · FX RACKS · MIXER in 13-px (`body`) uppercase, `secondary`
off, `accent` for the shown view (and MIXER while the mixer is open), `text` on hover, a 1 × 12-pixel `divider` between items, 26-pixel
hit targets with 10-pixel padding, keyboard focus an `accent` edge.

ASSISTANT | BROWSER at the right of the status row use the same targets, gap and divider tick (UI11).
- Motion (UI13): hover and the front tab fade (`fast`); a view switch animates over `slow` (D121).

## Legacy tab painter (drawTabButton)
Front tab `peacock` with `text`; others `panel` with `secondary`, `field` on hover; keyboard focus an
`accent` edge. Each tab is a registry command.
