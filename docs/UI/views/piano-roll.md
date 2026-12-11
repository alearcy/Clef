---
name: Piano roll
kind: view
reference: paintKeybed, keybedKeyBounds, paintPitchRows, pitchRowBounds, paintKeyRows, paintScaleMark, paintRollGrid, paintRollRuler, paintPlayhead, paintNote
status: mixed
impl: gallery
reference-source: [Source/PianoRoll.cpp, Source/PianoRoll.h]
components: [note, range-overlay, shadows, scroll-zoom-bars]
views: [timeline-rulers, controller-lanes, articulation-band, tool-row, midi-functions]
snapshot: snapshots/piano-roll.png, snapshots/piano-roll-harmony.png, snapshots/piano-roll-build.png, snapshots/piano-roll-fold.png, snapshots/midi-functions.png, snapshots/step-input.png
---

> **Legacy reference (C++).** The symbols and code here describe the original Composer
> implementation; they are not in this repository and are not an API. Clef builds this in
> Rust + egui. See [README](../README.md) and the [UI contract](../contract.md).

# Piano roll

The product's core surface.

## Clef T59 Edit mode

Edit replaces the region grid. It uses the sequencer's track headers and ruler stack, including
the secondary ruler, Loop, and Punch. The note grid uses the same horizontal transform as the
rulers. Command-click extends or drops a track and Shift-click selects a track range. The selected
tracks share the pitch grid, with a single active clip as the insertion target. The shared
[editing toolbar](tool-row.md) stays above both columns. The detached presentation remains
available from the editor's detach glyph. See the [T59 gallery](../snapshots/egui/t59-edit-1024.png).

## Clef T10

Open the lower dock by double-clicking a selected clip or by pressing Enter from a focused
arrangement clip; focus moves into the editor so arrangement commands stop firing. The dock
updates with the arrangement selection, and replacing the edit target scrolls the view to
the new clip's start so its notes are visible. Use the split handle between the arrangement
and the editor to redistribute height.

**One grid (T40, 2026-11-21).** All selected clips share one keybed and one pitch/time grid
covering the 128 pitches. The active clip is in front in its track colour and is the edit
target; the other selected clips draw behind it at reduced opacity, and clicking one of their
notes makes that clip active. With two or more clips, a row of clip chips (with ordinals when
two names would read the same) chooses the active clip. Opening or switching a clip scrolls
time to its start and centres its notes vertically, or C4 when the clip is empty.

```text
surface Piano Roll
  row wrap: heading + Snap + Follow + MIDI Functions + Fit width + Fit height + Close
  optional row wrap: clip chips (two or more selected clips)
  row: keybed-wide spacer + project-time ruler
  optional row: comp strip (take view)
  optional row wrap: MIDI functions
  row: keybed (56) + pitch/time grid (fills the remaining height) + vertical scroll/zoom bar
  row: Velocity + editable velocity bars
  rows: open CC lanes for the active clip
  row wrap: controller selector + channel + Add Lane
  row: keybed-wide spacer + horizontal scroll/zoom bar
  overlay: one playhead from the ruler to the last controller lane
```

