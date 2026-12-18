# D135 — Expose audio deadline and dropout diagnostics

Extends [E08](E08-Load-Test.md), [D07](D07-Audio-Output.md) and [D96](D96-Settings-Window.md).

## Scope and behaviour

Proposed feature. Before implementation confirm the composer's diagnostic workflow, desired display, reset scope and retention. Review the existing device CPU readouts and the results of E13 and E14. Agree a UI proposal using the library.

Distinguish driver-reported xruns from measured processing overruns and aggregate CPU. Show rate, block size, budget and unavailable counters accurately. Keep callback work bounded, collect summaries off-thread, reset or separate sessions on device change and avoid disk logging in the callback. Follow D17 for new actions.

## Acceptance

Inject known timing samples, unknown driver counts, counter resets and device changes. Verify correct units, counts and lifecycle. Measure instrumentation overhead with diagnostics off and on. Compare against a physical device and the approved component snapshot before acceptance.
