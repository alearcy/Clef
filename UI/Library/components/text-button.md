---
name: Text button
kind: component
kit: composer::style::LookAndFeel::drawButtonBackground / drawButtonText
status: kit
tokens: [field, peacock, text, disabled, controlEdge]
used-in: [settings, startup, side-drawers, fx-rack, transport-bar, callout]
snapshot: snapshots/settings.png
---

# Text button

## Purpose
A flat labelled button for actions that need words (Open…, Replace…, Store A, TAP, READ).

## Anatomy
`juce::TextButton` under the kit `LookAndFeel`: `field` fill, 4-pixel corners, label in `text` at
body or small size. **Primary** variant: `peacock` fill with `foregroundFor` label (one per surface,
e.g. "Open ↩" in the chooser).

## Metrics
Height `controlHeight` (24), or 22–26 inside rows. Horizontal padding 8. TAP and READ are 44 × 24.

## States
hover lifts the fill; down darkens; disabled `disabled` label; a toggle-style text button is lit
with `peacock` fill (READ while automation read is on).
- Motion (UI13): rest, hover, lit and focus fade into each other over `fast`; a press lands at
  once and lifts with the same fade.

## Do / Don't
- Do use a [tool button](tool-button.md) when a glyph says it; a text button only when words are
  needed.
- Don't use it for an option among a few: that is a [segmented control](segmented-control.md).
- Don't colour it with a track colour.

Use the shared flat body and states from [foundations](../foundations.md#depth).

Caption centring (UI11): words are centred with `style::captionBody` — the visible body, 1 px up
because the system font's capitals sit below the middle of their line. Horizontal padding is at least 2.
