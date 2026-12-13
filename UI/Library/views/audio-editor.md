---
name: Audio editor
kind: view
status: app-local
source: [Source/AudioEditorPanel.h, Source/AudioEditorPanel.cpp, Source/AudioEditorDrawer.h, Source/MainComponent.cpp (audioEditorPart, audioEditorShown)]
components: [text-button, glyph-toggle, menu-button, fader, sweep-bar, icons]
views: [timeline-rulers, midi-functions, ara-editor]
tokens: [panel, surface, canvas, text, secondary, accent, peacock, oxblood, divider, grid, barLine, capLight, automationLane]
used-in: [window]
snapshot: snapshots/audio-editor.png, snapshots/audio-editor-group.png, snapshots/audio-slice-arrangement.png, snapshots/audio-editor-stretch.png
---

# Audio editor (D73)

The Editor view's content (D121: in the arrangement's area) for a plain (non-ARA) audio part, where the piano roll is for MIDI and the
plugin's view is for ARA. Approved boards 1–6 of [Audio Quantise (D73)](https://claude.ai/artifact/8YZXAVuvF7p8Nz1atwwJSL)
(board 5, 2026-11-16: Guide toggles on every lane and the threshold pair; board 6, 2026-11-16: markers first, then
Quantize — the markers are the transients). Snapshots: `snapshots/audio-editor.png`
(one part, Warp preview), `audio-editor-group.png` (two parts, Taiko guiding, Slice preview),
`audio-slice-arrangement.png` (the pieces on the arrangement).

## Purpose
Quantise audio to the grid by warping or slicing at its transients, and edit transients and warp markers by hand.

## Anatomy
- **Header**, 28 px, `panel`, as the [ARA editor](ara-editor.md)'s: a 4-px strip in the first track's colour,
  "Audio" (13 bold), the track and the parts (11, `secondary`), "Warp · N markers" at the right for one part.
