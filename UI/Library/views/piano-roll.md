---
name: Piano roll
kind: view
kit: paintKeybed, keybedKeyBounds, paintPitchRows, pitchRowBounds, paintKeyRows, paintScaleMark, paintRollGrid, paintRollRuler, paintPlayhead, paintNote
status: mixed
source: [Source/PianoRoll*, Source/PianoRoll.h]
components: [track-state-button, note, range-overlay, shadows, scroll-zoom-bars]
views: [timeline-rulers, controller-lanes, articulation-band, tool-row, midi-functions]
snapshot: snapshots/ui17-editor.png, snapshots/piano-roll.png, snapshots/piano-roll-harmony.png, snapshots/piano-roll-build.png, snapshots/piano-roll-fold.png, snapshots/midi-functions.png, snapshots/step-input.png, snapshots/note-preview-on.png, snapshots/note-preview-off.png
---

# Piano roll

The MIDI editor rounds its two lower outer corners at 6 px. The keyboard retains its existing key geometry and black key shadows. The track column contracts on narrow windows to
reserve 160 px of grid beyond the MIDI drawer and keybed, down to the
130 px column minimum. Widening restores the preferred column width.

## Anatomy
D121: the roll is the Editor view of the arrangement's area, under its tool row and timeline header:
track column | MIDI functions drawer (under the articulation header) | keyboard | grid. Its tools take
the arrangement's row (Fold after SCALE); its own ruler is hidden and the grid follows the arrangement's
ruler, whose lead-in keeps bar 1 at the keybed's edge. Selecting tracks in the column opens all their MIDI parts
(D46 states); entering fits the width; Esc with no gesture or note selection returns to the Sequencer.
Notes copy, cut and paste with Cmd-C / Cmd-X / Cmd-V through the application clipboard: a paste lands at the
playhead (the part's start when the playhead is outside it) and selects the pasted notes. A click on the shared
ruler or a drag of the playhead leaves the keys with the editor (grid or articulation lanes), so copy, locate,
paste works; a ruler drag that selects time gives them to the arrangement. Glue Notes (Cmd-J) joins the
selected notes of each pitch in a part into one, first start to last end, first velocity.
With Select, holding Cmd (Control when the chord gestures use Cmd) over empty grid shows the pencil and the ghost, and a
press draws; over a note, edges included, it shows the macOS copy cursor: a drag leaves the originals plain and lifts
outlined copies, a click toggles the note. In the controller and Region lanes Cmd draws off every point (pencil) and
toggles the point under it (D156).
- **Parts column** (with more than one open part): 160 wide (100–320, hideable), 26-pixel rows with
  a 3-pixel stripe, a visibility mark (dot shown, ring ghost, dash hidden), part and track name;
  active row a 35 % selection fill. A click on a row brings that part into view at the same zoom; the track column
  keeps every selected track highlighted.
- **Keybed**, 56 wide: a real piano — seven equal white keys per octave (12/7 rows each, the C key
  closing on the bottom of the C row), black keys 1.25 rows tall and 57 % wide. Names on C keys only.
  A sounding key lights in the track colour; the pointer's pitch gets a weaker `accent` fill. The
  keybed auditions on the selected track's instrument, left edge loudest, right edge softest.
  Inline (D49) keybeds are 20 wide with `compactLabels`.
- **Note preview** (D155): a 24 × 24 [speaker](../components/track-state-button.md) at the left end of the key column (glyph in line with the lane captions),
  in the 24-pixel row above the keybed; wave and `accent` on, X off. On, a pressed, pitch-dragged or drawn
  note sounds (a selected one with the whole selection); off, notes and keybed are silent. The row stays with the button only
  while the articulation lanes are hidden.
- **Grid**: rows carry the pitch class (white-key rows lighter, black-key rows on `canvas`); seals at
  E–F and B–C, the B–C one darker as the only octave rule. Pitch rows 12 by default (6–24).
- **Notes**: see [note](../components/note.md). The selected part's end is a vertical line with a
  ruler grip (snap, Alt free, `accent` while dragged; refuses to cut notes).
- [Rulers](timeline-rulers.md) above, [articulation band](articulation-band.md) between the locators
  and the grid, [controller lanes](controller-lanes.md) below.

## Linked part (D154)
A part written by an [orchestration](orchestra.md) is read-only. The track band above the roll shows the `chain` glyph, "This part
follows its source.", **Open in Orchestra** and **Write This Part**. An edit is refused with the same reason in the status row.

## Harmony (D06.3)
Mockup: https://claude.ai/artifact/QCicLZHJHyQtvGv5TrqRWb, board 4.
- **Scale rows** (revised 2026-11-13, mockup board 6 option C): a row outside the scale in force is
  tinted `outOfScale` (#C75A50) at 5 % and carries a 3-pixel `outOfScale` edge at its segment's visible
  left (the grid's left edge, and just after each scale change), segment by segment along the scale
  changes; the light/dark key shading stays; every in-scale key on the keybed carries a 3-pixel `accent` mark at
  its right edge (`paintScaleMark`, the scale at the playhead). The **SCALE** chip toggles both.
- **Fold** ([menu button](../components/menu-button.md) "Fold: Off ▾", Off · Scale · Used notes):
  folded rows close up and keep their pitch-class tint, with a darker seal where a gap closed
  (`paintPitchRows` over a row list); the keybed becomes one key per row (`paintKeyRows`: light keys,
  dark keys 57 % wide, names on C and after each gap). Scale keeps any row that holds a note.
- **Selection readout**: caption "Selection" (11 px `secondary`) and a `canvas` well with the chord
  in bold 12 px `accent` ("Dm9 · ii9") of the selected notes; caption and well show only while notes
  are selected; empty under two pitch classes.
- **Placement**. In the linked editor SCALE and Fold follow Shape in the
  [tool row](tool-row.md). The optional selection readout yields to the fits.
  A narrow empty grid shows the first-note title only if it fits. The
  instructions need at least 220 × 64 px inside the margins.
- **Scale row** (2026-11-13, board 5): 16 px `globalLane` above the chord band, caption "Scale", while
  the project has chords or scale changes. Each scale in force from its change: a 2-pixel `accent` edge
  and the scale name (11 px `secondary`), as the chord lane's scale row. Read-only; edit scales in the lane.
- The **chord band** is a drag source: a chord dragged from it onto the grid is written as notes,
  as from the chord lane; a click still locates.
- **Build** (⌃-drag up from a note; the modifier is a setting): ghosts are 1-pixel `accent` outlines
  with "M3 · E4" labels (11 px `accent`) beside them; a ladder (210 wide, `background` at 90 %) at the
  view's top right lists "3 · …", "Triad · C", "7th · Cmaj7 · Imaj7" … with the reached step on a
  `peacock` fill. Inside a Draw or Paint stroke the same modifier shapes the chord on the drawn note
  (its root keeps the selection fill); after letting go, Paint repeats the chord in every cell. ⌃⇧ steps by semitone and the ladder shows the interval. **Strum** (⌃⌥-drag) has no
  overlay: the notes move and the status bar reads "Up-strum: 24 ms per note".

## MIDI functions and step input (D102, D103)
- The [MIDI functions drawer](midi-functions.md) sits at the editor's left edge, before the parts
  column and the keybed; collapsed it is a 24-pixel rail.
- While step input is on, the playhead is the step cursor: a translucent `accent` band (12 %) one step
  wide follows it from the note area down through the lanes.

## Note menu (D69)

Right-click on a note opens the kit popup menu for the note selection: a note outside the selection
becomes the selection first; right-click on empty grid opens it only while notes are selected.
Entries, each a registry command with its live binding and availability: Quantise pitch to scale,
Split chord into tracks…, Chord track from selection, then (D102, after a separator) Quantize, Humanize,
Transpose, Note operator and Strum with the drawer's values. On macOS ⌃-click stays the chord gesture.

The note menu ends with **Apply Articulation** (D129), a submenu of the six abstract articulations with
live bindings; one the Split has no row for reads "(not in this split)" and can still be applied.
Then **Classify Articulations…** and **Write Dynamics** (D132) act on the parts the roll shows. Their questions are
kit [dialogs](../components/dialog.md): the library for a track without an Articulation Split (a "Library" caption and a
menu; with no library, Open Settings instead), Replace / Cancel over hand-drawn articulations or hand-edited dynamics,
and, after classifying, the count per articulation with Not Now / Write Dynamics. Mockup: `UI/Mockups/D132/`.

## Hidden notes (UI11)
A note scrolled out of view leaves a 3-pixel tick on that edge of the grid, in its track colour, rounded 1:
`snapshots/roll-hidden-note-ticks.png`. Above or below the view the tick sits at the note's x and length on the top
or bottom edge; left or right of it, the tick (3 × the note's visible height) sits at the note's pitch row on the left
or right edge. A note out of view on both axes, a partly visible note and a note Fold hides leave no tick. Display
only: it never takes a click.

## Rules
Host owns zoom, scroll and quantization; the kit paints. Several open parts keep their colours,
non-active at 70 %, ghosts at 22 % never hit-tested.
- Motion (UI13): notes an edit only adds fade and grow in from 60 % (`base`); notes it only
  removes fade and shrink out (`fast`). Notes placed by a drag, and changes that both add and remove
  (move, quantise, their undo), do not fade. Zoom commands and fits glide the view (`base`); wheel
  and trackpad zoom stay direct.

## Transposition (D78)
Revised by the composer on 2026-11-19 after the GUI check (replaces the mockup's board 3 badge); snapshot
`snapshots/piano-roll-transpose.png`. Notes, the keybed, the scale rows and the chord band stay at the **written**
pitch. The **Transpose row** (16 px `globalLane`, caption "Transpose" in the key column) sits under the locator
band, directly above the articulation band, while the project has a transposition (shown by default; *Show
transposition row in piano roll* in Commands and the ruler menu's Chords section hides it, ticked while shown; saved
with the document). From each
transposition change: a 2-pixel `accent` edge and "+3 · Eb major" (11 px `secondary`, the offset and the sounding key
of the written scale there), the range tinted 8 % `accent` going up, `midi` going down, as the arrangement lane. On a
track that plays as written it reads "Plays as written". Read-only: edit offsets in the arrangement's lane. Auditions
from the keybed or a note sound at the sounding pitch (they go through the track).
