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
