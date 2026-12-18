# F15 — Retire part gain curves after the last reader

Extends [D77](D77-Gain-Trim-Automation.md). [Evidence](../Evidence/F15-Gain-Curve-Lifetime.md).

## Scope and behaviour

PartGainPlugin currently retires a replaced curve by elapsed wall time. Trace all process, graph reset, render and destruction paths. Replace the two-second assumption with an explicit guarantee that no live or offline reader can still use the curve. Account for a reader paused across multiple publications. Reuse an existing safe handoff where its reader model fits.

Keep curve interpolation, bypass, timing and history unchanged. Bound retired memory during continuous edits. No callback allocation, destruction, blocking or unbounded retry.

## Acceptance

Hold a reader across multiple updates longer than the old grace period. Resume, stop and tear down repeatedly. Prove safe reclamation, bounded memory and unchanged gain output. Run GainCurvePlayback and RenderPlayback plus targeted address and thread sanitizer checks.

## Ownership

Readers: Tracktion calls `applyToBuffer` from the graph that holds the plugin, one block at a time. Live playback and every render path never run together on one Edit: `Renderer` and `EditRenderer` hold `Edit::ScopedRenderStatus`, which frees the playback context (and its graph) before the render graph is built. Freeze, bounce and glue go through those paths; ARA renders a scratch Edit. So the plugin has one reader at a time, on whichever thread runs it. Its destructor runs only after every graph holding it has let go.

Implementation (`Source/PartGainPlugin.h`, the pattern of [F14](F14-Monitor-FX-Publication.md) plus a record of the loaded curve):

- Each block increments `blocks` (odd while it runs), loads `current` once, records it in `reading` (a sentinel when it loaded no curve) and, at its end, clears `reading` and increments `blocks` again. A debug assertion catches a second concurrent reader.
- `setCurve` (message thread) swaps `current` and retires the old curve with the count read after the swap. `collect` runs before and after each swap and frees a retired curve when the count was even, has moved on, or the running block has recorded a different curve. All of it is sequentially consistent: either a block loads the new curve or `collect` sees that block running.
- A block stalled across any number of updates pins only the curve it loaded; the retired list holds at most that curve, plus what is replaced in the few instructions before a block records its load. Curves left retired when updates stop are freed at the next update or with the plugin.
- The reader never allocates, frees, locks, waits or retries. Interpolation, the 16-sample ramp, bypass with no curve and history are unchanged.

`PartGainLifetimeTests` (ctest `PartGainLifetime`) checks the output sample by sample against the D77 ramp (first curve, an unchanged republish, a real replacement) and transparency with no curve; holds a block for 2.5 s across 5,000 updates (the held curve stays intact, at most one curve retired, freed once the block ends); runs a reader thread with random stalls of up to 3 ms against 40,000 random updates (every curve read intact, at most 3 retired, none once the reader stops); and repeats prepare, play, release and destruction with curves still retired 40 times. It links only JUCE, Tracktion and the gain curve model, so it builds alone under address and thread sanitizers (commands in the evidence).
