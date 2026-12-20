# Technical debt

Improvements that are known, worth doing and safe to postpone. This is not a plan: `TASKS.md` stays the only
ordered plan, and nothing here is scheduled. An entry is reviewed at the end of the project (or earlier, if it
starts to hurt); when it is taken up it becomes a task in `TASKS.md` and its entry is removed here.

One entry per item, newest first: what is slow or weak, what was measured, why it was postponed, where to start.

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
