---
name: Merge to stereo and track inputs
kind: view
status: app-local
source: [Source/MergeDialog.h, Source/ProjectSessionMerge.cpp, Source/MainComponentRender.cpp (openMergeDialog, runMerge), Source/ArrangementMenus.cpp]
components: [checkbox, text-button, menus, callout]
snapshot: snapshots/merge-dialog.png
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
