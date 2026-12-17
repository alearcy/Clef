# F15 — Retire part gain curves after the last reader

Extends [D77](D77-Gain-Trim-Automation.md).

## Scope and behaviour

PartGainPlugin currently retires a replaced curve by elapsed wall time. Trace all process, graph reset, render and destruction paths. Replace the two-second assumption with an explicit guarantee that no live or offline reader can still use the curve. Account for a reader paused across multiple publications. Reuse an existing safe handoff where its reader model fits.

Keep curve interpolation, bypass, timing and history unchanged. Bound retired memory during continuous edits. No callback allocation, destruction, blocking or unbounded retry.

## Acceptance

Hold a reader across multiple updates longer than the old grace period. Resume, stop and tear down repeatedly. Prove safe reclamation, bounded memory and unchanged gain output. Run GainCurvePlayback and RenderPlayback plus targeted address and thread sanitizer checks.
