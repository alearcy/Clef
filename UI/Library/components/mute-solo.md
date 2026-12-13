---
name: Mute and solo
kind: component
kit: composer::style::MuteSoloButton (colours::solo, colours::oxblood)
status: kit
source: [Source/Arrangement*.cpp, Source/Mixer.cpp] (subclasses for sweep gestures)
tokens: [oxblood, solo, field, text, controlEdge]
used-in: [track-header, channel-strip, mixer]
snapshot: snapshots/shared-controls.png
---

# Mute and solo

## Purpose
The only two lamps of headers and strips.

## Anatomy
Small "M" and "S" buttons. Off: `field`/`panel` fill, `text` letter. On: mute `oxblood` fill with a
light letter, solo `solo` yellow with a dark letter. The master has MONO (44 wide) instead of solo.

## Metrics
Bold body type on all three surfaces. Track header targets start at 22 × 20 and expand
in [wide headers](../views/track-header.md). Mixer strip rows are 22 px high.

## Behaviour
Registry commands per track; mixer strips support a sweep gesture across strips. Never repeated
beside the track title when M/S are already shown below.

## Do / Don't
- Don't use oxblood or yellow for anything else in a header or strip.

Raised (UI10 Fix 7): a body 2 px shorter than its bounds with a 1-pixel top light and a soft 2-pixel shadow under it (`paintControlBody`, `ControlDepth::raised`); hover adds the `controlEdge` edge; lit or pressed keeps the body and shadow and drops the top light; disabled is flat `panel` with a `divider` edge. See control depth in [foundations](../foundations.md).

D81: the [freeze button](freeze-button.md) sits beside M and S with the same body and is the third filled lamp.
