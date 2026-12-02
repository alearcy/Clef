# P04 — Bring T20 Forward

**Status:** Completed on 2026-11-29. **T20 specification approved:** 2026-11-29. **Depends on:** P03 (completed).

## Goal and Constraints

Schedule [T20](T20-regression-harness.md) immediately after P03, with this task as its specification and interview gate. Interview the user in Italian and obtain approval of the updated T20 specification. Remove the obsolete wording about claiming CI where no runner exists once P01 has demonstrated the runner.

Specify deterministic headless integration checks through the real session and engine paths for offline render against reference files, undo, routing and project migration. Specify external control of the app through the existing menu action dispatch, with observable state for agent-driven GUI checks. Keep product workflows and behavior intact.

Inventory the checks recorded in Git commits about the user's manual checks. Put the inventory in T20 and classify each check by what can be automated and what needs listening, hardware or aesthetic judgment. P04 delivers the approved T20 spec. Harness implementation belongs to T20.

## Acceptance and Before/After Metrics

Before the interview, count the manual checks found in Git history and baseline existing automated coverage for the named workflows. After approval, report how many checks have an agreed automated path and how many remain manual, with totals and reasons. T20 measures actual automated coverage after implementation against that baseline. P04 is accepted when the approved T20 spec contains those counts, the inventory with commit references, and acceptance criteria for both the headless flows and external GUI control.


## Current Deliverable and Approval Gate

The user accepted all three interview proposals on 2026-11-29 ("accetto proposte"),
approving the expanded [T20 specification](T20-regression-harness.md): all seven workflow
areas, control of isolated test instances only, required deterministic/native PR gates,
full GUI where supported with a local equivalent, and a ten-minute added warm-cache suite
budget. Listening, hardware and aesthetic acceptance remain separate.

The inventory contains 72 normalized checks with commit references. All 72 have an agreed
automated path or subcheck: 16 fully automatable and 56 with a manual remainder. The latter
include 37 listening, 17 physical and 18 visual classifications, with overlap. These are
agreed targets for T20, not implemented coverage or measured savings. Existing coverage is
baselined at 415 discovered tests, with selected workflow groups recorded in T20.

Progress, collection method, raw inventory, test-discovery baseline and verification are in
the [P04 evidence archive](../evidence/P04-advance-t20.md). Both macOS CI jobs passed on
the approved specification revision; the closing revision is verified through PR #5 before
final handoff. Harness implementation remains T20, which stays Todo.
