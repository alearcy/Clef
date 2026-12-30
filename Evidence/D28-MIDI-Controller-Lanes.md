# D28 — MIDI controller lanes · evidence

[Specification](../Specs/D28-MIDI-Controller-Lanes.md)

## Implementation (2026-10-27)

- `Source/ControllerCurve.h` — the point model shared by the editor and the session: editable type set,
  7-bit vs 14-bit ranges, switch-controller rules, the 128-scaling used by `MidiControllerEvent`,
  stroke merging and Ramer–Douglas–Peucker simplify with a minimum beat spacing.
- `ProjectSession`: `controllerPoints`, `setControllerPoints` (validated, one Tracktion transaction,
  no-op for an identical batch), `controllerLanes`/`addControllerLane`/`removeControllerLane`/
  `setControllerLaneHeight`/`setControllerLaneCollapsed` (view state in the part's own `LANES` child,
  no undo manager, marks the document modified), `simplifyControllerLane`, and
  `inheritedControllerValue` (D31 state carried in from earlier parts of the same track).
- `Source/PianoRoll.{h,cpp}` — a `Controller` component per open lane and a `LaneHeaders` column in the
  keybed: kit `paintControllerLane`/`layoutLaneHeader`/`paintLaneHeader`, velocity pinned at the bottom,
  lanes stacked above it with 4 px resize gutters, collapse strip, inherited `PRE` marker, crosshair per
  tool, stroke committed on release as one transaction, Erase tool removing points under the pointer,
  grid snap with Alt bypass, and an add affordance beside the velocity header.
- Commands `addControllerLane`, `removeControllerLane`, `collapseControllerLane`,
  `simplifyControllerLane` (category View, no default keystrokes) with a controller submenu, an
  *Other CC…* number dialog and a lane context menu; Actions list and Commands search included.

## Revision (2026-10-27, composer feedback after the first build)

1. **The lane header column is wider.** The piano roll's left column is now 120 logical pixels so a name
   as long as "Channel Pressure" is readable next to its top/bottom values. The keybed keeps its 64-pixel
   key geometry, right-aligned against the grid; the space left of it is the column margin. The design
   contract was updated in `UI/DESIGN.md` (lane headers are at least as wide as the longest name).
2. **Velocity opens the stack and lanes go under it.** `layoutLaneStack` now pins velocity at the top of
   the lane area and stacks controller lanes downwards in add order, followed by the contract and kit
   test updates. The add affordance ("+ Add lane") sits directly under the velocity row and a new lane
   always appears under velocity.
3. **Lane heights are resizable by a real handle.** Every gutter above a lane is its own component
   spanning the whole editor width (header column included), with an up/down cursor and a divider line;
   dragging rewrites the stored height live and commits it to the part on release.
4. **Controller points are selectable musical objects.** With the Select tool a click selects one point,
   Shift/Cmd-click extends, and a marquee selects many; the shared commands then act on that selection:
   Delete, Copy, Paste (landing the block on the playhead, opening the controller's lane when the part
   has none) and Duplicate (shifted past the selection). Delete, copy, paste and duplicate are one
   Tracktion transaction each, like a note gesture, and the pasted points become the selection.
   `command::copy`, `paste`, `deleteSelection`, `duplicate` and `selectAll` follow the focus, keeping
   their part/track behaviour outside the piano roll and, without a lane selection, their note behaviour
   inside it.

Known limitation, recorded: an overfull lane stack reports overflow through the kit but the editor does
not scroll it yet; lanes beyond the editor height are clipped.

## Revision 2 (2026-10-27, composer feedback on the running editor)

1. **The keybed stays at the left edge.** The whole left column (120 px) is the keybed's column and the
   keybed is painted across it from x = 0, so widening the header column never pushes the piano inwards;
   the note grid still begins at the column edge.
2. **A lane is resized from its header**, not from the lane surface: press and drag a lane header
   vertically. Dragging **up makes the lane taller** and down makes it shorter (the direction was
   inverted), the header shows an up/down cursor, a click without a 4 px drag still focuses/collapses,
   and the height is committed to the part on release.
3. **Selected points move.** With the Select tool a press on a point selects it and arms a drag: the
   whole selection moves in time (snapped to the grid, Alt for free placement) and value (clamped to the
   controller range and the part), and the moved points stay selected after the transaction.
4. **Paste overwrites.** Pasting a copied block removes every existing point inside the pasted time span
   and writes the copied points there, instead of merging into the old automation; points outside the
   span are untouched, and the pasted points become the selection.
5. **The add affordance is visible again**: its hit rectangle was computed only while painting, so it was
   empty before the first repaint; it is now a pure function used by both painting and hit-testing and
   sits directly under the velocity label.

## Revision 3 (2026-10-27, composer feedback on borders and stack ends)

1. **Resize is the header's bottom border**, like a track header in the sequencer: a 3-pixel band at the
   bottom of a header (and of the velocity row) starts the resize, the boundary follows the pointer, the
   cursor changes only over that border, and a click elsewhere in the header keeps focusing/collapsing.
