# T57 — Verification

## Baseline — 2026-12-09

- `rtk cargo test --locked -p clef-session opening_a_project_does_not_inherit_a_solo_take_from_the_previous_document -- --ignored` reproduced the defect. Reopening the same package produced a PCM mismatch against the saved comp at frame 768.
- `Action::Open` and `Action::New` both install a replacement through `Session::install_project`, which currently retains `view.solo_takes`. `Action::Recover` also uses this installer.
- `Action::Open` validates the candidate and retires the current journal before installation. The UI only dispatches the replacement when the transition proceeds.

## Local verification — 2026-12-09

- `rtk cargo test --locked -p clef-session regression::take_tests` passed all six tests. The
  enabled T20 reproduction compares decoded PCM with the saved comp after reopening the
  same package. Additional tests cover the reset on New Project and retention on failed Open.
- Source inspection confirmed that canceling the unsaved-project confirmation returns
  before dispatching an action.
- `rtk cargo test --locked` passed with 421 tests passed and 42 ignored across 17 suites.
- `rtk cargo check --locked`, `rtk cargo build --locked`, `rtk cargo fmt --all --check`, and
  `rtk cargo clippy --all-targets --locked -- -D warnings` passed. The runnable binary is
  `target/debug/clef`.
- Graphify's code graph was refreshed before analysis and after implementation.
- GitHub Actions has not run on the T57 changes. The task remains In Progress.

## Manual acceptance — 2026-12-09

- The user confirmed that reopening the same saved project without saving after soloing a
  different take clears Solo Take and plays the saved comp.

## Closeout — 2026-12-10

- [PR #17](https://github.com/alearcy/Clef/pull/17) merged as `3db698b800247d604883c34335aa8cb6ec6ffdda`.
- The PR run for `e3a850f` reported a successful fixtures job and a canceled checks job.
  The [macOS CI run on the merge revision](https://github.com/alearcy/Clef/actions/runs/48549169037)
  passed both macOS arm64 jobs, fixtures and checks.
- No manual acceptance checks remain outstanding.
- Closeout context measurement: 441 words across the pre-edit T57 specification and
  evidence file, measured with `rtk wc -w`. This excludes CI metadata and other files.
