# UI13 — Motion: transitions and softer state changes

## Status

Specified 2026-12-11 from the composer interview; spec approved 2026-12-11; motion prototype
approved 2026-12-11. First of two: UI13 (motion), then D121 (editor and FX Racks in place of the arrangement), which
uses these motion tokens for its own transitions.

## Goal

The app feels rigid: panels, menus, hovers and edits change state in one frame. Add brief, calm
motion everywhere a state changes, without ever slowing the composer down.

## Character

- **Sober and fast.** Three durations: `fast` 120 ms (hover, press, toggle, chip), `base` 180 ms
  (menus, popovers, dialogs, fades of notes and parts, tabs), `slow` 250 ms (panels, drawers, view
  changes). One ease-out curve for entries and moves, a shorter ease-in for exits. No springs, no
  bounce, no overshoot.
- **Never blocking.** The model and the command take effect at once; only the picture interpolates.
  Input during a transition is accepted and acts on the final layout. A new target retargets from
  the current value (no queue, no jump back).
- **Reduce Motion.** With macOS *Reduce motion* on, every transition becomes an instant change,
  except colour fades of `fast` length, which stay.

## Where

1. **Panels and drawers.** Left drawer (channel strip), right drawers (Playlist, Monitor FX,
   Browser, Assistant), the lower panel (open, close, maximise, height snap) and the inspector slide
   in and out (`slow`); the neighbouring area resizes with them. Switching lower-panel tabs and
   project tabs cross-fades the content (`base`).
2. **Hover and states.** Buttons, tool buttons, chips, segmented controls, list rows, track-state
   buttons, mute/solo and toggles fade between rest, hover, pressed, on and disabled colours (`fast`).
   Focus rings fade in.
3. **Editing.** Notes, parts and automation points created or deleted fade in or out (`base`);
   selection highlight fades (`fast`). Zoom commands and fit-to-view (D48) ease the visible range
   (`base`); wheel and trackpad zoom/scroll stay direct. Marquee and drag stay 1:1 with the pointer,
   with a soft fade of the marquee on release.
4. **Menus and dialogs.** Menus, popovers, the command palette, tooltips and dialogs fade and scale
   from 0.97 on entry (`base`) and fade on exit (`fast`). Native macOS menus keep the system's own
   animation.
5. **FX Racks cables.** Not animated (composer, 2026-12-12: no added value): a dragged node's cables move with
   it, one to one; a new cable appears and a removed one disappears at once.

Not animated: the playhead, meters (they keep their own ballistics), audio-driven displays, scroll
during playback, anything inside a plugin window.

## Implementation

- `composer::style::motion` in the kit: the three durations and the easings, in `tokens.json` and
  checked by the kit tests like the other tokens; a helper on `juce_animation`
  (`juce::Animator`, `ValueAnimatorBuilder`, `VBlankAnimatorUpdater`) that animates a float, a colour
  or a rectangle on a component and honours Reduce Motion. The existing hand-written easing in the
  style kit (`easeTowardValue`) moves onto it.
- Components and views opt in through the helper; no ad-hoc timers.
- Headless renders, snapshots and tests see final states only (motion off), so snapshots stay
  deterministic.
- Cost bound: an animation repaints only the components it changes; at 100 tracks a transition must
  not drop the arrangement below its current frame rate (E08 load test project).
- UI Library: a **Motion** section in `foundations.md`, and a line on motion in each component and
  view file whose behaviour changes.

## Resolved during implementation

- Notes and parts: an edit that only adds fades them in, one that only removes fades them out. A
  change that both adds and removes (move, split, quantise, their undo) is the same content changing
  place and does not fade; notes placed by a Draw or Paint drag are already on screen and do not fade.
- Zoom commands and fits set the zoom at once (the session holds the target) and glide only the
  view, so every reader sees the final zoom.
- Kit menus fade in only: JUCE closes a menu window at once. Dialogs fade in and out without the
  0.97 scale: the box and its dimmed backdrop are one overlay.
- The lower panel's content hides at once on close; the space it leaves glides.
- Not done in this task, pending the composer's choice: automation points fading in and out, the
  selection highlight fading, the marquee fading on release.

## Edge cases

- Closing a panel while it is opening reverses from where it is.
- A dialog dismissed during its entry fades out from its current opacity.
- Deleting thousands of notes at once skips the fade (above 500 items the change is instant).
- Window resize and full-screen changes never animate the layout.
- Undo/redo animate like the original action.

## Acceptance

- Unit: motion tokens match `tokens.json`; the helper reaches the exact final value, retargets
  mid-flight, and is instant under Reduce Motion and in headless mode.
- GUI (recorded separately): each item of *Where* checked in the running app, with Reduce Motion
  on and off; the E08 100-track project stays fluid while panels and the editor animate.
- Visual: the approved motion prototype compared with the app.

## Design

[Motion prototype](https://claude.ai/artifact/Q9ro8c1E7JMbqUCSXjHYD2) (Claude Design), approved 2026-12-11.
The arrangement → editor switch in it previews D121 and is not part of UI13's acceptance.

## Evidence

[History and evidence](../Evidence/UI13-Motion.md).
