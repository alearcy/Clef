---
name: Transcribe to MIDI and Adjust Transcription
kind: view
source: [Source/TranscriptionViews.h, Source/TranscriptionViews.cpp, Source/MainComponentTranscription.cpp]
snapshot: snapshots/transcription-dialog.png
---

# Transcribe to MIDI and Adjust Transcription

D139 (mockup `UI/Mockups/D139/`, boards 1–4). One body, `TranscriptionPanel`, in a kit
[dialog](../components/dialog.md) 720 wide (`withWidth`); it scrolls when taller than the window.

## Transcribe
Message: "Dettato, built in. The settings apply to the N selected parts." Sections under 11-px bold uppercase
`secondary` captions, separated by a 1-pixel `divider` line; rows 26 high, names in a 150-pixel column.
- **Instruments**: a [segmented control](../components/segmented-control.md) Detect instruments | One instrument and
  a `secondary` line saying what it does. One instrument adds the family buttons (`peacock` when the instrument is
  theirs) and "Or one instrument" with the instrument menu. **Drums** checkbox with "· drum-kit model, adds a Drums
  track", or disabled with "Unavailable: …" when a part is below 40 kHz.
- **Notes**: Sensitivity, Note length, Shortest note as sliders with their value right ("50 %", "Custom", "Off",
  "60 ms"); Clean-up as a four-way segmented control (none lit when its values were edited by hand); Two notes on
  one key; Drum sensitivity only with Drums on. The disclosure chevron and **Advanced** open two columns of number
  fields (thresholds, frames, smallest track, drum values) and a `secondary` note; **Reset** restores the model's
  defaults for the notes, not the instrument or the tempo.
- **Tempo**: Set the project tempo from this audio; Tempo source (Strongest beat, or a part), Mode Follow the audio |
  Constant | Sections, Meter (the part's), Round to whole BPM and Warp audio to the grid (Constant and Sections
  only); disabled while the checkbox is off. A `secondary` summary says what will happen; the result's notice names
  the tempo found.
- Buttons **Cancel** / **Transcribe ↩**. The settings are kept as the last used.

## Adjust Transcription
`snapshots/transcription-adjust.png`. Message: "N parts from “…” · from the kept analysis, no new network pass".
A `danger` line when the notes were edited by hand since; the Notes section only; under a divider the note count
("356 notes (were 412) · Cello, Viola"), the tempo line in `secondary` (the tempo stays as written) and the
preview status ("Updating the preview…", "Preview updated in 0.4 s."). A moved control previews in the document
behind the dialog; **Apply ↩** keeps it as one undo step, **Cancel** restores what was there.

## Progress strip
`JobStrip`, shared with [stem separation](stem-separation.md). A 40-pixel `panel` bar over the window's bottom edge: "Transcribing 1 of 2 · <part> · <stage>" (Reading the audio,
Finding notes, Cleaning up, Detecting instruments, Tempo), a 6-pixel groove with the `accent` fill, the percentage
and **Cancel**; "Preparing the model for this Mac…" without a groove until the model is loaded.
While the job works, a translucent light crosses the whole strip behind its text and button ([sheen](../components/sheen.md), D147).