- **Audio functions drawer**, 232 wide at the left, D102's anatomy (see [midi-functions](midi-functions.md)) with
  11 px bold section headings. **Markers**: Find (*Find markers* text button), Guides (with several parts: the guide tracks'
  names, `text`, or "None · each on its own", `secondary`; the lanes' toggles choose), Threshold (a value slider,
  −60…0 dB, the threshold lane's pair), the count ("14 markers · 3 below the threshold", 11 `secondary`) and Cut
  (*Slice at markers*). **Quantize**: Method (Warp · Slice flat choices, the chosen `peacock`), Grid (menu and the
  triplet/dotted [glyph toggles](../components/glyph-toggle.md)), Strength, Swing, Window, Dead zone and, for Slice,
  Crossfade: [value sliders](../components/fader.md#value-slider); a readout ("14 transients move · all parts move
  together"), Cancel and Apply; PREVIEW in its header while a preview runs, Cancel shown only then. Without markers
  the Quantize controls are disabled, its caption `secondary` and the readout "Find or add markers first."
  **Stretch** (D75, after Quantize's Apply): Mode (a kit menu button, "Auto · Rhythmic ▾" / "Tape ▾" / "Mixed ▾",
  opening the part menu's Stretch Mode rows bound to the registry), Stretch ("150 % · 24 warp markers", or
  "3 parts · 92–150 %"), the engine line (11 `secondary`, two lines: the engine and "Follows the track Strings."
  for Auto) and, while copies are prepared, "Preparing Rhythmic… 2 of 3" over a 3-px `field` track with the done
  fraction in `accent` and "Plays the previous audio until ready." A mode change applies at once, one undo step,
  not previewed. Snapshot `snapshots/audio-editor-stretch.png` (scrolled to the section).
- **Timeline**: a 112-pixel label column, the Bars and Time rows (40), the transient band (16, `automationLane`),
  then one lane per part (at least 96 high) when the parts come from several tracks; parts of a single track share
  one lane, each at its place on the timeline (the focused part draws the label and the row, the others their own
  span, without Guide toggles). A lane has a 14-pixel warp row and the waveform in the track colour over a 10 %
  body, drawn through the part's warp map with the arrangement's smoothed filled outline (`Source/WaveformDrawing.h`:
  the file's own peaks below 256 samples per pixel, the overview above). A lane also draws the other pieces of the same file on its track (a
  Slice leaves several).
- **Markers band** (caption "Markers"): the transients that count, merged in time — the guide lanes', or the focused lane's when no
  part is a guide. Detected ticks `accent` (2 px), hand-placed ticks `capLight` with a 6-px dot, selected ones
  `danger` with an `oxblood` dot; candidates under their threshold short `secondary` ticks at 70 %. The sweep bar
  runs along its foot while detection runs.
- **Markers in the lanes**: one per active transient — a pentagon handle in the warp row (`accent`, selected
  `oxblood` with a `capLight` edge) and a dashed `accent` line at 65 % through the waveform. A lane that follows the
  guides shows them at the guides' markers. The header reads "Warp · N markers" for one part.
- **Guide toggle**: a [text button](../components/text-button.md) "Guide" (60 × 22, on = `peacock`) under every lane's
  names when the parts come from several tracks; hidden while scrolled under the rulers.
- **Threshold**: on each lane whose transients count, a dashed 1-px `accent` pair (5 on, 3 off) around the waveform's
  centre at the threshold's level, scaled like the waveform (D72's strip silence threshold); its level in an
  `accent` chip at the right ("−30 dB", 10 bold `background`); the candidates under it ticked `secondary` above
  the upper line.
- **Preparing**: "<part> · Preparing warp…" at the lane's top left and the waveform at 45 % only while the part
  has nothing to play (its copy missing). A marker edit never dims it: the waveform redraws through the new map at
  once while the previous copy keeps playing until the new one is ready.

- **Gain line** (D77, board 4 of [D77](https://claude.ai/artifact/N8Nar147QgKg46vieC4Hup), `snapshots/gain-editor.png`):
  while Show Gain Lines is on (a "Gain lines" [text button](../components/text-button.md), 92 × 22, `peacock` while
  on, at the foot of each lane's label column, left-aligned with Guide — composer, 2026-11-19; registry **Show Gain Lines
  in Audio Editor**, its own document view state `composerShowEditorGainLines`, independent of the arrangement's), every lane shows its part's gain line as the arrangement draws it (see [arrangement](arrangement.md#gain-lines-d77)),
  with "0 dB" in 10-px `secondary` at the right end of the dashed 0 dB level; the waveform is scaled by the curve. The
  lane runs in seconds (key `ProjectSession::gainLaneSecondsKey`). Select near the line or a point edits it (D61
  gestures); **Cmd-click** adds a point, **Alt-click** on a point removes it; a part without points drags its part
  gain. Select on empty waveform drags a marquee over the lane's points (Shift or Cmd adds); Delete removes the
  selected gain points; Escape cancels a drag. Pressed before the threshold pair. With the lines hidden the lane
  keeps only its D73 gestures (the waveform is still drawn through the curve).

## Behaviour
- Shown in the Editor tab while the active arrangement part is a plain audio part and no MIDI part is selected;
  double-click on the part, Return (Open part) or Toggle editor opens it. Its lanes are the selected plain audio
  parts; a new selection focuses the active part, a click in a lane focuses that one (the band's adds and the
  playhead commands go to it).
- **Guides** are the part's own flag (saved, one undo step, *Guide part* in the registry and ticked in the part
  menu): a selection change or a MIDI part never clears it. The guides' transients merge (closer than 20 ms they
  are one hit) and every part moves by them; with no guide each part follows its own transients.
- **Markers are the transients** (feedback 6): a part has none until *Find markers* (registry) detects it — hand
  edits survive another Find. The threshold (−30 dB by default, −60…0) then picks them: drag either dashed line,
  the pair opens or closes together, the markers, the band and the count follow live, one undo step on release,
  Escape cancels. The drawer's Threshold slider is the same value for the threshold lane (the focused lane when its
  transients count, else the first guide): either moves the other, one undo step each. No warp copy is rendered
  during a drag.
- **Two handles for one point**: the band tick is where the marker grabs the audio (a drag moves its source); the
  pentagon is when it plays (a drag stretches the audio between its neighbours, one undo step). Deleting either
  removes the marker. Before any Apply nothing is stretched; Apply Warp puts every active marker on the grid from
  its original position (replacing the earlier quantize and pentagon drags). After Apply a new marker pulls nothing
  and an inactive one stops pulling (it pulls again when it comes back). *Slice at markers* cuts at them, nothing
  moves.
- Band: click on empty space adds a transient; click selects (Shift adds), drag moves, Option-click removes;
  Delete removes the selection (*Delete selected markers*). Warp row: click selects a handle, drag moves it
  between its neighbours (the status row shows the move in ms), Escape cancels. A double-click in the waveform adds
  a marker (a transient) snapped to the nearest candidate within 6 px (Option free); *Add audio marker at
  playhead* (Option-Shift-M) and *Add transient at playhead* (Option-Shift-T) add the same point.
- Every drawer change previews (D102's preview: rewritten in place, one undo step on Apply, Cancel restores).
  A threshold, guide or transient edit sets the preview aside, is its own undo step and previews again.
- The wheel scrolls the lanes vertically when they outgrow the panel (a scroll bar at the right; Shift or a sideways
  swipe moves in time), otherwise in time; Cmd + wheel zooms around the pointer (to 16 px per sample at 48 kHz).
- Double-click on one part of a selection (editor open or closed) opens the whole selection with that part focused.

## Differences from the mockup
- The ghost (original-position) ticks of the preview and the dashed cut lines across a group's lanes are not drawn;
  the moved waveforms show the result.
- Dead zone reads in % of half a grid step, as D102's, not in ms.
- Board 6's drawer is drawn 640 high; in a shorter panel the drawer scrolls (wheel, or an 8-px scroll bar at its
  right edge, as the lanes'), so Apply stays reachable.
- Board 5's Guide toggle has a crosshair glyph; the real one is the kit's text button without it (no matching icon
  in the kit). The guide lanes' threshold chip sits at the right of the waveform as drawn.

## Code
```cpp
audioPanel.show(audioEditorParts(), session.activeArrangementPart()); // from MainComponent::refresh()
```
