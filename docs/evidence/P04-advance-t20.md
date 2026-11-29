# P04 — Bring T20 Forward: Evidence

Read the specification for current requirements, decisions and status.

## Preparation — 2026-11-29

- Baseline: `4e7871c`; clean working tree at task start. P03 specification records completion
  on 2026-11-29, so its dependency is satisfied.
- Read root and session/engine/UI ownership guidelines, RTK, work-on-task and Graphify skills.
  No source changes, app interactions, commercial plugin probes or hardware measurements.
- `rtk proxy graphify update .` succeeded: 15,117 nodes, 30,207 edges, 644 communities.
  Graph above 5,000 nodes uses aggregated HTML. Existing warnings: 29 partially parsed
  C++/SDK files; 71 files without extracted symbols; code-only CLI update does not extract
  changed documentation semantics. Do not interpret graph absence as absence of behavior.
- Graph query located command registry/dispatch, session action/backend/snapshot and engine
  render/multitrack paths; directly verified dispatch availability, Backend::spawn_in,
  existing T02 rendering and named tests. Query was budget-truncated, so source inspection
  is the authority for these findings.
- Reviewed chronological Git history of committed specs for manual acceptance, feedback and
  named checklists. Current archived evidence explains moved records; no history was edited.
  [Extracted context](reports/P04/history-excerpts.txt) is a discovery aid, not an independent
  acceptance record. Original commits remain the provenance in the T20 inventory.
- [Normalized inventory](reports/P04/manual-inventory.json), [counts](reports/P04/counts.json):
  72 workflow checks; proposed H paths 56, G paths 56; full automation candidates 16,
  partial automation/manual remainder 56. Overlapping residuals: listening 37, physical 17,
  visual 18. These count workflows, not gestures, tests or eliminated manual work.
- `rtk proxy cargo test --locked -- --list` succeeded and discovered 415 tests; no tests
  were executed by this listing. [Raw output](reports/P04/test-list.txt),
  [coverage baseline](reports/P04/coverage-baseline.json). Existing P03 inventory records
  36 ignored cases; current workflow selects 23 of them. Named reusable groups were verified
  directly against source: 18 session history, 2 session routing/history, 10 model migration,
  3 engine graph, 6 engine mixer, 2 native single-instrument rendering cases.
- Prepared the expanded T20 interview draft and kept T20 Todo. Sent three interview questions
  covering implementation scope, normal-session control, and GUI/CI policy and time budget.
  No approval inferred from the request to work on P04; final agreement is still pending.

## Verification and Closure

Documentation-only preparation. Validate inventory arithmetic, provenance, local links and
whitespace before handoff. No Cargo runtime pass, GUI pass, listening pass or CI on this
uncommitted draft is claimed. P04 remains In Progress until interview answers, final T20
approval and green CI on the resulting task revision. No app rebuild is required because
no executable behavior changed; existing build location is target/Clef.app.

Context scope: test discovery covers default workspace members, excluding vendored crate
tests not selected by default. Source/test-group counts are inventory rather than measured
context savings. RTK session analytics may be reported separately; they are not tokenizer
measurements and do not measure total conversation context.

Draft validation: inventory arithmetic, 72 unique IDs, 19 resolving historical commit references,
local documentation links and `rtk git diff --check` passed. `rtk gain` could not open its
tracking database in this sandbox, so no RTK savings measurement is available.
Context measurement: 4517 whitespace-delimited words in ten fully read current
repository instruction/ownership/baseline source files (root AGENTS/TASKS, P03 spec, three
crate AGENTS files, backend.rs, render.rs, t02_native.rs and macOS CI workflow). This excludes
skills, history, partial reads, tool metadata and conversation; it is not a token count.

## Interview Approval — 2026-11-29

The initial asynchronous interview was not visible to the user. The same three proposals
were repeated directly in Italian in chat. The user replied "accetto proposte", approving
full scope, isolated test instances only and the proposed CI/GUI policy with a ten-minute
added warm-cache execution budget. T20's pending choices are resolved without expanding
scope. All 72 automation paths/subchecks and the 56 manual remainders are agreed targets;
none is claimed implemented by P04. T20 remains Todo. CI for this task revision is pending.

## Completion — 2026-11-29

- User interview and specification acceptance passed in chat. All P04 document review
  criteria are met. No app GUI/listening/hardware pass applies to this specification task.
- Approval commit `05c52811bbeab9f8b0c524fb18debdce6ffaa0f6` has green CI:
  [run 46310008108](https://github.com/alearcy/Clef/actions/runs/46310008108), both
  `macOS arm64 / checks` and `macOS arm64 / fixtures` successful.
  [Raw workflow and step outcomes](reports/P04/approval-ci.json).
- CI passed `cargo fmt --all --check`, `cargo clippy --all-targets --locked -- -D warnings`,
  `cargo test --locked`, the Clef/fixture builds and all 23 explicitly selected native/gallery
  regressions. Local `rtk git diff --check`, inventory arithmetic, 72 unique IDs, 19 commit
  references and relative links passed. Test discovery counted 415 cases; this number must
  not be confused with default executed tests.
- Graphify refreshed after the documentation update: 15,121 nodes / 30,211 edges; the same
  SDK parsing and documentation-semantic extraction limits remain. No source changed.
- P04 removed from TASKS.md; T20 is approved and remains Todo. PR is stacked on P03:
  [PR #5](https://github.com/alearcy/Clef/pull/5). The closing documentation revision's own
  two CI jobs must also pass before final handoff; their records are attached to its commit
  in the PR checks. No merge is performed by P04.
- Context measurement remains 4,517 words across the ten fully read baseline repository
  files listed above. It excludes subsequent edits, skill files, history, partial reads and
  tool metadata; no token savings are claimed. Existing runnable app: `target/Clef.app`;
  no rebuild is needed for this documentation-only task.
