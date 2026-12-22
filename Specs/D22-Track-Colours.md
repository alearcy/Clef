# D22 — Track colours inherited by parts

## Status

DONE 2026-10-25 — user acceptance: "ok, chiudi task" (accepted D22 including the piano-roll note/velocity follow-up). Depends on D11/D12/D17/D18/D19.

## Acceptance

- Add **Track Colour...** to the track context menu, targeting the clicked track. Offer a colour picker/palette and **Reset Track Colour** to return to the established default.
- Show the chosen colour on the track header and use it for all parts on that track, including existing, newly created, recorded, imported, duplicated and pasted parts. A part moved to another track adopts its destination track's colour; no separate per-part colour override in this task.
- Preserve readable names, note previews, keyboard focus, the selected-part cue, recording previews and mute/solo state across light/dark choices. Colour identifies the track without replacing existing non-colour selection/state cues. Preserve the application's ivory surfaces and established selection roles.
- Previewing/cancelling the picker must not leave unintended project edits. One accepted colour change/reset is one Tracktion undo transaction.
- Persist the colour in Tracktion-backed track/project state; older projects and missing/invalid colour values use the existing default. Undo/redo and reopen update headers and parts together. Do not recolour piano-roll note editing or change musical content/routing.

## Part title and selection

Every arrangement part has a title band in its track colour, selected or not. Selecting one part or several
turns only their content into one neutral light blue, the same on every track, in the Dark, Light and Grey
themes; the name turns bold. Muted and missing parts use a quieter tone. A row too low for a band turns whole,
inside an edge in the track colour. Approved design: board "D: contenuto neutro",
https://claude.ai/artifact/RECxAapUexhEQiqkCpYyhs (exact values: `UI/Library/views/arrangement.md`).

## Actions and shortcuts

Register **Choose Track Colour** and **Reset Track Colour** in D17's shared registry, Actions/keyboard configuration and Commands search, supporting user-assignable keystrokes and live hints. Commands act on the selected track; menu invocation captures the clicked track identity. Disable without a valid target. Individual colour values remain parameters of the chooser, not separate commands.

## Validation required

- Automated: per-track independence, propagation to all part creation/movement paths, stable targeting, cancellation, reset, one-step undo/redo, persistence/legacy fallback and command discovery/remapping.
- GUI launch and gestures: picker, light/dark colours, readable previews and selected/recording states, scrolling, all track heights, keyboard access and accessibility.
- Listening/hardware: not applicable. No audio behavior changes.

## Evidence

[History and evidence](../Evidence/D22-Track-Colours.md).
