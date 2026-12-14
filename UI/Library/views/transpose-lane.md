---
name: Transpose lane
kind: view
kit: paintGlobalHeader, drawIcon (Icon::transpose), makeValueSlider
status: app-local
source: [Source/TransposeLane.cpp, Source/TransposeLane.h, Source/PianoRoll*]
components: [callout, fader, menus, icons, track-state-button]
views: [arrangement, chord-lane, piano-roll, track-header, channel-strip]
snapshot: snapshots/transpose-lane.png
snapshots: [snapshots/transpose-editor.png, snapshots/piano-roll-transpose.png]
---

# Transpose lane

## Purpose
D78: the global, non-destructive transposition. One lane in the global band, under the Chords lane and above the
arrangement track. Each event moves every following track by −12…+12 semitones from its bar until the next; written
notes, chords and audio files never change. Mockup: https://claude.ai/artifact/1E6vnsSkj4u4Nx4Y7vYGik, board 1
(lane), board 2 (call-out and menus), board 4 (track menu, Commands search); board 3's piano-roll badge was replaced by
the roll's Transpose row (composer, 2026-11-19).

## Anatomy
- **Header** (`paintGlobalHeader`, `Icon::transpose`, caption "TRANSPOSE"): chevron (collapse) and, right-aligned,
  "N notes out of range" in 11 px `danger` while notes of following MIDI tracks in view sound outside 0–127
  (they are not played); its tooltip says so.
- **Events**: a 2-pixel `accent` edge at the event's bar, the offset in bold 12 px `text` ("+3", "−2", "0", a real
  minus sign) and the sounding key in 10 px `secondary` ("E♭ major" is printed "Eb major", the chord spelling).
  Selected: a `field` box with a 1-pixel `text` outline. Erase marks crossed events with a 1.5-pixel `danger`
  outline. Collapsed: only the edges.
- **Tint**: a non-zero range is washed at 8 %: `accent` going up, `midi` going down.
- Bar lines `grid`; the playhead crosses the lane.

## Metrics
Default height 34, 26–80 by its lower edge, 20 collapsed (`transpose::defaultHeight`, `minimumHeight`,
`maximumHeight`, `collapsedHeight`). Edge grab 4 px. Hidden in a new document, like the chord lane.

## Behaviour
- Select clicks (Shift adds) and drags events on the grid (Alt free); Draw clicks to add an event carrying the
  offset in force; Erase removes what it crosses; a double-click on an event opens the call-out, on empty space
  adds one. An event moved onto another's bar replaces it. Escape cancels. Each gesture is one undo step.
- **Call-out** (board 2, `TransposeLane::makeEditor`; snapshot `transpose-editor.png`): bold 13 px
  "Transposition", "Bar N" right; one bipolar [value slider](../components/fader.md#value-slider) −12…+12 ("+3 st"),
  range captions "−12 · 0 · +12" in 10 px `secondary`, then "Sounds in E♭ major (written C major)." It commits when a
  drag ends (a typed value or a wheel step commits at once): one undo step each. Return, Escape or a click outside
  closes.
- Menus are registry projections: on an event Edit Transposition…, Transpose Up/Down a Semitone, Copy, Cut,
  Duplicate, Delete Transposition Event (`danger`); on empty space Add Transposition Event Here, Paste; on the header
  Add Transposition Event at Playhead, Collapse, Hide Transposition Lane, Reset Transposition… (`danger`, asks first).
- The ruler menu's Chords section ticks Show transposition track; the menu bar lists it with the arrows and Reset.

## Elsewhere
- [Chord lane](chord-lane.md): chord names and the scale row read as they sound; numerals stay.
- [Track header](track-header.md): a track that plays as written shows the crossed glyph after its name.
- [Channel strip](channel-strip.md): the TRACK block's "Transpose" row with its *Follow* checkbox.
- [Piano roll](piano-roll.md): the optional Transpose row above the articulations (snapshot `piano-roll-transpose.png`).

## Do / Don't
- Don't draw notes, the keybed or the roll's scale rows transposed: the roll shows written pitch; its Transpose row
  names what sounds.
- Don't type offsets: the call-out's value slider is the one control.
