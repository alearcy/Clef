# F19 — Audible real-time render · evidence

[Specification](../Specs/F19-Audible-Real-Time-Render.md)

## Interview and approval (2026-12-20)

- Composer confirmed all five design points ("ok a tutti i consigli e accettazione dei test") and approved `Specs/F19-Audible-Real-Time-Render.md` ("ok"):
  1. Replace the silent paced `Real time` mode in the Render dialog with live audible capture (updated caption, no third mode).
  2. Capture all active mix/stem/bus/folder sources of a range in a single live pass while monitoring the normal mix; run explicitly ticked muted stems in isolated passes so they never leak into the mix or parent buses.
  3. Keep Monitor FX active on live hardware monitoring while excluding it from all exported files; disable metronome, count-in, loop, punch and live input monitoring during the pass.
  4. Abort immediately on capture-queue overflow, disk write failure, disk full or audio device change/disconnect without touching existing target files (F09); Cancel stops transport, removes partial files and restores edit state.
  5. Automated verification in `RenderPlayback` + `RenderUI`, followed by manual Mac listening and file check.

## Implementation (2026-12-20)

- **Lock-free tap plugin** (`Source/RenderTapPlugin.h`, registered in `Source/EngineHost.cpp`): `composer::renderTap::RenderTapPlugin` is a zero-allocation, zero-lock pass-through Tracktion plugin inserted transiently via `ValueTree` (without `UndoManager`) post-fader, post-pan, pre-`MasterMonoPlugin` (preserving F11 stereo delivery while keeping live mono auditioning) and pre-`LevelMeterPlugin`. `applyToBuffer` slices incoming blocks against `fc.editTime` (already PDC-compensated by Tracktion's `PluginNode`) and pushes stereo float blocks into `composer::recording::Queue` (`Source/AudioRecordQueue.h`, with `writeFunction()` accessor added to save/restore the recording write callback).
- **Live capture & resampling** (`Source/ProjectSessionRender.cpp`, `Source/RenderExport.h`, `Source/RenderExport.cpp`):
  - `ProjectSession::render` runs `settings.realTime` through the live transport and audio device (`initialisePlayback()`), saving and restoring playhead, loop, punch, click track, `stopAtEnd`, input monitor modes and the queue write callback (`LiveSessionScope`).
  - Starts 2 blocks before `0.0` when `rangeStart <= 0.0` so Tracktion's `WaveNode` is contiguous at sample 0 with no 40-sample live de-click ramp.
  - Visual folder stems share taps with their unmuted member tracks and sum their captured float files post-pass; explicitly ticked muted stems run in dedicated isolated passes.
  - When the requested output sample rate differs from the live device rate, `renderExport::resample` resamples captured 32-bit float WAVs off-thread using `juce::ResamplingAudioSource` before measurement, normalisation, dither and encoding.
  - Strict teardown order: disarm targets -> stop transport -> detach & remove taps -> `freePlaybackContext()` -> `queue.drain()` -> `queue.endTake()` -> close WAV writers -> restore edit state and clean flag.
- **F12 live tail isolation** (`Source/RenderSourceEndNode.h`, `Source/ClipAdvanceNode.h`): enabled `ComposerSourceEndNode` and `ClipAdvanceNode` boundary cuts whenever `composer::renderSourceEnd::seconds >= 0.0` (including live real-time render passes), and preserved `ComposerSourceEndNode`'s held-note/released state across live graph swaps via `findNodeWithIDIfNonZero`.
- **UI** (`Source/RenderDialog.cpp`): updated the Real time caption to `"Plays live and audibly at 1× speed while capturing all chosen sources."`.
- **Technical debt**: removed the completed `Audible real-time render capture (D80, 2026-11-19)` entry from `TECH_DEBT.md`.

## Automated verification (2026-12-20)

- Build: `rtk proxy cmake --build build-tracktion-matched --target TransportTests ProjectSessionTests ClefApp -j 8` — exit 0.
- Tests: `rtk proxy ctest --test-dir build-tracktion-matched -R "^(RenderPlayback|RenderUI)$" --output-on-failure`:
  - `RenderUI` — **Passed** (18.55 s)
  - `RenderPlayback` — **Passed** (76.75 s), covering D80, F09, F11 (offline + live real-time), F12 (offline + live real-time with bus delay and tail), F16, and F19 (single-pass live capture of mix + 3 tracks + bus + visual folder within −90 dBFS of offline with audible live output; Monitor FX ×4 active live and absent from exported files; explicitly ticked muted stem isolated from mix; live capture resampling to 44.1 kHz and 96 kHz; simulated capture-queue overflow and device change aborting cleanly with F09 sentinel file preserved; Cancel stopping transport, cleaning partial files and restoring clean state and playhead).

## Manual Mac verification (2026-12-20)

- Composer tested `Clef.app` on Mac and confirmed live audible real-time render works ("ok funziona").
