# T57 — Clear Solo Take When a Project Opens

- **Status** — Draft — 2026-12-09. Defect found by T20 (M63 automation); fix after T20.
- **Priority** — To agree; scheduled after T20 by the user (2026-12-09).
- **Task** — [T57](../../TASKS.md)

## Defect

`Action::Open` does not clear `view.solo_takes`. Solo a take on a track, then open a project
(the same package or any project with a track of the same ID): the opened project plays the
soloed take instead of its saved comp. T27 R21 defines Solo Take as view state that is not
saved; Save and history seeks already clear it.

## Acceptance

- Opening a project starts with no soloed take; the saved comp plays.
- Check whether New Project has the same defect and fix it there too if so.
- Enable the T20 reproduction
  `regression::take_tests::opening_a_project_does_not_inherit_a_solo_take_from_the_previous_document`
  (currently ignored as a known defect) in the default suite.

## Decisions

Fix after T20 (user, 2026-12-09).
