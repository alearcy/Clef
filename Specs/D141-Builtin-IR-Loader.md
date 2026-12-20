# D141 — Built-in IR loader

Extends [D139](D139-Builtin-Equalizer.md) (same family) and [D17](D17-Commands-And-Shortcuts.md).

Status: spec approved by Arcy 2026-12-20 ("Procedi"). UI mockup approved by Arcy 2026-12-20 (`UI/Mockups/D139/`).

## Purpose

Convolution plugin that loads external impulse responses, with a waveform view of the loaded IR.

## Decisions (interview 2026-12-20)

- Loads external IRs (WAV/AIFF/FLAC; mono, stereo, 4-channel true stereo).
- Parameters: mix, pre-delay, low cut, high cut, output gain, length trim.
- Waveform display of the loaded IR (with trim marker).
- Import: drag and drop a file onto the plugin, or import a whole folder (list of IRs in the plugin).
- The IR is copied into the project so it never breaks when the original moves (confirmed 2026-12-20).

## DSP and quality

- Uniformly partitioned FFT convolution, background-thread IR loading and resampling to the project rate, crossfade when swapping IR, latency reported to PDC.
- Audio-thread rules from AGENTS.md.

## Acceptance

- Unit tests: convolution against direct reference on test IRs; mix 0 bit-exact dry; sample-rate conversion; folder import; swap without clicks.
- GUI: drag and drop, folder import, waveform (manual Mac check).
