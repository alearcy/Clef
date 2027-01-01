# D121 — Editor and FX Racks in place of the arrangement

## Status

Specified 2026-12-11 from the composer interview (UI13 interview plus a D121 round); spec approved
2026-12-11; mockup approved 2026-12-11. Builds on [UI13](UI13-Motion.md) (motion tokens), [D46](D46-Multi-Part-Editor.md)
(several parts, active/ghost/hidden), [D48](D48-Fit-To-View.md) (fit), [D73](D73-Audio-Quantise.md)
(audio editor), [D87](D87-ARA-Support.md) (ARA editor), [D102](D102-MIDI-Functions.md) (functions
drawer) and the FX Racks (D59). It absorbs the former D122 (FX Racks in place). History: [Evidence/UI13-Motion.md](../Evidence/UI13-Motion.md) and
[Evidence/D121-Editor-In-Place.md](../Evidence/D121-Editor-In-Place.md).

## Goal

Editing opens in the space of the arrangement instead of a half-height lower panel, as in Orchestral
Tools Eclectic: the track column and the ruler stay, the timeline area becomes the editor, and the
tools, ruler and snap are shared rather than duplicated. The FX Racks move there too, so nodes and
cables get the large area. The switch is animated.

## Behaviour

1. **Three views of the same area.** The area right of the track column shows the **Sequencer**
   (the arrangement timeline, as today), the **Editor** or the **FX Racks**. The track column, the global lanes'
   headers, the ruler, the transport, the side drawers and the lower panel stay where they are.
2. **What the Editor shows.** Everything the lower panel's Editor tab shows today, at full height:
   the piano roll (with its velocity, controller and harmony lanes at the bottom of the area and the
   D102 functions drawer at its left edge), the audio editor (D73) and the ARA editor (D87). The lower
   panel keeps only the Mixer; its Editor and FX Racks tabs are removed.
3. **What FX Racks shows.** The racks of the selected track (today's FX Racks tab: rack boxes,
   graphs, macros, modulators, rack windows) at full width and height of the area, so nodes and cables
   have room. The track column stays, and selecting another track shows its racks. The tool row, the ruler
   and the global lanes stay as in the Sequencer: the composer places the playhead and plays while
   working on a rack. Zoom and scroll of the graph are its own,
   kept per rack as today. With several tracks selected it shows the racks of the last clicked one.
4. **Layout.** Track column | piano keyboard | note grid. The keyboard sits beside the column, never
   over it. The D46 part column stays available between column and keyboard (hidden by default).
5. **Track selection drives the content.** Selecting one or more tracks in the track column (click,
   Cmd-click, Shift-click, as today) opens every MIDI part of those tracks in one pitch grid: notes
   in their track colours, the active part full strength, the others per D46 (shown, ghost, hidden).
   Part boundaries stay visible as faint vertical edges with the part name in the ruler band. The
   active part is the double-clicked one, else the first part of the first selected track under the
   playhead, else its first part. A track with only audio parts opens the audio editor; a mixed
   selection opens the MIDI parts.
6. **Track column in the Editor.** Headers keep the arrangement's order, heights and controls (mute,
   solo, arm, meters); rows of selected tracks keep the selection edge. The column scrolls on its own;
   the note grid scrolls by pitch. Folders and lanes stay as in the arrangement.
7. **One ruler, one snap, one tool row.** The arrangement's ruler (bars, markers, loop, range,
   playhead) serves both views. The top tool row shows the arrangement's tools in the Sequencer and
   the editor's tools (Select, Draw, Paint, Erase, Cut, Shape; snap, grid, length, velocity) in the
   Editor, at the same place; snap and grid are one setting shared by both views. The lower panel no
   longer has an editor tool row.
8. **Zoom.** On entry the horizontal zoom fits the open parts (D48 fit width); on exit it returns to
   the arrangement's zoom and scroll as they were. Vertical zoom (pitch rows) is the editor's own, kept
   per project as today.
