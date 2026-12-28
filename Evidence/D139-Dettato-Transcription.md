# D139 — history

## 2026-12-21 — why, and what Dettato offers

- MuScriptor (D131's engine) has CC BY-NC 4.0 weights; NeuralNote 2.0 also moved to MuScriptor. Basic Pitch (Apache-2.0)
  was considered as a fallback.
- Dettato (github.com/kobimusic/dettato, package 2.0.1, checked 2026-12-21): code and the four models' weights
  Apache-2.0 (repository and Hugging Face cards). Author's benchmark: composite F1 59.2 against MuScriptor 1.3B 45.1 on
  nine public sets.
- Training data per the cards: transcriber — synthetic soundfont audio plus URMP (CC per the author); evidence
  repairer — in-house synthetic; drum-kit model — synthetic only; orchestral drum model — also MUSDB18-HQ
  (non-commercial); grouper — Slakh2100, MusicNet, GuitarSet, Medley-solos-DB, OpenMIC (CC BY) plus MUSDB18 and IRMAS
  (non-commercial research).
- Tunable values found in the code and configs: transcriber `on_th 0.25, off_th 0.3, fr_th 0.4, fr_low_frames 2,
  on_nms 3, v2_th 0.3`, decoder `min_dur 0.02, off_min_frames 2`; repairer `keep_th 0.4, insert_th 0.6`; grouper
  decode `min_notes 30` (and clustering internals); drums `drum_kit 0.5, peak_gap_frames 3, hit_length_s 0.1`.
- The package needs PyTorch; CPU is slow per the author (15 s clip in 87 s on a laptop), hence the probe with Core ML.
- This Mac has torch 2.12.1 and onnxruntime 1.27.0 with the Core ML provider (for the export probe).

## 2026-12-21 — interview (Arcy)

- Stages: first answer "anche grouper e batteria"; then, on the licence question, "Grouper e kit, no orchestrale".
- Tuning: "Prima e dopo, con anteprima". Controls: "Pochi macro + Avanzate".
- Tempo: "Dentro questa spec". Earlier in the conversation: the DAW may not know the tempo of imported audio; the
  exported MIDI should set the timeline tempo, averaged to stabilise it (Suno songs drift around their nominal BPM,
  which breaks loops).
- Weights: "Inclusi nell'app". Audio after stabilising: "Scelta nel dialog". Tempo scope: "Opzione nel dialog".

## 2026-12-21 — approval

Arcy: "Approvo tutto" (spec, mockup, and the three open points with their recommendations).

## 2026-12-21 — probe

Environment: this Mac (Apple silicon), Python 3.14.6, torch 2.12.1, onnx 1.24.0, onnxruntime 1.27.0 (CoreML EP),
Dettato 2.0.1 (GitHub `097b0bd`), weights at Hugging Face revisions: dettato `a0d1e354`, dettato-evidence `5633f28e`,
dettato-grouper `5a94cea2`, dettato-drums `97801f23`. Scripts: `Tools/dettato/export_transcriber.py`,
`export_others.py`, `compare_song.py`, `adjust_timing.py`.

Baseline, unmodified Dettato on `olafur.wav` (223.9 s mix, 48 kHz): MPS 61.9 s whole pipeline (peak RSS 2.7 GB);
stages on MPS / CPU: transcriber pass 28.5 / 87.8 s, decode + evidence 0.1 s, repairer 0.2 / 0.1 s, grouper
1.05 / 2.32 s, drums 12.4 / 6.5 s.

Transcriber graph (front end outside):
- First export: CPU parity 4.6e-5 (logits), 2.7 s per window; Core ML with the default NeuralNetwork format fails,
  ML Program runs but in 30 partitions (scalar Gather on rank-5 q/k/v, empty RoPE slice, Einsum in PitchMix).
- After the three rewrites (exactly equal to the original in PyTorch, max difference 0.0): 477/480 nodes in Core ML,
  4 partitions; per window 0.33 s (GRU on CPU 129 ms, Core ML 206 ms). Batch 4 or 8 is not faster per window.
  Parity Core ML vs PyTorch: logits 5.1e-5, probabilities 1.4e-6.

Other graphs on a real 60 s excerpt (CPU provider unless noted), max abs difference to PyTorch:
- repairer: 5e-6 to 2.4e-5 at 53, 5 and 300 notes; 3 ms per window. Core ML: differences up to 11 (wrong).
- grouper (batch 4): 1e-4 on the real batch, up to 1e-3 at 64 / 192 / 320 random notes; 0.73 s per batch
  (PyTorch CPU 0.32 s). Core ML with dynamic shapes: 4.7e-2 and "unbounded dimension" errors. Core ML with a fixed
  batch 4 × 192 notes: 4.4e-4, 0.33 s. A fixed batch-1 export gave wrong values on the CPU provider (2.1, at every
  optimisation level) but right values on Core ML: not investigated further; Clef always runs batch 4.
- drum embed / trunk: 2.4e-6 / 2.0e-5, Core ML equal; 0.11 s embed for 60 s.

Whole songs, transcriber via ONNX (Core ML), rest unchanged, against PyTorch CPU:
- `olafur.wav` 223.9 s: 42.2 s (network 37.1 s) vs 90.2 s; 1170 repaired notes both; final tracks identical
  (1055 of 1055 notes with the same track).
- `La via (demo).wav` 252.7 s: 48.3 s (network 41.6 s) vs 104.1 s; 6270 notes both; 4386 of 4428 grouped notes
  identical incl. track (strings 293 vs 322). PyTorch MPS vs CPU on the same song: 4402 of 4428 (strings 332).

Adjust from the cached pass (`olafur.wav`, repairer and grouper via ONNX on CPU): on_th 0.25 / 0.15 / 0.40 →
1170 / 1234 / 1043 notes; decode + evidence 0.10–0.14 s, repairer 0.10–0.12 s, grouper 4.4–5.1 s (network
3.4–3.8 s, its front end 0.9–1.0 s, which depends only on the audio and can be cached).

Verdict: full pass go. Adjust under 1 s for the notes; with Detect instruments the grouper adds about 4.5 s
(open point in the spec).

## Phase 2: engine behind the boundary (2026-12-21)

- C++ ports checked by `DettatoParity` (`Tests/DettatoTests.cpp`, fixture `Tests/Fixtures/dettato-parity.bin` from
  `Tools/dettato/make_fixtures.py`): 21 checks pass (front end 5e-5, notes and drum hits exact, repaired notes within
  one 0.1 ms rounding step, grouper tracks equal on the 2-window fixture).
- ONNX Runtime 1.27.0 (`ClefTranscription`: `DettatoRuntime`, `DettatoAnalysis`, `DettatoBackend`); the Job runs
  analyse then decode; MuScriptor, ggml and the model downloads removed.
- `ctest -R "DettatoParity|^Transcription$"`: pass. `TranscriptionWeights` (local, `CLEF_DETTATO_MODELS` =
  `.dependencies/dettato-models`, exported from the scratchpad probe): the struck C4 E4 G4 C5 fixture gives the four
  pitches at their times with One instrument (10.7 s for 5 s of audio on the first run, Core ML compiling);
  Detect instruments + Drums runs (4 notes, one track named Electric Guitar). Core ML logs E5RT shape errors while
  partitioning the drum graphs (dynamic time axis) and falls back; the run succeeds.
- Models published 2026-12-21 (user's approval) as the prerelease `dettato-models-2.0.1` of alearcy/Clef:
  `dettato-models-2.0.1.tar.gz`, 86,758,755 bytes, sha256 `d23e0334…cb5597b8`; a clean hash-checked fetch gave files
  byte-identical to the local exports.
- Open: the piano-and-bass grouper fixture with real weights is still to write.

## Phase 3: tempo from the audio (2026-12-21)

- `TempoAnalysis` (pure) with `TempoTests` on synthetic clicks (±3 ms jitter, accent every 4): 80 BPM ±2 BPM drift
  → 256/256 beats within 3.1 ms, downbeat on the accent, Constant 79.978 → 80; 90 → 120 BPM → Sections split at
  beat 97 (change at 96), 90 and 120; Follow (80 → 110 with ±3 BPM wobble) within 3.5 ms; 79.6 BPM over 300 beats
  not rounded (80 would add 564 ms).
- Session (`TranscriptionTempo`, click WAV imported at beat 4.3, fake engine with a note per click): Constant + warp
  writes 80 BPM from bar 3, moves the part 1.54 s so the fitted downbeat is on the bar, a guided marker per beat,
  every note on its grid beat (< 0.03 beat); without warp no marker and notes at real times (< 0.01 beat); one undo
  restores map, position and warp. Follow on Tracktion's real map: worst beat 3 ms (25 ms before the ramp
  integration mirrored Tracktion's quarter-beat steps).

## Phase 4: dialog, Adjust, Settings (2026-12-21)

- `TranscriptionPanel` replaces the D131 instrument question; the kit dialog gained `withWidth` and
  `setContentHeight`. Snapshots (`ProjectSessionTests --transcription`, `CLEF_SNAPSHOTS`): the dialog in its box
  (board 1, Advanced open: board 2), Adjust (board 3), Settings (board 5), compared by eye with the mockup.
- Automated: macro mapping and Custom, Clean-up with values edited by hand, Reset, Drums off below 40 kHz, settings
  round-trip; Adjust in the session (two previews, Cancel restores tracks and notes, Apply is one undo step after
  the transcription's own); the store's limit, pruning and a decode of a dropped record; command count 630.
- Not yet verified: Adjust with the real networks in the running app, and the composer's acceptance on Suno stems.

## Closed (2026-12-28)

- Composer: "La prova D139 considerala fatta e chiusa". Closed by this decision; no new check was run. Adjust with the real networks in the
  app and the real-weights grouper fixture have no recorded result here. The CI criterion was dropped with GitHub CI (2026-12-22).
