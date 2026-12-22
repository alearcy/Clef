---
name: Segment display
kind: component
kit: composer::style::paintSegmentDisplay
status: kit
tokens: [text, danger]
used-in: [transport-bar]
snapshot: snapshots/transport-bar.png
---

# Segment display

## Purpose
The transport's position counters, read as a pair (D57).

## Anatomy
Right-aligned seven-segment numerals directly on the panel, 16 px tall in the
standard position slots. Render only lit segments and narrow punctuation.
Each digit retains its own shape as adjacent digits change. Long sample
values fit the available width. No inset well, bevel, ghost segments or border.

## Format display (UI11)
`composer::style::FormatDisplay`: the audio device's rate, bit depth and buffer in 14 px seven-segment digits, 176 px
("48 kHz | 24 bit | 256 smp", units 10 px `secondary`) or 104 px (three numbers), each group behind a 1 × 12
`divider`. `disabled` "--" without a device (the buffer group is left out), `controlEdge` edge on hover, never
`danger`. A click runs Audio settings.

## Counter groups
The bars counter, the time counter and the format display sit 16 px apart with a 1-pixel `divider` centred in each
gap (composer request 2026-12-21), so the three read as separate groups.

## States
`text` normally, `danger` only while the transport records. While typed into, the primary slot
shows a plain [text field](text-field.md).

## Behaviour
The position counters follow the display's frame rate (UI11), not the status poll.
At the minimum window width the secondary (time) counter yields to the glyphs and returns when it
fits; the bars counter always stays.
