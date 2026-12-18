---
name: Performance readout
kind: component
kit: composer::style::PerformanceReadout (paintPerformance)
status: kit
tokens: [secondary, field, accent, danger, controlEdge]
used-in: [transport-bar]
snapshot: snapshots/audio-diagnostics-readout.png, snapshots/audio-diagnostics-readout-dropouts.png
---

# Performance readout

Compact CPU / Disk in the transport bar, from real supplied data only. Missing data renders as a dash;
never fictional values.

## D135 (approved [mockup](https://claude.ai/artifact/SGhxzWUpNeTt6FbXwpcRNe), boards 1–2)
- A button (`PerformanceReadout`), 130 wide and the transport's 28 high, right-aligned before the view buttons.
- CPU is the engine load: the share of each device block's budget the engine used, smoothed. Disk is Tracktion's
  file-reading time in the last block over the budget.
- Once a driver dropout or engine overrun happened since the reset, a 14-px warning glyph and the count (bold 12 px,
  `danger`, "999+" beyond) follow the bars in 40 more pixels, and a 1-px `controlEdge` outline stays on.
- Tooltip "48 kHz · 256 samples · budget 5.33 ms — Show Audio Diagnostics (⌥⌘D)" with the live binding. A click runs
  Show Audio Diagnostics, which opens the [call-out](callout.md#audio-diagnostics-d135-sourceaudiodiagnosticsviewh).
