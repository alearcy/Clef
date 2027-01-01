# D46 — Several MIDI parts in one editor, with per-part visibility

## Status

Specified 2026-10-30 from the composer interview; implemented 2026-10-30; accepted by the composer 2026-10-30. Builds on [D14](D14-MIDI-Editor-Panel.md) (editor
panel), [D16](D16-Part-Context-Menu.md) (part actions), [D22](D22-Track-Colours.md) (track colours),
[D28](D28-MIDI-Controller-Lanes.md) (lanes) and [D37](D37-Note-Driven-Part-Growth.md) (part growth).

## Requirement (composer interview, 2026-10-30)

1. **Multi-part selection in the arrangement.** Cmd-click adds or removes a part. Shift-click selects
   every part between the last clicked part and this one: the time range from the earlier start to
   the later end, on the tracks between the two (inclusive). With the Select tool, a drag from empty
   track space draws a marquee that selects the parts it touches (Shift adds to the selection, D156). A
   command **Select all parts of track** selects every part of the selected track(s). A plain click
   selects one part, as today.
2. **Group move and delete.** Dragging a selected part moves the whole selection by the same time
   and track offset (snap on the dragged part, Alt bypasses). The move is refused when any part would
   land before beat 0 or on a track that cannot host parts. Delete removes every selected part. One
   undo step each. Copy, duplicate and rename stay single-part (the clicked/active part).
3. **Opening.** Double-click or the editor toggle opens every selected part together, across tracks.
   While the editor is open it follows the arrangement selection: a new selection replaces the set.
   Every track of the open parts shows selected in the track column, with the other selected tracks; choosing
   another active part changes only which of them is the active track. Selecting tracks anew opens exactly theirs.
4. **Active part.** One part of the set is active: the clicked one when opening, then chosen in the
   part column, by clicking one of its notes, or by command. New notes (Draw, Paint, paste, add)
   go into the active part. Notes of every *shown* part can be selected, moved, resized, deleted and
   edited; a note always stays in its own part, which grows per D37. Velocity and controller lanes,
   the ruler part-end handle (D34) and the part-relative commands show and edit the active part only.
5. **Visibility per part.** Three states: **shown** (drawn and editable), **ghost** (dimmed,
   read-only reference, not selectable) and **hidden** (not drawn). The active part is always shown;
   making it ghost or hidden moves the active role to the next shown part, and refuses when none is
   left. The editor time span is the union of the shown and ghost parts.
6. **Colours.** Notes keep their track colour (D22); the active part is full strength, the other
   shown parts slightly dimmed, ghosts dimmer and never selectable.
7. **Part column.** A narrow, resizable column at the left of the keybed lists the open parts (track
   colour swatch, part name, track name). Click a row makes that part active and brings it into view: its
   start at the left and its notes in the middle, at the same zoom, unless it is already whole in view (so do Next
   and Previous active part; a click on a note moves nothing). Its eye glyph cycles
   shown → ghost → hidden. The column can be hidden.
8. **Deletion.** A part removed from the set (delete, undo) leaves the set; if it was active the next
   shown part becomes active. The editor closes only when no part remains.
9. **Persistence.** The part selection, the active part, each part's visibility and whether the
   editor is open are saved in `.composer` and restored on reopen. They are view state: never in the
   undo history.

## Commands

Through the registry, the Actions list and Commands search, with assignable keystrokes and live
bindings in menus (D17): Select all parts of track, Deselect all parts, Next active part, Previous active part, Cycle
part visibility, Show all parts, Show only active part (others ghost), Toggle part column. Part
commands are enabled only with an open editor holding more than one part, except Select all parts
of track (needs a selected track with parts), Deselect all parts (needs a selected part) and Toggle part column (needs an open editor).

## Edge cases

- A shift-click without a previous click behaves as a plain click.
- A click on the empty grid, or a marquee that touches nothing, deselects every part (one or several); the
  press still selects the track under it. With Shift the selection stays.
- Escape deselects every part too, after it has cancelled a gesture. With no part selected the MIDI editor
  shows none, and an edit or its undo does not pick a part again; a reopened document may.
- A note edit touching notes of several parts grows each part on its own; one undo step for all.
- Ghost notes are not hit targets: a click there acts on empty grid (Draw adds to the active part);
  they never enter a marquee.
- Hiding every non-active part leaves the editor as the single-part editor of D14.
- Files from before D46 open with one selected part, all parts shown, editor closed.

## Acceptance

- Unit: selection gestures (toggle, range, marquee), group move/delete with refusal, active-part
  fallbacks, visibility cycle, cross-part note edit with growth in one undo, persistence round trip.
- GUI: open three parts from two tracks, edit notes in each, ghost and hide, column and commands —
  recorded separately from the automated tests.

## Design notes

- **Editor frame.** `ProjectSession::editorOriginInBeats()` is the earliest start of the shown and
  ghost parts; `notes()`, `addNotes`, `editNotes`, `deleteNotes` and `seekInSelectedPart` speak that
  frame, so the piano roll and the note inspector kept their coordinate code. With one part the frame
  is the part's local time, as before. Lanes and the part-end grip convert to the active part with
  `PianoRoll::activeOffsetInBeats()`.
- **Selection.** `partSelection` beside the active `clip`; a selection that lost the active clip reads
  as `{clip}`, so every older `clip =` site keeps meaning "select only this part". Saved as
  `composerSelectedParts` (EditItemIDs); visibility is the clip property `composerEditorVisibility`,
  written without undo. Editor open/closed was already saved (F03). No schema bump.
- **Growth.** `editNotes` groups changes by owning part (`partOfNote` walks up to the MIDICLIP) and
  applies D37 growth per part through `planPartGrowth`, all in one transaction.
- The visibility mark is drawn in place rather than added to the style kit's icon set.

## Commands added

Seven registry entries appended after `projectEndFollowsContent`, no default keys, in Commands search
and Edit > Parts (column toggle ticked): Select all parts of track, Next/Previous active part, Cycle
part visibility, Show all parts, Show only active part, Toggle part column. Registry count 158.

## Evidence

[History and evidence](../Evidence/D46-Multi-Part-Editor.md).