- Double-click to create a note. Click to select and audition, Command or Shift to extend
  selection, drag empty space for a marquee, and drag a note or a [resize handle](../components/note.md#t55-drag-targets) to edit.
  Option temporarily bypasses snap for pointer and keyboard edits. A repeat source edit
  previews on visible occurrences.
- The wheel and trackpad scroll pitch and time; ⌘-wheel or pinch zooms time at the pointer,
  ⌘⇧-wheel steps the pitch-row height (6–24, ×1.25) at the pointer. The bars' −/+ step from the
  view centre; Fit width and Fit height frame the selected clips. Zoom and row height are saved
  with the project as view state; scroll is not.
- The keybed is a real piano: seven equal white keys per octave (12/7 rows each), black keys
  57 % wide and one row tall over them with a faint shadow, C names when rows are 9 points or
  more. Clicking auditions the key under the pointer (black where drawn) and moves the keybed
  cursor there; with keyboard focus, arrows move the cursor (an `accent` wash on the key) and
  Enter or Space auditions it on the clip channel.
- Notes, velocity bars and controller curves use the clip's track colour; selected notes add
  the `CAP_LIGHT` outline.
- Tab can reach visible notes and named controls. Enter on a note auditions it while stopped.
  With the grid focused, Enter or Insert creates, arrows adjust position or pitch, Shift with
  a horizontal arrow adjusts length, and Command-A/C/V/D selects, copies, pastes or duplicates.
  Delete and Backspace remove the selection. Undo and redo use project edit history.
- Empty clips retain the pitch grid. An unavailable clip has readable notes and values, with
  time and pitch navigation available and the MIDI functions disabled. The dock keeps ruler
  and grid alignment at 760 points.
- [Docked arrangement at 760 points](../snapshots/egui/t10-dock-760.png),
  [multiple clips at 1024 points](../snapshots/egui/t10-multiple-1024.png),
  [selection at 760 points](../snapshots/egui/t10-selection-760.png),
  [snap preview at 1024 points](../snapshots/egui/t10-snap-preview-1024.png),
  [empty clip at 760 points](../snapshots/egui/t10-empty-760.png), and
  [disabled MIDI functions at 1024 points](../snapshots/egui/t10-unavailable-1024.png).

## Clef T18 Phase 3

The marquee is the [range overlay](../components/range-overlay.md): `accent` at 12 % with an 80 %
edge (the edge was full `accent` before).

## Clef T26 Edit Take

Opening a take from a lane (double-click on its clip, or Edit Take) adds a banner reading
“Editing Take n · m clips” with a **Back to Comp** action. Every event of the take is listed;
events the comp does not play are painted at 35 % (50 % when selected). A 3-point `accent` strip
under the ruler marks the ranges where the comp plays the take. Edits write into the take and never
change the sections: a note moved out of its take's ranges stops playing. Selecting another clip,
closing the roll, or deleting or flattening the take returns to the comp.

## Legacy anatomy
- **Parts column** (with more than one open part): 160 wide (100–320, hideable), 26-pixel rows with
  a 3-pixel stripe, a visibility mark (dot shown, ring ghost, dash hidden), part and track name;
  active row a 35 % selection fill.
- **Keybed**, 56 wide: a real piano — seven equal white keys per octave (12/7 rows each, the C key
  closing on the bottom of the C row), black keys 1.25 rows tall and 57 % wide. Names on C keys only.
  A sounding key lights in the track colour; the pointer's pitch gets a weaker `accent` fill. The
  keybed auditions on the selected track's instrument, left edge loudest, right edge softest.
  Inline (D49) keybeds are 20 wide with `compactLabels`.
- **Grid**: rows carry the pitch class (white-key rows lighter, black-key rows on `canvas`); seals at
  E–F and B–C, the B–C one darker as the only octave rule. Pitch rows 12 by default (6–24).
- **Notes**: see [note](../components/note.md). The selected part's end is a vertical line with a
  ruler grip (snap, Alt free, `accent` while dragged; refuses to cut notes).
- [Rulers](timeline-rulers.md) above, [articulation band](articulation-band.md) between the locators
  and the grid, [controller lanes](controller-lanes.md) below.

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
- **Selection readout**: caption "Selection" (10 px `secondary`) and a `canvas` well with the chord
  in bold 12 px `accent` ("Dm9 · ii9"): the selected notes, else the open part's notes under the
  playhead; empty under two pitch classes.
- **Placement** (composer, 2026-11-12): Fold sits in the column beside the ruler's bars row, by the
  keys, with the meter right-aligned after it; SCALE (controlHeight, 60 wide) follows the tool buttons past a
  1-pixel `divider` line (a view toggle, not a tool; CHORD TONES and its out-of-chord marks were retired by the composer, 2026-11-13); the readout sits right-aligned before the
  fits and yields on a short row. All only invoke registry commands.
- **Scale row** (2026-11-13, board 5): 16 px `globalLane` above the chord band, caption "Scale", while
  the project has chords or scale changes. Each scale in force from its change: a 2-pixel `accent` edge
  and the scale name (10 px `secondary`), as the chord lane's scale row. Read-only; edit scales in the lane.
- The **chord band** is a drag source: a chord dragged from it onto the grid is written as notes,
  as from the chord lane; a click still locates.
- **Build** (⌃-drag up from a note; the modifier is a setting): ghosts are 1-pixel `accent` outlines
  with "M3 · E4" labels (10 px `accent`) beside them; a ladder (210 wide, `background` at 90 %) at the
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

## Rules
Host owns zoom, scroll and quantization; the kit paints. Several open parts keep their colours,
non-active at 70 %, ghosts at 22 % never hit-tested.

## Clef T41 round 3

[T41 round 3](../../specs/T41-session-window-layout.md#round-3--gui-review-2026-11-22):

- **Tool row (S3, S5, S2).** No "Piano Roll" title. Snap, Follow and MIDI Functions at the left; Fit
  Width and Fit Height right-aligned, just left of the lower-panel controls (Detach, Half / Full,
  Close; see [detach button](../components/detach-button.md)). The text "Close" button is gone.
- **MIDI Functions (S6)** open the [drawer](midi-functions.md) left of the keyboard.
- **Velocity handles (S7).** Each velocity stem ends in a filled lollipop head (`ROLL_VELOCITY_HEAD`,
  4.5-point radius) in the note colour, 35 % while inactive; a selected value adds an `accent`
  outline.
- **Keyboard shading (S8).** White keys darken toward their front edge over the last fifth of the
  key (`KEY_FRONT_SHADE`, applied in four steps); black keys cast a short soft drop shadow (three
  offset layers, 2.5 points at most) and carry a faint lit front edge.
- **No clip (S9).** The editor shows the [empty state](../components/empty-state.md) "Select a MIDI
  clip in the arrangement." with `Icon::Keys`.

**Evidence:** `snapshots/egui/t41-{editor,functions,no-clip}-{1024,760}.png`, t10 and t40 goldens.
