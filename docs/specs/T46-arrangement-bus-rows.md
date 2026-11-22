# T46 — Bus Rows in the Arrangement

- **Status** — Done — 2026-11-22: implemented, verified automatically and confirmed by the user
  in the app; closed.
- **Priority** — P1 (user request).
- **Task** — [T46](../../TASKS.md)
- **Dependencies** — Builds on [T41](T41-session-window-layout.md) (track headers, docked
  Master row), [T44](T44-track-selection-and-removal.md) (selection, removal) and
  [T45](T45-track-creation-gestures.md) (the space that creates tracks).

## Request (2026-11-22)

"Add the buses to the sequencer, docked at the bottom like the Master, but before it."

Today the arrangement lists instrument tracks only; buses appear only in the mixer.

## Interview decisions (2026-11-22)

- **Header (user):** like a track header without arm: colour stripe, name (inline rename),
  Mute, Solo and the stereo meter. No instrument, arm, take chip or take lanes.
- **Lane (user):** grid and playhead only, like the Master lane. No clips; a double-click
  does not create a clip.
- **Height (user):** the bus dock grows with no limit; every bus is always visible and the
  scrolled track area above shrinks.
- **Interactions (user):** click selection, context menu, drag reorder, and search filtering.

## Requirements

R1. **Bus dock.** Between the scrolled track rows and the Master row, the arrangement shows one
    row per bus, in project order, docked (it does not scroll with the tracks). With no bus
    (or none matching the search) the dock takes no space. The vertical scroll bar keeps
    reaching down past the Master row as today.

R2. **Row height.** Each bus row uses the current track row height (the arrangement
    track-height zoom), like instrument rows without take lanes.

R3. **Header.** Colour stripe, name (detail line "Bus" when the row is tall enough), Mute,
    Solo and the stereo meter at the right edge, laid out as the instrument header with the arm
    slot left empty. Mute and Solo act on the bus as in the mixer, including press-and-drag
    painting across rows.

R4. **Lane.** The bus lane draws the arranger grid and the playhead. It holds no clips; clicks
    there do nothing, and a double-click does not create a clip or a track.

R5. **Selection.** A click on a bus header makes it the session's selected track (the mixer
    follows). Cmd-click and Shift-click extend the selection as in T44 R2; a Shift range runs
    within the buses when the anchor is a bus and within the instrument tracks when it is an
    instrument track. Every selected bus header draws the selection edge.

R6. **Context menu and keys.** Right-click on a bus header opens Rename Track and Remove
    Track…, with the T44 R3 rules (a selected header keeps the selection). Choose Instrument
    is not offered. Backspace or Delete on a focused bus header removes the selection with the
    T44 R1/R5 rules (a bus with sources outside the selection is refused with the existing
    reason).

R7. **Reorder.** Dragging a bus header reorders the buses among themselves, with the same
    animated slide as instrument headers. Buses cannot be dragged among the instrument tracks
    nor instrument tracks into the dock. The move is one undo step.

R8. **Search.** The tool-row track search filters bus rows by name as it filters tracks.

R9. **Track creation space.** The T45 space below the last track ends at the top of the bus
    dock. A new bus created there appears in the dock.

## Out of scope

Clips or automation on bus lanes, a height limit or a resizable dock, bus input/output editing
in the header, folding the dock.

## Acceptance criteria

- A1. With buses in the project, they show docked above the Master in project order; the
  track rows above scroll and the dock stays (R1, R2).
- A2. Mute and Solo on a bus header change the bus as in the mixer; the meter moves (R3).
- A3. Clicking a bus header selects it and the mixer follows; Cmd/Shift extend (R5).
- A4. Rename and Remove work from the context menu; Backspace removes (R6).
- A5. Dragging reorders buses only; Undo restores the order (R7).
- A6. Search hides non-matching buses (R8).
- A7. Cmd-Shift-double-click adds a bus that appears in the dock (R9).

## Implementation

- `crates/ui/src/transport.rs` (`timeline_surface`): the buses matching the search are listed
  beside the instrument tracks; the track rows lose `buses × row height` to the dock, and the
  wheel surface and vertical bar reach over it. The dock's space is allocated after the rows'
  scope, before the Master row. Bus rows are drawn by the same header loop as tracks, with
  the dock's clip rect and their own `RowLayout` (so a drag reorders only within its group, and
  a pending drop is applied to its own group). For a bus the loop skips the arm, uses
  `Target::Bus` for Mute/Solo, draws only the lane grid (no `Lane`, clips or recording), and
  does not scroll to a focused bus. Fit Height shares the height between tracks and buses.
- After the frame, rename Tab and Shift ranges use the order of the clicked row's group; the
  header menu leaves out Choose Instrument for a bus.
- The dock rows keep this frame's pre-zoom height during a height-zoom frame.
- UI documentation: [arrangement view](../UI/views/arrangement.md#bus-dock-t46).

## Verification

Automated (2026-11-22):

- `t46_buses_dock_above_the_master_row_and_stay_while_tracks_scroll` (gallery tests, rendered
  through `main_surface` with AccessKit): buses placed anywhere in the project order sit below
  every instrument track, in project order, above the Master row (R1); the dock does not move
  when the tracks scroll (R1); the search hides non-matching buses (R8). It caught a first
  version where the Master row was drawn over the dock.
- The removal, rename and reorder actions reuse the T41/T44 session paths and their tests.
- `cargo fmt --all --check`, `cargo clippy --all-targets --locked -- -D warnings` and
  `cargo test --locked`: all pass.

GUI: confirmed by the user in the app on 2026-11-22 (A1–A7).
