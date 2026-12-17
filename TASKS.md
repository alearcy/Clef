## TODO

The single ordered plan: take the first line of the first incomplete wave, spec it, implement it, stop.
A line becomes a link once its specification exists in `Specs/`; when the task is done its line is removed.
A spec in `Specs/` that this list does not link is done.

**Process** — development cost and verification; no change to the app's behaviour
Done.

**0 Reliability.** Done.

**1 Foundations.** PDC first: it gates the mixer, sidechain, freeze, bounce and render. Done.

**2 Editing surface.**

**3 Arrangement and track state.** Done.

**4 Mixer and routing.** Done.

**5 Automation.** Done.

**UI pass.**
- [UI15 — Composer Dark refresh](Specs/UI15-Composer-Dark.md) — in progress
- [UI16 — Appearance themes](Specs/UI16-Appearance-Themes.md) — implemented, automated checks green; awaiting GUI check and CI
- [UI17 — Modern Studio](Specs/UI17-Modern-Studio.md) — revised, awaiting composer review and CI
- UI19 — Disclosure arrows readable everywhere: expand and fold arrows (rack node fold, file, plugin and preset lists, render folders, assistant rows, take-lane menu, REC chip) now use the kit chevron; implemented, awaiting macOS build, GUI check and CI. Open: the "▾" text after menu-button labels, and the ▸ buttons of the rack modulation rows
- [D125 — Project overview minimap and toggleable status info box](Specs/D125-Project-Overview-Footer.md) — implemented, automated checks green; awaiting GUI check and CI


**Fixes from the 2026-12-17 review (open).** Each needs a repro on the Mac before a change:
- A VI on a muted track does not initialise (Kontakt/Spitfire): muted tracks keep processing their plugins; check on the Mac
- [D132 — Assistant reasoning effort](Specs/D132-Assistant-Effort.md): implemented; check on the Mac
- Several selected tracks: move and fades apply to every selected track (cut and arm already do)

**Templates and presets.** Done.

**6 Recording and takes.** Done.

**7 Chords and composition.** Done.

**7b MIDI functions.** Done.

**7c Inspector.** Done.

**8 Audio** — needs its own `UI/` pass before implementation
- [D123 — ARA with any plugin, on a part or on a whole track](Specs/D123-ARA-Any-Plugin-Track-Slot.md) — implemented, automated checks green; awaiting GUI and listening checks

**9 Render and resources.** Done.

**10 Scale** — fluid at 100 tracks, usable up to Tracktion's 400. Done.

**UI motion and in-place editors** — composer request 2026-12-11. Done.

**11 Stems and notation**
- [D86 — Score lane in the MIDI editor](Specs/D86-Score-Lane.md) — spec and mockup approved; ready (E06 accepted)
- D116 — BWF timecode in rendered stems, so Digital Performer places them on import
- [D117 — MusicXML export](Specs/D117-MusicXML-Export.md): multi-instrument score, transposing instruments, a notation-only dynamics lane, articulations from expression maps

**12 Picture**
- E09 — Probe: video playback in sync with the transport
- D118 — Video track

**13 Plugin hosting**
- E03 — Probe: out-of-process plugin hosting
- [D09 — CLAP instruments](Specs/D09-CLAP-Instruments.md) — deferred until a hosting adapter exists

**14 Suno stems to articulated orchestral MIDI** — one JSON map per sample library; articulations are D63 directions
- [D126 — Articulation map: schema and loader](Specs/D126-Articulation-Map-Schema.md) — implemented, automated checks green; awaiting CI
- [D127 — Settings › Articulation Libraries: import, view and edit maps in a form](Specs/D127-Articulation-Libraries-Settings.md) — implemented; pure parts tested; awaiting macOS build, GUI check and CI
- D128 — Articulation Split loads a library from the Settings list: asks before replacing rows, keyswitch velocity, `requires` CC, velocity-zone advance, first-note link; a missing library opens Settings; spec and mockup approved, node loading built and seen working on macOS (Cinematic Studio Strings fills the rows); listening check done. Open: CI
- [D129 — Abstract articulations over D63 directions, editable in the piano roll](Specs/D129-Abstract-Articulations.md) — implemented, automated checks green, GUI check done; awaiting CI
- [D130 — muscriptor.cpp and ggml pinned in `cmake/fetch-dependencies.sh`](Specs/D130-Muscriptor-Dependencies.md) — implemented, built locally; awaiting CI (own PR)
- [D131 — Audio-to-MIDI transcription](Specs/D131-Audio-To-MIDI-Transcription.md) behind `TranscriptionBackend`; weights downloaded on demand after showing the CC BY-NC license — implemented and checked in the app; CI pending
- [D132 — Classify articulations and write dynamics](Specs/D132-Articulation-Classifier.md) — implemented and checked by hand by Arcy 2026-12-15; awaiting CI on the branch merge
- [D133 — Level matching](Specs/D133-Level-Matching.md) — implemented and checked by hand by Arcy 2026-12-15; awaiting CI on the branch merge: Clef applies each articulation's measured offset on a CC7 lane that follows the dynamics lane, so a pp legato then an ff staccato still gets louder
- [D134 — Measure levels](Specs/D134-Measure-Levels.md) — implemented and checked by hand by Arcy 2026-12-17; awaiting CI on the branch merge: automatic measure from the Articulation Split node: offline renders of the same test note per articulation at several dynamics through the loaded instrument (onset delay, loudness), written back to the library

**Nice to have** — not in the first release
- D64 — MPE with per-note automation
- D107 — Groove: extract from audio or MIDI, apply to MIDI and audio, a groove library across projects (split from D73)
- E07 — Probe: whisper.cpp word timestamps on sung vocals, local model
- D95 — Lyric lane: words extracted from a vocal clip, edges snapped to transients, a word selects its range for editing

Working rules for this list:

- One project schema bump for the time axis (D42/D44/D45/D53/D90) and one for automation and
  performance (D61–D66, D76, D54). Never one per task.
- Every new user action goes through the command registry, the Actions list, Commands search and an
  assignable keystroke (D17).
- Audio surfaces and the mixer are designed in `UI/` before they are implemented.
- A backlog item extends, never restates, the DONE spec it builds on; its spec names that predecessor.

## First-version acceptance

Compose and revise parts in the piano roll, arrange them with audio, listen through MIDI/audio routing,
and save/reopen without losing work. Automated checks, GUI use, listening and real timing remain
separate evidence.

Priority confirmed 2026-10-24: make MIDI reliable first. Tracks are hybrid (MIDI and audio on the same
track); host external VST3, AU and CLAP instruments with configurable audio output. Audio editing comes
last. Complete one task and stop before starting the next. UI authority is
[UI/Library](UI/Library/README.md).

## Where evidence lives

Dates, commands, results, limits, feedback and follow-ups of a task are recorded in `Evidence/`, in the
file with the same name as its specification. Read it only when the history is needed. It is not a planning
document; the specification holds only the current truth. This file holds the order and the acceptance criterion only, so nothing has to be read
twice.
