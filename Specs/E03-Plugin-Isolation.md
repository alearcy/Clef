# E03 — Probe out-of-process plugin hosting

Extends [D88](D88-Plugin-Sandboxing.md), [D38](D38-Latency-Compensation.md) and [E13](E13-Orchestral-Stress.md).

## Scope and behaviour

Evaluate optional isolation for AU/VST3 instruments and effects against the in-process baseline. Use a disposable harness with controlled crashes and hangs. Measure scheduling cost, shared audio/MIDI transfer, sample offsets, latency compensation, multi-output and sidechain mapping, editor focus and state restore. Compare offline and live processing. Keep the current host and project format unchanged during the probe.

Define the behavior of missed worker deadlines, recovery and bypass without waiting indefinitely or playing stale buffers. Preserve plugin identity, user state and existing quarantine semantics.

## Acceptance

Show that a worker crash or hang leaves the session responsive and saveable. Check deterministic nulls, reported latency, restoration and cleanup. Record per-buffer CPU, memory and reliability tradeoffs. Deliver a recommendation with explicit limits in Evidence. Obtain separate feature and UI approval before production integration.
