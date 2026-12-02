# T44 — Track Multi-Selection, Removal, Maximised Window, Flat Text Fields

- **Status** — Done — 2026-11-22: implemented, verified automatically and confirmed by the user
  in the app (R1–R8); closed.
- **Priority** — P1, before the next backlog task (user decision).
- **Task** — [T44](../../TASKS.md)
- **Dependencies** — Follows [T41](T41-session-window-layout.md) (track header interaction,
  context menu) and [T18](T18-ui-foundation.md) (control depth, text field).

## Request (2026-11-22)

Five corrections before the next task:

1. A track without clips is removed without asking for confirmation.
2. Several tracks can be selected; the context menu acts on the selection, including removal.
3. Backspace or Delete removes tracks.
4. Clef opens with its window maximised.
5. Text inputs are flat.

## Requirements

R1. **Confirmation only for clips (user).** Remove Track asks for confirmation only when at
    least one track being removed holds clips. A track with an instrument but no clips is removed
    at once. Removal stays one undo step that restores tracks, clips and instrument state.
    Confirmation text: "Remove this track and its clips?" or "Remove N tracks and their clips?".

R2. **Multi-selection gestures (user).** In the arrangement track headers:
    - a plain click selects only that track;
    - Cmd-click adds the track to the selection, or removes it when already selected (the last
      selected track cannot be removed this way);
    - Shift-click selects the contiguous range from the anchor to the clicked track.
    The **primary** track is the last clicked one: it drives the inspector, the instrument, the
    MIDI input target and every single-track command, as the single selection does today. The
    anchor is the primary track at the time of the last plain or Cmd click. Arrow keys on a
    focused header return to a single selection. Every selected header draws the selection edge.
    A selection change made by the session (new track, removal, undo, project open) resets the
    selection to the session's primary track. The selection is UI state and is not saved.

R3. **Context menu on the selection.** Right-clicking a selected header keeps the selection;
    right-clicking an unselected header selects only that track first. With several tracks
    selected, Remove Track… removes all of them as one undo step and reads
    "Remove N Tracks…"; Rename Track and Choose Instrument act only on a single selection and are
    disabled otherwise. Main menu and palette Remove Track act on the same selection.

R4. **Backspace / Delete by last focus (user).** When a track header has keyboard focus (the last
    click was on a header), Backspace or Delete runs Remove Track on the selection, with the R1
    confirmation rule. When the clip area has focus, the keys keep deleting the selected clips.
    Text fields keep their own editing.

R5. **Removal rules for several tracks.** The removal is refused as a whole, with the existing
    reason, when a bus in the selection still has sources outside the selection. During
    recording, removal is unavailable when the armed track is in the selection. After removal the
    track that took the place of the first removed one becomes the primary selection.

R6. **Maximised window (user).** The main Clef window opens maximised (zoomed, not macOS full
    screen) on every launch. The minimum size is unchanged.

R7. **Flat text fields (user).** Every text input uses the flat depth of the segmented control:
    `field` fill, 1-point `divider` edge, no top light, no shadow; focus keeps the 1-point
    `accent` edge; disabled stays flat `panel`. This covers the `TextField` primitive (and search
    fields built on it), the inline take-lane rename and the typed value entry of value sliders.

R8. **Dialog keys (user, 2026-11-22, after the first GUI check).** In every dialog with a primary
    button, Return runs that button and Escape cancels or closes the dialog: the confirmation
    dialog (including Remove Track), New Tracks, Project Format, the file picker and the startup
    recovery dialog. Dialogs that already did so (notice box, Choose Instrument, effect picker,
    command palette) are unchanged. Both keys wait while a menu or popup in the dialog is open,
    and app shortcuts on plain Return or Escape (Create Clip) pause while such a dialog is open.

## Out of scope

Multi-selection in the mixer, marquee selection of headers, multi-track Mute/Solo/Arm from the
menu, saving the selection.

## Acceptance criteria

- A1. Removing a track with no clips removes it without a dialog; one with clips asks first (R1).
- A2. Cmd-click and Shift-click build the selection; plain click resets it (R2).
- A3. Removing a multi-selection removes every selected track, and one Undo restores them in
  their original order with their clips (R3, R5).
- A4. Backspace/Delete on a focused header removes the selection; on the clip area it deletes
  clips (R4).
- A5. The window opens maximised (R6, GUI check).
- A6. Text fields render flat in the gallery snapshot (R7).
- A7. Return confirms and Escape cancels the dialogs of R8.

## Decisions

- 2026-11-22 (user): confirmation only when clips exist; Cmd + Shift gestures with the last
  clicked track primary; Backspace/Delete follow the last focus; maximised, not full screen;
  all text inputs flat.

## Open questions

None.

## Evidence Archive

See [T44 history and verification](../evidence/T44-track-selection-and-removal.md) for progress,
commands, results, failures and verification limits.
