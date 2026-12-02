# P02 — Move Evidence Out of Working Context

**Status:** Completed on 2026-11-29. **Approved:** 2026-11-29. **Depends on:** P01 (completed).

## Goal and Constraints

Make task specs quicker to read while retaining their full verification record. Keep requirements, current decisions, acceptance criteria and a link to evidence in each spec. Carry forward any decisions made during verification and move progress, history and verification text verbatim into `docs/evidence/Txx-<name>.md`.

Move `reports/` into `docs/evidence/reports/` and update incoming and outgoing links. A directory is the proposed layout because individual reports stay directly addressable. Add `.graphifyignore` entries for evidence, logs and JSON. Update root `AGENTS.md` to direct new evidence to `docs/evidence/` and have agents open it only when they need the task history or verification record.

## Acceptance and Before/After Metrics

Before moving content, record total `docs/specs/` Markdown words, the ten longest specs by words, and the file count and bytes under the original `reports/`. Repeat on the same corpus after the move and report the corresponding evidence counts and sizes, including the ten longest specs after the move. Provide a word diff that pairs moved passages with their original text, account for link rewrites, and verify report contents and relative links. Record measurements during P02.

## Approved Scope — 2026-11-29

The user confirmed the specification and its application to all existing task specifications.
Keep current status, requirements, decisions and acceptance criteria in each specification.
Archive historical progress, implementation and verification sections without rewriting their
prose; relative links and report path references may change to preserve their destinations.
Carry current decisions out of mixed historical sections before archiving them. Preserve
completion dates and unresolved verification limits; this task does not reopen or close
earlier tasks or change application behavior.

Record the original revision, section locations and hashes, report hashes, link rewrites and
word comparisons in supporting evidence. Compare the same 56 Markdown specification files
before and after using whitespace-separated word counts. Include P02's own specification in
that corpus and identify measurement overhead. Check local file links and moved heading
anchors against the baseline, distinguishing pre-existing missing targets from regressions.
The manual P02 check is a review of mixed-section decisions and the migration diff; GUI,
listening and hardware checks do not apply. Green CI on the task revision is required for
closure under the repository rules.

## Evidence and Completion

The migration is implemented and locally verified. See the [P02 evidence record](../evidence/P02-evidence-archive.md)
for the before/after measurements, paired passage word diff, report hashes, link checks and
local command results. Both macOS CI jobs passed on the implementation revision; the [PR checks](https://github.com/alearcy/Clef/pull/3/checks)
record CI for the final task revision. No GUI, listening or hardware acceptance is required for this documentation and
report-path migration.
