---
name: Callout
kind: component
kit: none yet (JUCE CallOutBox)
status: app-local
source: [Source/RackEditor.cpp (MappingEditor, ModulationEditor), Source/AudioDiagnosticsView.h, Source/PluginPicker.h, Source/AutomationControls.h (AutomationPicker, AutomationPointEditor), Source/AudioImportViews.h, Source/AudioProcessViews.h, Source/TrackIconPicker.h]
tokens: [panel, field, text, secondary, peacock]
used-in: [fx-rack, track-lanes, mixer, channel-strip, arrangement, transport-bar]
snapshot: snapshots/callout-plugin-picker.png
---

# Callout

## Purpose
A small anchored editor for one object, instead of a separate window: macro mapping, modulation
amount, plugin picker (Replace…), automation parameter picker, point value editor.

## Anatomy
An opaque box pointing at its anchor (kit `drawCallOutBoxBackground`): a soft drop shadow and a 1.25-pixel edge in
`text` at low alpha lift it off the window. Dark themes fill it with `panel`, never lighter, so the `field` controls
inside stay visible; the light theme lifts it towards white. Bold title, then the content (search field, list rows,
fields); action buttons bottom right (Cancel, primary).

## Behaviour
Escape or a click outside closes and discards unless the content commits live; Return commits.
One commit is one undo step.

## Do / Don't
- Don't open a separate window for a single-object edit.

