# P01 — CI on macOS

Status: suspended (2026-12-22). Removed from GitHub Actions by the composer's definitive decision; builds and tests run locally only until a stable release restores CI.

## Current decision

- `.github/workflows/ci.yml` is removed. Do not re-enable GitHub CI or block pull requests / merges on GitHub Actions runs until the composer explicitly asks to restore it.
- Push and merge to `main` happen without GitHub CI, after local build/test verification and required manual checks.
- `.github/workflows/release.yml` (manual Release `.dmg` packaging) is kept because it is not CI.
- To restore CI later, recover `.github/workflows/ci.yml` from git history and update `AGENTS.md` and this spec.

## Goal (when CI is restored)

Every branch about to be merged into `main` is built and tested, and every push to `main` is built, on a macOS arm64
runner, so the composer no longer has to check by hand that the project builds and that the automated tests pass.

## Design

- `.github/workflows/ci.yml`, triggers `workflow_dispatch` and `push` to `main`, runner `macos-26` (arm64, as the
  development Mac). Opening or updating a pull request starts nothing.
- When a branch is ready to merge: bring it up to date with `main` (the run tests the branch head, not a merge),
  push, then `gh workflow run CI --ref <branch>`. Merge only if that run is green on the head commit being merged
  (`gh run list --workflow CI --branch <branch>`). A later push needs a new run, except
  one that changes only documentation (`TASKS.md`, `Specs/`, `Evidence/`, `UI/Library/**/*.md`): after a green run on the
  last code commit it can be merged without a new run. Nothing on GitHub enforces this.
- To limit waiting, one branch normally carries 2–3 related tasks and gets one run before the merge (`AGENTS.md`
  says which changes go alone).
- The run on `main` after the merge does not block anyone: it only builds (the tests passed on the branch, the
  code is the same) and saves the caches that branch runs restore. A run started by hand with
  `gh workflow run CI --ref main` still tests.
- `cmake/fetch-dependencies.sh` is the one place that pins and fetches `.dependencies/`:
  - Tracktion Engine `8032dfed601176ac3fbf25b4f08ca298c54835ce` with its JUCE submodule
    `7ff644f65d7daa1428c34b9738ebb5c449dc9172`;
  - ARA SDK `releases/2.3.0` (`0005c532bb03eb210e7bb490329fc6d7ba1792c7`) with `ARA_API` and `ARA_Library` only;
  - melatonin_blur `fcc18578d9db3f9400c74ee1bb2eb1070ee959f9` (required by the style kit);
  - ONNX Runtime 1.27.0 for macOS arm64, a release archive checked by its sha256 ([D139](D139-Dettato-Transcription.md)).
  - Dettato's ONNX networks, the `dettato-models-2.0.1` release asset of this repository, checked by its sha256 (D139).
  It fails if a checked-out commit or an archive differs from its pin.
- `actions/cache` for `.dependencies/` (key: hash of the script) and for the compiler cache (`ccache`).
- Configure as in `Research/TracktionProbe/README.md` (Debug, `JUCE_SOURCE_DIR` from the Tracktion submodule,
  `TRACKTION_ENGINE_SOURCE_DIR`, `ARA_SDK_DIR`), build, then `ctest --output-on-failure -LE "needs-"`.
- On failure the ctest log is uploaded as an artifact.

## Constraints

- Never use `/Users/arcy/dev/JUCE`. No patch to JUCE or Tracktion.
- No test is deleted, weakened or made to pass without running. A test the runner cannot run gets an explicit
  ctest label in `CMakeLists.txt`; local `ctest` still runs it.
- No application source change.

## Tests excluded from CI

| Label | Tests | Reason |
| --- | --- | --- |
| `needs-melodyne` | `AraUI`, `AraPlayback`, `TracktionAra` | Melodyne (third party) is not installed |
| `needs-weights` | `TranscriptionWeights` | D131: transcribes with the downloaded Medium model (590 MB, CC BY-NC 4.0), which the runner does not fetch. Without it it reports skipped (exit 77). |
| `needs-plugins` | `LoadTemplate` | E08: the composer's own project with the real audio device and third-party instruments (Kontakt, Spitfire, SINE, Opus), none of which the runner has. Without `CLEF_LOAD_TEMPLATE` it reports skipped (exit 77). |
| `needs-realtime` | `PlaylistTiming` | All playlist playback checks (D53): they need a message-thread timer close to wall time. The virtual runner failed "No block plays past its end" twice and "Adjacent entries play in order" twice (the second time stopped at beat 8.17); a CPU-throttled local run fails "Every entry plays in order". Not determined whether a loaded Mac can show the same in the app. Approved by the composer. |

Confirmed by the runs:

- No registered test opens audio hardware or a third-party VST3/AU instrument: playback tests use the hosted
  software device. The native modes (`--hosted`, `--recording`, `--punch`, `--loopback`, `--native-instruments`,
  `--ui-performance`) are not registered in ctest.
- `ProjectSession` (menu anchoring) and `D63Lanes` put windows on the desktop; the runner provides a window
  server, so no `needs-display` label was needed.
- The checks that can skip themselves inside a passing test reported no "SKIPPED" line in the final run.
- Any further exclusion is added here with the failing output that justifies it, and told to the composer.

## Acceptance

1. A run on a trial branch is green.
2. A deliberately broken test pushed to that branch shows a red run; the break is then removed.
3. `ctest -N -L needs-` lists exactly the excluded tests.
4. `AGENTS.md` says a task is closed only with green CI before the merge, in addition to the manual checks already required.

## Metrics

| | Before | After |
| --- | --- | --- |
| Automated build and test per run | none (run by the agent on the Mac) | 11 min 19 s with caches (build 1 min 19 s, tests 8 min 42 s); about 23 to 29 min cold |
| Tests run automatically | 0 | 58 of 62 |
| Local build (incremental, `--parallel 8`) | 12 s | unchanged |
| Local `ctest`, serial | 61/61 passed, 296 s, Melodyne installed | 62/62 passed, 288 s, Melodyne installed |

## Evidence

[History and evidence](../Evidence/P01-macOS-CI.md).
