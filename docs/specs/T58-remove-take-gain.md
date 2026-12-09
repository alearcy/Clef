# T58 — Remove Take Gain

- **Status** — Draft — 2026-12-09. Requested by the user during T20; no interview yet.
- **Priority** — To agree; scheduled after T20 by the user (2026-12-09).
- **Task** — [T58](../../TASKS.md)

## Goal

Remove per-take gain from audio takes: the user does not need it. Raised when T20 found that
Take to New Track does not carry the take gain to the new track.

## Open Questions

1. Projects saved with a non-zero take gain: on open, discard it, bake it into the part gain,
   or warn? (Discarding changes how those projects sound.)
2. Is clip/part gain kept as the only gain on audio parts?
3. Remove the take-gain slider and its menu entries everywhere (take-lane header, inspector)?
4. Update T27 (R16 Take to New Track and the take-gain requirements) and the T20 tests that
   use take gain (M63, M68).

## Decisions

Remove take gain (user, 2026-12-09). Interview before implementation, including the
migration of existing projects (project schema version and T20 migration fixtures).
