---
name: Track lanes
kind: view
kit: colours::automationHeader/automationLane/automationOutside, roll::laneGutterHeight
status: app-local
source: [Source/AutomationLane.cpp, Source/AutomationControls.h, Source/Arrangement*.cpp, Source/PinnedMacros.h, Source/AudioTakes.h]
components: [segmented-control, chip, knob-cell, text-field, range-overlay, colour-picker, menus]
snapshot: snapshots/track-lanes.png
---

# Track lanes

Lanes recessed directly under their owner track. Each opens with a 4-pixel `panel` gutter that also
crosses the header column; the seam under a lane resizes it within the track heights (24–320).

## Automation lane (D61, D62)
Header on `automationHeader`, indented one step, continuing the owner track's 4-pixel track-colour
stripe uninterrupted across the 4-pixel gutter whenever the track has a colour. Row 1: parameter name ▾
(picker), R (lane read, `peacock` when on), ✕ (hide). Row 2: Region | Track
[segments](../components/segmented-control.md) and the value at the playhead with units. A 40-pixel
lane keeps one row. Band on `automationLane`: the curve in the track colour (or the lane's own
colour) over a 22 % fill, ringed points, oxblood selected points, a hollow 4-pixel bend handle
(smaller than the 7-pixel points) at each segment's middle, held steps for discrete parameters, `disabled` when R is off. Region lanes
paint each part as a 10 % band, `automationOutside` elsewhere with the Track curve as a dashed
`disabled` guide. While writing: a 2-pixel `danger` stroke behind the playhead, "· writing" in the
header. "+ Add lane" sits alone in a 28-pixel gap under the last lane, flat 11-px `secondary` text.

## Take lane (D66)
40-pixel `automationLane` band, header indented with the 2-pixel stripe, "Take n" (11 bold) and
"Plays …" (10 `secondary`), ▾ lane menu. 8 % track-colour band per take, 24 % where the comp plays
it. Comp by Select drag (range overlay with an `accent` readout chip), cuts dragged at ↔ edges.

### Audio take lanes (D76)
The same lane for audio parts with takes (and for MIDI and audio takes together on a MIDI track). The band
draws the take's waveform in the track colour brightened 35 %, at full strength where the comp plays it and
at 35 % elsewhere; a take gain other than 0 dB repeats as an 11-px `field` chip at the lane's right edge. The
header adds, right to left before ▾: S (Solo take, an 18 × 16 flat `field` body, lit `peacock` with a
`text` S) and, on two-line lanes, the take gain as the kit
[value slider](../components/fader.md#value-slider) (bipolar, −30…+12 dB, text "−1.5 dB"); a take group shows the link
glyph (two 6 × 4.6 rounded rings, `secondary`) and its size after the name. Cmd-drag on a lane slips the
take: the audio follows, its former place stays as a 15 % outline, readout chip "Slip −0.0.720 · −375 ms · grid".
The part on the track draws the comp's waveform section by section, D66's dashed cuts and captions, and each
cut's crossfade: a 10 × 8 X in the part's ink under the name row while narrower than 8 px, else D70's
crossfade drawing (25 % `background` box, both curves) with 2-px `accent` edges while hovered; dragging an
edge shows "Crossfade 120 ms · Equal power" inside the part. A soloed track shows "Solo Take n" in `accent`
at the part's bottom right and hides the crossfade marks.

## Macro lane (D59.2)
A recessed `canvas` band with the track stripe, "MACROS" caption and 56 × 64
[knob cells](../components/knob-cell.md) in rows as wide as the header.
