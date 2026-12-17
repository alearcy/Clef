# D136 — Offer isolated hosting for eligible instruments and effects

Extends [E03](E03-Plugin-Isolation.md) and [D88](D88-Plugin-Sandboxing.md).

## Scope and behaviour

Conditional feature. Proceed only after E03 demonstrates viable timing and recovery. Confirm plugin selection, defaults, overhead budget, failure behavior and retry workflow with the composer. Obtain approval for the hosting design and UI before implementation. Keep ARA in process. Existing documents must still open with their current routing and state.

Use the validated transport for bounded block exchange and timestamped MIDI. Integrate with Tracktion latency reporting, automation, offline processing, editor lifecycle, quarantine and recovery. Prevent worker failure from blocking audio or silently degrading a delivery.

## Acceptance

Exercise a synthetic crash, hang, late block, editor failure and worker restart during playback and rendering. Check project recovery, saved plugin state, multi-output alignment, exact MIDI ordering, deterministic nulls and physical device overhead. Confirm real AU and VST3 behavior with the composer. Review concurrency and compatibility before merging separately.
