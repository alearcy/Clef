---
name: Disable button
kind: component
kit: composer::style::DisableButton
status: kit
source: [Source/Arrangement*.cpp, Source/Mixer.cpp] (callers)
tokens: [field, secondary, text, disabled, panel, divider]
used-in: [track-header, mixer]
snapshot: snapshots/disable-headers.png
snapshots: [snapshots/disable-mixer.png]
---

# Disable button (D83)

## Purpose
Disables and enables a track (its plugins unload, it is silent, its parts stay editable), or a visual folder and
everything in it. Approved board 1 of [D83 Disable Track](https://claude.ai/artifact/FBjkMPtdGhC5oNmqmEYnon)
(2026-11-20, "Approvo tutto").

## Anatomy
A flat button with the body and size of [mute and solo](mute-solo.md), holding the power glyph
(`strokePowerGlyph`, 13 px).

| State | Rendering |
| --- | --- |
| enabled | `field` body, `text` glyph: quiet, most rows look like this. Tooltip "Disable track" |
| disabled | `secondary` fill, dark glyph (`foregroundFor(secondary)`): the fourth filled lamp, apart from mute oxblood, solo yellow and freeze accent. Tooltip "Enable track" |
| disabled by folder | unavailable (flat `panel`, `divider` edge), `secondary` glyph and a folder mark on a `panel` knock-out in the lower right corner (`setByFolder`). Tooltip "Disabled by folder <name>" |
| unavailable | flat `panel`, `divider` edge, `disabled` glyph: a frozen track (tooltip "Frozen. Unfreeze to disable"), recording |

The master has no disable button.

## Metrics
22 × 20 in track headers, in its own column (`HeaderSlot::power`) between monitor and freeze, on every row kind but
the master (visual folder rows too). In a mixer strip it leads the M / S row, in thirds (quarters with freeze only when the TRACK
section is hidden on a part track).

## Behaviour
Runs the registry command `Toggle Track Enabled` on the clicked track, or on every selected track when the clicked
one is among them: while any of them can be disabled they are disabled, otherwise they are enabled. A bus folder's
bus row acts on its folder. A visual folder row's button acts on that folder. The state comes from the session.
