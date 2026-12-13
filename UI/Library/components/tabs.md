---
name: Tabs
kind: component
kit: composer::style::TextToggle (since UI10.3; drawTabButton kept for JUCE tab bars)
status: kit
tokens: [panel, field, text, secondary, accent]
used-in: [window]
snapshot: snapshots/transport-bar.png, snapshots/ui15-transport-wide.png, snapshots/ui15-compact.png
---

# Tabs

## Purpose
SEQUENCER, EDITOR and FX RACKS switch the main view. MIXER opens the lower panel.
ASSISTANT and BROWSER open the right drawer. The same buttons, accessible
names, commands and live shortcut hints survive a change of width.

## Metrics
Navigation uses 12 px bold labels with 10 px side padding, 26 px high. The
gap is 4 px between neighbours and 12 px before Mixer. The active button
has a peacock fill and light text. Inactive buttons use secondary ink.
Hover adds a field fill and keyboard focus adds an accent outline.

## Responsive layout
The transport reserves the digital display first. Where the words would
displace the time counter the six controls show 18 px glyphs on 28 × 26
targets. If even the four view glyphs would cover the primary counter,
they move together to the left of the status message. Assistant and
Browser stay at its right. The MIDI / AUDIO pair in a hybrid track's band
retains flat text, with accent ink for the current editor.

## Legacy tab painter (drawTabButton)
Front tab `peacock` with `text`; others `panel` with `secondary`, `field` on hover; keyboard focus an
`accent` edge. Each tab is a registry command.
