# T47 — Rename Project

Status: Done (2026-11-23)

## Goal

Rename the open project from the File menu without Save As leaving a copy behind.

## Decisions (user, 2026-11-23)

- File ▸ **Rename Project…** (registry command `file.rename`) renames the saved project on disk
  in its folder: the `Name.clef` package (audio and peaks included, nothing copied) or a
  single-file project from an earlier build.
- On an untitled or read-only project the command opens Save As instead.

## Behavior

- A small Rename Project window holds the name (prefilled with the current one), Rename and
  Enter to confirm, Escape or close to cancel.
- `.clef` is added; a typed `.clef` suffix is accepted. Empty names, a leading dot, `/` and `:`
  are refused. A project of that name in the folder is refused; a change of case alone renames.
- Unsaved changes stay unsaved and now save to the new path. The recent-projects list and the
  autosave recovery journal follow the new path; audio tracks read their media from it.
- Disabled while recording (the session also refuses it).

## Evidence

- Automated: `rename_project_moves_the_package_and_refuses_clashes` (session) — untitled
  refusal, invalid names and a clash refused, package moved, recents relinked, save in place
  after the rename. Full `cargo test --locked` result recorded in the T14 feedback entry of
  the same day.
- GUI: not checked by eye in the running app.
