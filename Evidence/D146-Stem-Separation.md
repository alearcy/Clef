# D146 — history

## 2026-12-25 — request and interview

- Arcy: "aggiungiamo lo stem separator con demucs", from github.com/adefossez/demucs, "usa l'ultimo tag, la 4.1.0".
- Answers: model "6 stem" only (four-stem fast and fine-tuned models not chosen); weights "Dentro l'app"; result "Tracce
  sciolte, originale muto"; choice "Stem singoli + Resto".

## 2026-12-25 — what was checked

- `git ls-remote --tags`: `v4.1.0` = `6a604bb002d12c4fbabb303ba64db40b5c5743f0`, the only tag. Repository licence MIT.
- The Hugging Face pages of `HTDemucs`, `HTDemucs-ft` and `HTDemucs-6s` (adefossez) have no licence field. The README
  says of the training set "MusDB + 800 songs", and of the six-stem model that the piano source "is not working great".

## 2026-12-25 — probe (Apple M4 Pro, 24 GB; throwaway scripts, not in the repository)

- Demucs 4.1.0 with torch 2.16.0; `htdemucs_6s` exported to ONNX opset 17 without STFT and inverse STFT, attention
  fast path off. 114.6 MB in single precision.
- ONNX Runtime 1.27.0 in Python, one 7.8 s window of noise, against PyTorch:

| Provider | Load | Runs | Error below the output (frequency / time branch) |
|---|---|---|---|
| CPU, 6 threads | 0.2 s | 0.99, 1.05, 0.72 s | 82 / 75 dB |
| Core ML, CPU and GPU | 16.5 s | 6.42, 0.25, 0.23 s | 122 / 113 dB |
| Core ML, all units | 22.9 s | 0.45, 0.27, 0.24 s | 122 / 113 dB |

- A 4-minute part is 42 windows: about 10 s of network time on Core ML by calculation, after the first run's compile.
- Not measured: a whole song, music instead of noise, the half-precision graph, the C++ side, a second launch with
  Core ML's cache.

## 2026-12-25 — approval

- Arcy: "Approvo tutto" (spec, mockup, shipping the weights, copying fader, pan and output). Publishing the models as a
  release asset was set apart and needs his word.
- Arcy, on the draft's "Clef is sold": "clef non è in vendita, ricordatelo". Spec and D139 corrected.

## 2026-12-25 — engine against Demucs 4.1.0 in Python (shifts 0)

- Export: 27,414,996 weights, 27,389,976 in half precision, 59.9 MB. Against PyTorch on the CPU: −82.2 dB (frequency
  branch), −75.5 dB (time branch).
- `DemucsTests`: spectrogram −132.5 dB, inverse −136.9, overlap −141.1, resampling there and back −114.6.
- `ProjectSessionTests --stems-weights`, 12 s synthetic signal on Core ML: Vocals −120.5 dB, Drums −111.3, Bass −127.4,
  Guitar −122.0, Piano −121.7.
- Real music (`test.mp3` of the Demucs repository, 20 s, looped to 4 minutes), first 4 s against Python: Drums −118.0 dB.
  The clip has no real bass, voice, guitar or piano (stems at −78 to −85 dBFS): their errors are −76 to −81 dB. Other
  takes the leftovers by design, so it differs from Demucs's own (−24.4 dB).
- 4 minutes of stereo at 44.1 kHz: 15.8 s, engine start from the cache included (target 30 s). The first start on this Mac
  compiled for 21.3 s; the cache is 416 MB. The stems' sum is 138.5 dB below full scale off the original.

## 2026-12-25 — session, dialog and window

- `ProjectSessionTests --stems` passes with a fake network: names, order, copied settings, Rest, trimmed, reversed,
  stretched, warped, crossfading, mono, 48 and 96 kHz parts, one undo step and redo, cancel, failure, full disk, parts deleted,
  changed or moved meanwhile, saving meanwhile, refusals, the dialog, the strip, the command.
- The first run failed at −43.8 dB on a stem against its source: the check was wrong. Demucs removes the mix's mean before
  the network and gives it back to every source; the expected value now has it.
- Snapshots compared with boards 1 and 3: same content and order. Differences: the reasons are a call-out, not a tooltip.
- Found on the way in the kit's dialog, older than D146: the last letter of a button's label could be clipped ("Cance"),
  and five buttons passed a "↩" the kit draws itself. Both fixed.

## 2026-12-25 — whole suite, `build-release`

- `ctest -j 4` without three tests: 118 of 118 passed in 118 s, the two `needs-weights` ones included. `PlaylistTiming` and
  `LoadTest100` run on their own: passed.
- Not run: `LoadTemplate`, which plays the composer's template through the real audio device.
- Not done: separating a Suno song in the open app, listening, transcribing a stem (the composer's acceptance).

## 2026-12-25 — models published

- Arcy: "Pubblica i modelli". Pre-release `demucs-models-4.1.0` on alearcy/Clef (public), 51,004,501 bytes, the pinned sha256.
  `releases/latest` still answers `v0.1.5`.
- The script's own download into an empty folder: hash accepted, files identical to the local ones.

## 2026-12-25 — acceptance

- Arcy, after trying the `build-release` app opened for a Suno song: "funziona, chiudi D146 e fai il push".
