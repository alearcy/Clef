---
name: Mixer
kind: view
kit: paintChannelBackground, ChannelRole, paintLevelMeter, paintChannelName, ChannelNameLabel (setShortenedLines), channelWidth, channelGap
status: mixed
source: [Source/Mixer.cpp, Source/Mixer.h, Source/ProjectSession.h (MixerSection)]
components: [search-field, slot-button, power-button, tap-button, knob, width-knob, fader, level-meter, mute-solo, track-state-button, automation-mode-chip, chip, knob-cell, range-overlay, menus]
snapshot: snapshots/mixer.png, snapshots/ui15-mixer.png
---

# Mixer

## Search row
D101: a 30-pixel row above the bank with the mixer's own [search field](../components/search-field.md)
(200 wide, at the first strip's edge, "Find channel", ⌘F right-aligned) and "N of M channels · Esc clears". It filters the bank only (folders
that enclose a match show open; a D54-hidden match shows with the `hidden` glyph and a dimmed name);
the dock never filters. Independent of the arrangement's search.

## Bank
Empty bank space (after or between the strips, never the dock): double-click creates a MIDI track,
Cmd+click an audio track, right-click opens the shared creation menu (D100, see
[track header](track-header.md)).
Strips 92 wide, touching, separated only by the `background` gap; a small bank is never stretched.
Folder children sit under their folder bar (no group rail). FX returns, buses and master dock right
with their role accents; a bus folder's bus leads its members. Send and bus-output cables hang in a
band under the strips in role accents, lit when they touch the selection. Range and marquee use the
[range overlay](../components/range-overlay.md).

## Strip, top to bottom
Scrolling part, by the **Sections** toggles (saved view state, default Inserts + Output): TRACK
(arm, monitor, then freeze on a part track; monitor: MIDI monitoring on a MIDI track, audio monitoring on an audio track), Input (2 rows
tall; one input of the track's kind, D100), Inserts start with the Plugin slot on a MIDI track and with the ARA slot on an audio track (D123, no power button; drops land after it), Trim (34 knob + value), Inserts (slot + power, 20-pixel rows), Sends
(two rows each: tap glyph, level knob and dB above; slot and power below; the empty "+" keeps the
upper row disabled). Fixed bottom, never scrolled: automation mode chip, Pan and Width (master: pan
only), the fader 38 wide with its dB scale and a 14-pixel meter on its law, the shared bold dB readout, the D83 [disable button](../components/disable-button.md) before M/S (MONO
on master) and ◆, output, and the name box tinted by the track or role colour (UI10.4), 36 high, under the D149 icon row: the name stands on one line, or on two of
15 px broken at a space, [abbreviated](../foundations.md) where a line is still too long (D144, `snapshots/track-names-mixer.png`); a hidden
channel's eye takes the first 20 px. Folder bars abbreviate on one line, with "BUS" whole, and say the full name in their tooltip. The icon row (D149, `snapshots/track-icons-mixer.png`): 28 px taken from the fader on every strip while
Settings › Appearance shows icons in the mixer, the track's 20-px [icon](../components/icons.md#track-icons-d149) in `secondary` or its 18-px kind glyph centred in it, empty on
FX returns, buses and the master; a double-click opens the picker. A macro column (72 wide, 3-pixel cap,
◂ to close) can open right of a strip.

## Moving inserts
Dragging a loaded insert slot (past 5 px) moves it onto any strip's inserts, the same strip included; the accent
2-pixel bar shows where it lands, as for a Browser plugin. Cmd held at the drop copies it instead (a new instance
with the same settings). A move keeps the instance, its window and automation. Racks and frozen slots refuse with a
status message. One undo step either way.

## Disabled strip (D83)
A disabled channel's strip dims its fader, knobs, readouts, mode chip, output and name box to 45 %; they stay
editable. Its meter is blank (the channel is out of the graph). Snapshot `snapshots/disable-mixer.png`.

## Rules
- Spacing (approved 2026-11-11): the strip has 8 px top, 5 px side and 6 px bottom padding; its
  sections (TRACK, Input, Trim, Inserts, Sends, Automation, Pan / Width, Fader, M/S, Output + name)
  are groups 12 px apart with 3 px between rows inside a group. Never rules between them.
- A strip's colour tints only its name box, never its background; selection uses the
  [selection edge](../components/selection-edge.md).
- Fader caps of routing channels take their role colour.
- The Sections menu stays open while toggling (`ToggleMenuItem` rows, UI10.6): click, Return or
  Space toggles a section and the strips relayout at once; each toggle is a registry command.

## Freeze (D81)
Strips of tracks that hold parts show the [freeze button](../components/freeze-button.md) in the TRACK row, beside
monitoring (composer request 2026-12-21: more room there than among M / S). When the TRACK section is hidden it falls
back to the bottom row, in quarters (disable, freeze, M, S). A frozen strip's arm and monitor are disabled.

## Instrument outputs (D150)
Snapshot `snapshots/instrument-outputs-mixer.png`. The output channels of an instrument stand to its right, in output order, under one 18-px
bar in the folder bars' neutral grey that spans the group: disclosure arrow, instrument name in bold, "3 outputs" at the right. Closed, only the
instrument stays and its bar reads "▸ 3 outputs". A click opens or closes the mixer's channels only; a search finds closed ones.
An output strip has freeze, M and S (no power button, arm, monitor or Plugin slot), a source row naming its output, and the `trackOutput`
glyph in the icon row. A missing output shows the warning glyph, dims the fader, knobs and readouts, and says "This instrument has no output 5.
The channel is silent."
