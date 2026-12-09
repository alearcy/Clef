# T56 — Per-Track MIDI Input Selection

- **Status** — Draft — 2026-12-09. Raised by the user during T20 manual checks; no interview yet.
- **Priority** — To agree.
- **Task** — [T56](../../TASKS.md)

## Goal

Each MIDI/instrument track chooses its MIDI input. The default is **Any**: every available
input is accepted and active.

## Open Questions

0. `main` (T53, recording several MIDI tracks at once, each on its own input) already adds a
   per-track MIDI input. Reconcile with it before the interview; this task may reduce to the
   default value and any remaining UI.


1. How does this interact with the current rule that only the selected track receives live
   notes (T04)? Does an armed or monitored track receive its input when not selected?
2. Is the choice a port, a port plus channel, or several ports? Is "Any" also a channel filter?
3. Where is it set: track header, inspector, or both? Is it saved in the project, and what
   happens when a saved device is missing on open (keep the name, show it offline)?
4. Does it apply to recording (T06) and comping (T26) as well as live play?

## Decisions

Default input: Any (user, 2026-12-09). Interview the user before implementation; the device
side touches T17 device handling and the realtime rules in `AGENTS.md`.
