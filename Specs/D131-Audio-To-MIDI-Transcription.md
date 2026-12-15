# D131 — Audio-to-MIDI transcription

Status: approved 2026-12-14; dynamics revised 2026-12-15 (notation dynamics instead of a CC1 curve); implemented, awaiting the composer's GUI and listening checks and CI. [Mockup](https://claude.ai/artifact/UqcsdcZcQKbet16pYx4mu5) approved (sources in `UI/Mockups/D131/`). History: [Evidence/D131-Audio-To-MIDI-Transcription.md](../Evidence/D131-Audio-To-MIDI-Transcription.md).

Part of the Suno stems → articulated MIDI feature (D126–D134 in `TASKS.md`), on the engine pinned by [D130](D130-Muscriptor-Dependencies.md). The composer turns an instrument stem into editable MIDI notes with dynamics. Articulations are D132.

## Workflow

- **Transcribe to MIDI…** (registry command, also in the audio part menu) is available with one or more audio parts selected.
- A dialog asks what the audio is: a **family** (Strings, Brass, Woodwinds, Keyboards, Guitars, Bass, Drums, Voice, Synth) or a single instrument of the model. There is no automatic choice (it misreads Suno stems); the last answer is preselected. It applies to every selected part.
- The job runs in the background with progress and **Cancel**; the composer keeps working. Parts are transcribed one after another; one job at a time. Closing the project cancels it.
- The result is one MIDI track per instrument found, placed under the audio track, with one MIDI part per transcribed audio part at the same position and length. The whole result is one undo step. Cancel or failure changes nothing.

## Behaviour

- The input is the part's audio as it plays (trim, stretch and reverse applied), without track effects.
- Notes stay where they sound, on the project tempo. No quantisation and no tempo detection.
- **Velocity** comes from the audio level at each onset, relative to the loudest passage of that part.
- **Dynamics** (decision 2026-12-15): the audio level over time becomes notation dynamics in the existing D86 Dynamics lane of each new part: a mark (ppp … fff) where the level settles on a new step, a crescendo or diminuendo hairpin where it moves by two steps or more, without a rest, over a second or more (a quicker move is one mark). The level is smoothed over about 0.4 s and changes step only past a 1.5 dB margin, so a single accent makes no mark. The loudest passage of the part is ff; each step below is 5 dB. Marks closer than one beat are merged. The Dynamics lane opens. No controller is written: D132 turns the dynamics into velocity, CC1 or CC11 per articulation.
- CC7 is never written: it is reserved for level matching between articulations (D133).
- With several instruments found in one part, they share the dynamics of that audio.
- A note the model writes on two instruments at once (same pitch, onsets within 50 ms) is kept once, on the instrument with more notes in that part.
- No notes found: a message says so and nothing is created.

## Model

- Weights: muscriptor GGUF, small (200 MiB), medium (590 MiB, default) or large (2.6 GiB), from [DamRsn/muscriptor-gguf](https://huggingface.co/DamRsn/muscriptor-gguf), kept in `~/Library/Application Support/Clef/Models/`.
- Settings › Transcription: choose the size, download, remove.
- Nothing is downloaded before the composer accepts the CC BY-NC 4.0 (non-commercial) licence, shown with the size. Transcribing without a model opens this page.
- A download is checked against a SHA-256 pinned in the source. A failed or cancelled download leaves no usable file.

## Implementation constraints

- `TranscriptionBackend` is the boundary: audio in, notes out. Only its muscriptor implementation includes `msl` headers, in its own C++23 target.
- Loading and transcribing run on a worker thread with a limited CPU thread count; nothing runs on the audio thread. The first device enumeration can take about 13 s and shows "Preparing the model".
- Audio is mixed to mono and resampled to 16 kHz with a windowed-sinc resampler.
- Build as in D130 "What D131 must handle"; muscriptor.cpp, ggml and pffft appear in Window › Licenses.
- Own pull request (dependencies).

## Commands

"Transcribe to MIDI…" and "Settings: Transcription…", with no default key.

## UI contract

`UI/Library/` and `UI/ComposerStyleKit`: the dialog, the progress and Cancel, and the Settings page. A Claude Design mockup is approved before UI implementation.

## Acceptance

- Automated, with a fake backend: note placement on trimmed, moved and stretched parts, velocity and notation dynamics (marks and hairpins) from known audio, one undo step, cancel and failure leave the project unchanged, download rejected on a wrong hash, command availability.
- With real weights (test labelled `needs-weights`, run locally): a known fixture produces the expected notes.
- The composer transcribes strings, brass and woodwind stems of a real Suno song and judges the notes correctable with small edits.
- CI green on the merged commit.

## Open points

- None.
