# F14 — Remove callback waits from Monitor FX

Extends [D60](D60-Monitor-FX.md) and [F11](F11-Mono-Monitoring.md).

## Scope and behaviour

Trace MonitorFx::Processor::processBlock, publish, refreshDevice and shutdown. Replace the shared spinlock dependency with prebuilt routes and a bounded handoff. The callback must keep a coherent route if the UI stalls. Retain each snapshot and plugin until its last reader is known to have exited. Release resources, destroy plugins and allocate buffers off the callback.

Keep routing, dry paths, master selection, audition fold, latency and independent pairs intact. Reprepare only when no callback can access the affected instance. Include load errors, disabled routes, disappearing devices and teardown.

## Acceptance

Stress bypass, reorder, removal, pair changes, buffer/rate changes and shutdown. Delay the publisher deliberately while processing. Prove bounded handoff, no callback disposal or wait, no stale references and correct channel identity with impulses. Run Transport and RenderPlayback, review race diagnostics and record separate device listening results.
