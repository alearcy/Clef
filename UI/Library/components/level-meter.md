---
name: Level meter
kind: component
kit: composer::style::paintLevelMeter, paintStereoMeter, LevelMeterState
status: kit
tokens: [field, divider, accent, danger, secondary]
used-in: [track-header, channel-strip, mixer]
snapshot: snapshots/kit-gallery.png
---

# Level meter

## Purpose
Post-fader level: peak, hold tick and a clipped flag.

## Anatomy
A `background` well with an `accent` fill, a 1-pixel `text` hold line and a 2-pixel `danger` clip bar at the top; stereo meters sit in a `divider` outline, except the track header's 9-pixel meter, which has none. The host supplies the facts, the kit paints them.

## Metrics
9 pixels wide at the right edge of every channel header, full row height; 14 in mixer strips beside
the fader, on the fader's own law (0 dB on the cap meets 0 dB on the meter).

## Scale
Strips draw a dB scale beside the meter (`ChannelStrip::paintMeterScale`), on the fader's own law:
6, 0, −6, −12, −24, −36, −48. The 0 dB tick is 6 pixels in `secondary`, the others 4 pixels in
`divider`; labels are 11 px `secondary` and a label that would collide with another is dropped
(ticks never are). Both strips use `ComposerStyleChannel.h` for the
14 px stereo pair, its outline and 2 px centre gap. The scale sits between fader and meter.

## Gain reduction (D140)
Every mixer strip and the channel strip carry a 5-pixel gain-reduction column 3 pixels right of the stereo
meter, on the same travel, in the same `divider` outline (`style::paintGainReduction`): a `background` well
with a `solo` (yellow) bar falling from the top, 0 to −24 dB on a linear dB scale. It is always shown;
with no plugin reporting gain reduction on the channel (today: Clef Compressor) it stays empty.

## Behaviour
Smoothing, hold timing and dB conversion stay with the host on the message thread. A clip latches
until clicked.
