---
name: Width knob
kind: component
kit: composer::style::WidthKnob (paintWidthKnob); app ChannelStrip::WidthKnob sets range and text
status: kit
source: [Source/ChannelStrip.cpp] (range, default, description)
tokens: [cap, accent, capDark]
used-in: [channel-strip, mixer]
snapshot: snapshots/shared-controls.png
---

# Width knob

## Purpose
Stereo width, drawn as what it does.

## Anatomy
No pointer: a fan of sound from below the centre, one upright ray at mono, open to 60 degrees each
side at full width, with two wavefronts across a flat 32% tint.

## Behaviour
The fan glides to a new value (vblank easing) instead of jumping. Reset on double-click. The master
has no width knob.
