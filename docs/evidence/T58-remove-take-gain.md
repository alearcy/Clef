# T58 — History and Verification

## 2026-12-11 — T20 CI selector correction

- [macOS CI run 82](https://github.com/alearcy/Clef/actions/runs/48771178947) failed because
  the T20 runner selected the pre-T58 name of the Slip/Solo Take test. The removed take gain
  also caused the M68 egui test to be renamed; its runner selector was stale as well.
- Updated both selectors to the existing tests, preserving the runner's exact-one-test check.
- Local T20 deterministic, egui and native scenarios passed after the correction. The first
  sandboxed native run timed out loading the worker; the native suite passed outside the sandbox
  with access to local Unix sockets. Reports are in `/private/tmp/clef-t20-ci-fix/`. CI on the
  correction remains pending.

## Kickoff — 2026-12-10

- The user requested that T58 start after Clear Solo Take was merged into main.
- The product interview opened with questions about legacy project migration, clip gain,
  take-lane controls, and manual acceptance.
- `rtk proxy graphify update .` refreshed the code graph. An initial query located the
  `ResetTakeGain` UI command, the model's `TakeGain` edit, and the session's
  `AudioTakeToNewTrack` action. Source verification will follow the agreed scope.

## Product interview — 2026-12-10

- The user chose to ignore stored legacy take gain values, keep clip gain, and remove all
  take-gain controls, including Reset Take Gain.
- The user accepted manual checks for legacy project opening and the Solo Take, Flatten Comp,
  and Take to New Track workflows in a new project.
- The user identified the control as the volume fader in the header of each audio take lane.
- The written specification and lane proposal are ready for review.

## Implementation — 2026-12-10

- The user approved the updated specification and UI proposal.
- Removed the lane fader, readout, reset command, and their runtime state. A saved override for
  the retired command is skipped when loading shortcuts.
- The project reader discards the obsolete field while preserving its existing rejection of
  unrelated unknown fields. Save and recovery use the same project format. Version 10 remains
  sufficient because the previous version 10 reader already accepted an omitted take-gain field.
- Updated the T27 regression coverage for Slip, Solo Take, Flatten Comp, and Take to New Track.
  Added a legacy package regression with exact decoded PCM for open, Solo Take, save and reopen,
  and Flatten Comp. It verifies that the original file is untouched and the saved field is gone.
- Captured and inspected the regular and soloed lane renders at 1024 and 760 points and refreshed
  the fades snapshots as they show the same lanes. The default gallery launch on the Retina display
  yielded doubled image dimensions and an AppKit error at teardown. A local gallery-only viewport
  adjustment produced successful 1× captures at both widths. The gallery source was restored
  after building the capture binary.

## Verification — 2026-12-10

- `rtk cargo check --locked`, `rtk cargo build --locked`, `rtk cargo fmt --all --check`,
  and `rtk cargo clippy --all-targets --locked -- -D warnings` passed.
- `rtk cargo test --locked` passed with 422 tests passed and 42 ignored across 17 suites.
- `rtk cargo test --locked -p clef-ui state_changes_keep_widget_ids_in_every_gallery_case -- --ignored`
  passed. `rtk git diff --check` passed.
- `rtk proxy graphify update .` passed after implementation. The refreshed graph contains
  47,938 nodes and 92,392 edges.
- Context measurement: 7,110 words across the UI README, foundations, and contract, measured
  with `rtk wc -w`. This excludes source, graph queries, other documentation, and tool metadata.

## Closeout — 2026-12-10

- The user approved the implementation and explicitly requested closing the task and committing
  the changes.
- Local playback regressions compared decoded PCM. Live playback of a legacy project and the
  agreed workflows in a new project were not recorded as performed.
- CI had not run on the T58 revision at closeout. The closeout was recorded locally.
