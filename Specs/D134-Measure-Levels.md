# D134 — Measure levels from the Articulation Split

Status: spec and mockup approved by Arcy 2026-12-15; implemented, automated checks green; awaiting the composer's GUI check with a real library and CI. [Mockup](https://claude.ai/artifact/G6QpuLmUak2w7E6RWEE915) (sources in `UI/Mockups/D134/`). History: [Evidence/D134-Measure-Levels.md](../Evidence/D134-Measure-Levels.md).

## Purpose

Last task of the Suno stems → articulated MIDI feature ([D126](D126-Articulation-Map-Schema.md)–[D133](D133-Level-Matching.md)). D133 evens articulations out from offsets the composer types; this task measures them from the instrument that is actually loaded, so the composer does not have to compare by ear.

## User decisions (interview 2026-12-15)

- The measure is started by the composer, from the Articulation Split node (button and registry command), when the instrument is loaded. It never runs by itself.
- It measures **level only** (dB). The onset delay ("Plays early") is not measured here.
- The result is shown first; on confirmation it is written to the node's embedded library copy and to the library file in Settings, with `source` `measured`.

## Measure

- Available on a node with a library loaded (D128) and an instrument after it in the same rack. Without them the button is disabled and says why.
- For each enabled articulation of the library and each of three dynamics (p 48, mf 80, f 112), Clef renders offline, through the Split and the instrument exactly as playback would, a test note (C4, 2 s) with that articulation selected at the start. What drives the dynamics follows the library's `dynamics` field (D132): velocity, CC1 or CC11 at that value; CC7 is sent at 127 so a volume left low by an earlier Write Dynamics (D133) does not mute the measure.
- The level of a render is the RMS of its loudest 100 ms (so a short note is measured at its body), in dB. An articulation's level is the average of its three dynamics; its offset is that level minus the reference articulation's (Sustain by default), rounded to 0.1 dB and limited to −24…+24.
- An articulation that renders silence (below −80 dBFS) is reported as "no sound" and left unset: usually its keyswitch is wrong or the instrument has not finished loading. The measure of the others still completes.
- A measure can be cancelled; nothing is written until the composer confirms. It runs off the message and audio threads and does not touch the live transport; the project is not modified by it (no undo step until Apply).

## Result and writing

- A dialog lists each articulation with its measured offset (and "no sound" where it applies) next to the value it has now, with **Apply** and **Cancel**.
- Apply writes the offsets to the node's embedded copy (`gain_compensation.offsets_db`, `source` `measured`) in one undo step, and asks before also saving them to the library file of the same name in Settings; with a different content already measured or typed, the dialog says so. The library file is saved through the D127 save path (validated, atomic).
- Typing a value in Settings afterwards sets `source` back to `manual` (D133).

## Commands

"Articulation Library: Measure Levels…" goes through the shared registry (Mixer category, no default key), Actions and Commands search, with an assignable key, and is the node's button.

## Engine and safety

Message thread starts and polls a worker; the worker owns its own offline render and never touches live audio. No project format change beyond the offsets already allowed by D126. Cancelling or closing the project stops the worker; a plugin that fails to render reports the articulation as "no sound".

## UI contract

Authority `UI/Library/` and `UI/ComposerStyleKit`: a kit button in the Split node footer (beside the Library menu), the render status view, the kit notice with its table for the result and a kit Dialog for the save question. A Claude Design mockup is approved before UI implementation.

## Acceptance

- On a test instrument with known gains per articulation, the measured offsets match them within 0.5 dB.
- A silent articulation is reported and left unset; Cancel writes nothing; Apply is one undo step and does not change anything else.
- The library file keeps its other fields and gains the offsets with `source` `measured`.
- Automated tests for the level maths, the Apply and the file write; the offline render with a deterministic test instrument; full suite and CI green.
- Manual check by Arcy with a real sample library: the measured offsets sound right under Write Dynamics (D133).
