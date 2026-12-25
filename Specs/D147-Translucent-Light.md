# D147 — Translucent light on the progress strip and the update pill

Extends [D146](D146-Stem-Separation.md), [D139](D139-Dettato-Transcription.md), [D138](D138-Release-Update-Notice.md) and
[UI13](UI13-Motion.md).

Status: done. [Mockup](https://claude.ai/artifact/C1qvYekaivnCB14sAZmnbu) (source in `UI/Mockups/D147/`) approved, implemented
and accepted by the composer 2026-12-25. [Evidence](../Evidence/D147-Translucent-Light.md).

## Purpose

The composer notices at a glance that work runs in the background and that an update is available.

## Behaviour

- **Progress strip** (`JobStrip`: stem separation and transcription): an `accent` light crosses the whole strip, behind its
  text, percentage and Cancel, every 2.4 s, from the start of the job until its result is ready. "Preparing the model
  for this Mac…" and "Cancelling…" have the same light and no bar.
- **Update pill** (`ReleaseUpdateBadge`): an `accent` tint (18 %, 28 % under the pointer) and an `accent` edge. A light
  crosses it in 1.6 s, then rests 1.6 s. It stops while the pointer is over the pill.
- **Reduce Motion**: no moving light; the tint and the edge stay.
- The other progress bars (render, audio import, Glue, analysis) do not change.
- Exact values: [sheen](../UI/Library/components/sheen.md).

## Acceptance

- Kit tests cover the clock (crossing, rest, stop, Reduce Motion, motion off) and the painting.
- App tests: the light runs with the job and ends with it, runs while the pill shows, stops under the pointer; snapshots
  of the real strip and status row match the mockup in the three themes.
- The composer checks both in the running app.
