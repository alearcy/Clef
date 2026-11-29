# T12 — Insert Effects Hosting

- **Status** — Done — 2026-11-20. Specification and written UI proposal approved on 2026-11-19;
  implementation, automated verification, and the user listening pass complete. Closed at the
  user's request on 2026-11-20.
- **Priority** — P1.
- **Task** — [T12](../../TASKS.md)
- **Roadmap** — [Post-T03 backlog](../planning/post-T03-backlog.md)
- **Dependencies** — T04 multitrack worker isolation, T11 mixer, and T02/T03 hosting contracts.

## Behavior

- Discover VST3 and CLAP audio effects by their declared capabilities. The insert picker
  shows effect entries with a compatible stereo processing path.
- Each instrument track and Master owns one ordered serial insert chain. The chain has
  no fixed slot count. Add, remove, reorder, and bypass are undoable project edits.
- Reuse isolated plugin workers and original editor hosting. Persist plugin identity,
  order, bypass, and opaque state. Preserve unavailable entries and their saved data so
  the user can restore them later. Existing projects open with empty insert chains.
- Keep existing project and plugin-state size checks and bound worker handoffs, buffer
  memory, and prepared compensation. If a chain change cannot be prepared within
  supported resources, explain the failure and retain the previous chain. Prepare and
  reclaim resources off the device callback.

## Signal Path and Failure Behavior

- Instrument track → Gain → inserts → Width → Pan → fader → mute/solo gate → Master sum.
- Master sum → inserts → Pan → fader → meter → device output safeguard.
- Include each chain’s effective processing delay in path alignment. Bypassed, missing,
  or failed slots pass the aligned dry signal onward. A late or crashed worker cannot
  stall the device callback or healthy tracks. Discard results that arrive after their
  deadline or belong to a retired chain.
- Prepare topology and latency updates outside the device callback and publish them at a
  block boundary. When a plugin changes its reported latency during playback, keep
  transport running and measure the transition. Count transition frames and retain the
  existing T04 protections against stale output.

## Written UI Proposal

```text
Mixer
  Instrument bank (horizontal scroll)    Master (docked)
    Instrument strip                       Master strip
      Gain
      Inserts                               Inserts
        Effect slot + Power                  Effect slot + Power
        Insertion line (on hover)            Insertion line (on hover)
        Effect slot + Power                  Effect slot + Power
        …                                    …
        Add audio effect…                    Add audio effect…
      Pan / Width                           Pan
      Fader / meter                         Fader / meter
```

- T35 adds a fixed Plugin row before the effect chain on instrument tracks. It is the track's
  source, not an effect insert, and is specified separately; the T12 effect chain starts after
  it.
- Use the mixer’s [slot button](../UI/components/slot-button.md) and
  [power button](../UI/components/power-button.md) primitives. **Add audio effect…** at the
  end appends an insert and is also available on an empty chain. Scroll long chains
  vertically in the insert area while keeping the lower mixer controls reachable and
  Master docked.
- On an instrument strip or Master, hovering over the gap between two populated insert
  slots reveals a thick horizontal accent line marking that insertion point. Clicking the
  gap opens the effect picker for that position. Selecting a plugin inserts a new slot
  between the two existing slots, preserving their relative order and settings. Dismissing
  the picker leaves the chain unchanged. The preceding slot's **Insert Effect After…**
  menu action provides a keyboard-accessible path to the same picker and position.
- Activate the slot name to open the [original plugin editor](../UI/views/plugin-window.md).
  Use the existing editor window path, including attach-before-reveal and focus behavior.
  Move a slot by dragging it or by choosing **Move Up** or **Move Down** in its menu. The
  menu also provides **Remove**. Route interactions through the shared command registry.
- Show empty, active, bypassed, missing, and failed states. A failed slot exposes the cause
  and preserves its last saved settings. Provide accessible names that identify the
  channel and plugin, plus keyboard paths for the picker, editor, bypass, move, and
  remove actions. Show long names in full through accessible text and tooltips.
- Follow the [mixer reference](../UI/views/mixer.md) and
  [UI change protocol](../UI/contract.md#change-protocol). Review empty, populated,
  bypassed, missing, failed, hovered insertion gap, and long-chain renders at 1024 and 760 points.

## Out of Scope

The T28 node/cable graph, sidechain routing, parameter automation, AU (T21), internal
effects, and ARA (T29).

## Acceptance Criteria

- Verify VST3 and CLAP effect discovery, instrument filtering, serial processing, and track
  and Master insert placement using deterministic fixtures. Exercise a chain with more
  than eight effects, including scrolling, reordering, and save/reopen.
- On both an instrument strip and Master, verify that hovering between two active slots
  reveals the insertion line and clicking opens the effect picker for that gap. With
  `A → B` loaded, choosing `C` yields `A → C → B` without replacing or changing either
  existing effect. Verify picker cancellation, the keyboard path, and undo/redo for
  insertion at that position.
- Verify alignment across tracks with different chain latencies and through a delayed
  Master chain. Exercise bypass, missing plugins, worker misses and crashes, and reported
  latency changes during playback. Record transition frames and check for stale output,
  callback allocation or blocking, and disruption to healthy tracks.
- Verify undo/redo of add, remove, reorder, and bypass. Round-trip identity, order, bypass,
  and changed plugin state. Check that a rejected resource change leaves the prior chain
  usable and that older projects open with empty insert chains.
- Verify keyboard access and plugin editor open/reopen. Compare real egui renders with
  the approved UI proposal and run the existing T02/T03 hosting regressions.
- Listen with at least one VST3 effect and one CLAP effect, including at least one effect
  with nonzero reported latency. Confirm audible processing, bypass, and restored sound
  after reopening. Record listening separately from automated and GUI results. The plugins
  used were the FabFilter Pro-Q 4 VST3 and CLAP builds and the bundled Clef insert fixtures.

## Decision and Approval Record

- 2026-11-19 — The user approved the interview baseline and asked to remove the proposed
  eight-insert limit. The specification uses resource-based constraints instead of a
  fixed slot count.
- 2026-11-19 — The user requested direct insertion between populated slots from the mixer
  gap, with a thick hover line and the effect picker opening on click.
- 2026-11-19 — The user approved the updated specification and UI proposal and authorized
  implementation.
- 2026-11-20 — The user reported that FabFilter Pro-Q 4 VST3 showed no analyzer while its
  CLAP build did. The bridge now relays off-thread `IConnectionPoint` messages from the
  worker audio thread to the controller instead of dropping them.
- 2026-11-20 — The user confirmed the listening pass and asked to close the task.

## Current Decisions and Verification Boundaries

Bypass crossfades wet and dry over 5 ms. A bypass-only replacement preserves stage and dry-delay
identity without changing the compensation epoch. Reject chains that exceed compensation
capacity while keeping the published chain. A missed Master packet falls back to aligned dry
signal. The stopped output gate stays closed until Play or live audition under this task's
original behavior; T15's approved Stop and Tails contract supersedes that policy.

## Evidence Archive

See [T12 history and verification](../evidence/T12-effect-hosting.md) for progress,
commands, results, failures and verification limits.
