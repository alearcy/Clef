# P01 — CI on macOS · evidence

[Specification](../Specs/P01-macOS-CI.md)

## Found by the first runs

- The runner is slow and virtual: CI builds Debug with `-O1` (assertions on).
- Tests that assumed one short message pump (chord dialog, preset alerts) now wait for the window, bounded.
- The large rack window is clamped to the runner's screen: the grid is compared with the viewport's visible area.
- `ProjectSession` read two projects from the ignored `Examples/`. Cleaned copies (no third-party plugins,
  device names or author) are in `Tests/Fixtures/`; the composer approved publishing them.
- `BouncePlayback` did not deliver Tracktion's posted track-name tidy-up, which on a slow machine became an
  undo step of its own; the test now delivers it, as the running app does (not tried in the GUI).
- `GlueUI` waited too little for the posted glue render, and pending fixture work became an unnamed undo step
  above "Glue"; the test now waits and delivers it first.
- `BounceUI` showed the same unnamed undo step and assumed that a click is delivered within 50 ms; the test
  now waits for each click's effect and delivers pending work before the "Replace part" bounce.
- The `needs-melodyne` label drops all of `AraUI` from CI, including its checks that do not need Melodyne.

## Evidence (2026-11-29, pull request 8)

- Green: runs on `92f1954`, `af07752` and `af1afb6` (58/58).
- Red: `edd2d92` broke `PlaybackStartup` on purpose; the run failed with its message. Removed in `af1afb6`.
  The same run also failed `BounceUI` (see above), fixed in the same commit.
- `ctest -N -L needs-`: `AraUI`, `PlaylistTiming`, `AraPlayback`, `TracktionAra`.

## Remaining risks

- Several UI and playback tests depend on wall-clock waits; those found were fixed, others may still fail
  intermittently on the runner.

## 2026-12-05 — CI no longer runs on pull requests

Composer: "vorrei che la CI giri solo quando bisogna mergiare su main, non a ogni PR altrimenti non finiamo più".
Chosen: run by hand before the merge, keep the run on `main`. The `pull_request` trigger is replaced by
`workflow_dispatch`. Not yet exercised: GitHub offers a manual run only once the workflow is on `main`.

## 2026-12-12 main only builds

The composer did not want a second 40-minute run for the same code after every merge. The run on `main` stays,
because only `main`'s cache is readable by every branch (a branch cache is not), but it skips Test, the skipped-checks
report and the log upload; they run only for `workflow_dispatch`. Not checkable before merging: the push path
itself; the first merge to `main` after this shows the shorter run.

## 2026-12-22 — GitHub CI removed (local builds and tests only)

Several consecutive `workflow_dispatch` runs on `macos-26` (`50866516754`, `50870916257`, `50900222945`, `51115827271`) were cancelled after 15 minutes in queue with no runner assigned. The composer decided definitively to remove `.github/workflows/ci.yml` and rely solely on local builds and tests, pushing and merging to `main` without GitHub CI until the project reaches a very stable version and CI is restored. `.github/workflows/release.yml` (manual release packaging) was kept.
