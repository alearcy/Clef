# T49 — Widget ID Stability Across the App

Status: Complete
Completed: 2026-11-24
Created: 2026-11-23
Surface: main window (workspace, track rows, lower panel, channel strips)
Related: T32, T41 (round 4, Q6/Q7)

## Problem

The user reported red outlines around components while testing, mostly when opening or closing
panels and take lanes, and asked for an app-wide check for egui duplicate-ID errors, a durable
caution for later tasks, and a check of the UI against the primitives.

## Findings

No ID clash (two widgets with one ID in a frame) exists in any gallery case or transition
tested. Every outline was egui's debug `warn_if_rect_changes_id`: a rect whose every widget ID
changed between two frames. A sweep over the whole app found six causes:

| Transition | Cause | Fix |
| --- | --- | --- |
| Toggle the left drawer | the drawer's child `Ui` is skipped, moving the automatic ID of the editing column and the status row | `skip_ahead_auto_ids(1)` when hidden (`lib.rs`, `workspace`) |
| Editor ↔ Mixer in the lower panel | the panel controls sit at one place after different widgets | global ID in `panel_controls::at_right` |
| Open or close take lanes | lane rows moved the automatic IDs of the track headers below | header scopes with global IDs (`transport.rs`) |
| Remove or add a track or bus | the same, and the rows slide from their old place | outer scope keyed by screen slot, inner scope keyed by the track |
| Remove a bus | the dock is anchored at the bottom | bus slots count from the bottom |
| Select an audio track after an instrument track (left drawer) | the insert chain takes the Plugin slot's rect | both in a scope with the same salt (`mixer.rs`, `INSERT_HEAD`) |

The warnings stay enabled; nothing is suppressed.

## Rule

Recorded in `docs/UI/contract.md`, "Stable widget IDs", with a checklist line.

## Verification — 2026-11-24

- Automated: `state_changes_keep_widget_ids` renders the whole app (`App::surface`: main surface
  plus every window and dialog) for ten gallery cases and, for each, dispatches 42 commands twice
  with Escape between, toggles take lanes and selection per track, toggles recording, clears and
  adds inserts, and removes tracks; it fails on a red outline or an ID-clash text. Before the
  fixes the full sweep reported 169 transitions (drawer 132, Editor→Mixer 18, track selection 11,
  bus removal 4, take lanes 4) and, once extended, 62 track removals; after them, none.
- Automated: the ignored `state_changes_keep_widget_ids_in_every_gallery_case` (all 70 cases,
  the startup cases and the history window) passes.
- `cargo test --locked`, `cargo clippy --all-targets --locked -- -D warnings` and
  `cargo fmt --all --check` pass.
- Not covered: pointer-driven transitions the sweep does not script (drags, menus opened by
  click, plugin editor windows, the detached panel's own viewport), and a hand check in the
  running app.

## Follow-up

The primitive-coherence audit is recorded in [T50](T50-ui-primitive-coherence.md).
