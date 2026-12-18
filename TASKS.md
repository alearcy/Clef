## TODO

The single ordered plan: take the first line of the first incomplete wave, spec it, implement it, stop.
A line becomes a link once its specification exists in `Specs/`; when the task is done its line is removed.
A spec in `Specs/` that this list does not link is done.

**P0 — Protect recordings and delivered audio.** Work in this order, one task at a time.
- [F09 — Protect existing renders and reject unsupported formats](Specs/F09-Safe-Render-Replacement.md) — implemented, local checks passed, awaiting CI and merge
- [F10 — Report recording failures even when Stop comes first](Specs/F10-Recording-Final-Status.md) — implemented, local checks and EVO 16 Stop test passed, awaiting CI and merge
- [F11 — Keep master MONO out of deliveries](Specs/F11-Mono-Monitoring.md) — implemented, automated checks passed, awaiting listening check, CI and merge
- [F12 — Keep later clips and notes out of render tails](Specs/F12-Isolated-Render-Tails.md) — implemented, automated checks and listening check passed, awaiting CI and merge

**P1 — Real-time safety, DSP accuracy and studio qualification.** Reproduce suspected defects before changing the engine.
- [F13 — Give the audio thread exclusive ownership of smoothing](Specs/F13-DSP-Control-Ownership.md) — implemented, automated and ThreadSanitizer checks passed, awaiting click check, CI and merge
- [F14 — Remove callback waits from Monitor FX](Specs/F14-Monitor-FX-Publication.md) — implemented, automated, ThreadSanitizer and listening checks passed, awaiting CI and merge
- [F15 — Retire part gain curves after the last reader](Specs/F15-Gain-Curve-Lifetime.md) — implemented, automated, address and thread sanitizer checks passed, awaiting CI and merge
- [F16 — Remove DC bias from PCM quantization and dither](Specs/F16-PCM-Dither.md)
- [F17 — Verify muted instruments, plugin recall and latency changes](Specs/F17-Instrument-Recall.md)
- [F18 — Contain invalid plugin output and measure denormal cost](Specs/F18-Invalid-Audio-Samples.md)
- [E11 — Validate sample-rate conversion, LUFS and true peak](Specs/E11-Conversion-And-Metering.md)
- [E12 — Measure summing, automation timing and stereo coherence](Specs/E12-Mix-And-Automation-Accuracy.md)
- [E13 — Qualify real orchestral templates and playback deadlines](Specs/E13-Orchestral-Stress.md)
- [E14 — Qualify multichannel recording and physical latency on EVO 16](Specs/E14-EVO16-Recording.md)
- [D135 — Expose audio deadline and dropout diagnostics](Specs/D135-Audio-Diagnostics.md)

**P2 — Plugin isolation and audio interchange.** Confirm new feature workflows before implementation.
- [E03 — Probe out-of-process plugin hosting](Specs/E03-Plugin-Isolation.md)
- [D136 — Offer isolated hosting for eligible instruments and effects](Specs/D136-Isolated-Plugin-Hosting.md)
- [D116 — Write BWF timestamps for stem placement in other DAWs](Specs/D116-BWF-Stem-Placement.md)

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

**13 Plugin hosting**
- [D09 — CLAP instruments](Specs/D09-CLAP-Instruments.md) — deferred until a hosting adapter exists

**14 Suno stems to articulated orchestral MIDI** — one JSON map per sample library; articulations are D63 directions
- [D127 — Settings › Articulation Libraries: import, view and edit maps in a form](Specs/D127-Articulation-Libraries-Settings.md) — implemented, CI green; awaiting GUI check

**Nice to have** — not in the first release
- D64 — MPE with per-note automation
- D107 — Groove: extract from audio or MIDI, apply to MIDI and audio, a groove library across projects (split from D73)
- E07 — Probe: whisper.cpp word timestamps on sung vocals, local model
- D95 — Lyric lane: words extracted from a vocal clip, edges snapped to transients, a word selects its range for editing

**P3 — Picture and timecode.** Deferred until the composer starts working with video.
- [E09 — Probe video sync, timecode and frame rates](Specs/E09-Picture-Sync.md)
- [D118 — Add a synchronized video track and timecode workflow](Specs/D118-Video-Track.md)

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
