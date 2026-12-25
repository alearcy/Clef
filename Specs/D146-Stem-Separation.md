# D146 — Stem separation with Demucs

Status: spec and mockup approved 2026-12-25; implemented; the composer's acceptance is open.
[Mockup](https://claude.ai/artifact/GN2f8vJiJobmeXagmqf5E9) (sources in `UI/Mockups/D146/`): board 1 the dialog
(interactive), board 2 the result, board 3 progress and states. History:
[Evidence/D146-Stem-Separation.md](../Evidence/D146-Stem-Separation.md).

Builds on [D139](D139-Dettato-Transcription.md) (ONNX Runtime, the job and its progress strip),
[D127](D127-Mono-Merge-And-Track-Input.md) (new audio tracks and files in one undo step),
[D75](D75-Audio-Stretch-Algorithms.md) (stretch) and [D17](D17-Commands-And-Keybindings.md) (commands).

## Purpose

Split a mixed audio part (a Suno song, a reference recording) into stems on their own tracks, ready to mix, replace or
transcribe to MIDI. Demucs knows vocals, drums, bass, guitar and piano; strings, brass and woodwinds stay together in
**Other**, and the dialog says so.

## Decisions (interview 2026-12-25)

- **Engine**: [adefossez/demucs](https://github.com/adefossez/demucs) tag `v4.1.0`
  (`6a604bb002d12c4fbabb303ba64db40b5c5743f0`), the only tag of that fork.
- **Model**: the six-stem `htdemucs_6s` only. There is no model choice.
- **Weights inside the app**: no download, works offline.
- **Result**: one track per stem directly below the original, without a folder; the original part is muted.
- **Choice**: the composer ticks the stems; the stems not ticked are summed in one **Rest** track.

## Workflow

- **Separate Stems…** is available with one or more audio parts selected. The dialog lists the six stems, all ticked
  the first time and the last answer afterwards, and says which tracks will be made. With none ticked, Separate is
  disabled.
- The job runs in the background with progress and Cancel in the strip D139 uses. One job at a time, transcription
  included. Closing the project cancels it.
- The result is one undo step, "Separate Stems". Cancel or failure changes nothing and leaves no file.
- The new parts are selected, so Transcribe to MIDI… can follow.

## Behaviour

- **Input**: the range of the file that the part plays, before stretch, reverse, gain, fades and track effects. Each
  new part repeats the original's start, length, stretch, reverse, gain, gain curve and fades. A warped part is
  separated from the stretched copy it plays, and its stems carry no warp markers. A new part cannot be extended past the separated range.
- **Tracks**: "<track> Vocals", "… Drums", "… Bass", "… Guitar", "… Piano", "… Other", "… Rest", in this order, only
  those chosen. They take the original track's colour, folder, fader, pan, output, stretch mode and exclusion from
  transposition; not its inserts, sends or automation. Several parts of one track share one set of stem tracks; parts
  of different tracks get a set each.
- **Muting**: the original part, not its track.
- **Sum**: the stems of a part add up to its original audio. What Demucs leaves out, and everything above its
  22.05 kHz limit, goes to Other when it is ticked, else to Rest.
- **Crossfades**: they stay between parts that are separated together. A part separated without its neighbour keeps the
  fade as its own.
- **Files**: 32-bit float WAV in the package's `Audio/` folder, at the original file's sample rate, mono for a mono
  file and stereo otherwise. Undo keeps them there so redo works, as for Merge and Bounce.
- **Unavailable**, with the reason: ARA parts, parts with takes, missing files, files with more than two channels,
  more than an hour of audio, while recording, on a frozen or disabled track, while another job runs. The command is
  disabled without an audio part, while recording and while another job runs; the other reasons are said by a call-out
  when it runs, as for the other part commands (a macOS menu row has no tooltip, which the mockup asked for). A part
  that is warped and transposed is bounced first: the copy it plays has the transposition in it already. Too little
  disk space is reported before the network runs.
- The document may change while the job runs. If an original part was deleted, or what it plays changed, nothing is
  added for it and a notice names it.

## Engine

- **No Python at run time.** `Tools/demucs/` exports the network of the pinned tag to ONNX for the ONNX Runtime 1.27.0
  Clef already ships. The STFT and its inverse stay outside the graph and are written in C++ with vDSP.
  - Weights: `adefossez/HTDemucs-6s` on Hugging Face, revision `3c5ee475be622df764938de97e4281a7b07ffa58`
    (`5c90dfd2`, half precision, 55 MB). The graph keeps them in half precision and computes in single: about 55 MB
    more in the app.
  - Graph inputs: 343 980 stereo samples (7.8 s at 44.1 kHz) and their spectrogram; outputs: the frequency and time
    branches of the six sources. Core ML (ML Program), CPU as the fallback. Core ML compiles the network once per Mac
    (about 20 s) and keeps about 420 MB in `~/Library/Caches/Clef/CoreML/demucs-4.1.0`.
- **As Demucs does it**: 44.1 kHz stereo, normalised by the mean and deviation of the whole range, windows overlapping
  by 25 % with a triangular weight. Demucs's random time shift is left out, so the same audio always gives the same
  stems.
- The models are the release asset `demucs-models-4.1.0` of alearcy/Clef, fetched hash-checked by
  `cmake/fetch-dependencies.sh` and copied into `Contents/Resources/Demucs`. It is a pre-release, so the app's
  update check does not take it for a version of Clef.
- A separation backend is the boundary, with a fake one for tests. Reading, network and writing run on a worker
  thread; nothing runs on the audio thread. Audio is streamed in windows, so memory does not grow with the part's length.
- The job strip is shared with transcription rather than copied.
- Window › Licenses: Demucs (MIT, Meta Platforms). Its note says that the weights' pages state no licence of their own
  and that the model was trained on MUSDB18 (non-commercial) and 800 other songs.

## Commands

"Separate Stems…" (new; audio part menu above Transcribe to MIDI…, Actions, keyboard shortcuts, Commands search; no
default key). The strip's Cancel command serves both jobs and is named "Cancel Transcription or Stem
Separation".

## UI contract

`UI/Library/` and `UI/ComposerStyleKit`: the kit dialog with kit checkboxes, and the existing strip. A new view file
`UI/Library/views/stem-separation.md`.

## Acceptance

- Automated, with a fake backend: tracks, names, order and copied settings; Rest; parts trimmed, stretched, reversed,
  warped, mono, 48 kHz; several parts on one and on two tracks; one undo step and redo; cancel, failure and a full disk
  leave no track, mute or file; an original deleted or changed meanwhile; command availability and its reasons.
- The C++ STFT, inverse and window overlap match reference outputs written by Demucs in Python.
- The stems of a part sum to its original within −90 dBFS.
- With the real network (`needs-weights`, local): stems match Demucs 4.1.0 in Python (random shift off) with an error at
  least 50 dB below them; the time for a 4-minute stereo part on this Mac is recorded, with a target of 30 s after the
  first run.
- Snapshots of the real dialog and strip match the mockup.
- The composer separates a Suno song, listens to stems and Rest, and transcribes one of them.

## Resolved points

1. The weights carry no explicit licence. Clef is not for sale, and the composer accepts shipping them in the app.
2. Fader, pan and output are copied to the stem tracks; inserts, sends and automation are not.
