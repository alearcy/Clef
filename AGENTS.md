# Clef

Build a macOS DAW for film, neo-classical and orchestral composers using JUCE + Tracktion Engine. Prioritize MIDI, arrangement, chords and a convenient piano roll, then audio. This is not a trap, hip-hop, DJ or bedroom/lo-fi DAW.

## Working rules

- Respond and interview in Italian; write documents and code in plain English.
- Work directly in the main agent. Do not delegate unless the user explicitly requests it. Prefer the smallest correct change, respect existing architecture and preserve user edits; inspect the working tree before writing.
- Prefix shell commands with `rtk`; use `rtk proxy <command>` when needed. Follow `/Users/arcy/.codex/RTK.md` when available.
- Use Graphify first for code reconnaissance: refresh with `rtk proxy graphify update .` from the repository root, never a subfolder. Preserve user-owned graph changes. If unavailable, report it before choosing a fallback. Graph evidence does not replace builds, tests or app runs.
- A source file above about 2,500 lines is split along its existing boundaries, as a reorganisation-only task, before more code is added to it.
- Use the Tracktion model and history. Never modify `/Users/arcy/dev/JUCE`; use the verified pairing in `.dependencies/tracktion_engine` and its JUCE submodule.

## Tasks and specifications

- `TASKS.md` is the only project plan and entry point; TODO is ordered, one line per task. Honor the requested task and its dependencies. Read its spec in `Specs/`, plus referenced contracts only as needed. Do not create another backlog, roadmap or planning document. `TECH_DEBT.md` is not a plan: it lists known, postponable improvements (what, what was measured, why postponed, where to start); add an entry when the user postpones one, and move it to `TASKS.md` when it is taken up.
- A spec holds only the current truth. Record dates, quotes, commands, results, feedback and other history in `Evidence/<spec file name>` and link it from the spec; read it only when the history is needed (it is not a planning document). A decision taken during feedback is written into the spec's behaviour or resolved points first.
- Work on one task. Finish implementation, verification and tracking, then stop. Remove its TODO line only when acceptance is met; keep the spec. Leave incomplete acceptance open.
- Before a new feature, interview the user about goals, workflow, edge cases and acceptance. Then write `Specs/Dxx-<Name>.md` and obtain approval before implementation. Reuse matching prior approvals. Localized fixes to existing behavior need no new feature interview or spec.

## Product and safety

- Every new user action uses the shared command registry, appears in Actions/keyboard shortcuts and Commands search, and supports a user-assignable keystroke. Menus/tooltips reflect live bindings; preserve context-aware availability and native text editing.
- Audio callbacks must avoid blocking I/O, allocations, potentially blocking locks, GUI work and network access. Preserve sample accuracy, channel mapping, deterministic transitions and project compatibility. Validate thread ownership and lifetimes, especially recording/device changes. Separate capture from disk writing and report overflow instead of silently losing data. Real-time, persistence, synchronization and concurrency changes require high-reasoning review.
- `UI/Library/` is the sole UI authority (start at `UI/Library/README.md`): foundations, one file per component and per view, for any AI model or human. `UI/ComposerStyleKit` implements it and its C++ wins on exact values. Reuse library components; a component needed by a second surface moves into the kit first; update the library file in the same change as the code. Do not create another design document. Never use Impeccable (it fits web projects), its hooks/detector or `.impeccable/`. Before UI implementation, use Claude Design to prepare mockups when working with Claude, or have Codex propose the UI when working with Codex. Obtain user approval of the mockup or proposal before implementation; reuse matching prior approvals. Link the approved design in the task spec, follow it, resolve differences explicitly and compare a real-component snapshot before claiming visual acceptance.

## Verification

- A task is closed only when CI (`.github/workflows/ci.yml`) is green on the commit that is merged into `main`, in addition to the manual checks it requires. CI does not run on pull requests: when the branch is ready and up to date with `main`, run it once with `gh workflow run CI --ref <branch>` (procedure in `Specs/P01-macOS-CI.md`); do not merge without that green run (a later commit that changes only documentation — `TASKS.md`, `Specs/`, `Evidence/`, `UI/Library/**/*.md` — needs no new run). To limit CI waiting, one branch and pull request normally carries 2–3 related tasks (or a few days of work), one or more commits per task, and one CI run before the merge. Work on one task at a time: finish its local verification and commit it (when asked) before starting the next on the same branch; its TODO line is removed on that branch, and it is closed when the merge lands. A change to real-time audio, project persistence or dependencies goes in its own pull request. While CI runs, further work goes on a new branch. CI skips the tests labelled `needs-*`: run those locally when a change can affect them. Label a test `needs-*` only when the runner cannot run it, and record why in `Specs/P01-macOS-CI.md`; never delete or weaken a test to get green. Dependency revisions are pinned in `cmake/fetch-dependencies.sh`.
- Discover and run the actual build/test commands appropriate to the change. Never invent results. Keep automated checks, GUI launch/gestures, listening and physical hardware evidence separate. Report commands, status, modified paths and material remaining risks concisely; never claim completion with required acceptance or critical checks unverified.