## Plugin picker (UI10.7, `Source/PluginPicker.h` over `Source/PluginList.h`)
The one way to choose a plugin. It opens directly beside the slot that asked (no menu step, no second
pop-up): focused search, Maker | Category segment, a "New rack" row first, FAVOURITES, RECENT, then
every plugin grouped by maker (the Browser's Plugins list). One row per plugin, its installed formats
in the caption with the preferred one first (Settings › Plugins › Preferred format, AU by default on
macOS); the row's context menu loads another format. No menu ever lists plugins.

Entry points: an empty instrument slot (strip and mixer), "Add audio effect…" and the mixer's "+", insert-before/after and Load audio effect… in a slot's menu, New FX send…, a Monitor FX add, a rack's Add node › Plugin… and Replace…. Recent plugins and the preferred format are per-user settings (`ProjectSession::recentPlugins`, `preferredPluginFormat`).

## Audio import (D05, `Source/AudioImportViews.h`)
`ImportProgressView` is a call-out drawn the same way (panel, divider edge, an arrow at its anchor) that lives
in the arrangement instead of a CallOutBox, so it updates at the timer rate while the session keeps playing:
"Importing N files", one row per file with its state, a recessed groove with the `accent` fill under the file
being written, Cancel import. `RefusedFilesView` is the content of a CallOutBox: warning glyph, "N files were
not imported", FILE and REASON rows, the primary OK (Return or Escape closes).

## Part Gain (D77, `Source/AudioProcessViews.h` `PartGainView`)
Board 3 of [D77](https://claude.ai/artifact/N8Nar147QgKg46vieC4Hup); snapshot `part-gain-callout.png`. 268 wide, hung from
the first selected audio part: bold "Part Gain" with "· N audio parts", the "Gain" caption and one bipolar
[value slider](fader.md#value-slider) on the gain line's scale (−∞ … +24 dB, 0 dB at 70 % of the travel; 58-px value
text, "+4.5 dB", "−∞ dB"), a divider, "Every part moves by +2.5 dB" with several parts, and up to six rows "name ·
+2.0 dB → +4.5 dB". It shows the first part's gain and moves every part by the same amount, **live**: one undo step per
drag (a typed value or wheel step is one). No buttons; Escape, Return or a click outside closes.

## Normalise and Strip Silence (D72, `Source/AudioProcessViews.h`)
Approved boards 2 and 3 of [D72](https://claude.ai/artifact/WVbhEKQzLmSgenbcg1M35P); snapshots
`normalise-analysing.png`, `normalise-callout.png`, `strip-silence-callout.png`. Both hang from the first selected
audio part in time (a scrolled-out part leaves them over the timeline) and share `AudioProcessView`: a bold 13-px
title with "· N audio parts" in 11-px `secondary`, the parts measured off the message thread as the call-out opens
(*Analysing… N %* over the D05 import groove, the primary flat and disabled), Cancel and the lit primary
("Normalise ↩", "Strip ↩") bottom right. Every number is a [value slider](fader.md#value-slider) with an 11-px
`secondary` caption (never a typed field); choices are flat text buttons side by side, the chosen one `peacock`.
- **Normalise** (248 wide): Peak | Loudness, Target (−1.0 dBFS / −23.0 LUFS), Each part | Together with more than one
  part, then the result: what was measured (11 px), the gain in 13-px `text` ("Gain +4.2 dB", a range for Each
  part, "… on every part" for Together), parts limited to +24 dB or silent by name, and in `danger` with the
  warning glyph "Peaks over 0 dBFS on N parts (max +1.8 dBFS)".
- **Strip Silence** (272 wide): Threshold, Minimum silence, Pre-roll, Post-roll, Fade in, Fade out (times on a
  logarithmic travel; a typed plain number is milliseconds, "1.2 s" seconds), then "N pieces from M parts" (13 px)
  and, in 11-px `danger`, the part (or count) that is entirely silent and will be removed. While it is open the
  arrangement previews every analysed part (see [arrangement](../views/arrangement.md)).
- Return applies (one undo step) and closes; Escape or Cancel closes without a change and clears the preview. Their
  commands are unavailable while either call-out is open. The last values are application settings.

## Audio diagnostics (D135, `Source/AudioDiagnosticsView.h`)
Board 3 of [D135](https://claude.ai/artifact/SGhxzWUpNeTt6FbXwpcRNe); snapshots `audio-diagnostics-callout.png`,
`audio-diagnostics-not-reported.png`. 380 wide, hung under the Performance readout (or the transport's right end when
the readout is hidden) and read live at 4 Hz: bold "Audio diagnostics" with "· since 14:02 (device change)" in 11-px
`secondary`; the device row (name, then rate · buffer · ms per block in `secondary`); 11-px bold `secondary` section
heads DROPOUTS REPORTED BY THE DRIVER (Count, or "Not reported by this driver" in `disabled`), ENGINE OVERRUNS
(MEASURED BY CLEF) (Blocks over budget "2 of 412,830", Block time median · p99 · worst in ms) and HEAVIEST WHEN IT
HAPPENED (up to five events, newest first: "14:37:12 · engine overrun (7.1 ms)" or "driver dropout (slowest block 4.9 ms)", then
the three slowest plugins of that block, "Plugin on Track — x.x ms" in 11-px `secondary`, or "No plugin took noticeable
time"; "Nothing so far." when empty); the note on what the plugin times are; "Each session is summarised in AudioDiagnostics.log" and Reset bottom
right. Show Audio Diagnostics toggles it; Escape or a click outside closes it.

## Track icon picker (D149, `Source/TrackIconPicker.h`)
Board 1 of [D149](https://claude.ai/artifact/XSieM4gdLbQtewZJnZjJF7); snapshot `track-icon-picker.png`. 528 × 576, hung from the icon
that was double-clicked (or the first target's header): "Icon for Solo Cello" (or "Icon for 3 tracks") with From Name and No Icon at the
right, a [search field](search-field.md) with the focus, the families on the left (148 px, 28-px rows, the active one on `field`) and an
8-column grid of 40-px cells on the right under 11-px family captions, each instrument followed by its ensemble. The icon in use sits on
`peacock`, the hovered cell on `field`, the cell the arrows are on has a 1.5-px `accent` outline; the last line names it. A click or Return
applies to every target in one undo step and closes. While the search has text, Left and Right move its caret until Up or Down enters the grid.

## Instrument outputs (D150, `Source/InstrumentOutputsView.h`)
[D150](https://claude.ai/artifact/W8Wq7UtbMvuttZ29yACAdn); snapshot `instrument-outputs-list.png`. 380 wide, hung from the instrument slot or
the strip: bold "Instrument Outputs" with "· Kontakt 8 on Strings" in 11-px `secondary`, a [search field](search-field.md) with the focus, then a
[checkbox](checkbox.md) row per output with its width ("Stereo", "Mono") at the right, under an 11-px bold caption per instrument of the rack.
The main output is ticked and locked. An output cabled to another node is unavailable and says "Used in the rack" in `danger`; its tooltip gives
the reason. The last line counts the channels. Outputs the instrument declares but does not use (Kontakt's "Unassigned") are left out. Up, Down and Return work from the search. Nothing changes until the call-out closes, then one undo step.

The bounce refusal (`OutputsBounceView`, snapshot `instrument-outputs-bounce.png`) has the warning glyph in `danger`, "Strings has 3 outputs", why
Bounce would lose them, and one primary button, *Render...*.

## Linked instrument (D151, `Source/LinkedTrackViews.h`)
[D151](https://claude.ai/artifact/LriNwLTwd4vrSxro5vDbYo); snapshot `linked-tracks-callout.png`. 420 wide, hung from the instrument or channel slot: bold "Play Another Track's Instrument" with
"· Violas" in 11-px `secondary`, a [search field](search-field.md) with the focus, then 28-px rows under the captions INSTRUMENT and PLAYED BY:
tick in `accent`, the track, its instrument in 11-px `secondary`, how many tracks play it. The chosen row sits on `field`. MIDI CHANNEL is a grid of
sixteen 28-px cells, the chosen one on `peacock`; a small line marks a channel already played and the tooltip names who plays it. The line under the
grid says whether the channel is free or shared. The first free channel is proposed. Cancel and *Link ↩*; nothing changes before Link, then one undo
step. Up, Down and Return work from the search. Set Linked MIDI Channel… opens the same call-out on the channel.

The bounce refusal of a linked track is `OutputsBounceView` at 300 px, snapshot `linked-tracks-bounce.png`.
