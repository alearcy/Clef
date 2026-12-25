---
name: Separate Stems
kind: view
source: [Source/StemSeparationViews.h, Source/StemSeparationViews.cpp, Source/JobStrip.h, Source/MainComponentStems.cpp]
snapshot: snapshots/stem-dialog.png
---

# Separate Stems

D146 (mockup `UI/Mockups/D146/`, boards 1 and 3). `StemPanel` in a kit [dialog](../components/dialog.md) 520 wide.

## Dialog
Message: "Demucs, built in. The stems of “X” go on new tracks below it, and the part is muted."; with several parts, "The
stems of the N selected parts go on new tracks below them, and the parts are muted."
- **Stems**, a section heading, then six [checkboxes](../components/checkbox.md) in rows 28 high: Vocals, Drums, Bass,
  Guitar, Piano, Other. Piano ("· the weakest stem of the model") and Other ("· strings, brass, woodwinds, synths: all the
  rest, together") carry a `secondary` note after the name; the whole row ticks the box.
- Under a 1-pixel `divider`, a `secondary` line that follows the choice: "6 new tracks. Together they sound like the
  original.", "4 new tracks: 3 stems and Rest, with Guitar, Piano and Other in one track. …" (`snapshots/stem-dialog-rest.png`)
  or "Choose at least one stem.".
- **Cancel** / **Separate ↩**; Separate is disabled, Return included, while no stem is ticked. All are ticked the first
  time, the last answer afterwards.

A part that cannot be separated opens no dialog: a call-out at the pointer says why, as for the other part commands.

## Progress strip
The bar of the [transcription](transcription.md) (`JobStrip`, one class for both): "Separating 1 of 2 · <part> · Finding
stems", the groove, the percentage, **Cancel** and the light that crosses it ([sheen](../components/sheen.md),
`snapshots/stem-strip-light.png`); "Preparing the model for this Mac…" until the network is loaded
(`snapshots/stem-strip.png`). Only one of the two jobs runs at a time.

## Result
New audio tracks "<track> Vocals", … "<track> Rest" directly below the original, in its colour; the original part is drawn
muted and the new parts are selected.
