# F17 — Verify muted instruments, plugin recall and latency changes

[Specification](../Specs/F17-Instrument-Recall.md)

## 2026-12-18 — Synthetic reproduction and render warnings

- No written report of the Kontakt/Spitfire defect exists in the repository; reproduced with a held-note sine instrument (released only by MIDI) on a live graph, M toggled between blocks at 48 kHz, blocks 64/256/512. Mute at 0.5 s during a note held 0.2–0.8 s, unmute at 1.0 s; a note 1.1–1.3 s struck while muted again; unmute 1.5 s; a note at 2.0 s. Result: silent while muted, no ringing after either unmute, the 2.0 s note within one sample of its position, the instrument processed 713/179/89 blocks while muted. Not reproduced; no engine change.
- Cause analysis: `TrackMuteState` sets `processMidiWhileMuted = true` unconditionally in the pinned Tracktion; `EngineHost::shouldProcessMutedTracks()` returns true.
- Render: before this change a mix with a missing or quarantined instrument completed with no warning. Now `ctest -R '^InstrumentRecallPlayback$'`: pass (mix and stem name the missing instrument, quarantined named, muted track's missing plugin not named in the mix, state 0.37 survives a save without the plugin and returns on reopen).
- `ctest -R 'InstrumentRecall|RenderPlayback|DisablePlayback|FreezePlayback|Quarantine|Transport$'`: 6/6 pass.
- Real plugins through the Clef MCP server: a disposable Untitled project with Glass Strings (Crow Hill, VST3) and three notes was built; the render tool waits for the composer's file-access consent in the app, which was left to the composer. Not verified with real plugins.

Composer session (2026-12-20, release build of main e12d57a, Kontakt): a muted Kontakt track renders without a warning and is left out of the mix, as intended (a muted track is a deliberate exclusion; only an instrument that should be heard but has no instance is named). The remaining real-plugin checks in the spec's Open section were not reported yet.

Real-plugin session (2026-12-20, composer, release build of main e12d57a, Kontakt 7.10.9 VST3/AU installed): mute/unmute during playback, first attack after opening and after unmute, save/reopen, tab switching and a render with the plugin removed: pass, as reported by the composer. Crash recovery with the real plugin was not part of the hand list; it rests on the automated recovery checks.
