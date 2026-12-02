# T35 — Instrument Slot, Bypass, and Offline Tracks

- **Status** — Done — 2026-11-20. Requirements agreed on 2026-11-20; implementation, automated
  verification, and the user device/template and listening pass complete. Closed at the user's
  request on 2026-11-20.
- **Priority** — P1.
- **Task** — [T35](../../TASKS.md)
- **Roadmap** — Post-T03 backlog.
- **Dependencies** — T11 mixer, T12 insert effects, and the existing isolated instrument worker path.

## Behavior

- Every instrument track shows one fixed **Plugin** slot as the first row of its Inserts section.
  The slot is not an insert effect, is not reorderable or removable, and always precedes the
  effect chain. Master has no Plugin slot. A later audio-track type has no instrument slot.
- The slot shows the instrument name, truncated in the column; the full name and format remain
  available through the tooltip and accessible name. Activating it opens the original
  instrument editor through the existing hosted-editor path.
- If the track has no instrument, the slot shows **No instrument** and activating it opens the
  instrument picker. Missing, quarantined, failed, loading, and ready states use the same slot
  state vocabulary as inserts.
- The slot power control is a normal plugin bypass: the instrument worker stays online and
  continues to process MIDI and state, but its stereo output is replaced with silence before
  Gain and the effect chain. Downstream effects receive silence; their tails may continue.
  Bypass is persisted and undoable.
- The slot menu and the command registry provide Bypass/Enable and Take Offline/Bring Online.
  The same menu offers Open Instrument Editor and Replace Instrument while the track is online.
- **Offline** is a persisted per-track state separate from bypass. While offline:
  - the instrument worker is released after its current state is captured into the project;
  - the instrument is not loaded on project open, track selection, Enable Audio, play, or record
    preparation;
  - the track produces no instrument audio; its effect chains are not newly activated;
  - the slot uses the field surface with a disabled name and power control, and the track status
    reads **Offline**;
  - the saved plugin identity and state are retained for a later Bring Online.
- Bring Online clears the flag and loads the instrument from the saved state on the next explicit
  use. The load is asynchronous like an initial instrument load.
- Bypass and Offline are separate: an offline track has no worker to bypass; a bypassed online
  track still has a worker and editor.
- The mixer reserves the Plugin row plus up to two effect rows and the **Add effect…** row, for a
  maximum of four rows. All instrument strips and Master reserve the same total height so Pan,
  fader, meter and name stay aligned. Longer effect chains scroll inside the effects area; the
  Plugin slot stays visible.
- Existing projects open online and not bypassed. Projects with the flags absent decode with both
  clear.
- Add, remove, move and bypass of effects remain unchanged and remain undoable. Bypass and Offline
  changes are one history step each.
- Accessible names identify the channel, the **Plugin** role, the instrument name and the state.
  The Plugin/power controls have keyboard activation; the command registry exposes the state
  commands for the focused channel.

## Out of Scope

Audio-track input slots, instrument replacement undo semantics beyond the existing replacement
flow, per-instrument gain/trim, sidechain routing, AU hosting, and a general plugin manager.

## Acceptance Criteria

- On instrument tracks the first Inserts row is the Plugin slot; no effect can be inserted,
  dropped, or moved before it. Master has no Plugin slot. An empty track opens the instrument
  picker from its slot.
- Bypass silences the instrument output before Gain and effects while the instrument editor and
  worker remain active. Undo and redo restore the flag. The state survives save and reopen.
- Offline releases the instrument worker and preserves its state; opening the project, selecting
  the track, enabling audio, playback and record preparation do not load it. Bring Online loads
  the saved state. Both directions survive undo/redo where history is available.
- Existing projects without the flags open online and unbypassed. Save and reopen round-trips
  both flags and the instrument state.
- The command registry and context menu expose both states; keyboard focus on the Plugin slot
  targets them. Accessible names and long-name tooltips are present.
- Compare egui renders at 1024 and 760 points for online, bypassed, offline, empty, long-chain
  and Master states. The Plugin row stays visible while effect chains scroll.
- Run the T02/T03 hosting regressions and T12 insert effects regressions after the worker
  lifecycle changes.

## Decision Record

- 2026-11-20 — The user asked for the first slot of an instrument track to be the virtual
  instrument and chose a fixed slot with a power control.
- 2026-11-20 — The user chose normal plugin bypass for power (output muted, worker online) and a
  separate context-menu/command Offline state that releases the worker, for templates where
  instrument tracks are brought online gradually.
- 2026-11-20 — The user chose a four-row capacity: Plugin, up to two effects, and Add effect.
- 2026-11-20 — The user confirmed the device/template and listening pass and asked to close the
  task.

## Evidence Archive

See [T35 history and verification](../evidence/T35-instrument-slot.md) for progress,
commands, results, failures and verification limits.
