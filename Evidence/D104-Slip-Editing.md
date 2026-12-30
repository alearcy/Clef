# D104 — Slip editing: slide a part's content inside fixed edges · evidence

[Specification](../Specs/D104-Slip-Editing.md)

## Implementation

- `ProjectSession::slipLimits` / `slipParts` (`Source/ProjectSessionSlip.cpp`): one transaction; audio sets the
  offset with the same time range; MIDI uses `moveAllBeatPositions`, `takes::shift`, `directions::shifted`
  (preflighted) and `moveRegionAutomation`. No crossfade reconciliation is needed: the edges do not move.
- Arrangement timeline: `SlipDrag`, `slipBodyAt`, `updateSlipHover` (mouse move and modifier changes; Shift
  mid-drag re-snaps at once), `slippedView` / `slippedNotes` for the in-part preview, `paintSlipOverlay` for the
  snap line and chip.
- Tests: `ProjectSessionTests --slip` (session) and `--slip-ui [renders]` (window); ctest `SlipSession`, `SlipUI`.

## Projects with hidden notes did not open — 2026-12-30

- A real project was refused on opening ("A note needs a positive length and must stay inside the part."). `adoptOpened`
  compared every note with the part's length, ignoring the part's offset, so notes hidden by a trim or a slip, and notes
  ending on the part's end after a tempo change (a rounding error under 1e-5 beats), made the whole project unreadable.
- Opening now checks only the notes' own values. `SlipSession` saves and reopens a part with a hidden note; a copy of the
  project opens with all its parts and notes (plugins not loaded). Passed: ProjectSession, SlipSession, SlipUI, ProjectTabs,
  DawProject, SessionRecovery, SessionRecoveryStorage, SessionRecoveryUI, PlaybackStartup.