2. **Velocity is resizable too.** Its height is part of the same per-part lane view state, clamped to
   40–240 pixels, stored under the part's `LANES` tree and reopened with the document.
3. **The add affordance is the last strip of the stack**, always after the last lane, instead of sitting
   under the velocity label.

## Revision 4 (2026-10-27, composer feedback on borders, preview, naming)

1. **Resize is the header's top border.** The grab band is the gutter above a lane plus its first 3 pixels;
   the boundary follows the pointer, so dragging up grows the lane and dragging down shrinks it. Velocity
   keeps its top border at the stack edge.
2. **Collapsed lanes show a preview** of their curve in the strip instead of an empty rectangle.
3. **Every header states the controller number**: "Modulation CC1", "Brightness CC74", "Pitch Bend",
   "Channel Pressure".
4. **Lanes can be renamed** from a double-click on the name or from the lane context menu, with the same
   inline editor behaviour as track renaming: Enter commits, Escape cancels, Tab/Shift-Tab renames the
   next/previous lane. The name is per-part view state (`LANES/LANE/name`), trimmed, control characters
   rejected, 48 characters maximum, empty returning to the controller name. Command
   `renameControllerLane` added to the registry with its Actions entry and search.
5. **Only the chevron collapses**; clicking the name focuses the lane.

## Validation

- Build: `cmake --build build-tracktion-matched` clean; kit 1/1; app 4/4 (`MidiEditing`,
  `ProjectSession`, `Transport`, `TracktionFeasibility`).
- Model (`Tests/ControllerLaneChecks.h`): unsupported types and out-of-range heights rejected before
  mutation; duplicate lane addition idempotent; lane membership, height and collapse stored without an
  undo step; points round-trip for a 7-bit controller and for 14-bit pitch bend; invalid batches
  (outside the part, out of range, shared beat) leave the lane untouched; one undo step per batch with
  redo; simplify reduces a dense ride while keeping the endpoints and every kept point within tolerance,
  and is a no-op on an already simple lane; the following part reports the pedal inherited from the
  earlier part while owning no pedal data; lane state and data survive save and reopen with a clean
  history.
- Layout and commands (`Tests/CommandChecks.h`, `Tests/ChromeAndToolsChecks.h`): 87 registered actions,
  the four lane actions registered with no stolen keystroke, discoverable in search, disabled without a
  lane and enabled with one, the roll exposes the focused lane, velocity stays pinned at the bottom, the
  lane sits on the velocity gutter with its stored height, and the note area gives the lane stack its
  space.
- Points in the editor (`Tests/ControllerLaneChecks.h`, `checkControllerPointEditing`): a simulated
  Select-tool click on a point selects it, copy puts it on the clipboard, paste lands it on the playhead
  and selects it, select-all plus delete removes every point as one undo step, and duplicate adds a
  shifted copy.
- Kit (`ctest --test-dir build-style-kit`): `layoutLaneStack` keeps velocity at the top, stacks lanes
  below it without overlap, exposes the gutter above each lane, clamps heights and reports overflow.
- Point gestures (`checkControllerPointEditing`): clicking a point selects it, dragging it moves the
  point in time and value while keeping the selection, pasting over an existing point overwrites it
  instead of adding one, dragging a lane header upwards increases its stored height, and the add
  affordance below velocity fires the host callback.
- Velocity lane state: the stored height round-trips, is clamped to the design range and reopens with the
  document; the header border drag moves the stored lane and velocity heights, and the add click at the
  last strip requests a lane.
- Header behaviour: dragging the top border up grows and down shrinks the stored lane and velocity
  heights, a name click does not collapse, the chevron does, a collapsed lane still paints its curve, and
  the inline editor commits a typed name (Enter) while the command opens it.
- Not automated: pointer gestures in the running app, listening, accessibility, Windows, Release.

## Follow-up (2026-10-28, composer feedback: no way to delete a lane)

Reported: "se faccio tasto destro sulla lane non compare nessun menu contestuale per eliminarla".

Two defects against the contract above, both in the header the composer actually aims at:

1. The header **hit-tested a close target it never painted**: `PianoRoll` removed the lane from
   `layoutLaneHeader(header, true).remove`, while the kit painted the header with `removable = false`,
   so no affordance was visible and the only removal path was an invisible click zone (or the curve's
   context menu, to the right of the keybed column).
2. `LaneHeaders::mouseDown` returned early on `e.mods.isPopupMenu()`, so right-clicking the lane name,
   its values or its collapsed strip opened nothing, while the same menu existed over the curve.

Fix:

- Kit: `paintLaneHeader` takes `bool removable` and paints the close glyph (`Icon::close`) on the
  `layoutLaneHeader` remove rect; one layout call feeds both painting and hit-testing, and the name plus
  the top/bottom values are trimmed so they never sit under the target. The gallery passes `false` for
  the velocity header and `true` for controller lanes.
- App: the lane header passes `true`, and a right-click on a lane header focuses that lane and opens the
  same lane context menu as the curve (velocity, the resize border and the add strip stay inert). The
  menu is still a projection of the command registry, so *Remove controller lane* is one entry with its
  live shortcut, and removal keeps the controller data in the part (decision 1).

