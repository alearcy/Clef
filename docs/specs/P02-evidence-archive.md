# P02 — Move Evidence Out of Working Context

**Status:** Planning draft. **Depends on:** P01.

## Goal and Constraints

Make task specs quicker to read while retaining their full verification record. Keep requirements, current decisions, acceptance criteria and a link to evidence in each spec. Carry forward any decisions made during verification and move progress, history and verification text verbatim into `docs/evidence/Txx-<name>.md`.

Move `reports/` into `docs/evidence/reports/` and update incoming and outgoing links. A directory is the proposed layout because individual reports stay directly addressable. Add `.graphifyignore` entries for evidence, logs and JSON. Update root `AGENTS.md` to direct new evidence to `docs/evidence/` and have agents open it only when they need the task history or verification record.

## Acceptance and Before/After Metrics

Before moving content, record total `docs/specs/` Markdown words, the ten longest specs by words, and the file count and bytes under `reports/`. Repeat on the same corpus after the move and report the corresponding evidence counts and sizes, including the ten longest specs after the move. Provide a word diff that pairs moved passages with their original text, account for link rewrites, and verify report contents and relative links. Record measurements during P02.
