---
name: Channel strip
kind: view
kit: paintChannelBackground, paintLevelMeter, paintChannelName, ChannelNameLabel, inspectorWidth
status: mixed
source: [Source/ChannelStrip.cpp, Source/ChannelStrip.h]
components: [slot-button, power-button, tap-button, knob, width-knob, fader, level-meter, mute-solo, track-state-button, automation-mode-chip, menu-button, text-field, caption-and-heading]
snapshot: snapshots/channel-strip.png
---

# Channel strip

## Purpose
The selected channel and the channel it feeds, in the left drawer (`inspectorWidth` 208), scrolling as one. The viewport has 6 px outside corners, independent of scrolling.
Approved mockup (D109): https://claude.ai/artifact/MYusqMeeByToUCuBPGRSbx

## Anatomy (D109)
**Header**, 8 px side insets, full width, selected channel only: name row (the track's 20-px [icon](../components/icons.md#track-icons-d149) first when it has one, D149, `snapshots/track-icons-strip.png`; a double-click opens the picker) with arm, monitor and freeze (D81, on a part track; audio monitoring on an audio
track, whose arm is unavailable); TRACK (record mode "Global (Merge) ▾" for MIDI and audio tracks, D78's
"Transpose" caption with a *Follow* [checkbox](../components/checkbox.md), the "Delay" field and − / +,
Chain and PDC wait readouts, Lanes). Captions use a 62-pixel column.

**Two columns** under it, 98 wide with 4 pixels of `background` between them, 5-pixel side padding, built
like [mixer](mixer.md) strips. Left: the selected channel. Right: its output (bus, else master), or the send
chosen on the left; empty for the master. Top to bottom: input (none on the master), the ARA slot on an audio track (D123, [slot button](../components/slot-button.md)), trim (34 knob + value),
inserts (20-pixel slot + 14 power; the slot shows the plugin name, "FX n: name" in title and tooltip; a
latency line only when the plugin declares one; "+"), sends (tap, level knob, dB above; slot and power below;
then the empty send as on a mixer strip: its upper row disabled at 0 dB and a "+" slot that opens the sends
menu, to an FX or a bus track), automation mode chip, pan and width (master: pan), fader 38 wide with its dB
scale and 14-pixel meter, dB readout, M / S (MONO on master), output, name box tinted like the mixer's.
No written headings: sections are 12 px apart and start at the same height in both columns. The left send or
Output button that feeds the right column carries the [selection edge](../components/selection-edge.md).

## Rules
- Neutral surface: no stripe, no colour wash; the [selection edge](../components/selection-edge.md)
  only. MIDI tracks label the first slot **Plugin**. M/S appear once per channel.
- The columns take two thirds of the drawer, through the fader (never under 208), on its bottom edge; the
  spare space stays empty under the header.
- Every section stays reachable by scrolling; a hidden drawer gives its width back.

## Freeze point (D81)
On a track that holds parts the INSERTS list carries one **freeze point** row (16 high): the `freeze` icon (11 px),
"FREEZE POINT" in 11-px bold `accent` and a 1-px `accent` line to the right edge, dashed while the track is live and
solid while it is frozen. It sits after the last insert by default and is dragged between the inserts like a slot (a
2-pixel `accent` bar shows where it lands; right under the Plugin slot freezes the instrument only); `Move Freeze
Point Earlier / Later` do the same from the keyboard. One undo step; it does not move while the track is frozen.
Slots above the point of a frozen track are unloaded and locked: disabled (flat `panel`, `divider` edge, `disabled`
label ending in "· frozen"), power off and disabled, no latency row, tooltip "Track is frozen. Unfreeze to edit."
Slots below it stay live. Snapshots `snapshots/freeze-point-live.png`, `snapshots/freeze-point-frozen.png`.

## Disabled track (D83)
A disabled track's Plugin slot and inserts end their label with "· off" and carry the tooltip "Track is disabled.
Enable to open plugins."; a click on one shows that sentence as a call-out at the pointer instead of opening the
plugin. Bypass, order and removal stay available. Snapshot `snapshots/disable-strip.png`.

## Instrument output channel (D150)
Its header has no arm, monitor or freeze. In place of the input it has a disabled row with the output's name (in `danger` "No output 5" when it is
missing), there is no Plugin slot, and the freeze point works as on its instrument.

## Linked MIDI track (D151)
[D151](https://claude.ai/artifact/LriNwLTwd4vrSxro5vDbYo); snapshots `snapshots/linked-tracks-strip.png`, `linked-tracks-strip-frozen.png`, `linked-tracks-strip-lost.png`. Only what concerns
MIDI: the Track block without the latency rows, the MIDI input, the instrument slot (lit, the name of the instrument's track; "No instrument" in
`danger`; "Strings · frozen" locked), the channel slot "Channel 3 ▾", then mute, solo and the name at the foot. A click on the instrument slot opens
the instrument's window, a right click its menu; the channel slot opens the [call-out](../components/callout.md) that links the track. The second
column is the instrument's track, whatever the linked track's own output is, and is empty when the instrument is lost.
