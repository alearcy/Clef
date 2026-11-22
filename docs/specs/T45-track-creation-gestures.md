# T45 — Track Creation Gestures

- **Status** — Done — 2026-11-22: implemented, verified automatically and confirmed by the user
  in the app; closed.
- **Priority** — P1 (user request).
- **Task** — [T45](../../TASKS.md)
- **Dependencies** — Builds on [T41](T41-session-window-layout.md) (session window, New Tracks
  action) and [T44](T44-track-selection-and-removal.md) (selection reset on a new track). The
  Audio gesture waits for [T14](T14-audio-recording.md).

## Request (2026-11-22)

"Double-click creates a MIDI track, Cmd-click an audio one, Cmd-Shift-click a bus."

## Interview decisions (2026-11-22)

- **Where (user):** the empty space below the last track in the arrangement track rows, across
  the header column and the lane column, including the "No tracks yet." empty state. A
  double-click on an existing lane keeps creating a clip; the mixer is unchanged.
- **Gesture (user):** double-click with modifiers, not single clicks, to avoid accidental tracks.
- **Audio (user):** no Audio track kind exists yet. Cmd-double-click does nothing in this task;
  the gesture is recorded as a T14 requirement.
- **After creation (user):** the new track gets its default name and becomes the single
  selection; no inline rename.

## Requirements

R1. **Instrument track.** A plain double-click in the empty space below the tracks adds one
    Instrument (MIDI) track with its default name and no instrument, as New Tracks with
    count 1 does. It is one undo step.

R2. **Bus.** Cmd-Shift-double-click in the same space adds one Bus with its default name
    ("Bus N"), one undo step. The arrangement lists instrument tracks only, so the new bus
    appears in the mixer and becomes the session's selected track.

R3. **Audio (deferred).** Cmd-double-click in the same space does nothing until T14 adds audio
    tracks; T14 then maps it to one new audio track.

R4. **Selection.** The new track becomes the single selection (the session selects it and T44
    resets the header multi-selection). It is appended after the last track, where the
    double-click happened, so it is in view.

R5. **Availability.** The gestures follow New Tracks: they do nothing when the project is at
    its track limit, when no project is open, or while the UI is busy. Other modifier
    combinations (Shift, Option, Ctrl) do nothing.

R6. **Scope of the space.** The space is the part of the track rows below the last drawn track
    (after search filtering and take lanes), down to the Master row. It does not exist when the
    tracks fill the visible rows.

## Out of scope

Audio tracks (T14), gestures in the mixer, inline rename after creation, a hover hint.

## Acceptance criteria

- A1. Double-click below the tracks adds an Instrument track, selected (R1, R4).
- A2. Cmd-Shift-double-click adds a Bus, selected, shown in the mixer (R2, R4).
- A3. Cmd-double-click adds nothing (R3).
- A4. Double-click on an existing empty lane still creates a clip.
- A5. Undo removes the added track in one step.

## Implementation

- `crates/ui/src/transport.rs`: after the track rows, a click-sensing area spans the rows below
  the last drawn track (`content_height`, so search filtering and take lanes count) down to the
  Master row, or the whole rows area when no instrument track is shown. A double-click there
  hands its modifiers to `App::add_track_by_gesture` once the frame's borrows end.
- `crates/ui/src/lib.rs`: `add_track_by_gesture` maps no modifiers to Instrument and exactly
  Cmd-Shift to Bus, checks `enabled(Command::NewTracks)` (track limit, busy UI, dialogs) and
  sends `Action::AddTracks` with count 1, default name and no plugin. The session's existing
  `add_tracks` path adds the track as one undo step and selects it.
- The area is named for accessibility so the gallery gate passes.
- UI documentation: [arrangement view](../UI/views/arrangement.md#track-creation-gestures-t45).

## Verification

Automated (2026-11-22):

- `t45_double_click_modifiers_choose_the_new_track_kind`: none and Cmd-Shift send one action;
  Cmd, Shift, Option and Cmd-Option send none (R1–R3, R5).
- `t45_double_click_adds_nothing_at_the_track_limit` (R5).
- The session's `AddTracks` behavior (one undo step per track, bus naming) is covered by the
  existing session tests.
- `cargo fmt --all --check`, `cargo clippy --all-targets --locked -- -D warnings` and
  `cargo test --locked`: all pass.

GUI: confirmed by the user in the app on 2026-11-22 (A1–A5).
