---
name: Merge to stereo and track inputs
kind: view
status: app-local
source: [Source/MergeDialog.h, Source/TrackSourceRow.h, Source/ResampleDialog.h, Source/ProjectSessionResample.cpp, Source/ProjectSessionMerge.cpp, Source/MainComponentRender.cpp (openMergeDialog, runMerge), Source/ArrangementMenus.cpp]
components: [checkbox, text-button, menus, callout]
snapshot: [snapshots/merge-dialog.png, snapshots/resample-dialog.png, snapshots/track-sources.png]
---

# Merge to stereo and track inputs (D127)

Approved boards: https://claude.ai/artifact/FUmwBXaqi8d6JxzGhsZf5j.

## Merge dialog (board 1)
`Merge Mono Tracks to Stereo…` (⌥⌘M; track menu on audio tracks, Edit menu) opens its own window (native title bar),
320 wide on `panel`.

- Title "Merge to stereo" at 13 bold.
- **L** and **R** rows: a bold `secondary` letter and the source track's name on a `field` chip.
- **Swap L / R**: a [checkbox](../components/checkbox.md); the two names exchange. Remembered in the project.
- When the parts do not line up, an 11-px `danger` line "Clips do not line up on both tracks."
- 11-px `secondary` "Originals are kept and muted."
- Footer: **Cancel** and the primary **Merge ↩**. Return merges, Escape cancels.

Progress is the [render](render.md) card, tag "MERGE · RENDERING". A selection that cannot be merged (not mono,
frozen, disabled, ARA, missing file) opens no dialog and says why in a [call-out](../components/callout.md).

## Track sources in the In menu (board 2)
The audio track's **In** menu (also `Track Input: Sources…`) has a **Tracks** section between the interface inputs and
Audio settings, one 24-px row per eligible track:

- Unlinked: the name. Clicking links it Post fader, on.
- Linked: a tick and the name, then three 38-px chips: **Post**, **Pre** (the current tap filled `content`, the other
  outlined) and **On** / **Off**. Clicking the name unlinks.
- A source that would make a loop is greyed, "<name> (would loop)".
- **Clear Track Sources** closes the section when something is linked.

Every click is one change and closes the menu. The track header reads "In: N tracks" in the track colour.

## Resample dialog (board 3)
`Resample Selected Tracks…` (channel menu, Edit menu) opens its own window, 360 wide on `panel`.

- Title "Resample".
- **One stem per track (N new tracks)** / **Sum to one track**, then **Offline (faster than real time)** /
  **Online (real time, records live plugins and hardware)**: two exclusive pairs of [checkboxes](../components/checkbox.md).
  Both choices are remembered in the project.
- Three labelled rows: **Tap point** (combo: Post fader / Pre fader), **Range** (combo of the ranges that exist, each
  with its bars: First to last part, Loop, Selection; or "Markers (n ranges)"), **Tail** (slider 0–30 s, "None" at 0).
  All are remembered.
- 11-px `secondary` "Source tracks are left unchanged. Undo removes the new tracks."
- Footer: **Cancel** and the primary **Resample ↩**. Return resamples, Escape cancels.

Progress is the [render](render.md) card, tag "RESAMPLE · RENDERING" or "RESAMPLE · RECORDING".
