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

## Follow-up

The primitive-coherence audit is recorded in [T50](T50-ui-primitive-coherence.md).

## Evidence Archive

See [T49 history and verification](../evidence/T49-widget-id-stability.md) for progress,
commands, results, failures and verification limits.
