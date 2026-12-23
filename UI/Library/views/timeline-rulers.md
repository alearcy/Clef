---
name: Timeline rulers
kind: view
kit: paintRollRuler, rollGridLevels
status: mixed
source: [Source/TimelineRows.h, Source/LocatorBand.h, Source/Arrangement*.cpp, Source/PianoRoll*]
snapshot: snapshots/timeline-rulers.png
---

# Timeline rulers

Shared by the arrangement and the piano roll.

- **Timeline rows** (D44), fixed order: Bars, Timecode, Time, Samples. The first row keeps the
  ruler height (24); each further row adds 16 with 11-px `secondary` labels. Row names sit
  right-aligned in the column left of the ruler. Labels thin out with zoom; every row locates on
  click; its context menu is the registry's ticked row list.
- **Chord band** (D06.3, piano roll only): 16 pixels between the marker row and the locator band,
  present while the project has chords. Each chord is a `field` box over its range with a 2-pixel
  `accent` left edge and "name · numeral" in 11 px `text`; read-only, a click locates to its start.
  Caption "Chords" in the column.
- **Locator band** (D90): three 12-pixel rows, Loop, Punch, Project, with 11-px `secondary` names.
  Loop `solo` yellow (2026-12-02), Punch `danger`: 60 % while their toggle is on, 25 % off, 2-pixel edges. Project is a
  faint `secondary` span with 2-pixel `text` grips (`secondary` when following content). Drag empty
  space to draw, the body to move, within 5 pixels of an edge to resize; snap, Alt free, Escape
  cancels. The band never scrubs.
- **Playhead**: one unbroken `accent` line with a white edge and a single triangle at the top of the visible
  ruler, drawn over every lane below it (global lanes, track band, track rows, pinned tracks) and never over the
  header column. Lanes draw none of their own. While the transport runs it moves on every display frame (D143). Settings ›
  General chooses how the views follow it: by pages, or continuously, with the playhead still at the centre of the visible
  time area while the music scrolls.
- Grid tiers are suppressed, not aliased: bars always; beats above 7 px per beat; subdivision above
  7 px per subdivision (`minimumGridPixels`).
