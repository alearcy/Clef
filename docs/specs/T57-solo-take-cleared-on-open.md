# T57 — Clear Solo Take When a Project Opens

- **Status** — Done — completed 2026-12-10. Manually accepted on 2026-12-09 and merged
  into main in [PR #17](https://github.com/alearcy/Clef/pull/17). CI passed on the merge revision.
- **Priority** — After T20 (completed).
- **Task** — [T57](../../TASKS.md)
- **Evidence** — [T57 verification](../evidence/T57-solo-take-cleared-on-open.md)

## Defect

`Action::Open` previously retained `view.solo_takes`. Opening the same package or any project
with the same track ID could play the previous soloed take instead of the saved comp. T27 R21
defines Solo Take as unsaved view state. Save and history seeks already cleared it.

## Acceptance

- Opening a project, including reopening the current package, starts with no soloed take.
  Playback uses the saved comp even when the previous project used the same track ID.
- New Project starts with no soloed take inherited from the previous project.
- Canceling a project change or failing before installing the replacement leaves the current
  project's Solo Take state as it was immediately before the attempted replacement.
- Enable the T20 reproduction
  `regression::take_tests::opening_a_project_does_not_inherit_a_solo_take_from_the_previous_document`
  in the default suite.

## Decisions

- The user approved the project replacement and cancellation behavior on 2026-12-09.
- Reset Solo Take when the session installs a replacement document. The common installer
  also applies that reset when a recovery replaces the active document.
