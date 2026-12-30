# D61 — Automation lanes: "Automation: add {parameter}"

Status: specified 2026-11-05 (composer interview). Mockup: board 15 of the [FX Composer canvas](https://claude.ai/artifact/LyNxXbKmBtQNC1qAitpPPk)
("15 · D61"), accepted 2026-11-05 after two comment rounds.

## Board decisions (2026-11-05)

- Lanes are recessed under their track: header `automationHeader` (#0F181A, #070D0F since D61.2 review), band `automationLane`
  #0C1416 (new kit roles), track-colour stripe kept, header indented one step.
- Each lane opens with a 4 px `panel` resize gutter (the roll's `laneGutterHeight`), the drag handle.
- Under a track's last lane, "+ Lane" sits in a 28 px gap on the arrangement background (no lane
  surface, stripe or band), a `field` button opening the picker; the new lane lands last. On a track
  without lanes the "A" chip opens the picker directly.
- Lane header: name ▾ (picker), R, ✕ on the first row; Region | Track segments and the value at the
  playhead in its units on the second (one row for a 40 px lane). R off dims the curve to `disabled`.
- Region lane: parts as a faint track-colour band; outside parts a darker band with the Track curve
  as a dashed `disabled` guide. Bend handle: hollow circle mid-segment. Selected point: oxblood fill.
- Shape preview: dashed `accent` curve with its readout ("Sine · 6 × 1/2 · ±27 %").
- Transport: "Read" chip after Loop/Punch/Click, `peacock` fill when on.
Builds on [D28](D28-MIDI-Controller-Lanes.md) (lane editing), [D59.2](D59-FX-Composer.md#d592--macros-and-pinning)
(macros), [D92](D92-Scissors.md) (tool row). Record modes are D62.

## Decisions (composer, 2026-11-05)

1. **Automatable**: volume, pan, width, mute of every channel (tracks, FX, buses, master); send levels;
   every VST3/AU parameter, including plugins inside racks; macros and native rack-node controls.
2. **Entry points**: the control's context menu ("Automation: add Volume", in mixer, inspector, rack
   and node); "Automation: add last touched parameter" (also a parameter moved in a plugin window);
   a searchable picker in the lane header; Commands search.
3. **One lane per parameter**, stacked under its owner track, in the order added, resizable like
   tracks. An **"A n"** chip left of the M/S block (beside "◆N"; n = parameters with a curve) shows or
   hides every lane of the track, lit while open. Macros get ordinary lanes; the D59.2 macro lane band
   stays empty.
4. **Region | Track per lane** (Logic model). A new lane is Track. Track points live on the
   parameter's curve and ignore parts. Region points live in the part and move, copy and delete with
   it. Inside a part with Region points on that parameter, Region wins; elsewhere Track plays.
   Drawing in Region mode outside every part is refused with a status message.
5. **Region lanes in the piano roll** too: the roll adds automation lanes of the shown part beside
   the CC lanes, same editing.
6. **Editing as D28** (Select, Draw, Paint, Erase, Scissors keep their meaning; Alt bypasses snap),
   plus: a **bend** dragged on each segment; **drag a segment** vertically to move both ends; marquee
   selection with cut/copy/paste/duplicate, also between lanes of the same parameter kind;
   **double-click a point** to type value (parameter units) and position; an arrangement **range
   selection** covers the points of every open lane in it. A gesture is one undo step.
7. **Shape tool**: sixth tool, both surfaces, default key **S** (each surface's own context), active
   only on automation lanes. A menu beside the tool chooses Line, Ramp, Sine, Triangle, Square, Saw.
   Drag start→end = length, vertical = amplitude, period = grid; release commits one undo step.
8. **Discrete parameters** (mute, toggles, bypass, stepped plugin parameters) draw as steps like CC
   64–69: no intermediate values, no bend; shapes are quantised to steps.
9. **Read**: an R toggle per lane (off: the curve is ignored and the control stays where it is put)
   and a global "Automation read" chip in the transport bar. While a control is held its gesture wins;
   on release the curve takes over. No writing in D61.
10. **Removing a lane hides it**; the curve keeps playing. "Delete automation" is a separate command.
    Removing a plugin or node removes its curves in the same undo step.
11. **Reset lane** (follow-up, 2026-11-05): removes the curve and returns the parameter to its default
    (0 dB, centre, 100 %, off, the plugin's own default) in one undo step; the lane stays open. From the
    command and the lane's context menu (band or header), beside Delete automation, Lane read and Hide lane.
12. **Review round 1** (2026-11-05): the 4 px gutter crosses the header column too, so lane headers are
    separated like their bands; each lane's curve and points take a colour of their own through the shared
    colour picker (Reset colour follows the track; the header keeps the track's stripe), one undo step;
    lane heights work exactly like track heights: the same range (24–320 px), the five presets (Micro,
    Mini, Normal, Big, Jumbo) in the lane menu's Height submenu, and the track height commands (presets,
    Increase, Decrease) act on the lane pressed last; the seam drag stays. A hidden lane keeps its height
    and colour and comes back last.

## Phases

- **D61.1 — Track lanes**: session API, width and mute made automatable, lanes in the arrangement
  (rows, A chip, + Lane, picker, header, Track mode), editing (Draw, Paint, Erase, Select: points,
  bend, segment drag, typed value, Delete), discrete steps, R and global Read, control context menus,
  last touched, delete automation, schema 3.
- **D61.2 — Region**: Region | Track, clip curves, parts carry their points, refusal outside parts,
  Region lanes in the piano roll.
- **D61.3 — Shape and clipboard**: Shape tool and menu, marquee, cut/copy/paste/duplicate, range
  across lanes, per-parameter entries in Commands search. Done 2026-11-05.

## Model

- Track curves: `AutomatableParameter::getCurve()`; Region curves: `Clip::getAutomationCurveList()`
  with `CurveModifierType::absolute` (Tracktion's own clip curves, which override the base value inside
  the clip range). Bend = the native per-point `curve`; per-lane R = `AutomationCurve::bypass`;
  global read = `AutomationRecordManager::setReadingAutomation`. No second model.
- Lane view state (open lanes, order, heights, Region/Track, R) is saved with the track and marks the
  document modified without an undo step, as track heights do. This task opens the one `.composer`
  schema bump shared by D61–D66, D76, D54.

## Commands

Registry, Actions list, Commands search, user-assignable keystroke, live bindings in menus and
tooltips; no defaults except the Shape tool. Automation: add parameter… (opens the picker on the
selected track; Commands search also lists "Automation: add {owner › parameter}" for that track as
results of this command), Automation: add last touched parameter, Show/hide automation lanes, Hide
lane, Delete automation, Reset lane, Lane colour…, Reset lane colour, Lane Region/Track, Lane read, Automation read (global), Arrangement: Shape
tool, Piano Roll: Shape tool, Shape: Line/Ramp/Sine/Triangle/Square/Saw.

## Acceptance

Automatic: add a lane from each entry point; Track and Region playback (Region wins inside its part,
Track outside); part move/copy/delete carries Region points only; out-of-part Region draw refused;
bend, segment drag, typed value, copy/paste, range across lanes, each shape, discrete steps; R and
global read; hide keeps playback, delete removes, plugin removal undoes with its curves; save/reopen
keeps curves and lane state. GUI gestures, listening and hardware recorded separately.

## D61.1 — Track lanes

Implemented 2026-11-05 (`Source/ProjectSessionAutomation.cpp`, `AutomationLane.*`, `AutomationControls.*`,
`AutomationMenu.h`, `ChannelMutePlugin.h`; width made automatable in `StereoWidthPlugin.h`).

- Keys: `channel/volume|pan|width|mute`, otherwise `<owner EditItemID>/<paramID>` (sends, inserts and the
  instrument, rack macros and nodes; D58 sidechain feeds excluded). Width and Mute stages are created with
  their first lane; Mute is a post-fader stage (5 ms ramp), distinct from the M button.
- Lane view state: `COMPOSERAUTOLANES` child of the track (key, height, hidden, colour) and
  `composerAutomationShown`. Height and hide are view state; the colour is an undo step.
  Global read lives in Tracktion's transport state (saved with the document). Schema 3; 1 and 2 still open.
- Header chip "A n" in every header with room (hidden on a master row in a narrow column; the commands and
  the "+ Lane" gap still reach the picker). The transport's READ is a text button sized like TAP (44 × 24)
  after Click, `peacock` while on (review 2026-11-05: the first build's glyph read poorly).
- Read hold: while a hand moves an automated parameter its curve is bypassed (no undo step, released before
  a save), until the channel gesture ends, or 300 ms after the last move for a plugin window.
- Right click on the inspector's and mixer's fader, pan, width and send levels, on rack node controls, in
  the macro menu and (review 2026-11-05) on a pinned macro in the track's macro row and in the mixer's
  macro column (control, name or value): add/show the lane, add last touched, delete the curve.
- Bend limited to Tracktion's quadratic range (±0.5), so the lane draws exactly what plays.
- Reset lane: the curve is cleared, then the parameter's base set to its default through an undoable
  parameter action (`ParameterAction.h`, shared with width), one transaction. A right click on the band or
  the header (the name and ✕ included) opens the lane menu.

Evidence:
- Automatic: `Tests/AutomationChecks.h` — model (targets and order, curve round trip in beats and normalised
  values with bend, one undo step, invalid points refused, dB/percent/on-off text both ways, mute stage and
  held steps, R undoable and refused without a curve, global read, hide keeps the curve, height clamp, show
  automated, last touched, reset lane (Volume back to 0 dB, undo restores the curve, redo resets again; pan
  without a curve resets undoably; Mute resets to off), rack macro and node targets, rack removal and undo, save/reopen schema 3 with
  curves, lanes, R, heights, delete automation) and arrangement UI (lane and gap rows, header, Draw snapped
  points, chip "A 1", Select drag and selection kept, one undo step, bend within range following the
  pointer, segment drag, Delete, Erase, Paint stroke and undo, discrete Draw, R and ✕, seam resize, picker
  groups, search and choice). Command count 263; colour undo and hide/reopen keeping colour and height; Jumbo, Decrease and Micro on the focused lane. ProjectSessionTests and CTest 5/5; style kit 1/1.
- Snapshot of the real arrangement (`D61-Lanes.png`, `COMPOSER_NODE_SNAPSHOTS`) compared with board 15:
  recessed header and band, gutter, stripe, flat name ▾, R, ✕, Region | Track, value, "+ Lane" gap, chip.
- GUI: app launched and stayed up; gestures by hand, menus and the picker callout not yet tried.
- Listening: not done (Mute stage, width and read hold untested by ear).
- Limits: the lane draws in normalised space, so a skewed node parameter (a crossover split) bends slightly
  differently from what plays; curves are time-based, so a later tempo change moves points in beats
  (Tracktion's behaviour).

## D61.2 — Region

Implemented 2026-11-05 (`ProjectSessionAutomation.cpp`, `AutomationLane.*`, `Arrangement.cpp`, `PianoRoll.*`,
generated `AutomatableParameter` patch in `cmake/TracktionMidiSafety.cmake`).

- Region points: Tracktion's clip curve modifier, absolute curve, in the part's content beats; the session API is
  part-local (the notes' frame) and refuses points outside the part. Lane mode is the lane's `region` property
  (view state). R, Delete automation and Reset lane cover the Track curve and every part's Region curve of the
  parameter; a new Region curve takes the lane's R; the read hold bypasses Region curves too.
- Global read and bypass gate Region curves through the generated TU (Tracktion's modifier source ignored read).
- Parts carry their points: move and delete are Tracktion's; Duplicate copies them (new modifier IDs); paste
  copies the clip; a split shifts the later pieces with their notes and trims each piece, keeping the value it
  played at the cut; a note-driven start growth and a punched take shift them with the notes. After undo/redo
  every part's curve list is rebuilt, so a restored part's curves play again.
- Arrangement: Region | Track segments and the lane menu's "Region points" switch the mode; Draw/Paint outside
  every part is refused ("Region automation lives in a part — there is no part at bar N on {track}."). Board
  rendering, new kit role `automationOutside` #070D0F; the board's "no part · Track plays" caption was removed
  on review (2026-11-05).
- Review 2026-11-05: the lane header takes the outside band's #070D0F (`automationHeader`), and the gap's
  button is the roll's flat "+ Add lane" text. The roll's controller lanes take the same `automationHeader`
  header and `automationLane` band. Draw on an automation lane (both surfaces) keeps drawing while held, one
  point per grid step crossed with values following the pointer (every 4 px with Alt or Free), as a controller
  lane draws; a click still writes one point and a press on a point still moves it. The lane menu adds
  "Simplify curve" (Automation: simplify curve): drops points within 1 % of the range of the line between the
  kept ones (Douglas-Peucker), keeping ends, bent segments and step changes; Track curve, or every part's
  Region curve in Region mode; one undo step. Command count 266.
- Piano roll: Region lanes of the shown part's track after the controller lanes (velocity stays first, as D28
  has it; the board draws the stack bottom-up), the same Editor and tools, Delete on a selected point; their
  menu and point fields are the arrangement's. Height is the lane's own (clamped to the roll's 40–240), resized
  in the arrangement only.
- Commands: Automation: lane Region/Track; Piano Roll: Automation (region)… (count 265; 266 with Simplify).

Evidence:
- Automatic: `Tests/AutomationChecks.h` `runRegion` — Region wins inside the part and Track outside (Tracktion's
  own evaluation), one undo step, out-of-part point refused, R and global read off ignore Region, move,
  duplicate (independent copy), delete and undo, paste, split values on both pieces, discrete Region steps,
  save/reopen with mode, Delete automation and undo, Reset; UI `runRegion` — header segments, Draw in a part,
  refusal outside, drag stops at the part end, Track mode over a part, roll lane under velocity, Draw and
  Delete in the roll. ProjectSessionTests and CTest 5/5; style kit 1/1.
- Snapshots (`D61-Region.png`, `D61-Region-Roll.png`) compared with board 15: part band, darker outside, dashed
  Track guide, roll header name/REGION/value.
- GUI: app launched and stayed up; gestures by hand not tried.
- Listening: not done.
- Limits: two Tracktion assertions fire during undo/redo of Region edits (assignment restored before its
  modifier, repaired by Tracktion and by the rebuild); a removed plugin's Region curves stay inert in their
  parts (undo brings them back); a split's edge point drops the cut segment's bend.

## D61.3 — Shape and clipboard

Implemented 2026-11-05 (`AutomationLane.*`, `AutomationControls.*`, `Arrangement.*`, `PianoRoll.*`, `Commands.*`,
`MainCommands.cpp`, `ProjectSessionAutomation.cpp`; the kit's `Icon::shape`).

- Shape: sixth tool in both tool rows (S), the "Shape: Sine ▾" menu beside it (the six Shape commands; a choice also
  arms the tool). The press sets the start (snapped) and the centre value, the drag the end and the amplitude (the
  vertical distance, signed: dragging down starts downward); the period is the grid at the press, 1/16 when Free.
  Line runs from the press to the pointer. Saw is a straight rising ramp per period and Ramp the same with
  Tracktion's bend (the board gave the two names, not their difference). Release replaces the points under the
  shape, one undo step ("Shape automation"); a discrete lane gets the shape in steps. Outside automation lanes
  Shape acts as Select; on a Region lane it stays in its part and is refused outside parts.
- Marquee: Select on a lane's empty band drags a range overlay; in the arrangement it covers every lane it crosses
  (each part of a Region lane), in the roll its lane. Shift adds to the selection (Cmd draws, D156). The arrangement has no
  time-range selection, so this marquee is the "range across lanes". A press on a selected point keeps every lane's
  selection; the drag moves that lane's points.
- Clipboard (shared by arrangement and roll, not saved): Copy keeps every selected lane's points in project beats.
  Paste at the playhead puts one copied lane into the focused lane (the lane pressed last) if it is of the same kind
  (continuous or stepped; otherwise refused with a status message), several lanes each into its own; a Region lane
  takes the points that land in its parts. A paste replaces the points under its span and leaves the pasted points
  selected. Duplicate puts the copy right after the selection's last point, one grid step on, as controller points
  do. Cut = copy, then delete. Every multi-lane write is one undo step (`ProjectSession::setAutomationEdits`, all or
  nothing); Delete of a multi-lane selection is one step too.
- New command "Cut selection" (⌘X, the platform's cut; also cuts controller points). Copy, Paste and Duplicate
  route to automation points when a lane holds the selection. Commands search: typing lists "Automation: add
  {owner › parameter}" (or "Automation: show … lane" when open) for the selected channel, as results of Automation:
  add parameter…, up to 50. Command count 275 (282 after review).
- Review 2026-11-05 (the shape was unreadably dense: the project grid defaults to a fixed 1/16 and the arrangement
  had no grid control): the Shape menu adds a Period section — Grid (default, follows the project grid), Bar, 1/2,
  1/4, 1/8, 1/16, and Triplet for a value of its own — seven commands ("Shape period: …"); the button reads
  "Shape: Sine · Grid ▾". The arrangement's tool row shows the project grid after it, the same two boxes as the
  MIDI editor's (`GridControls.h`, shared), so snapping is visible and set from either surface. Board 15 updated
  (version 92). Command count 282.
- Review 2026-11-05, second round: a segment between two selected points is selected too (its bend handle takes the
  selection fill); dragging the handle of a selected segment bends every selected bendable segment alike, one undo
  step. A marquee takes a point it touches (its dot), so a point at beat 0 can be reached. The arrangement's grid
  boxes carry the editor's "Snap" label, and the shape button's tooltip says what the period is; board 15
  version 93.
- Review 2026-11-05, third round: the arrangement drew bar lines only, so a snap change did not show. It now draws
  the project grid as the roll does (`grid` lines, bars in `barLine`); lines closer than 8 px are left undrawn and
  still snap (the roll's limit is 4 px; 1/16 at the default zoom would be a 4.5 px hatch).
- Also fixed: the D61.1 automation target names ("Macro ›", "› Level", node "›") used non-ASCII literals, a JUCE
  assertion on every target listing.

Evidence:
- Automatic: `Tests/AutomationChecks.h` `runShapes` — Sine around the centre ±amplitude per period, Square jumps,
  Line, steps quantised, Ramp bends, values in range, the board's readout, two lanes in one undo step, a failed edit
  changing nothing; UI `runShapeAndClipboard` — the shape menu (six shapes with the board's glyphs, the current one
  ticked), Shape drag draws a sine (one undo step), a marquee across volume and
  pan, Copy and Paste at beat 20 into both lanes (one undo step, pasted points selected), Cut across lanes and undo,
  a one-lane marquee, Duplicate after the selection, a pan clip pasted into the focused volume lane, refusal on Mute,
  Shape (Square) in the roll's Region lane kept in the part, Paste into it; review: the menu's seven period items
  with Grid ticked, a 1/4 period drawing one sine per beat whatever the grid; select-all then one handle bending every saw segment alike (one undo step); model: a period of its own, triplet,
  Bar never triplet. `Tests/CommandChecks.h`: 282 commands; Commands search lists "Automation: add Pan" and
  choosing it opens the lane; the arrangement's grid box sets the project grid and the editor's box follows
  (snapshot `D61-ToolRow.png`). Tool count 6. ProjectSessionTests and
  CTest 5/5; style kit 1/1.
- Snapshot of the real arrangement (`D61-Shape.png`) mid-drag compared with board 15: Shape tool lit beside
  "Shape: Sine ▾", dashed accent preview, end lines, readout.
- GUI: app launched and stayed up; gestures by hand, the shape menu popup and Commands search by hand not tried.
- Listening: not done.
- Limits: with Auto grid at a wide zoom the period is fine (1/16), so a long drag draws many periods; the clipboard
  is per app session.
