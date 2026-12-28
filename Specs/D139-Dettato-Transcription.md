# D139 — Dettato transcription, adjustable, with tempo from the audio

Status: done; closed by the composer 2026-12-28. Spec and mockup approved by Arcy 2026-12-21 ("Approvo tutto"), including the three open points with their
recommendations; probe done (full pass go); Adjust timing decided 2026-12-21. Interview 2026-12-21.
[Mockup](https://claude.ai/artifact/WcziNb8MGCByCDcbZTNNw7) (Claude Design, sources in `UI/Mockups/D139/`): board 1 the
dialog (interactive), board 2 Advanced open with One instrument and Sections, board 3 Adjust with the live preview,
board 4 progress and states, board 5 Settings › Transcription. History:
[Evidence/D139-Dettato-Transcription.md](../Evidence/D139-Dettato-Transcription.md).

Replaces the engine of [D131](D131-Audio-To-MIDI-Transcription.md) and removes [D130](D130-Muscriptor-Dependencies.md)'s
dependencies. Builds on [D42](D42-Tempo-Track.md) (the tempo map and `writeTempoMap`), [D43](D43-Meter-Track.md)
(meter), [D73](D73-Audio-Quantise.md) (onset detection, warp markers), [D75](D75-Audio-Stretch-Algorithms.md) (the
part's stretch mode), [D86](D86-Score-Lane.md) (Dynamics lane) and [D17](D17-Commands-And-Keybindings.md)
(commands). D131's velocity and dynamics rules and its doubled-note rule stay as they are.

## Purpose

MuScriptor's weights are CC BY-NC 4.0, for non-commercial use only; Clef is not for sale, but should not depend on them. Dettato (KobiMusic, code and
weights Apache-2.0) transcribes more accurately with a model 65 times smaller. The composer also wants to tune the
transcription before and after running it, and to get a stable project tempo from audio that has none
(a Suno song "at 80 BPM" drifts all along, which breaks loops and the grid).

## Decisions (interview 2026-12-21)

- **Stages**: transcriber, evidence repairer, grouper (instrument tracks) and the **drum-kit** drum model. The
  orchestral drum model is left out: its training data includes non-commercial recordings. The grouper's also does
  (MUSDB18, IRMAS); the composer accepts it, and the Licenses page says so.
- **Weights ship inside the app** (Apache-2.0 allows it): no download, works offline.
- **Tuning before and after**: settings in the dialog before running; afterwards **Adjust Transcription…** re-decodes
  from the kept analysis with a live preview, without running the network again.
- **Controls**: a few musical controls, and an **Advanced** section with the model's real thresholds.
- **Tempo**: inside this task. An option in the dialog sets the project tempo from the audio; the stabilisation mode
  and whether the audio is warped to the grid are chosen in the dialog.

## Workflow

- **Transcribe to MIDI…** (unchanged command, audio part menu too) opens the dialog for the selected audio parts.
  The job runs in the background with progress and Cancel, one job at a time, as in D131. Closing the project
  cancels it. The whole result (tracks, notes, dynamics, tempo map, part move, warp markers) is one undo step;
  cancel or failure changes nothing.
- **Adjust Transcription…** (new command, MIDI part menu too) is available on MIDI parts written by a transcription
  of this session whose analysis is still kept (see Analysis cache). It opens the same dialog in adjust mode; the
  notes of those parts update live while controls move (the tracks too with Detect instruments). Adjust shows the
  Notes section only: the instruments and the tempo stay as the transcription wrote them, and a line names that
  tempo. **Apply** keeps what the preview shows as one undo step; **Cancel** restores what was there. If notes were
  edited by hand since, the dialog says the edits will be replaced.
- After the project is reopened the analysis is gone: Adjust Transcription… is unavailable and its tooltip says
  "Transcribe again to adjust".

## Dialog

One dialog, two modes ("Transcribe" runs the job; "Adjust" applies the preview). Sections, top to bottom:

### Instruments
- **Detect instruments** (grouper): one MIDI track per instrument found, named with its General MIDI name.
- **One instrument**: the D131 family chips and the instrument menu. Every note goes to one track with that name;
  the grouper does not run. Suno stems of one instrument family are the main case.
- **Drums** checkbox (drum-kit model): adds a Drums track. Disabled, with the reason, when a selected part's file
  is below 40 kHz (the model reads 7.8–20 kHz).
- The last answers are preselected; the first time: Detect instruments, Drums off.

### Notes (macros)
| Control | Range, default | Drives |
|---|---|---|
| Sensitivity | 0–100 %, 50 % | onset threshold 0.60 → 0.25 (50 %) → 0.08, piecewise linear; second-voice threshold scaled by the same ratio |
| Note length | 0–100 %, 50 % | frame threshold 0.65 → 0.40 → 0.15: higher holds notes longer |
| Shortest note | Off, 10–250 ms; Off | notes shorter after repair are removed |
| Clean-up | Off · Gentle · Standard · Strong; Standard | repairer keep / insert thresholds: Gentle 0.25 / 0.75, Standard 0.40 / 0.60, Strong 0.55 / 0.50; Off skips the repairer |
| Two notes on one key | on/off; on | the transcriber's second voice per key |
| Drum sensitivity | 0–100 %, 50 % | drum-kit threshold 0.80 → 0.50 → 0.20 (shown with Drums on) |

**Advanced** (folded): the real values, edited directly — onset, offset, frame and second-voice thresholds, frames
below the frame threshold that end a note (2), onset suppression window (3 frames), offset search start (2 frames),
repairer keep and insert thresholds, the grouper's smallest track (30 notes), drum peak gap (3 frames). Moving a macro
updates the Advanced values; editing an Advanced value shows the macro as "Custom". **Reset** restores the defaults
(the model's own `config.json` values).

The settings used are stored with each transcribed part (re-opened by Adjust) and as the app's last-used settings.

### Tempo
- **Set the project tempo from this audio** checkbox, off by default. Available with one or more parts; the tempo is
  read from the **tempo source**, a menu of the selected parts (default: the part with the strongest onsets).
- **Mode**: **Follow the audio** (a tempo point per beat, lightly smoothed: the grid follows every drift),
  **Constant** (one tempo for the whole range), **Sections** (constant stretches with a change only where the tempo
  really moves). Default: Constant.
- **Round to whole BPM** (Constant and Sections; on): 79.62 becomes 80 when the rounded grid moves no detected beat
  more than 30 ms further from the grid than the exact tempo does (per section), else the exact value is kept and
  the dialog says why ("79.60 BPM kept: 80 BPM would move a beat 564 ms further from the audio").
- **Meter**: the meter at the part's start (D43), changeable; Clef does not detect it.
- **Warp audio to the grid** (Constant and Sections; on): warp markers (D73) on every detected beat move the audio
  onto the stabilised grid with each part's stretch mode (D75); Reset Warp removes them. Applied to the selected
  parts; other audio parts in the range are named in a warning, not warped. Off: the audio is untouched.
- A summary under the section says what the chosen options will do; the tempo found ("79.6 BPM, steady within
  ±1.8 BPM → 80 BPM, 4/4, downbeat at 0:00.42", the part move, a rounding kept) is reported when the transcription
  is added, as the dialog cannot know it before the audio is analysed.
- The tempo source menu: "Strongest beat (automatic)", then the selected parts.

## Behaviour

### Notes
- The input is the part's audio as it plays (trim, stretch, reverse), without track effects, as in D131. Pitched
  notes cover the 88 piano keys.
- Tuning: estimated first; when the audio sits 10 cents or more off A440 it is analysed retuned and the times mapped
  back, as Dettato does.
- Velocity and notation dynamics: D131's rules from the audio level. Drum hits take the drum model's velocity.
- D131's doubled-note rule (same pitch, onsets within 50 ms on two instruments: kept once) stays.
- Placement: with no tempo written, notes stay at their real times on the existing tempo (D131). With the tempo
  written and the audio warped, notes are placed by beat position (each note keeps its place between its two
  detected beats), so they land with the warped audio. With the tempo written and the audio not warped, notes stay
  at their real times, so they stay with the audio.

### Tempo
- **Beats**: an onset-strength curve from the tempo source (D73's detector) plus the transcribed note onsets, a
  tempo estimate (autocorrelation with a prior centred on 100 BPM, 60–180 BPM, half and double tempo resolved by the
  prior) and dynamic-programming beat tracking. Clef's own code; no beat model (the open ones are non-commercial or
  of unchecked licence).
- **Downbeat**: with the chosen meter, the bar phase that best matches low-register note onsets and onset strength
  on bar starts.
- **Constant**: a robust line fit of beat index against time (Huber); its slope is the tempo.
- **Sections**: piecewise-constant fit by dynamic programming, a section at least 8 bars, a change only when the
  tempo moves by 2 % or more.
- **Follow the audio**: one point per beat, median of three beat intervals pulled halfway back to each detected beat,
  linear ramps; each point's tempo is corrected until the ramps, as Tracktion plays them (steps of a quarter beat),
  put every beat where the smoothed grid has it.
- **Local tempo**: the beat tracker follows a tempo per 6 s stretch (a Viterbi path over the autocorrelation lags,
  one octave of change costing more than a strong peak gains), so Sections and Follow can find changes.
- **Writing**: the map is replaced only over the tempo source's range, through `writeTempoMap` (D42), one undo step
  with the rest. The transcribed audio parts move together so the source's fitted first downbeat lands on the nearest
  bar line at or after the part's start (less than one bar); the summary shows the move. Warp markers are written
  as markers that pull without a transient of their own (the kind guided parts use), so they are not pentagons.

### Analysis cache
- One network pass per part keeps what the decoders need: the probability maps (six 88-key maps at 50 frames/s,
  about 100 KB per second of audio), the three transcriber states the repairer and grouper read (float16, about
  10 MB per second: 2.4 GB for a 4-minute part), the tuning estimate and the drum-model outputs.
- Kept on disk under `~/Library/Caches/Clef/Transcription/<session id>/`, deleted when the project closes and at
  launch; at most 8 GB, the oldest analysis dropped first (its parts lose Adjust). A transcription whose MIDI parts
  or audio parts are no longer in the document is dropped too.
- Adjust re-runs decode, repairer, grouper and drum decode on the cache. For a 4-minute part on an M-series Mac the
  preview updates within 1 s with One instrument and about 5 s with Detect instruments (resolved point 4).

## Engine

- `TranscriptionBackend` stays the boundary, split in two: **analyse** (audio → analysis, the slow pass) and
  **decode** (analysis + settings → notes per track and drum hits). The MuScriptor backend, muscriptor.cpp, ggml,
  pffft, the Metal shader step and the D130 pins are removed; the `instruments`/`families` tables move to General
  MIDI programs (the grouper's 73 instruments).
- **Runtime**: ONNX Runtime 1.27.0 (MIT), pinned in `cmake/fetch-dependencies.sh`. Five graphs are exported from
  Dettato's PyTorch code by `Tools/dettato/` (Dettato 2.0.1; the Hugging Face weight revisions are in the archive's
  README). The `.onnx` files and the grouper's track head (`grouper_track_head.bin`), with Dettato's LICENSE and
  NOTICE, are the release asset `dettato-models-2.0.1` of alearcy/Clef (a prerelease, 87 MB packed), fetched
  hash-checked by `fetch-dependencies.sh` and copied into the app bundle (`Contents/Resources/Dettato`). No Python at build or run time.
  - `transcriber.onnx`: one 8 s window, input the front end's output (1, 9, 800, 288), outputs the six head logits,
    the hidden state and the stem output. Core ML (ML Program, all compute units) runs 477 of its 480 nodes; the three
    GRUs run on the CPU provider. The export rewrites three spots without changing the arithmetic (attention split,
    rotary embedding without an empty slice, pitch mixing as matrix products).
  - `repairer.onnx`: one 8 s window of notes (any count), with the context and beat-grid features computed by Clef.
    CPU provider (Core ML returns wrong values for it).
  - `grouper.onnx`: four 24 s windows at a time (Clef pads the last batch), any note count, from the grouper's own
    front end computed by Clef. CPU provider (Core ML fails on its dynamic shapes).
  - `drum_embed.onnx` (run by Clef in chunks of 8000 frames with 200 frames of margin) and `drum_trunk.onnx` (the
    whole part), both Core ML.
- **Ported to C++** from Dettato's Python (Apache-2.0, "modified" noted in the file headers): the harmonic
  log-frequency front end (STFT 2048 and 512, 10 ms hop, 3 bins per semitone, harmonics 0.5–7), the tuning estimate
  and resampling, the 8 s windows every 2 s with the Hann taper, the peak-picking decoder, the repairer's note
  features, the grouper's clustering decode and the drum decode. Each port is checked against reference outputs that
  the export script writes from Python on fixtures.
- Loading and running on worker threads with a limited thread count; nothing on the audio thread; memory bounded
  for long parts (hidden states streamed to the cache, not held whole).

## Settings › Transcription

- "Dettato, built in" with its version and Hugging Face revisions; licence Apache-2.0 with a link; the note: "The
  instrument grouper was trained partly on recordings licensed for non-commercial research (MUSDB18, IRMAS)."
- When old MuScriptor files are found in `~/Library/Application Support/Clef/Models/`: "Old MuScriptor models
  (1.4 GB) are no longer used. Remove" (moves them to the Trash).
- Window › Licenses: Dettato (Apache-2.0 and NOTICE), ONNX Runtime (MIT and its third-party notices); muscriptor.cpp,
  ggml and pffft removed.

## Commands

"Transcribe to MIDI…" (unchanged), "Adjust Transcription…" (new, MIDI part menu), "Settings: Transcription…"; no
default keys; in Actions, keyboard shortcuts and Commands search.

## UI contract

Implemented as [transcription](../UI/Library/views/transcription.md) and [settings](../UI/Library/views/settings.md).
Differences from the mockup, resolved: the pre-run tempo summary describes the options (see Tempo); Adjust has no
"Change…" link for the tempo (the tempo is changed by transcribing again); the Advanced fields are in two columns of
name and number.

`UI/Library/` and `UI/ComposerStyleKit`: the dialog (both modes, Advanced folded and open, the tempo summary), the
progress strip, Settings › Transcription. The dialog is a new view file in the library. A Claude Design mockup is
approved before UI implementation.

## Order of work

1. **Probe**: done 2026-12-21. Full pass go (42–48 s for a 4-minute mix, under the 90 s limit; final notes match
   PyTorch). Adjust: the notes take 0.25 s, re-running the grouper about 4.5 s (resolved point 4). Results in
   Evidence.
2. Engine, decoders and cache behind the boundary, with the fake-backend tests updated.
3. Tempo analysis and writing.
4. Dialog, Adjust, Settings page, licences.

## Acceptance

- Automated: the C++ front end and decoders match the Python reference outputs; macro → threshold mapping;
  Advanced shows "Custom"; Adjust changes notes and restores on Cancel, one undo step on Apply; analysis cache limit
  and cleanup; tempo: a synthetic click track at 80 BPM with ±2 BPM drift gives Constant 80 within 0.05 BPM, Sections
  splits a 90 → 120 BPM file at the change within one beat, Follow places every beat within 20 ms; warp markers on
  every beat; note placement in the three cases; the part move to the downbeat; command availability (Adjust off
  after reopening); old-model removal.
- With real weights (`needs-weights`, local): a known fixture gives the expected notes, and the grouper names a
  piano-and-bass fixture with two tracks.
- The composer transcribes strings, brass and woodwind stems of a Suno song, adjusts them with the preview, sets the
  tempo with Constant and warp on, and judges notes and grid usable for loops.

## Resolved points (2026-12-21)

1. The exported `.onnx` files are a pinned release asset of the Clef repository.
2. Warp applies to the selected parts only; other audio parts in the range are named in a warning.
3. Adjust is unavailable after the project is reopened.
4. With Detect instruments the Adjust preview waits for the grouper: notes and tracks change together, about 5 s
   after a control moves (a spinner shows meanwhile); with One instrument it updates within 1 s.
