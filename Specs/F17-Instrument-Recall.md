# F17 — Verify muted instruments, plugin recall and latency changes

Extends [D08](D08-Hybrid-Instruments.md), [D21](D21-Track-Mute-And-Solo.md), [D38](D38-Latency-Compensation.md) and [D88](D88-Plugin-Sandboxing.md). [Evidence](../Evidence/F17-Instrument-Recall.md).

## Scope and behaviour

Reproduce the reported Kontakt/Spitfire issue on the Mac before changing code. Distinguish mute, solo exclusion, disable, bypass and freeze. Verify initialization, async sample loading, plugin state and first attack after unmute. Preserve intentional suspension for disabled tracks. Test the same project after save, reopen, recovery and tab switching.

Check missing, quarantined and failed plugins before Render and Render Again. Identify affected tracks and avoid silently presenting a degraded mix as complete. Agree any new confirmation flow with the composer before UI changes. Check dynamic latency reports, bypass and graph rebuilds live and offline.

## Acceptance

Use a deterministic delayed-load instrument and latency-changing insert alongside real AU/VST3 sessions. Verify no sound while muted, no lost first attack after readiness, restored patch, routing, controller state, plugin parameters and sample alignment. Preserve missing plugin state across save. Run Transport, Quarantine, RenderPlayback and recovery checks. Record actual plugin versions, reproduction conditions and listening separately.

## Findings and behaviour

- Mute (the M button) is Tracktion's track mute. The pinned Tracktion forces `processMidiWhileMuted` on, and Clef's engine behaviour processes muted tracks, so a muted instrument keeps receiving its MIDI and processing; only its audio is silenced, with Tracktion's one-block ramp. A note released while muted is released in the instrument; a note struck after the unmute is heard from its first sample. No defect was reproduced with the synthetic instrument, so the mute path is unchanged.
- Disable (D83) and freeze (D81) unload plugins on purpose; bypass keeps the declared latency (D38).
- Dynamic latency: a plugin reporting a new latency makes Tracktion's `ExternalPlugin` restart playback, rebuilding the graph with new compensation; D38's `LatencyPlayback` checks the result offline.
- Render and Render Again wait, in "Preparing audio", for any hosted plugin still creating its instance asynchronously. A hosted plugin that should be heard in a file but has no instance (not installed, failed to load, quarantined) is named in the render summary's first warning: "Rendered without Track: Plugin (not loaded|quarantined)." For the mix, the unmuted channels count; for a stem, its channels and the tracks feeding them. Frozen and disabled tracks are not listed. No new confirmation flow: the existing summary card shows the warning.

`InstrumentRecallPlaybackChecks.h` (ctest `InstrumentRecallPlayback`) covers the live mute cases at blocks of 64, 256 and 512, the warnings for a missing and a quarantined instrument in mix and stem, a muted track's missing plugin, and a missing plugin's state across save and reopen.

## Open

- Real AU/VST3 sessions (Kontakt, Spitfire) on the Mac: mute/unmute during playback, first attack after opening and after unmute, save/reopen, recovery and tab switching, and a render with a plugin removed. Record plugin versions and listening separately.
- The asynchronous-instance wait has no automated test (the test host creates instances synchronously).
