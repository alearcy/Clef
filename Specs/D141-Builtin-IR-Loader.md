# D141 — Built-in IR loader

Extends [D139](D139-Builtin-Equalizer.md) (same family) and [D17](D17-Commands-And-Shortcuts.md).

Status: spec approved by Arcy 2026-12-20 ("Procedi"). UI mockup approved by Arcy 2026-12-20 (`UI/Mockups/D139/`). Implemented; accepted by Arcy in the app 2026-12-21.

## Purpose

Convolution plugin that loads external impulse responses, with a waveform view of the loaded IR.

## Decisions (interview 2026-12-20)

- Loads external IRs (WAV/AIFF/FLAC; mono, stereo, 4-channel true stereo).
- Parameters: mix, pre-delay, low cut, high cut, output gain, length trim.
- Pre-delay in milliseconds or tempo-synced (Arcy, 2026-12-21): a *Sync* toggle turns the pre-delay knob into a note value (1/64, 1/32T, 1/32, 1/16T, 1/16, 1/8T, 1/16D, 1/8, 1/4T, 1/8D, 1/4, 1/4D, 1/2) at the tempo under the playhead.
- A bypass (power) button in the editor, the same state as the insert slot's power (all three Clef effects).
- Values read in whole numbers; a Q or ratio below 10 and a time below 1 ms keep one decimal (all three Clef effects).
- Waveform display of the loaded IR (with trim marker).
- Import: drag and drop a file onto the plugin, or import a whole folder (list of IRs in the plugin).
- The IR is copied into the project so it never breaks when the original moves (confirmed 2026-12-20): the plugin state stores it as 24-bit FLAC (base64), so it also travels with presets, copies and undo. At most 10 s are kept.

## DSP and quality

- Clef's own convolution (`Source/PartitionedConvolver.h`): no PDC latency, so the dry path needs no delay, and the same work in every block at any buffer size. The first 64 taps are summed directly; the rest is cut into partitions of 64, 512 and 4096 samples, and the work of the longer ones is spread over the blocks before their result is due.
- A 4-channel file is true stereo (LL, LR, RL, RR). Responses are brought to the same energy, each input's pair of channels on its own, so different IRs sit at a similar level.
- A background thread resamples a new response to the session's rate and builds its engine; the audio thread takes it without waiting, allocating or freeing, and crossfades to it over 50 ms (from the plain signal when there was no response). Playback, renders, bounces and freezes start only once the engine holds the whole response, so the tail is complete from the first block and two renders are identical.
- Wet path: pre-delay (0–250 ms, or a note value up to 2 s when synced; the tempo is read on the message thread every 150 ms and handed to the audio thread through an atomic), convolution, low cut (off at 20 Hz) and high cut (off at 20 kHz), 12 dB/oct matched biquads, output gain; then mixed with the dry signal.
- Length trims the tail with a 10 ms fade; the trimmed copy reloads 150–300 ms after the value rests.
- Import: Load file…, Import folder… (lists the folder's WAV/AIFF/FLAC files in the response menu and loads the first), previous / next, and drag and drop of a file or a folder anywhere on the editor. Errors show as a dialog.
- Audio-thread rules from AGENTS.md; the tail length is reported to Tracktion.
- Listed as "Clef IR Loader" (maker Clef, format Clef).

## Acceptance

- Session checks (Tests/BuiltinFxChecks.h): a WAV is loaded, stored in the project, survives deleting the original; a missing file is refused.
- The convolution against a direct sum in double precision, for every partition size, odd block sizes and both layouts; its level and resampling against JUCE's convolution, which older projects were made with; responses changed while blocks are processed all arrive, without a click (`TransportTests --offline-effects`).
- A 10 s true stereo response at a 64-sample buffer keeps every block far from its deadline (measured, not an automatic check).
- Offline renders (`TransportTests --offline-effects`): the first render after a load, a second one and one after a Length change each play the whole response, stereo and true stereo (every 0.1 s window within −60 dB of the response).
- Listening on the Mac: convolution matches the IR, mix 0 is dry, swapping IRs does not click.
- GUI: drag and drop, folder import, waveform (manual Mac check).

[History and evidence](../Evidence/D141-Builtin-IR-Loader.md).
