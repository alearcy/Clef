---
name: Checkbox
kind: component
kit: composer::style::LookAndFeel::drawToggleButton
status: kit
tokens: [field, accent, text, controlEdge]
used-in: [fx-rack, settings, transcription, stem-separation, import-session, callout]
snapshot: snapshots/settings.png
---

# Checkbox

## Purpose
A boolean setting with a visible label ("Skip first note", settings switches).

## Anatomy
`juce::ToggleButton`: a small `field` box with a `controlEdge` edge, an `accent` check when on, the label
to its right in `text`.

A list row that is a whole checkbox (D150's output list) draws the same box with `style::paintCheckbox(g, box, ticked, enabled, hover)`.

## Behaviour
Changing it invokes a registry command (one per row when it belongs to a row, as in the Articulation
Split), so it can be bound to a key; the tooltip shows the live binding.

## Do / Don't
- Don't use a checkbox for a mode with more than two values; use a segmented control.

The box keeps its 1-pixel `controlEdge` edge (`divider` while disabled). See control depth in [foundations](../foundations.md).
