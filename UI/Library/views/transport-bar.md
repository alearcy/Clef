---
name: Transport bar
kind: view
kit: composer::style::paintTransportBar, ToolButton, paintSegmentDisplay, paintPerformance
status: mixed
source: [Source/MainComponent.cpp]
components: [tool-button, segment-display, text-button, chip, performance-readout, menu-button]
snapshot: snapshots/transport-bar.png
---

# Transport bar

## Anatomy, left to right
Back to start, Play (with a caret in its own 16-pixel slot opening the play-start menu), Stop,
Record, Capture MIDI (back chevron + record dot: `disabled` when nothing is buffered, `accent` when a
phrase is ready, never a second red lamp), the global record-mode chip "REC Merge ▾" (24 high, D66
colours: Merge `secondary`, New take `accent`, Replace `danger`), Punch, Loop (`solo` yellow when on), Metronome, Click,
READ (44 × 24 text button, `peacock` while automation read is on), BPM, TAP, the Conductor glyph,
the bars and time [segment displays](../components/segment-display.md), the device format display, CPU/Disk,
then (D121) the view switch SEQUENCER | EDITOR | FX RACKS and, after a wider gap, the MIXER toggle
([tabs](../components/tabs.md) style), Commands… and the settings glyph.

## Lamps
Play accent green while running; Record `danger` while recording; everything else `accent` when
active. A lit lamp stays lit while disabled.

## Rules
- One row; it never grows a second row. At narrow widths the device format turns compact, then hides, then the
  time counter yields; at the minimum width the format word narrows.
- Every control is a registry command with its live shortcut in the tooltip.
