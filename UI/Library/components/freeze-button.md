---
name: Freeze button
kind: component
kit: composer::style::FreezeButton, composer::style::Icon::freeze
status: kit
source: [Source/Arrangement*.cpp, Source/Mixer.cpp] (callers)
tokens: [field, accent, text, disabled, danger, panel, controlEdge]
used-in: [track-header, mixer]
snapshot: snapshots/freeze-headers.png
---

# Freeze button (D81)

## Purpose
Freezes and unfreezes a track that holds parts. Approved board 1 of
[D81 Freeze Track](https://claude.ai/artifact/CbXZB1zBiXYCMbFjWc4yMP); the composer asked for the snowflake inside a
button like M and S (2026-11-20).

## Anatomy
A flat button with the body and size of [mute and solo](mute-solo.md), holding the `freeze` icon (a
snowflake, 13 px) instead of a letter.

| State | Rendering |
| --- | --- |
| live | `field` body, `text` glyph. Tooltip "Freeze track" |
| frozen | `accent` fill, dark glyph (`foregroundFor(accent)`); the third filled lamp of a header or strip, apart from mute oxblood and solo yellow. Tooltip "Unfreeze track" |
| out of date | frozen, plus an 8-px bold `danger` "!" on a `panel` knock-out in the lower right corner (`setStale`). Tooltip "Freeze is out of date" |
| unavailable | disabled: flat `panel`, `divider` edge, `disabled` glyph; the tooltip gives the reason (no parts, a plugin feeding other channels, recording…) |

Bus, FX, folder and master rows have no freeze button; their column stays empty.

## Metrics
22 × 20 in track headers, in its own column between monitor and M. In a mixer strip it shares the M / S row in thirds.

## Behaviour
Runs the registry command `Toggle Freeze` on the clicked track, or on every selected track when the clicked one is
among them: the live ones freeze; when every one that can freeze is frozen, they unfreeze. The state comes from the
session, never from the click.
