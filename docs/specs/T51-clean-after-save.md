# T51 — Project Stays Clean After Save

- **Status** — Todo — draft created on 2026-12-02 at the user's request. Interview pending.
- **Priority** — To agree with the user.
- **Task** — [T51](../../TASKS.md)
- **Found by** — [T20](T20-regression-harness.md) M2, `history-reopen` scenario
  (see the M2 decisions and the [T20 evidence](../evidence/T20-regression-harness.md)).

## Problem

After a Save with the audio engine running, the project is marked as having unsaved changes
again right away. Observed in a T20 test instance, which runs the same session code as the
app:

1. The Save action captures the project, writes the package and sets `dirty = false`
   (`crates/session/src/coordinator/mod.rs`, `Action::Save`).
2. The capture stops the engine. Because it was running, Save restarts audio before it returns
   (`start_audio`, then `after_engine_start` in `coordinator/transport.rs`).
3. `after_engine_start` calls `attach` for every instrument runtime. Their brokers were
   dropped with the old engine, so each `attach` creates a broker and calls
   `mark_other_change()` (`coordinator/tracks.rs`). This sets `dirty = true`.

Expected (to confirm with the user): a project that was just saved and not changed since
is clean, so closing or quitting does not ask to save it.

## Scope (draft)

- Restarting the engine to resume audio after a Save, or for another reason that does not
  change the project, must not mark the project as changed.
- Attaching a broker that does change instrument state must still mark a change, if any such
  case exists. The interview and source inspection must establish why `attach` marks a change.

## Open questions

1. Does the user see the unsaved-changes prompt after Save in the app today? Reproduce it
   on a real device before changing code.
2. Why does `attach` call `mark_other_change` and set `touched`? Which workflows depend on it,
   for example a first load or a reload after a rate change?
3. Do other engine restarts mark the project dirty the same way: a settings change, a device
   change or opening a project?
   T20 M3 observation (2026-12-02): in a test instance, opening a project that has plugins
   leaves it dirty before any edit; a plugin-free project stays clean. Open sets
   `audio_pending` and the audio start attaches the instrument brokers. The `migration`
   scenario records `dirty_after_open` without asserting it. The cause is to be confirmed.
4. Which acceptance evidence is required: a session test, a T20 assertion (`history-reopen`
   records `dirty_after_save` and could assert it), and a manual check in the app?

## Acceptance criteria (draft)

To be agreed after the interview. Candidates:

- Save with the engine running and loaded instruments leaves `dirty = false`. A later Close
  or Quit does not prompt.
- An actual edit after the Save marks the project dirty as before.
- T20 `history-reopen` asserts a clean project after Save.

## Decisions

None yet.
