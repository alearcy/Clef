---
name: MIDI functions drawer
kind: view
status: app-local
source: [Source/MidiFunctionsDrawer.cpp, Source/MidiFunctionsDrawer.h, Source/MainComponent.cpp]
components: [text-button, glyph-toggle, menu-button, checkbox, text-field, icons]
views: [piano-roll, tool-row]
snapshot: snapshots/midi-functions.png, snapshots/midi-functions-sections.png, snapshots/midi-functions-collapsed.png
---

# MIDI functions drawer

## Purpose
D102: Quantize, Humanize, Transpose, Scale quantize, Note operator, Strum and Legato for the selected notes (else every note of the
selected MIDI parts), with a live preview. Mockup:
https://claude.ai/artifact/5BCECRPQKTsLA6D4ZeugKa (boards 1–2, revised after the composer's comments of
2026-11-12).

## Anatomy
- A `surface` drawer at the MIDI editor's left edge, left of the keybed and the parts column, from
  the first row under the timeline header (beside the Transpose and articulation rows, so no empty `canvas`
  area is left above it) to the editor's bottom; the keybed (or the parts column) and the lanes rest against it, with no gap. 232 wide.
- Title row: "MIDI functions" (13 bold) and the collapse chevron (the kit chevron, mirrored). Under it
  the target readout (11 px): `accent` ("5 notes · 1 part", "All notes of 3 parts") or `secondary`
  ("Nothing to process").
- Seven accordion sections (Quantize, Humanize, Transpose, Scale quantize — board 5 — Note operator,
  Strum, Legato — board 4, added 2026-11-13): a 28-pixel header with the
  chevron (down open, right closed), the name in 11 bold and, while that section previews, PREVIEW in
  11 bold `accent` at the right. Rows are 28 high: a 64-pixel `secondary` caption, then the control.
- Choices share space equally where possible. Longer labels such as Nearest borrow space from shorter ones. Choices are flat [text buttons](../components/text-button.md) side by side, the chosen one
  `peacock` (Keep · End · Fixed, Chromatic · In scale, Nearest · Up · Down, Count · Grid, Up · Down) — never the recessed segmented
  well (composer, 2026-11-12). Feels are a [glyph toggle](../components/glyph-toggle.md) pair.
- Values use 12 px regular with space for the full ± 100 ms timing range. They are [value sliders](../components/fader.md#value-slider) (composer, 2026-11-13: sliders, not
  − + steppers), the unit in the value text ("80 %", "± 10 ms", "+2", "120 tick"); Semitones/Degrees,
  Octaves and Curve fill from zero.
- Note operator draws its repeats for the current values on a nominal note: a 40-pixel `canvas` strip
  with one `selection` (oxblood) bar per repeat, its width the gate and its height the velocity.
- Scale quantize: "Move to" and, under it, the readout "3 of 14 notes outside the scale" (11 px
  `secondary`).
- Bottom of each open section: Cancel and Apply (Humanize: Random and Apply). Apply is lit `peacock`
  while its section previews; Cancel shows only then. Other sections' Apply is disabled meanwhile.
- **Collapsed** (snapshot `midi-functions-collapsed.png`): a 24-pixel `surface` rail by the keybed with
  the expand chevron and "MIDI FUNCTIONS" (11 bold `secondary`, vertical). A click on the rail opens it.

## Behaviour
Changing a value previews (the roll and playback show the result, recomputed from the original
notes); Apply or Return commits one undo step, Cancel or Escape restores the notes and the section's
values as they were when the preview began. Any other command, a press outside the drawer and the
transport bar, a key the roll handles, another section's preview, recording or a document change ends
the preview the same way, with no history. Every action is a registry command (MIDI functions, Quantize, Humanize,
Transpose, Quantise pitch to scale, Note operator, Strum, Legato, the six transpose steps); the chevrons' tooltips carry the live binding.
Values, open sections and the collapsed state are application settings.

## Differences from the mockup (resolved)
- The Note operator's velocity ramp is two stepper rows (Velocity, →) instead of one "100 % → 60 %"
  row: two steppers do not fit one 190-pixel row.

## Do / Don't
- Do keep the drawer for functions that modify notes; Step input lives in the tool row (D103).
- Don't add a tool-row button for the drawer: it collapses to its rail.
