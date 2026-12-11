# T54 — Open the Plugin Editor When a Plugin Is Added

## 2026-12-10 — Planning

- Confirmed T54 is the next open task in `TASKS.md` and its T20 dependency is complete.
- The user approved the scope, loading behavior, and editorless handling. The user also
  approved the occupied-slot menu entry for effect replacement and its use of the existing picker.
- `rtk proxy graphify update .` succeeded. The graph queries located the plugin worker, the
  insert coordinator and the instrument coordinator. Focused source reads confirmed that
  instruments use asynchronous load jobs, inserts load in the session command, and both already
  expose editor requests to their workers. Editor opening also has existing state bookkeeping
  that needs to be considered when verifying undo behavior.

## 2026-12-10 — Implementation and Verification

- Local implementation checks used `be7a017` with the T54 working changes. The test branch
  is based on `origin/main` so the pending local T58 commit remains separate.
- Instrument assignment, replacement, and the final New Tracks job carry a one-shot request
  through the existing load identity and project-generation checks. Effect additions and
  replacements request the editor only after the new chain and history entry are committed.
- The mixer slot menu and command registry route replacement through the existing effect
  picker. Replacement retains the slot position and bypass setting, with a new instance ID.
- `rtk cargo check --locked`, `rtk cargo fmt --all --check`, and
  `rtk cargo clippy --all-targets --locked -- -D warnings` passed.
- `rtk cargo build --locked` passed. The explicit `clef` and `vst3-host-testplug` build and
  TestSynth bundling also passed.
- `rtk cargo test --locked` passed with 423 tests and 42 ignored. Three explicitly selected
  session regressions passed, covering native instrument assignment, New Tracks, replacement,
  editorless effects, failed effect replacement, and insert history. Both ignored
  `editor_lifecycle` tests passed, including worker processing after an editorless reply.
- Unprivileged native runs were blocked by the local Unix socket sandbox. The same tests
  passed with permission to use private Unix sockets and native fixture windows.
- `rtk proxy graphify update .` passed after implementation. The refreshed code graph has
  47,953 nodes and 92,425 edges. Context measurement covers the reviewed Rust and test diff
  only, containing 2,191 whitespace-delimited words. There is no estimate of savings.
- The T20 launched-app smoke reached all 22 checkpoints, including two manual opens and
  closes through the command registry. Both runs reported AppKit `NSRangeException` at app
  exit. The [first run](reports/T54/20261210T135215Z-gui-277dfd4b/report.json) and
  [repeat run](reports/T54/20261210T135326Z-gui-4a060b1b/report.json) exited with status 134.
  The [baseline run on `be7a017`](reports/T54/baseline-be7a017/20261210T135627Z-gui-8a13ac8f/report.json)
  reached the same 22 checkpoints and reproduced the same Touch Bar observer exception on
  exit with status 134. The baseline was built from a separate source archive using the same
  SDK checkout and bundled TestSynth binary. The screenshots capture the main app. Native
  editor first-frame appearance and focus still need manual observation. CI on the task revision
  remains pending.

## 2026-12-11 — Acceptance and Closeout

- The user confirmed that the visual verification of T54 passed using the current `main` build.
- GitHub Actions macOS CI passed on task revision `87ab118` ([run 80](https://github.com/alearcy/Clef/actions/runs/48767737171)) and merge `2221120` ([run 81](https://github.com/alearcy/Clef/actions/runs/48770572377)).
- The separate pre-existing AppKit exception at launched-app exit remains recorded above; the
  visual acceptance does not establish that it has been resolved.
