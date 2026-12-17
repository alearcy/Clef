# F13 — Give the audio thread exclusive ownership of smoothing

Extends [D25](D25-Track-Inspector.md), [D29](D29-Master-Track.md) and [D61](D61-Automation-Lanes.md).

## Scope and behaviour

Review InputTrimPlugin, MasterMonoPlugin after F11, StereoWidthPlugin and ChannelMutePlugin. Trace edits, undo, state restoration, automation and device preparation against processing. Establish which accesses can overlap before changing them.

The processing thread alone advances or mutates a live ramp. Publish scalar targets through a lock-free transfer or the existing safe parameter path. Keep Tracktion state and history on their owning thread. Preserve automation precedence, ramp durations, unity bypass, mono fold and one ramp per stereo pair. No locks, allocations or UI calls in processing.

## Acceptance

Exercise rapid gestures, automation, restore and undo while processing. Compare steady levels, transition length, L/R coherence and unity bypass at different rates and blocks. Run a targeted ThreadSanitizer check and review any framework diagnostics separately. Document the ownership proof and check for clicks on the Mac.