9. **Entering and leaving.**
   - Double-click a part: Editor with that part active (its track selected).
   - A three-word switch at the right of the transport bar (Sequencer | Editor | FX Racks), followed,
     after a divider, by the Mixer panel toggle; the status row keeps messages and the Assistant and
     Browser buttons, and loses the Editor, Mixer and FX Racks buttons.
   - The **Toggle Sequencer/Editor** command, with a user-assignable key (default: the current editor
     toggle's binding).
     Editor needs a selected track with parts or a selected part; FX Racks needs a selected track.
   - The FX Racks command (today's lower-panel tab) shows the FX Racks view.
   - **Esc** returns to the Sequencer when nothing else is to cancel (an open menu, a drag, a text
     field, a marquee, a selection of notes or nodes cancels first).
   - The existing commands map: Show piano roll → Show Editor, Close editor → Show Sequencer, Show FX
     Racks → the FX Racks view.
10. **Animation (UI13 tokens).** The switch is one `slow` (250 ms) transition: the arrangement parts
   of the selected tracks grow vertically into the note grid while the other content cross-fades, and
   the ruler glides from the arrangement's zoom to the fitted zoom (and back on exit). Reduce Motion
   makes it an instant cut. Entering or leaving FX Racks cross-fades the area (`slow`). Input during
   the transition acts on the final view. The first switch after opening a project is as smooth as
   the later ones: the views are built and laid out before their transition starts, never on its
   first frame (the mockup showed a stutter on the first switch only).
11. **Persistence.** Which view is shown, the editor's open set, active part and visibilities are
    view state saved in the project (as D46), never in the undo history. Projects from before D121
    open in the Sequencer; a project saved with the editor open in the lower panel opens in the Editor.

## Commands

Through the registry, Actions list and Commands search, with assignable keystrokes and live
bindings: Toggle Sequencer/Editor (new), Show Sequencer, Show Editor, Show FX Racks (the existing Show
piano roll, Close editor and Show FX Racks are renamed or remapped to these, keeping their bindings).
Availability: Show Editor needs a selected track with parts or a selected part; Show FX Racks needs a
selected track; Show Sequencer needs another view shown.

## Edge cases

- Selecting a track with no parts in the Editor keeps the current set and shows a hint in the grid
  ("No parts on this track"); Draw on empty grid creates a part there as today (D37).
- Deleting the last open part returns to the Sequencer.
- A drag-and-drop of a MIDI file onto the Editor imports to the arrangement as today (D119) and
  stays in the Editor.
- Recording while in the Editor shows the recording part growing in the grid.
- The Score lane (D86) and global lanes stay arrangement content: hidden in the Editor.
- Window too narrow for keyboard plus grid: the track column narrows to its minimum first.
- An open rack window (detached) stays open whichever view is shown.
- Selecting a folder or a track without racks in FX Racks shows the empty-rack hint with New rack.

## Acceptance

- Double-click a part, the Sequencer/Editor switch and its key, and Esc each enter or leave the
  Editor; menus and tooltips show live bindings.
- Selecting one, then several, tracks in the column opens all their MIDI parts in one grid with D46
  states; audio-only tracks open the audio editor; ARA parts open the ARA editor.
- FX Racks shows the selected track's racks across the whole area; selecting another track switches
  them; existing rack checks (graph, cables, macros, modulation, undo) pass in the new place.
- Ruler, tool row and snap are single and shared; zoom fits on entry and is restored on exit.
- The switch animates in 250 ms with Reduce Motion off and is instant with it on; the first switch
  after opening a project shows no stutter.
- Existing editor, D46, D102, D73 and D87 checks pass in the new place; the E08 100-track project
  stays fluid entering and leaving the Editor and FX Racks. The lower panel holds only the Mixer.
- A real-component snapshot matches the approved mockup.

## Resolved during implementation

- **Everything opened in the area stays under the tool row and the timeline header** (composer,
  2026-12-11). The Editor, the audio and ARA editors and FX Racks start below the arrangement's ruler
  and global lanes; the tool row stays in place. In the Editor the roll's tools (the same six as the
  arrangement's, without Range and Glue) take the row; Fold joins SCALE there.
- **The roll is locked to the arrangement's ruler.** The roll's own ruler is hidden; it draws beats
  where the ruler above does, and its horizontal zoom, scroll and fit move the arrangement's view.
  The timeline keeps a lead-in before beat 1 as wide as the drawer and the keybed, so bar 1 starts
  at the keybed's edge and follows it when the drawer collapses.
- **Placing the playhead keeps the editor's keys.** A click on the shared ruler or a drag of the playhead
  returns keyboard focus to the open editor (the grid, the articulation lanes or the audio editor); a ruler
  drag that selects time leaves it with the arrangement.
- **The MIDI functions drawer** sits at the left under the roll's header rows (articulations), so the
  header stays joined to the track column's.
- **The Mixer is independent**: it can be open under any view; the divider and the close glyph belong
  to it. FX Racks and the Mixer are no longer exclusive.
- **Selecting tracks in the Editor** opens their MIDI parts in the roll; tracks with audio parts only
  open those in the audio editor (or the ARA editor). A part selection (a click, double-click or
  marquee on parts) opens as it is and its tracks show selected; clicking one of several selected tracks opens its parts alone.
- **Hybrid tracks** (MIDI and audio parts): MIDI | AUDIO at the right end of the track band, above the
  Editor, shown only in the Editor while a selected track is hybrid (composer, 2026-12-12). It starts on
  MIDI and remembers the choice per track, saved with the document outside the history; the other kind
  is the fallback. Commands "Editor: Show MIDI parts" and "Editor: Show audio parts" (View menu).
- **Views under the header follow it**: a global lane that grows or shrinks moves the Editor, the audio
  and ARA editors and FX Racks with the header.
- **The transition** blends two pictures (before and after) on an opaque overlay, so heavy content
  (waveforms) is not repainted on every frame; the fit on entry and the restore on exit land at once
  under it. Its clock starts once the after-picture exists.
- Open: the audio and ARA editors keep their own time axis (not yet locked to the ruler).

## Design

[Mockup](https://claude.ai/artifact/YAeusphBX8bqLTfUNV1TEK) (Claude Design, interactive), approved 2026-12-11. Behaviour wins where the
mockup simplifies (the mockup is a single artboard, not the kit components).
