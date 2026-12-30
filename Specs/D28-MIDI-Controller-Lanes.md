# D28 — MIDI controller lanes

## Status

Closed 2026-10-27 — composer acceptance after four feedback rounds: "perfetto tutto, chiudi il task".
Implemented from the interview (see *Decisions*); automated evidence below. Listening, accessibility,
Release and Windows remain separate evidence, as everywhere in this project.

## Requirement

Below the notes the composer edits controller data of the selected part, not only velocities: one lane
per MIDI controller, drawn as a curve, editable with the same tools as notes, and heard through the
instrument.

## Decisions (composer, 2026-10-27)

1. **Lane view state is per part**: which lanes are shown, their heights and collapsed state are stored
   in the part's own state, so they reopen with the document, never create an undo step, and a lane
   add/remove/resize does mark the document modified (as track heights already do).
2. **Track-level pedal question**: controller data stays in the part that owns it — there is no parallel
   track-level controller model. Continuity across parts is already the job of D31: a pedal written in
   part 1 stays down when playback starts in part 2. To make that visible, a lane shows the **inherited
   value at the part start** (read-only marker plus a `PRE n` readout in its header) when the value in
   force comes from an earlier part on the same track.
3. **Catalogue**: a lane can be added for the common controllers (modulation, breath, volume, pan,
   expression, sustain, sostenuto, soft pedal, resonance, brightness), for *Other CC…* by number, and
   for **pitch bend and channel pressure**, which D31 already treats as state. Polyphonic aftertouch is
   excluded because it is per note and has no single lane; the RPN/NRPN plumbing (CC 6, 38, 96–101) is
   excluded because a data-entry byte has no meaning on its own — the same reasoning as D31.
4. **Drawing is a curve, never a staircase**: values follow the pointer continuously; a click writes one
   point, a drag writes a curve sampled on the note grid (Alt bypasses the grid for free placement).
   There is no bar-chart rendering for continuous controllers.
5. **Simplify** is a command: it redraws the lane as a smoothed, simplified curve when a drawn swell has
   far more points than its shape needs, keeping the endpoints and the visible shape, in one undo step.
6. **Switch controllers (64–69) are steps**: click or drag toggles held 0/127 blocks, rendered as steps,
   never intermediate values.
7. **Lane clicks never select notes**; the velocity lane keeps its current selection coupling.
8. **Commands** in the shared registry with Actions entries, Commands search and user-assignable
   keystrokes, no default keystrokes: add controller lane, remove controller lane, collapse/expand
   controller lane, simplify controller lane.

## Behaviour

- Velocity stays the lowest lane and keeps today's behaviour; controller lanes stack above it, in the
  order they were added. The lane stack is laid out by the kit (`layoutLaneStack`: 64 px default,
  40–240 px clamp, 4 px gutter above every lane, overflow reported so the host scrolls).
- Lane headers live in the keybed column: controller name, its top/bottom values, the inherited `PRE`
  value when relevant, a collapse chevron and a remove target (kit `layoutLaneHeader`, `paintLaneHeader`).
- Each lane paints through the kit (`paintControllerLane`): filled curve with points for continuous
  controllers, held steps for 64–69, explicit no-data text instead of an empty rectangle, and the part's
  track colour.
- Editing follows the four tools: Draw writes points under the pointer, Paint fills the gesture, Erase
  removes points, Select leaves the lanes untouched. A whole stroke is one Tracktion transaction,
  committed on release, undoable and redoable like a note gesture.
- Values are read and written through the existing `MidiControllerEvent` list of the part's
  `MidiList`; the editor stores 7-bit values scaled by 128 (`value << 7`), which is what Tracktion
  playback divides back down, and pitch bend uses its 14-bit range.
- Simplify: Ramer–Douglas–Peucker decimation over (beat, value) with a tolerance expressed as a fraction
  of the controller range, a minimum beat spacing, endpoints preserved, and a guard that never grows the
  data.
- Empty, invalid or stale targets (no selected part, track deleted, part deleted) fail cleanly and leave
  the lane unchanged.

## Constraints

- No audio-thread access, no timers added by the kit, no parallel controller model.
- One lane per controller per part; adding a duplicate focuses the existing lane.
- Unsupported numbers (outside 0–127 and the three extra types) are rejected before mutation.
- Batches are validated before mutation; a rejected edit leaves the document untouched.
- The kit stays the only rendering authority; the app converts controller ranges and beats.

## Open questions resolved during implementation

- Which Tracktion call supplies controller events for `MidiClip` in the pinned 3.5.0 checkout:
  `MidiList::getControllerEvents()`, editable through `addControllerEvent`/`removeControllerEvent`
  inside one transaction.
- Whether clicking a lane point selects the owning note: no (decision 7).

