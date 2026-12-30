# D27 — Visual folders convertible to buses

Status: CLOSED 2026-10-26 — user acceptance: "funziona". Automated checks and native GUI launch are recorded below; audible summing and formal gestures stay open. Bus mode uses the D26 bus model.

## Scope

- Create named, coloured, collapsible folders for organizing arrangement tracks; allow moving tracks into/out of folders and nested organization without losing stable identities, clips, selection or routing.
- A visual-only folder changes presentation and hierarchy only: no audio summing, gain stage, output rewrite or implicit mute/solo grouping.
- Explicitly convert a visual folder into a summing/bus folder using D26's bus model. This is a routing change, not merely a visual badge. Present which child outputs will change and preserve sends and plugin state.
- Support conversion back to visual-only mode with explicit route restoration/conflict handling; never guess when children or routes have changed. Define the exact conversion policy before implementation, including nested folders, existing subgroup outputs, FX returns and missing destinations.
- Bus folders expose their channel strip in D25; visual-only folders do not pretend to have an audio channel. Distinguish both modes visually and accessibly.
- Folder collapse/expand is view state. Membership, ordering and routing conversions use Tracktion history and persistence. Reject hierarchy and audio-routing cycles atomically.
- Separate ungroup/remove-folder operations from deleting a folder and its contents; require clear confirmation before destructive child deletion.

## Acceptance

Group several hybrid tracks without changing their audio, collapse/expand and reopen, then convert to a bus folder and verify actual summing. Undo/redo conversion, move a child, test nested folders, convert back with explicit route handling and remove the folder without losing its tracks. Check fixed headers, hidden-track selection, keyboard navigation and routing persistence.

## Shared requirements

Use Tracktion state, routing and history, not a parallel UI model. Musical changes support undo/redo and save/reopen; view-only changes do not dirty the project. Preserve older projects and stable track identities. Every new user action uses the shared D17 command registry, appears in Actions/keyboard shortcuts and Commands search, supports a user-assigned keystroke, and exposes live bindings in menus/tooltips. Preserve context-aware availability and native text editing.

## Manual acceptance

1. Select two channels and run *Group tracks in folder*; confirm the folder header appears above them, members are indented, and audio is unchanged.
2. Collapse and expand with the triangle, save, reopen and confirm the folder and membership return while collapse state resets.
3. Run *Convert folder to bus*, read the listed output changes, confirm, and verify both channels now feed the folder channel and are audible through it with the folder fader and mute.
4. Undo/redo the conversion; then move another channel into the bus folder with *Move to folder* and confirm it joins the bus, and move it back out to confirm its previous output returns.
5. Create a nested folder, convert it to a bus and confirm it sums into the parent folder bus; convert the parent back and confirm the nested case is refused with an explanation.
6. Change a member's routing, then try *Convert bus folder to visual* and confirm it refuses and lists the conflict; restore the route and conversion succeeds.
7. Remove a folder (tracks kept) and delete a folder with its channels (confirmation naming them), then undo both.

## Later decisions

Decisions taken during feedback. Where they differ from the text above, they win.

- Visual folder rows resize from their lower edge (undoable). Nested headers step 12 px per depth with one rail per enclosing folder in its colour. Folder colour uses the shared colour picker plus Reset.
- A folder action on a multi-selection applies to every selected channel. Every channel inside a bus folder, nested ones included, routes to the innermost enclosing bus; leaving every bus folder restores the earlier output.
- Dragging channel headers reorders and moves them into or out of folders in one undo step; bus folder headers are not draggable.
  Near or past the top or bottom of the visible rows the drag scrolls them, faster further out, for as long as the pointer
  rests there; a release while they scroll lands at the visible edge.

## Evidence

[History and evidence](../Evidence/D27-Track-Folders.md).
