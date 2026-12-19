---
name: Transport bar
kind: view
kit: composer::style::paintTransportBar, ToolButton, paintSegmentDisplay, paintPerformance
status: mixed
source: [Source/MainComponent.cpp, Source/MainComponentLayout.cpp]
components: [tool-button, segment-display, text-button, chip, performance-readout, menu-button]
snapshot: snapshots/transport-bar.png, snapshots/ui15-transport-wide.png
---

# Transport bar

## Anatomy, left to right
Back to start, Play (with a caret in its own 16-pixel slot opening the play-start menu), Stop,
Record, Capture MIDI (back chevron + record dot: `disabled` when nothing is buffered, `accent` when a
phrase is ready, never a second red lamp), the global record-mode chip "REC Merge ▾" (24 high, D66
colours: Merge `secondary`, New take `accent`, Replace `danger`), Punch, Loop (`solo` yellow when on), Metronome, Click,
READ (44 × 24 text button, `peacock` while automation read is on), BPM, TAP, the Conductor glyph,
the bars and time [segment displays](../components/segment-display.md), the device format display, the
[Performance readout](../components/performance-readout.md) (D135, right-aligned before the views), the [view switch and Mixer](../components/tabs.md),
Commands… and Monitor FX with its power button on macOS.

The flat bar is 46 px high with 6 px corners and 8 px side insets. Both
positions and the audio format use flat seven-segment figures. The active
project tab joins the bar on macOS. Allow 4 px between transport tools (2 px below
1040 px window width), with Play and its caret joined. Navigation switches to icons
when the labels would push out the time counter, then moves below if the
primary position would be obscured.

## Lamps
Play accent green while running; Record `danger` while recording; everything else `accent` when
active. A lit lamp stays lit while disabled.

## Rules
- One row; it never grows a second row. The Performance readout keeps its place; at narrow widths the device format
  turns compact, then hides, then the time counter yields, and only then the readout; at the minimum width the format
  word narrows.
- Every control is a registry command with its live shortcut in the tooltip.
