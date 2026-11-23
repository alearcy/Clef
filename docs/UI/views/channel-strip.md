---
name: Channel strip
kind: view
reference: paintChannelBackground, paintLevelMeter, inspectorWidth
status: mixed
impl: planned
reference-source: [Source/ChannelStrip.cpp, Source/ChannelStrip.h]
components: [slot-button, power-button, tap-button, knob, width-knob, fader, level-meter, mute-solo, track-state-button, automation-mode-chip, menu-button, text-field, caption-and-heading]
snapshot: snapshots/channel-strip.png
---

> **Legacy reference (C++).** The symbols and code here describe the original Composer
> implementation; they are not in this repository and are not an API. Clef builds this in
> Rust + egui. See [README](../README.md) and the [UI contract](../contract.md).

# Channel strip

## Purpose
The selected channel's full strip in the left drawer (`inspectorWidth` 208), one scrolling column.

## Anatomy (top to bottom, since UI10.4)
Name row with arm and monitor (audio monitoring on an audio track, whose arm is unavailable); TRACK (record mode "Global (Merge) ▾" for MIDI tracks, the "Delay"
caption with the track offset field and − / +, Chain and PDC wait readouts, Lanes); then the signal chain: INPUT (D100: the MIDI
input on a MIDI track, the physical audio input on an audio track), TRIM, INSERTS (the Plugin slot on
MIDI tracks only; an audio track's inserts start at FX 1; inserts with power and latency rows, "Add
audio effect…"), SENDS (tap glyph, name, level knob, dB readout, power), AUTOMATION (the mode chip,
full width), PAN / WIDTH, the fader with its dB scale and stereo meter and the dB readout, Mute /
Solo (Mono on master), OUTPUT. Section headings are drawn by `paintSectionHeading`; sections are
separated by spacing only; captions use a 62-pixel column. Insert and send rows keep 4 pixels
between them, so stacked slots never touch.

## Clef T15

The selected instrument channel adds a Sends section between Inserts and Pan / Width. Each
send is one line: pre/post tap, destination slot, level knob, bypass. The knob popup shows
only the live dB value and remains open while the knob is dragged. A Bus channel has Gain,
Inserts, a read-only Inputs summary, Pan / Width, fader, M / S and a fixed Master output; it
has no Plugin slot and no sends. Clicking anywhere on a strip selects the channel. See the
[mixer](mixer.md#clef-t15) for the shared layout.

## Rules
- Neutral surface: no stripe, no colour wash; the [selection edge](../components/selection-edge.md)
  only. MIDI tracks label the first slot **Plugin**. M/S appear once.
- Every section stays reachable by scrolling; a hidden drawer gives its width back.

## Clef T41 left column

The selected track's strip sits in the bottom half of the left column, under the inspector, and
scrolls vertically. It is the mixer's own strip (`App::selected_strip`), so every control and
event behaves as in the mixer. It draws no selection edge, since it always shows the selected
track. With no track selected the half shows "No track selected".

### T41 round 2

The left drawer shows two strips side by side: the selected track's and its output
destination's (its bus, else Master), both the mixer's own strips.

Every strip keeps the same section heights so the two strips line up row by row: a strip
without a Plugin slot (audio track, bus, Master) keeps that insert row empty, Master reserves
the M / S row, and every Output field is the same full-width field.

## Clef T14 audio inspector

[T14](../../specs/T14-audio-recording.md) U2: for an audio track the inspector's Instrument and
Recording blocks give way to **Audio Input**: an Input menu button ("No input", then the input
channels, or channel pairs for a stereo track, that the running input offers), Format
(Mono | Stereo segmented control; a width that no longer fits moves the input to the first
channel), Monitor (Off | Auto | On) and, while the track monitors, the caption
"Monitor latency N.N ms". Each change is one undo step. Not yet: the channel strip below still
shows the instrument Plugin slot for audio tracks.
