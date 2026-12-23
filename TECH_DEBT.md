# Technical debt

Improvements that are known, worth doing and safe to postpone. This is not a plan: `TASKS.md` stays the only
ordered plan, and nothing here is scheduled. An entry is reviewed at the end of the project (or earlier, if it
starts to hurt); when it is taken up it becomes a task in `TASKS.md` and its entry is removed here.

One entry per item, newest first (the composer may put a group ahead of the others): what is slow or weak, what was measured, why it was postponed, where to start.

## First to do: minor findings of the 2026-12-23 audit

Taken up before the other entries, in this order, once the important ones in `TASKS.md` are done (composer,
2026-12-23). Items marked "read" come from reading the code and need a repro first.

**Engine**

1. **IR Loader values tied to the message thread** (read). The synced pre-delay follows the tempo under the
   transport's position, and an automated Length reloads the response from a 150 ms timer, so an offline render with
   tempo changes or Length automation can differ from playback. Start: `readTempo()` and `timerCallback()` in
   `Source/BuiltinIrLoaderPlugin.h`; the render context carries the block's time.
2. **A macro does not switch a node's power from automation.** Macro automation never drives power, and in an offline
   render neither does a morph (it keeps the range's start; only a render reports it, a bounce or freeze does not).
   Start: `followMacros` and `MorphRender` in `Source/ProjectSessionMacros.cpp`; power needs a parameter the audio
   thread can read.
3. **True stereo responses are normalised one input at a time.** Left (LL, LR) and right (RL, RR) get their own gain,
   so an uneven response shifts its balance; found while testing the IR Loader. Start: `queueResponse()`, one gain for
   the four channels, then `Normalise::no`. It changes the level of existing projects: decide with the composer.
4. **`Source/ProjectSession.h` is 2,558 lines**, above the 2,500-line rule: split it, as a reorganisation only,
   before adding to it.

**UI**

5. **Switching view costs 15 to 30 ms** before the transition starts (`Audio.composer`, 25 tracks, 750 parts,
   1600×1000): two to four lost frames at 144 Hz. Start: profile `MainComponent::showView`.
6. **Meters refresh at 25 Hz** (Mixer, channel strip, track headers). Start: one shared `VBlankAttachment`, as the
   time counters do.
7. **The playhead's halo is a fixed white 3 px line in every theme** and hides notes and waveforms under it in the dark
   ones. Start: `Source/Playhead.h`, with a palette colour; needs an approved proposal.
8. **"Senza titolo" in an English interface.** Start: `Source/MainComponent.cpp` (two places) and
   `Source/MainComponentDocument.cpp`.
9. **Painting muted parts is quadratic in their number** (read). Start: `mutedBelow` in
   `Source/ArrangementTimelinePaint.cpp`.
10. **Following the playhead reads the settings file's property on every tick** (read). Start:
    `MainComponent::followPlayhead`, keep the value and update it when the setting changes.

## Large plugin state in separate files of the package

2026-12-23, postponed by the composer in favour of [D142](Specs/D142-Compact-Project-Document.md). Large ARA edits and
impulse responses are rewritten with `Project.xml` at every save: about 3 ms per MB on the message thread (43 MB: 134 ms;
separate files: 22 ms). Take it up if a project's document passes about 150 MB. Start: `Source/DocumentState.h`; each
shared value becomes a file named by its SHA-256, written before `Project.xml`, and Save As, templates and recovery
copies must carry it.

## Edits at 380 tracks still rebuild the whole playback graph (F07, 2026-12-07)

- **What**: every edit, undo and track creation rebuilds Tracktion's whole playback graph. After F07 it is fast at
  100 tracks but noticeable near Tracktion's 400-track limit. A tab switch also rebuilds the MIDI chase snapshot of
  every part twice (`refreshMidiChase` on activate and on play).
- **Measured**: E08 load test, 380 tracks (RelWithDebInfo): part move refresh 0.44 s, its undo 0.32 + 0.44 s, track
  creation 0.31 s, graph rebuild with nothing changed 67 ms, tab switch back to playing about 0.4 s on a real device
  (Evidence/E08-Load-Test.md). Profile: about 35 % copying cached MIDI sequences into new nodes and destroying the
  old ones, the rest Tracktion's own per-track searches (`TrackList::visitAllRecursive`,
  `getTrackContainingPlugin`, `TrackMuteState`).
- **Why postponed**: the composer's sessions are about 100 tracks, where edits take under 20 ms; the next gain means
  patching Tracktion's MIDI playback nodes (close to the audio thread) for about a third less (composer, 2026-12-07).
- **Where to start**: measure again (`ProjectSessionTests --load-test 380 60 50 4`,
  `E08_PROFILE=part-move`). Then share the sequences from `Source/PlaybackSequenceCache.h` with `MidiNode` and
  `LoopingMidiNode` (already generated TUs in `cmake/TracktionMidiSafety.cmake`) instead of copying them, and cache
  the chase snapshot per part like the playback sequence.

## Opening a project with ARA parts is slow (D87, 2026-11-14)

- **What**: a project with Melodyne parts takes seconds to open; the composer waits behind the loading screen.
- **Measured**: `Examples/Audio.composer` (three ARA parts of 47–236 s, a 6 MB ARA archive) opens in 7.4 s
  headless in a Debug build; 7.0 s of it is inside Tracktion's Edit load while Melodyne restores its document.
  The samples are in Melodyne's own code; no part is re-analysed.
- **Why postponed**: the time is the plugin's restore, not ours, and removing it means changing when Tracktion
  sets ARA up, which is not possible without patching Tracktion.
- **Where to start**: measure a Release build first. Then look at restoring the ARA document after the project
  is shown (parts play their original file until their plugin is ready, as an unavailable plugin does today),
  at one plugin instance per document instead of one per part, and at the size of the archive saved with
  rendered parts (a rendered part keeps its own copy of the plugin's edits).
