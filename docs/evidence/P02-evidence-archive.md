# P02 — Evidence Archive Migration

**Status:** Completed on 2026-11-29. Local verification and both macOS CI jobs passed.
**Specification:** [P02](../specs/P02-evidence-archive.md).

## Baseline and Measurement Scope

The immutable baseline is `c04bdc03d8e269d1c7b5f7ad32e36e671f5fe97d`. Count whitespace-separated words
with Python `str.split()` across the same 56 `docs/specs/*.md` files before and after.
This measures the specification corpus agents may need to read, not total session tokens or
actual future savings. Skill text, command output, source reads and other documentation are
outside this context measurement. The after count includes P02's approved-scope and closure
text, archive links and carried-forward decisions. The machine-readable [verification report](reports/P02-verification.json)
is authoritative for final counts and byte sizes; it is regenerated after this record.

The original specification corpus contained **96,331 words**; the after corpus contains
**66,602 words**, a reduction of **29,729 words (30.9%)**, keeping all 56 specifications. Original `reports/` contained
**95 files / 3,034,547 bytes**; its relocated corpus contains **95 files / 3,034,569 bytes**.
The 22-byte increase comes exclusively from relative Markdown link destinations.
The archived Markdown corpus and its bytes are reported separately in `evidence_markdown`;
P02's new JSON, diff and command logs are audit overhead, excluded from the relocated-report
comparison. No token count or session-wide words-read total was measured.

## Ten Longest Specifications

| Rank | Before specification | Words | After specification | Words |
| --- | --- | ---: | --- | ---: |
| 1 | T14-audio-recording.md | 8,062 | T27-audio-comping.md | 5,208 |
| 2 | T27-audio-comping.md | 6,171 | T18-ui-foundation.md | 4,329 |
| 3 | T18-ui-foundation.md | 5,959 | T14-audio-recording.md | 4,053 |
| 4 | T02-engine-validation.md | 4,758 | T26-midi-comping.md | 3,945 |
| 5 | T41-session-window-layout.md | 4,593 | T15-routing.md | 3,427 |
| 6 | T26-midi-comping.md | 4,502 | T41-session-window-layout.md | 3,376 |
| 7 | T15-routing.md | 4,485 | T04-multitrack-session.md | 2,254 |
| 8 | T04-multitrack-session.md | 3,524 | T28-fx-rack.md | 2,220 |
| 9 | T02-handoff.md | 3,125 | T29-ara2-hosting.md | 2,219 |
| 10 | T36-audit-fixes.md | 3,068 | T02-engine-validation.md | 2,059 |

## Preservation and Decision Review

- 119 historical sections from 42 specifications have paired source/destination line ranges
  and hashes. [Manifest](reports/P02-migration-manifest.json), [word diff](reports/P02-word-diff.txt)
  and [verification](reports/P02-verification.json) account for every passage. Prose is retained;
  only report paths, Markdown destinations and terminal separator whitespace may differ.
- The verifier checks every retained paragraph against the baseline, excluding P02's own
  approved revision. Requirements, current decision sections and acceptance/verification plans
  stay in the specifications. The completed T02 handoff is a small pointer to T02 and T01;
  obsolete backend choices and transient hardware indices remain in its history archive.
- Mixed-section review carried forward T02's SDK adoption and corrected MIDI port, T04's
  provisional UI boundary, T07's recovery publication/retention ownership, T09's repeat/split
  rules, T10's keyboard paths and manual-check limits, T11's missing reopen listening evidence,
  T12's bypass/failure invariants and later T15 Stop policy, T14's final save/import/recording
  decisions and deferred work, T15's UI decisions and accepted coverage gaps, T18's deviations,
  shadow/contrast choices and VoiceOver scope, T27's model/UI deviations, and T50's accepted
  primitive exceptions. Existing separate decision sections were retained.
- All 95 reports are accounted for: 92 byte-identical, three Markdown reports changed only
  relative links. JSON and log payloads remain byte-identical, including historical paths.
- Incoming links to archived headings and outgoing report links were rebased. The old T15
  Stop link named a former draft heading; it now reaches the approved section. No broken
  local file or heading links remain in the checked Markdown corpus. Ignored local Graphify
  review artifacts are available here but are not guaranteed in a fresh clone.
- Root `AGENTS.md` directs future evidence to this directory and makes reading it conditional
  on needing history/verification. `.graphifyignore` excludes `docs/evidence/`, `*.log` and
  `*.json`. Only the offline probe's report destination changes in existing Python code;
  its exclusive-create and renderer behavior are retained. No Rust or native code changed.

## Verification — 2026-11-29

Run `rtk proxy python3 scripts/p02_verify_evidence.py` from the repository root. It reads the
immutable Git baseline and writes the migration verification and word diff. It checks section
hashes, verbatim prose with recorded link rewrites, retained paragraphs, all report payloads,
the fixed specification corpus, and Markdown file/heading links against the baseline.
A [negative control](reports/P02-negative-control.json) appended one space to a relocated
JSON report: the verifier exited 1 for the altered report, then the exact bytes were restored.
The final clean verification passes.

Local commands (all passed; [results and timings](reports/P02-local-checks.json)):

- `rtk cargo fmt --all --check`
- `rtk cargo check --locked`
- `rtk cargo clippy --all-targets --locked -- -D warnings`
- `rtk cargo test --locked` — 379 passed, 36 ignored, 17 suites.
- `rtk cargo build --locked`
- `rtk git diff --check`
- Python AST parsing of the verifier and updated offline probe.

Graphify was updated before analysis and after changes. The graph's matching vocabulary was
`reports offline matrix probe`; graph traversal located the probe/scripts and related engine
paths, then direct source inspection identified the sole fixed report writer. The refreshed
AST graph contains approximately 15,000 nodes and uses an aggregated HTML view above 5,000.
Its [exclusion check](reports/P02-graphify-check.json) confirms no evidence/log/JSON leaks.
The extractor still reports 29 partially parsed C++ files and 68 files without symbols;
these are existing extraction limits. This is a code graph, not document semantic extraction.

Manual P02 review: mixed-section decisions and the relocation/link diff were reviewed during
implementation. GUI, listening and hardware checks do not apply. The native ignored suite
was not rerun locally because this change affects no application processing or UI behavior;
its CI fixture job remains required for closure. The existing app was rebuilt successfully:
`/Users/arcy/dev/clef/target/debug/clef`.

## Completion — 2026-11-29

Both macOS CI jobs passed for implementation commit `baaacda1457aa5b6e94942c3b46deba4adee059c`:
[implementation CI run](https://github.com/alearcy/Clef/actions/runs/46268355120).
The checks job passed formatting, Clippy and all 379 default tests (36 ignored); the fixture
job passed all 23 explicitly selected ignored regressions. The mixed-section and migration
diff review also passed. P02's row is removed from `TASKS.md`; no later task was started.

The [PR #3 checks](https://github.com/alearcy/Clef/pull/3/checks) are the canonical CI record
for the final revision, including this closure documentation. The PR remains available for
review; this task does not merge it into `main`. No manual verification remains for P02.
