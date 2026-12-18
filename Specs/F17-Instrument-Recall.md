# F17 — Verify muted instruments, plugin recall and latency changes

Extends [D08](D08-Hybrid-Instruments.md), [D21](D21-Track-Mute-And-Solo.md), [D38](D38-Latency-Compensation.md) and [D88](D88-Plugin-Sandboxing.md).

## Scope and behaviour

Reproduce the reported Kontakt/Spitfire issue on the Mac before changing code. Distinguish mute, solo exclusion, disable, bypass and freeze. Verify initialization, async sample loading, plugin state and first attack after unmute. Preserve intentional suspension for disabled tracks. Test the same project after save, reopen, recovery and tab switching.

Check missing, quarantined and failed plugins before Render and Render Again. Identify affected tracks and avoid silently presenting a degraded mix as complete. Agree any new confirmation flow with the composer before UI changes. Check dynamic latency reports, bypass and graph rebuilds live and offline.

## Acceptance

Use a deterministic delayed-load instrument and latency-changing insert alongside real AU/VST3 sessions. Verify no sound while muted, no lost first attack after readiness, restored patch, routing, controller state, plugin parameters and sample alignment. Preserve missing plugin state across save. Run Transport, Quarantine, RenderPlayback and recovery checks. Record actual plugin versions, reproduction conditions and listening separately.