## Proposed follow-up: audible interpolation and editable bends — 2026-11-07

Status: APPROVED (2026-11-07, user: "si"); implemented 2026-11-08 (see Implementation below); accepted 2026-11-09 (user: "ok funziona tutto, chiudi"). The user requires actual playback interpolation and adjustable curvature, beyond the current straight visual joins between authored MIDI events. Predecessors: D28 controller lanes, D31 controller chase, D61 automation bend gestures; retain D63 timing/routing contracts.

### Written interaction proposal

- Continuous controller segments start straight. In Select, a hollow midpoint handle follows the existing automation bend-handle appearance and hit target. Drag it vertically to bend the segment while keeping endpoint times and values fixed. Reuse the existing bounded Tracktion quadratic bend convention; do not add spline types or a toolbar.
- Provide contextual and registry actions `Edit controller curvature…` and `Reset controller curvature`, available for the focused segment, with assignable shortcuts and live bindings. The edit action exposes a labelled Curvature percentage with zero meaning straight; it provides a keyboard route to the same value. Reset returns to a straight segment.
- One drag or accepted numeric edit is one Tracktion undo step. Cancel changes nothing. Keep existing point editing, grid/Alt behavior, lane size/fold state and content colours. No bend handles for switch lanes or segments that cannot bend. Compare a real-component snapshot against this written proposal before claiming visual acceptance.

### Playback and ownership

- Evaluate the same straight or curved segment that is painted, in musical beats; preserve exact authored endpoints and controller range (7-bit CC/pressure and 14-bit pitch bend). Deliver intermediate values during playback, including tracks with no Articulation Split and eligible Split/Advance paths. A lane being hidden does not disable its data.
- CC64–69 remain held switches. Bank/program, channel-mode commands, and RPN/NRPN protocol messages must not acquire invented ramp messages. Restrict interpolation to continuous lane data under the existing supported-controller rules.
- Start/seek/loop inside a segment reconstructs its evaluated value, without replaying the whole ramp. Maintain existing inherited-state rules before the first point and held-state rules after the last; do not connect unrelated parts or loop repetitions with a new curve. Preserve tempo mapping, clip offsets/trims/repeats, channel separation and articulation routing/Advance.
- Keep authored points in the Tracktion part model with persistent, undoable bend metadata. Old points without bend data are straight. Generated MIDI is playback data, not permanently inserted editable points. Save/reopen, copy/paste, duplicate and part edits must preserve the relevant bends; MIDI export must represent the played curve as MIDI events because SMF has no native bend-shape metadata.
- Reuse the existing automation/Tracktion curve evaluator where it fits, without creating a second musical model. Trace native clip playback, advanced clip playback, chase and MIDI export before selecting the shared integration point. Retain integer quantization, bounded event generation, deterministic timing across audio block sizes and explicit overflow handling; no allocations, locks or model access introduced in audio callbacks. Review real-time ownership and lifetime changes.

### Acceptance

- Two distant CC1 points produce actual intermediate values at a hosted MIDI receiver; bending changes those values consistently with painting. Check ascending/descending/flat ramps, extrema and pitch-bend precision.
- Check switches and protocol messages stay discrete; start/seek/loop mid-curve, tempo changes, offsets/repeats, hidden lanes, channel isolation, merged Split outlets and mixed Advances. Check MIDI export, persistence and undo/redo without densifying saved points.
- Automated curve/model/render/playback tests, build and appropriate CTest suites; snapshot review and native gestures; actual Kontakt/CSS listening recorded independently. Do not claim hardware timing or listening from synthetic MIDI capture.

Implement after the explicit Sends-velocity replacement, as a separate task under the single ordered TASKS.md plan.

## Later decisions

Decisions taken during feedback. Where they differ from the text above, they win.

- The left column is 120 px, with the keybed at its left edge. Velocity opens the lane stack and "+ Add lane" is its last strip.
- Lanes and velocity (40–240 px) resize from the header's top border; heights are saved per part. Only the chevron collapses; a collapsed lane previews its curve.
- Headers state the controller number. Lanes can be renamed (double-click or menu; Enter, Escape, Tab/Shift-Tab; 48 characters; empty restores the controller name; command `renameControllerLane`).
- With Select, points are selectable (click, Shift/Cmd, marquee) and can be moved, deleted, copied, pasted (overwriting the pasted span) and duplicated, one undo step each.
- The edit keys (Select all, Copy, Delete…) act on a lane only after a press in it. A press on the notes or the velocity lane, or opening another part, gives them back to the notes.
- A lane header has a close target and a right-click menu with *Remove controller lane*; removal keeps the controller data in the part.

## Evidence

[History and evidence](../Evidence/D28-MIDI-Controller-Lanes.md).