Evidence: `cmake --build build-tracktion-matched` clean; `ctest --test-dir build-style-kit` 1/1
(painting check: a removable header differs from a view-only one inside the remove rect);
`ctest --test-dir build-tracktion-matched` 4/4, including new checks that right-clicking a lane header
opens the lane menu for that lane, that right-clicking the curve opens the same menu, that clicking the
painted close target removes the lane, that its points survive the removal, and that reopening returns
it to the stack. Not automated: the pointer gestures in the running app, listening, accessibility,
Windows and Release.

## Evidence boundaries

Build/tests, GUI gestures, listening, hardware and release remain separate claims.

### Implementation (2026-11-08)

- `Source/CurveSegment.h` — the one bent-segment evaluator (Tracktion's bounded quadratic via `tracktion_Bezier.h`): segment, value, handle middle and the bounded integer stepping used for playback. `AutomationLane.cpp` now evaluates and places its handles through it, so automation and controller lanes share one curve model.
- `Source/ControllerCurve.h` — `Point::curve` (bend of the segment to the next point), `isContinuous` (editable and not a switch), `segment`, `bendable`, `valueAt`, `forEachRampValue` (1/128-beat sampling, one event per changed integer, strictly between the end values). The header no longer includes the kit, so it also builds inside Tracktion's generated TUs.
- `Source/ControllerRamps.h` — the bend is the `composerCurve` property of Tracktion's own `CONTROL` tree (saved, copied, split, undone with the point; absent means straight). `withRamps` adds the ramp values to the sequence Tracktion builds, in the same window and time mapping as `MidiList::createDefaultPlaybackMidiSequence`; a looped clip's repetitions are never joined. `EditorBehaviour::createPlaybackMidiSequence` is the single integration point: native clip playback (beats and seconds), the Articulation Split/Advance clip feed and MIDI export all build through it. Ramp values are never written back as points.
- `Source/MidiChaseState.h` — the D31 snapshot also holds the ramp values, so a locate inside an earlier part's ramp (or the current part's pressure) resumes on the curve. Message thread only; the audio-thread resolver is unchanged.
- `ProjectSession` — `controllerPoints`/`setControllerPoints` read and write the bend (finite, clamped to ±0.5, zero on switches and on the last point) in the existing single transaction; an identical batch is still no step. Simplify decimates only the straight runs between bends.
- Kit — `ControllerPoint::controlBeat/controlValue`, `ControllerBendHandle`, `controllerLanePosition`, and a lane painter that draws quadratic segments, hollow handles (automation's look) and segments crossing the view with both ends outside it.
- Piano roll — Select presses a handle to focus its segment and drags it vertically to bend (all selected segments together), committed on release as "Bend controller curve". Commands `Edit controller curvature…` (labelled Curvature % dialog, -100…100, positive bows upward, Cancel changes nothing) and `Reset controller curvature`, category Piano Roll, no default keystroke, enabled only with a focused or selected bendable segment, also in the lane context menu (a right-click on a handle focuses that segment). Command count 351.
- Existing D63 Advance behaviour applies to the directed phrase as a whole, so its controller ramp moves with the Advance like its authored controllers already did.

Evidence (automated, 2026-11-08): `cmake --build build-tracktion-matched` clean; `ctest --test-dir build-style-kit` 1/1 (bent segment, handle ring at `controllerLanePosition`, crossing segment); `ctest --test-dir build-tracktion-matched` 9/9, including: the real track graph stepped at 64 and 256-sample blocks plays CC1 0→127 through every intermediate value in order with an identical stream, halfway at the middle, a falling 14-bit bend, CC64 held, a locate mid-ramp resuming on its value, a bent segment playing the value its curve paints; a hosted receiver behind an Articulation Split with Advance receiving more than 100 distinct CC1 values; the playback sequence passing each CC1 value once while switches, flat segments, CC 6 and program changes stay discrete; looped repetitions ramping without joining; chase resuming a pressure ramp; MIDI export writing the played curve; bend persistence through save/reopen without densified points, clamping, NaN refusal, undo/redo; Simplify keeping a bent segment; handle press focusing, handle drag bending (one undo step, ends unchanged), typed/refused/reset curvature, no handle on a switch lane; a probe build without the hook failed the render check. A real-component snapshot of the roll (bent CC1 with its focused handle above a CC64 step lane) was compared with the written proposal. User acceptance (2026-11-09): native gestures, dialog and listening confirmed by the user. Not verified: MIDI hardware timing, accessibility, Release and Windows.

### Fix (2026-12-30): Select all skipped the notes

Reported by the composer: in some parts Cmd+A did not select the notes. Any part with a controller lane sent the command
to the lane, focused or not, and a lane once pressed kept the edit keys after a press on the notes. `CommandChecks`
covers the open, focused and other-part cases; the press on the notes is not covered by a check. Local CTest 122/122
(`needs-*` labels not run). Not driven by hand.
