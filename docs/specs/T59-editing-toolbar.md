# T59 — Editing Toolbar

**Status:** In progress. Layout and tool behavior approved 2026-12-11.
**Opened:** 2026-12-11.
**Task:** [Open work](../../TASKS.md).
**Evidence:** [Implementation and verification](../evidence/T59-editing-toolbar.md).

## Requested behavior

| Tool | Purpose |
| --- | --- |
| Pointer | Default tool with the mouse arrow for ordinary editing. |
| Draw | Create regions in the arrangement and notes in the piano roll. |
| Spray | Create a sequence of equally long regions or notes. |
| Eraser | Delete regions or notes with the tool. |
| Glue | Drag directly over the notes or regions to join. Gluing audio regions produces a bounce in place. |
| Automation Curve | Open a waveform dropdown with shapes including Sine, Square, and Triangle, then draw automation with the chosen shape. |

## Decisions recorded on 2026-12-11

- Glue collects items directly under the stroke regardless of the previous selection. Highlight
  the collected items during the drag. Release commits the operation once for two or more
  compatible items. Escape cancels the stroke.
- Use one toolbar and one active tool. Edit mode replaces the sequencer grid with the piano roll
  and keeps the track headers visible and selectable, including multiple tracks. This follows the
  workflow described by the user for Eclectic. Orchestral Tools lists the
  [piano roll and controller lanes](https://www.orchestraltools.com/eclectic/full-fledged-daw/features)
  in its public feature overview. The interaction described here is the Clef proposal.
- Draw uses a click for a grid-length item and a drag for a custom length. Spray uses the grid
  length at the start of the stroke. Eraser supports direct click and drag. The automation menu
  starts with Sine, Square, Triangle, Saw Up, and Saw Down, with one cycle across the drag.
- Use glyphs in place of persistent text wherever there is a clear icon, especially for every
  editing tool. Each glyph exposes its meaning and shortcut in a tooltip and has an accessible
  name. Waveform choices in the popup use names.

## Layout and navigation

Keep the [tool row](../UI/views/tool-row.md) under the transport. Use named
[tool buttons](../UI/components/tool-button.md) for the mode switch and editing glyphs.
The waveform glyph opens an anchored [menu](../UI/components/menus.md) for waveform
selection. Register the view, tool, and waveform commands in the shared command registry.
Use the existing track-header selection modifiers in both modes.

The user clarified that Edit retains the sequencer's actual track headers and timeline.
Render the same track header controls, meters, bus and Master headers, and ruler stack
in both modes. Edit replaces the region grid with the piano roll. The shared rulers and
note grid use the same time scale, with room for the piano keyboard beside the note grid.

[Original two-state mockup](../UI/proposals/T59-editing-toolbar.png) ·
[Updated Edit gallery](../UI/snapshots/egui/t59-edit-1024.png)

```text
workspace
  existing transport
  row (toolTarget)
    existing track search and creation controls
    Arrangement / Edit
    Pointer, Draw, Spray, Eraser, Glue, Automation Curve dropdown
    fill
    current surface controls
  row fill
    sequencer track headers and shared ruler stack
    active surface: arrangement lanes or piano roll
```

Enter or double-clicking a MIDI clip enters Edit with that clip active. Clicking Arrangement
returns to the previous arrangement viewport. The toolbar stays in place and retains the
active tool when switching modes. The piano roll overlays visible MIDI clips from the selected
tracks in one grid and updates as track selection changes. Its active clip is the destination
for new notes and is identified separately from the track selection. Clicking a note belonging
to another displayed clip activates that clip. If the active clip leaves the selection, use the
first visible MIDI clip on the focused track, then the first visible clip on another selected
track in track order.
Show the existing empty-state primitive when there is no MIDI material to edit.

The new in-place editor replaces the MIDI editor's docked Half / Full presentation. The
detachable editor remains available with one application tool state and one editing toolbar.
Audio region editing takes
place in Arrangement in this proposal. A separate audio editor is outside this proposal.
At 760 points, move secondary surface controls to an accessible menu if needed to keep the
mode switch and six tools reachable. Keyboard focus follows visual order.

## Approved editing defaults

- **Creation.** Draw and Spray create empty regions on MIDI tracks and notes in Edit. Drawing
  audio regions is outside this revision. Pointer preserves existing selection, drag, and
  resize gestures.
- **Glue compatibility.** The first hit sets the group: regions of one kind on one track, or
  notes with one pitch and MIDI channel in one clip. MIDI region glue preserves event timing.
  Glued notes span from the first onset to the last release, including any gap. The audio bounce
  renders the hit regions with their audible fades and comps before track inserts and mixer
  processing, preserving silent gaps. Reject an overlap if it would change playback of an
  untouched audio region.
- **Automation targets.** Start with track volume and pan in Arrangement and MIDI CC in Edit.
  Plugin parameter automation requires a separate target decision. The gesture sets a vertical
  range and replaces points inside its time span.
- **Track automation hold.** The user approved holding the last written value between drawn
  strokes and after the last stroke. Before the first written value, the manual mixer setting
  applies. At a new stroke the curve starts at its first value. Each track parameter is evaluated
  independently at the current song position.

### Arrangement automation surface

The shared waveform menu arms Automation Curve. While it is active, each selected audio or
instrument track exposes Volume and Pan lanes beneath its existing track header. The lanes
use the existing arrangement grid, take-lane header treatment, and curve preview styling.
The waveform drag writes one undo step. Escape cancels the gesture and Option bypasses snap.
Existing curves show their held values through gaps. The waveform menu and its tooltips stay
in the shared tool row. Edit mode continues to use the MIDI CC lanes.

## Open implementation and verification

- Track volume, pan and MIDI CC automation are implemented. The user accepted live Volume and
  Pan playback including the loop wrap. CI and the remaining gesture and audio glue checks
  are pending.
- Verify gesture cancellation, long multi-track selections, and musical edge cases with
  repeated and comped clips. Audio bounce needs a listening comparison with the source
  regions, including audio crossfades and anti-click settings.
- Session and range export remain tracked by [T13](T13-export.md).

### Track automation playback

Persist mixer automation on the track in project ticks. Prepare sample-timed segments off the
device callback and publish them as immutable playback data with bounded handoff and off-thread
reclamation. Evaluate against the current song frame so seeking, looping and tempo changes
follow the same curve as normal playback. Apply the result after the track inserts, using the
same mixer level and pan law as manual settings, including post-fader sends and the existing
mute, solo and bus routing behavior.

## Acceptance

- Pointer starts active. Tool changes are visible and accessible, follow the approved focus
  rules, and leave the project and edit history untouched.
- With the same tool armed, switch from Arrangement to Edit and back. Confirm that there is a
  single toolbar, the track list is available throughout, and single and multiple track selections
  update the editor. Verify that returning restores the arrangement viewport.
- At the same layout size, verify that the track headers retain their positions and controls
  and that Bars, the optional secondary ruler, Loop, and Punch are available in Edit. Verify
  that ruler seeking and the note grid share a time position at different zoom levels.
- Draw, Spray, Eraser, and Glue work on their approved targets. Each completed gesture is one
  undo step. Escape cancels a preview. Alt bypasses snap where the operation snaps.
- Spray keeps a constant duration across the stroke and fills intermediate positions
  consistently if pointer events skip grid cells.
- A Glue stroke hits each item at most once and respects its compatibility group even if it
  crosses other tracks or notes. MIDI glue preserves the approved timing and note behavior.
  Audio glue renders the approved signal, lands in place, survives save and reopen, and restores
  originals on undo. Render failure or cancellation leaves the arrangement and undo history intact.
- Automation curves persist and play on the approved targets. Verify waveform, range, point
  replacement, undo and redo, and save and reopen.
- Cover gesture and persistence behavior with focused tests. Review gallery states at 1024 and
  760 points, then perform GUI and listening checks and require green CI for closeout.
