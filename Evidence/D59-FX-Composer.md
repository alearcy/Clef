# D59 — FX composer and macro racks · evidence

[Specification](../Specs/D59-FX-Composer.md)

## Implementation

D59.1:
- `Source/RackNodes.h`: Gain, M/S Encode, M/S Decode, Crossover (JUCE `LinkwitzRileyFilter`, each lower
  band through the higher splits' allpasses), Mix; created by `EditorBehaviour::createCustomPlugin`.
  Parameters are `AutomatableParameter`s (ready for D59.2 macros); channel names come in L/R pairs.
- `ProjectSession` (`Source/ProjectSessionRacks.cpp`): `racks`, `rack`, `addRack`, `rackAtSlot`,
  `renameRack`, `addRackNode`, `addRackPlugin`, `removeRackNodes`, `moveRackNode`, `canConnectRack`,
  `connectRack`, `disconnectRack`, `setRackNodesBypassed`, `showRackNodeEditor`, `rackNodeValue`,
  `setRackNodeValue` (knob drags join `beginChannelGesture`). `effectPlugins` now lists rack
  instances as serial inserts; removing one removes its `RackType`. `racksShown` is the third tab,
  saved with the document as `composerRacksShown`.
- `Source/RackEditor.h/.cpp`: the tab (boxes, graph, node views, cables, pins, node menu); a rebuild
  only on structural change, values synced in place so a dragged control is never destroyed.
- `MainComponent`: `LowerTab`, the FX Racks button, `CommandContext::racks`, the rack slot route,
  four new commands (IDs appended). The insert menu's per-slot IDs had a stride of two against a
  decode of three, so slot actions collided; fixed to three.
- Kit 1.8.0: `colours::midi` (#C08A4E) in `ComposerStyle.h`, `tokens.json`, `design.json`, `DESIGN.md`.

D59.2:
- Model in `ProjectSessionRacks.cpp`: macros are the rack's `MacroParameterList`; Composer settings are extra
  properties on Tracktion's own trees (`composerKind`, `composerPinned`, `composerCC/Channel/Device` on the
  macro; `composerAt0/At100/Curve/Invert` on the assignment; `composerExposed` on a node;
  `composerPinnedMacrosShown` on the track), so save, undo and later presets carry them. A mapping sets the
  target's base to its minimum and the assignment's offset and range to the two ends; curves are Tracktion
  bends (±0.45 exponential/log, −0.3 equal power) and Step narrows the input range to 0.499–0.501. A mapped
  parameter refuses direct edits; unmapping leaves it at the macro's value. `MacroTouch` (parameter
  listener, map mode) and `MacroMidi` (one listener per physical input; CC moves write no undo step).
  New racks get 8 macros.
- UI: `RackEditor` macro strip (`MacroCell`, `MacroStrip`), map-mode states on node controls, plugin
  "Params ▾" knobs, `MappingEditor` callout; `PinnedMacros.h` grid shared by the track header
  (`Arrangement` `Controls`, name row reserves its toggle when tall) and the `Mixer` macro column (strip x
  positions now include columns: bars, drop marker and cables follow them). Eight commands appended (IDs
  after `rackAddNode`).
- Round 1: the lane is an `Arrangement` row with `laneOf` set and `track` -1, so part, note and track
  gestures never land on it; its `PinnedMacroGrid` is positioned like the header controls; compact headers
  give the chip 30 px of the name. The mixer strip's toggle is an extra insert row on strips with pinned
  macros (the bank's insert count keeps sends aligned).
- Round 2: `selectMacro` re-arms map mode. `macroValueRevision()` is bumped by every value change;
  `RackEditor` and `PinnedMacroGrid` timers sync values in place when it moves (controller moves no
  longer rebuild views). The graph sizes to `Graph::extent()` (nodes plus padding, within the canvas)
  and `origin()` maps canvas to graph coordinates; scroll memory is kept in canvas coordinates. Node
  power is `ProjectSession::nodePower`, stored on the node (`composerPowerMacro`, `composerPowerAt0`,
  `composerPowerAt100`, `composerPowerInvert`) and listed after the parameter rows; `followMacros` sets
  the node's `enabled` (no undo step for controller moves). `syncMacrosFromState()` after undo and redo
  rejoins Tracktion's live macro value with the restored stored one (it lagged before). The mixer's ◆
  replaces the insert row; `columnWidth(track, height)` wraps.
- Limits: a plugin's Params list shows its first 300 parameters. Mapped power follows macro moves made
  through the session, not macro automation (D61 must hook it).

D59.3a:
- `Source/RackMidiNodes.h`: `MidiNode` base (no audio; note-on/off routing table so every note-off follows
  its note-on; plain settings mirrored into atomics from the node's state), `KeySplitNode`,
  `VelocitySplitNode` (both `SplitNode`), hidden `OutletNode` (one per zone; finds its parent on every graph
  build, keeps every parent it saw alive), `VelocityCurveNode`, `MidiFilterNode`, `TransposeNode` (scale masks,
  nearest note, ties down), `ChannelNode`, `MidiMergeNode`; registered through `rackNode::create`.
- Tracktion gives a rack node one MIDI stream, so a split is a parent plus outlets fed by its MIDI;
  `RackPin::via` names the outlet behind a zone pin, and `nodesOf`/`cablesOf`/`connectRack`/`disconnectRack`
  translate. Merge input pins all land on Tracktion pin 0, assigned to cables in connection order.
  Delete, duplicate and the zone count carry the outlets (one undo step).
- Instrument rack: a `RackInstance` tagged `composerInstrument` at the head of the plugin list;
  `instrumentSlot`/`instrumentRackOf` replace the hosted-instrument lookups where any slot content counts
  (audition, record, MIDI route conflict, bypass, latency, name); `effectPlugins` skips it; `racks()` lists it
  first (slot -1, PLUGIN). `addInstrumentRack`, `wrapInstrumentInRack` (same instance moved by
  `RackType::addPlugin`), `addToInstrumentRack` (cabling), the instrument load path adding into the rack.
- D59.1 fix found here: undoing "New rack" asserted in `ValueTree` and redo lost the macros. Tracktion's
  constructors added the rack's window state and pins outside the history and each macro's
  `MODIFIERASSIGNMENTS` from inside another undo action. `createRackType` now builds the whole rack tree and adds
  it in one undoable step. Tracktion's plugin cache can reuse a rack instance after undo and redo with the old
  `RackType` object (sharing the restored tree), so instances are matched and removed by rack-type ID
  (`findInstance`, `removeRack`).
- UI: `MidiSplitDisplay` (keyboard with zones, overlaps and draggable splits; velocity bar with its overlap),
  fields keyed by parameter, setting buttons (toggle or choice menu), CC chips and "+ CC"; the node menu adds
  instruments and a MIDI section in instrument racks; the PLUGIN box's power is the slot bypass.
  Commands `newInstrumentRack`, `wrapInstrumentRack` (IDs appended); the slot menu offers them, and "Open
  instrument rack" goes to the FX Racks tab.
- Limits: bypassing a MIDI node while a note it routed is held releases that note unrouted (cleared by the next
  stop or locate). Debug builds assert in Tracktion's `EditItemCache` when an undone rack is redone (the reused
  instance keeps the old `RackType` alive under the same ID); release behaviour is unaffected.

D59.3b:
- `Source/RackPerformanceNodes.h`: `ArticulationSplitNode` (a `SplitNode`: rows are outlets like zones; the parent
  tags every message it passes with its row in a per-block table the outlets read by message index, -1 for
  messages every row takes), `RangeGuardNode` (instrument presets, fold by octaves), `CcRemapNode` ("1>11 2>21"),
  `ArpeggiatorNode` (grid from `tempo::Sequence::Position`, a free clock at the project tempo while stopped,
  seeded random), `midiPath`/`firstOnPath`/`advancedSplit`/`followAdvance`. D59.3a base: `messageIndex`,
  text settings (`text`/`setText`), `zoneGainAt`/`zoneTakes`.
- Advance: `Source/ClipAdvance.h` (the per-split channel) and `Source/ClipAdvanceNode.h`, a feed the generated
  builder wraps around the track's clip nodes (`cmake/TracktionMidiSafety.cmake`, two new anchors). The feed
  passes clip MIDI unchanged, notes the clip nodes' MPE source IDs, and each block hands the split the events of
  the next 500 ms (from the track's clips exported as Tracktion plays them, seconds base, looped) stamped with
  their reference sample; at a start or jump it adds the notes already sounding, at a loop wrap the note-offs.
  The split schedules clip events at due − advance (never before the block), drops normal-time copies from the
  noted sources, and plays live input at once. The channel belongs to the split, so a graph rebuild while
  playing carries on (the new feed takes the old one's read position).
- Session: `rows` (outlets, undo, free keyswitch for a new row), `rackNodeText`/`setRackNodeText`,
  `rackPlayingArticulation`, `instrumentRange`; `RackNode::listRows`. Piano roll: dashed danger edge on notes
  outside the first Range Guard's range. Editor: the four node views, `RangeDisplay`, `ArpStepGrid`; node menu
  MIDI section gains the four nodes.
- Keyswitch out (2026-11-04): `out<i>` texts (stored apart, absent = follows the trigger), inserted in the
  split's final output pass so live and advanced clip notes share one "last sent" row; the Active readout
  follows triggers at the editor's timer rate.
- Row removal: `ProjectSession::removeArticulationRow` deletes the row's outlet, renumbers later outlets (an
  outlet re-reads its index when its state changes) and writes moved names and triggers out explicitly.
- Limits: removing a row leaves automation and macro mappings on later rows' advances at their old row
  number; a row's keyswitch also reaches an output cabled to a patch without keyswitches (clear its Out);
  trigger and automation share one active articulation, so a clip keyswitch read ahead also switches
  live notes up to 500 ms early; a channel trigger routes its own notes without latching; a trigger CC is eaten
  only at its value; programs read 1–128. An Arpeggiator's grid advance is read when the playback graph is built
  (a macro moving the advance reaches it at the next rebuild).

D59.4:
- `Source/Modulation.h`: the COMPOSERMOD assignment (source = the modulator's itemID, value = amount −1..1,
  `composerCurve`, `composerInvert`) on the target parameter's MODIFIERASSIGNMENTS, so Tracktion sums it with
  its own modifiers and macros, clamps, saves and undoes it; `Output` is the modulator's side. The build-local
  model TU (`cmake/TracktionMidiSafety.cmake`) teaches `AutomatableParameter` the type
  (`Source/ModulationSource.inl`); the playback TU keeps a modulator that feeds nothing processing through a
  silent sink (`Source/ModulatorSinkNode.h`), and feeds a RackInstance's sidechain bus to rack inputs 3-4.
  Attached values now store the parameter's base, not its modulated value, so a modulated or macro-mapped
  control saves what the user set (this also covers D59.2 mapped controls, which stored the macro's value).
- `Source/RackModulatorNodes.h`: `GridClock` (project grid while playing, a clock at the tempo while stopped),
  `LfoNode` (shapes, custom points "x:y:bend;…", sync with triplet and dotted, phase, retrigger), `EnvelopeNode`
  (Follow, AD-AHDSR, audio or MIDI trigger), `PumpNode` (grid, sidechain hit, MIDI note; lookahead delay as its
  latency), and the hidden `MorphNode` that holds snapshots A/B and the morph parameter.
- Session: `modulations`, `canModulate` (loops through mod cables, macro mappings and mapped power),
  `modulate`, `setModulation`, `unmodulate`, `modulationView` (base, live, swing); a deleted modulator takes its
  cables; `rackNodeValue` and `rackParameterNormalised` read a modulated control's base; `snapshots`,
  `storeSnapshot`, `setMorph`, `setMorphPinned`, `followMorphs` (20 Hz, no undo); the pinned morph is the
  macro `morphMacro` in the lane; `rackPluginState` for Rack In's SC sources (D58 calls, a RackInstance now
  counts as sidechain-capable). Racks gain two sidechain inputs, made on first use for older racks.
- UI: `LfoShapeDisplay` (custom points), `EnvelopeDisplay`, `PumpDisplay`; the modulator node views; hollow mod
  pins, dashed mod cables, drops on node controls, the arc and live dot (`paintModulationRing`), the
  arc-end amount drag, `ModulationEditor` callout (double-click a mod cable; round 2: the "~" chip and the target rows);
  the strip's snapshot row; "SC ▾" on Rack In. Four commands appended: Store snapshot A/B, Morph to A/B.
- Differences from board 7, as built: pins stay under the node title, as on every node (the board drew some at
  the bottom), and the mod output's label reads "mod"; the LFO gains T and · beside the synced rate (spec: triplet
  and dotted); the Pump puts Rate and Note on a second row; the snapshot row is one line under the macros
  (Store A, A, fader, B, Store B, Morph %) since a box is 620 px wide; a macro caption too long for its cell
  shows "~" instead of the source name; right-click on the morph pins it.
- Review round 3: fold state is `composerFolded` on the node's plugin state and on the `RackType` state, written with no
  undo manager (`setRackNodesFolded`, `setRackFolded`, like a controller lane's collapse) and read into `RackNode::folded`
  and `Rack::folded`; `dropMacroModulations` runs on open. `RackEditor`: `Spine`, the row of boxes and spines in chain order
  sharing the width (`minimumBoxWidth` 520, then it scrolls), `focusRack` swaps; `NodeView::showFolded` hides every child
  but power, ▸ and the `ModChip`, sizes the node to `foldedWidth`/`foldedHeight` at the same top left and moves its pins to
  14 px steps; the graph opens a folded node while a mod pin is held over it (`peeked`). `stepKnob` and `feelKnob` drive
  settings from a knob (one gesture per drag). `MainComponent::racksHeight` (0 = tallest) is saved as
  `composerRacksHeight`. Six commands appended.
- Limits: modulation is block-rate (out of scope: audio rate); a macro-mapped and modulated control's base is
  estimated from the live value; the Pump's sidechain detector is fixed (−24 dBFS, re-armed under −36 dBFS);
  the morph follows automation and mod cables at 20 Hz; a duplicated modulator does not copy its cables.

D59.5:
- Session (`ProjectSessionRacks.cpp`): `rackPreset` is the rack type's flushed tree in a `COMPOSERRACK` wrapper with
  `kind` (effect/instrument) written first; `remappedRackTree` gives every ID a new value through Tracktion's
  `EditItemID::remapIDs` and follows the same map in Composer's own references (`composerOutletOf`,
  `composerPowerMacro`, the snapshots' "macroID=value" lists). `loadRackPreset` (`ProjectSession.cpp`, beside
  `addInstrumentRack`) adds the tree with `addRackTypeFrom`, one `RackInstance` at the end of the inserts, in the
  Plugin slot (replacing an instrument or instrument rack only when asked), or in an empty rack's slot (`fill`);
  one transaction. `newRackTree` is split out of `createRackType`; `rackTemplate` builds the four templates from
  it (IDs from 1, remapped on load). `replaceRackNode` and `placeOnEmptyNode` move the old node's cables onto the new
  one where its pins exist (`cablesAt`, `recable`). A missing plugin reports no channels: `describe` gives it a
  stereo pin each way (MIDI in for an instrument) so its cables stay drawn; Tracktion keeps them (it strips only
  pins of a loaded instance) and the rack graph passes the audio through it unchanged. `rackLibraryRoot` (settable
  for checks) and the browser view (`rackBrowserWidth`, `rackBrowserFolded` in the engine's property file).
- Native node `EmptyNode` (`composerRackEmpty`, `RackNodes.h`): stereo in/out and MIDI, a no-op `applyToBuffer`,
  `composerCaption` for its template branch.
- `RackLibrary.h`: folders and `.composerrack` files; listing reads only the first 512 bytes of each file for the kind;
  `/` in a name is kept as macOS stores it (`:`), so the Finder shows the name as typed; Trash via
  `File::moveToTrash`.
- UI: `RackBrowser` (`RackBrowser.h/.cpp`): rows (headings, templates, categories, presets), search, fold to the
  spine, width drag, context menus, inline rename, drag source (`DragAndDropContainer` is the `RackEditor`) and drop
  target for moving a preset to a category. `RackEditor` lays the browser left of its viewport, is the drop target
  for the row (accent bar before New rack), `Graph` for an empty rack (fill); `insertPreset`, `savePreset` /
  `writePreset` (name and category dialog, New category…, Overwrite / Keep both / Cancel), `PluginPicker` in a
  `CallOutBox` for Empty and missing nodes; a plugin node dragged onto an Empty node calls `placeOnEmptyNode`. Box
  header ⋯ menu. Commands appended: FX Racks: Show rack browser, Save rack as preset…, Replace missing plugin… (246).
- Differences from the spec, as built: the acceptance's "passes audio unchanged" holds as a null for M/S EQ; the
  multiband template's Linkwitz-Riley bands sum to an allpass, so its check is the level (within 0.2 dB); the
  parallel template's equal-power Mix at 50 % with two identical branches is +3 dB by design. The rename of a preset
  or a category and a move never overwrite (they report the name taken). A file added in the Finder shows when the
  pointer comes back to the panel.
- Limits: a preset dropped on a detached rack window is not received (the drag lives in the tab); an instrument
  picked in an Empty node of an instrument rack loads synchronously (its pins exist only once it loads).

## Evidence

D59.1 (2026-11-02):
- Automated: `RackChecks` (model, DSP, one Tracktion render: M/S through the rack nulls against dry,
  Side alone cancels to mono) and `RackEditorChecks` (tab, boxes, controls, commands, slot route)
  green inside ProjectSessionTests; CommandChecks counts 223; Transport, PlaybackStartup,
  MidiEditing, TracktionFeasibility and ComposerStyle green. Two stale D60 checks (button label
  "MONITOR FX", glyph inside the button) were updated to the shipped interface.
- Review round 1: RackChecks add bus-named pins and the format, duplication (values and inner
  cables, one undo); RackEditorChecks add the scrolling canvas, duplicate and multi-delete, the
  spectrum and unit fields, detach and the window's racks context. All suites green. The menu
  anchor check compares a pointer position read twice and fails if the mouse moves while it runs.
- Review round 2: RackEditorChecks add the rails on the visible edges (also after a scroll) and a large
  window's graph covering its viewport. All suites green.
- Review round 3: RackEditorChecks add the window's look and feel. All suites green. The live-signal
  animation has no automatic check (needs audio through the device).
- GUI launch: the app starts and stays up. Gestures by hand: verified by the user after round 3
  ("funziona tutto", 2026-11-02).
- Listening: a VST instrument heard through a rack with the live spectrum; the multiband and M/S
  listening passes are not separately recorded. Hardware: not separately recorded.

D59.2 (2026-11-02):
- Automated: `RackChecks::runMacros` (8 macros, count 1–16 with undo, map and follow, ends, Step, invert,
  exponential/logarithmic shape, units text and parsing, no direct edit on a mapped target, one macro per
  parameter, own rack only, kind/rename/default/reset, pin and header toggle, learn then follow by CC and
  channel, save/reopen, unmap keeps the value, fewer macros drop their mappings, map mode by touch,
  exposed parameters); a Tracktion render where a macro on a Gain node sets the level (−40 dB between its
  ends); `RackEditorChecks` (strip cells, macro commands' availability, map mode click routing, mapped
  control locked, pin, header toggle, mixer column open beside the selected strip and closing).
  CommandChecks counts 231. ProjectSession, Transport, PlaybackStartup, MidiEditing and TracktionFeasibility green.
- Round 1: RackEditorChecks add the lane row (shown, hidden and shown by the chip's command) and the
  strip's toggle row with the closed column hidden. All suites green.
- Round 2: RackChecks add power mapping (follow, no direct switch, undo of value and switch, On/Off text,
  invert, unmap) and the value revision; RackEditorChecks add map mode moving between macros, the node
  power taking the click in map mode, the scroll range shrinking after a node goes (rails still on the
  edges) and the short mixer's wrapped column. All suites green.
- After acceptance: RackEditorChecks add the count question (none for empty macros; named losses;
  nothing removed before the answer). All suites green. The user found a crash on "Remove" (the callback destroyed the box that owned it); fixed by keeping the box until the next question. The native dialog is not driven by the tests, so the Remove click is covered by hand only. After the fix the user confirmed Remove and the one-mapping value readout ("funziona, chiudi", 2026-11-02).
- GUI launch: the app starts and stays up. Gestures by hand: the first build reviewed by the user
  (rounds 1 and 2 above); round 2 accepted by the user ("perfetto chiudi", 2026-11-02). Hardware: MIDI learn with a physical controller verified by the user (2026-11-02). Listening: not verified yet.

D59.3a (2026-11-03):
- Automated: `RackMidiChecks` (instrument rack in the slot, first and PLUGIN, one undo step, refused twice;
  MIDI nodes refused in inserts; Key Split outlets hidden, Low/High and Zone pins, zone count with its cables
  and undo, splits as notes; Merge growing and shrinking, loops refused; duplicate and delete with outlets;
  every MIDI node's pins; filter CC list with undo; transpose settings validated; macro on semitones; slot
  removal and undo; save/reopen of zones, cables, settings, lists and mappings. DSP: hard and crossfaded key
  split, note-offs after the split moved, bypassed split, velocity split ends and overlap, curve, filter
  block/pass, transpose and scale lock ties with shared notes, channel listen/send; one Tracktion render where
  a low note through Key Split Low reaches a synth and a high note on the unconnected zone stays silent).
  `RackEditorChecks::runMidi` (the two commands' availability, the tab focus, "open instrument" opening the
  rack, the PLUGIN power, Key Split keyboard, zones button, typed note, filter mode, typed CC chip, Notes
  switch, transpose knob text, tonic and scale, channel choices, every control inside its node). CommandChecks
  counts 233. ProjectSession, Transport, PlaybackStartup, MidiEditing and TracktionFeasibility green.
- GUI launch: the app starts and stays up. Gestures by hand, listening and hardware: not verified yet.
- Not covered automatically: a hosted (VST3/AU) instrument wrapped, loaded into a rack or producing MIDI;
  the tests have no third-party plugin.
- Review round 1: `checkInstrumentRackLive` in TransportTests (headless player, a hosted test instrument, notes
  injected live with the transport stopped): the plain instrument, the same one wrapped in a rack, and one chosen
  for a new rack's slot all sound; the new rack keeps only MIDI In → instrument → Out; a second instrument from
  the node menu reaches Out too, one undo step. All suites green. A physical MIDI input is not driven by the tests.
- Gestures and listening by hand (2026-11-03): the user played an instrument rack live from a MIDI input once the
  track's monitoring was on ("ok funziona ... ora si sente"); the earlier silence was monitoring off, not the rack.

D59.3b (2026-11-04):
- Automated: `RackPerformanceChecks` in ProjectSessionTests: model (refused in inserts; Legato/Staccato pins; rows
  1–16 with undo; CC, program and channel triggers, duplicate and invalid refused; names label pins; advance in ms
  clamped to 500; macro on the active articulation; Violin preset, Custom after typing; range only on the MIDI path;
  CC rows, duplicate source refused, undo; arpeggiator settings; save/reopen of all of it); DSP (default row,
  CC trigger eaten and latched, note-offs across a switch, other CCs to every output, keyswitch eaten, unmatched
  keyswitch-range note passes, automation switch from the next note, held note kept, channel routing, bypass; fold
  up, down and to the limit; CC remap); Arpeggiator with the transport stopped (up on the 1/16 grid at 120 bpm,
  up-down Repeat and Once, zigzag, two octaves, rest, chord strum, bass + chord); two Tracktion renders: a Legato
  note 250 ms early, a note due before its advance at once from the start, a clip keyswitch moving the next note
  to an unconnected Staccato. `RackEditorChecks::runPerformance` (row fields, typed and refused triggers, typed
  advance, + Row, Active, Range Guard fields, CC rows typed and removed, arpeggiator controls and steps, every control
  inside its node). CommandChecks still counts 233 (no new commands). ProjectSession, Transport, PlaybackStartup,
  MidiEditing and TracktionFeasibility green.
- GUI launch: the app starts and stays up.
- Listening (user, 2026-11-04, Kontakt 7 AU, both outputs to one instance): clip notes take the Legato advance,
  live notes do not. The same session found live C0/F0 switched nothing audible (triggers eaten, both outputs
  to one patch) and the Active readout stale: answered by the keyswitch out above.
- Keyswitch out (2026-11-04): DSP checks (the default row's C0 before its first note; a CC trigger sent again
  before the next note; none twice in a row; a channel row sends none; typed Out apart from the trigger; empty
  sends none; channel refused) and a UI check (Out follows the trigger, typed Out). All five suites green.
  Heard with Kontakt (user, 2026-11-04): works. Row removal: model check (outputs, cables, values and active
  row move up, one undo, last row kept) and a UI check (a row's × removes it).
- Fix (user, 2026-11-04): the Arpeggiator went silent after a slower rate while playing (it kept the last step
  by number; now by beat, as is the note retrigger). Regression check: 1/16 → 1/4 with notes held plays the next
  quarter steps.
- Labels (user, 2026-11-04): every MIDI node value now names itself (menu prefixes, field captions, knob captions
  clear of the step grid, Range Guard's High back inside the node, no truncated caption); checked on PNG snapshots of
  every MIDI node (`COMPOSER_NODE_SNAPSHOTS=<folder>` with ProjectSessionTests writes them).
- Board controls (user, 2026-11-04): the Arpeggiator now uses the board's segments (mode, order, ends), T and ·
  toggles beside the rate, Oct − n +, Retrig beside the knobs; Range Guard on one row ("Violin ▾ Low … High …").
  UI check: segments light the value, a segment picks the order, T toggles triplet on and off, + adds an octave.
- Not covered automatically: live MIDI while the transport plays through an advanced split, the Arpeggiator with
  the transport running, hosted (VST3/AU) libraries.

D59.4 (2026-11-04):
- Automated: `RackModulationChecks` in ProjectSessionTests: model (Rack In's SC pin, the nodes' pins, cables
  listed, amount/curve/invert, one undo step each, clamp, self, power and non-modulator refused, loops through
  cables refused, (round 2) a macro refused as a target, a deleted modulator takes its cables in
  and out with undo, points and lookahead settings, save and reopen); engine (base + 25 % of the range, bypass
  adds nothing, two sources add and clamp, curves and invert, a modulated control stores its base); DSP (free
  and synced LFO, depth, note retrigger, custom shape and bend, Follow at depth, ADSR from MIDI, audio
  threshold, MIDI/sidechain/grid Pump with release and chosen note); snapshots (Store A/B with undo, knobs
  between and toggles at half way, a hand move kept until the morph moves, no macro maps the morph, (round 2) the
  morph refused as a mod target, pinned morph in the lane, save and reopen). `RackEditorChecks::runModulation`
  (controls per node, inside and not overlapping; Hz shows the free rate; segments set shape and mode; AHDSR
  lights Hold; lookahead typed; a mod cable dragged onto Pan and onto macro 1; the arc's end sets the amount,
  one undo step; the callout opens; Delete removes a selected mod cable; the snapshot row and the Morph
  commands). CommandChecks counts 237. ProjectSession, Transport, PlaybackStartup, MidiEditing and
  TracktionFeasibility green. Node PNGs (`COMPOSER_NODE_SNAPSHOTS`) checked against board 7.
- Found and fixed on the way: a drop over the macro strip could land on a node scrolled under it; open mapping
  callouts outlived their editor (crash on close).
- GUI launch: the app starts and stays up. Gestures by hand, listening and hardware: not yet.
- Not covered automatically: the rack sidechain heard through playback (the graph change is not rendered by a
  test), Envelope Follow on real material, the Pump against a real kick, plugin parameters as targets.
- Review round 1 (user, 2026-11-04): node knobs take the darker `panel` body (kit: a knob's fill colour is
  honoured, `field` by default); the LFO's free rate and the Envelope's threshold are knobs as well as typed
  fields; the Articulation Split's column captions have 4 px more air above the rows; the Arpeggiator's Strum
  is off in Notes mode (it spreads a stroke's notes); a detached rack window follows edits while the FX Racks
  tab is hidden; an SC cable connects on racks made before D59.4 (their sidechain inputs were missing), Rack
  In's SC is grey until a source is linked, and an SC cable made without one opens the sources menu.
  Proposals for reaching the modulation editor and for macro/morph modulation: board 8 of the canvas, awaiting
  the user. ProjectSession green; UI checks for the two new knobs.
- Review round 2 (user, 2026-11-04; board 8): macros and the morph take no mod cables (choice B for points 7
  and 8; the dot on a modulated macro stood still because an unmapped macro is never recalculated, and the
  morph fader took no drops). The modulation callout is reached from a "~" chip on every modulated control (on
  the knob's bottom, in the gap of its sweep, or at a fader's right end) and from each modulator's target rows
  (amount dragged or typed, ▸ for the callout, ✕ to remove), as well as by double-clicking the cable (choice
  A + B). A modulator's knob has one readout: the value line under it, typed into on double-click, with no
  popup and no second field (the LFO's Hz field and the Envelope's threshold field are gone). Linking a
  sidechain source now rebuilds the graph, so Rack In's SC pin and its cables turn lavender. ProjectSession,
  Transport, PlaybackStartup, MidiEditing and TracktionFeasibility green.
- Review round 3 (2026-11-05): `RackModulationChecks::runFolding` (a new insert rack folded by default, node and rack
  folds independent, folding is no undo step, an old macro modulation dropped on reopen while the node's stays, folds
  survive a reopen) and `RackEditorChecks::runFolding` (the tab opens at the tallest height and keeps its own height
  apart from the mixer's; the new rack open with the others as spines in chain order, New rack in view; a click swaps
  a spine in, Shift-click opens it beside; Fold or unfold rack, Focus next and previous; a folded node is one 24 px line
  in its place with its pins on the edges and the ~ chip; ▸ unfolds; Fold all; a mod pin held over a folded node opens
  it and the drop lands on Pan, the node folding again). Board 9 checks: the LFO's one Rate knob (typed "1/8 T"), Hz
  showing the free knob, Retrig and Snap menus; the Pump's Rate and Note swapping, Lookahead typed into its knob; the
  Arpeggiator's menus, Rate knob ordered by length and one undo step, Order dimmed outside Notes. CommandChecks counts
  243. All five suites green. Node and tab PNGs (`COMPOSER_NODE_SNAPSHOTS`, now also `FxRacksTab.png`) checked against
  boards 9 and 12. Found on the way: a plugin node's Params button and knobs were only laid out when it had a "~" chip;
  mode dimming (Strum) waited for the first value change after a rebuild. GUI launch: the app starts and stays up.
  Gestures by hand, listening and hardware: not yet.
- A dimmed control (one that does not apply in its node's mode: Strum outside the chord modes, Hold outside
  AHDSR, the Pump's rate off the grid) takes no mod cable and shows no drop edge; a cable made earlier stays.
  UI check: a drop on Hold in ADSR makes nothing.
- Review round 3 (user, 2026-11-04; boards 9–12 of the canvas, board 12 chosen): the FX Racks tab is redesigned,
  superseding the interview's one box per rack in a horizontally scrolling row (built 2026-11-05). The tab keeps its own
  panel height, opens at the tallest the window allows (window minus 394 px), still drags, and saves the height
  with the project. The focused rack fills the tab's width; the track's other racks fold to 32 px spines in
  chain order (power, name, slot), "+ New rack" stays at the end of the row; a click on a spine, or Focus next /
  previous rack, swaps it in (it opens, the others fold); Shift-click opens it beside the open ones, which share the
  width. A rack with no stored fold state (made before this round, or from the mixer's insert menu) is folded unless it
  is the track's first. Every node folds to one line (power glyph as bypass, name, ▸) with every pin kept on its edge;
  ▾ folds, double-click or ▸ unfolds; folded nodes keep their place. A modulated folded node shows "~" on its
  header and its mod cables end there; holding a dragged mod pin over it unfolds it until the drop. Fold state
  is per node and per rack (a folded rack is its spine), saved with the rack and its preset, the same in the
  tab and the detached window, and is not an undo step. Rejected: board 10's options A–C (tiles with a panel,
  zoomable canvas, fold and tidy) and board 11's header chips. Commands (registry, assignable keys): FX Racks:
  Fold or unfold selected nodes, Fold all, Unfold all, Fold or unfold rack, Focus next rack, Focus previous rack (a
  single "Focus rack" had no target from the keyboard). Board 9 proposals 2–5, accepted the same day (the macro strip,
  proposal 1, stays as built): the LFO's shapes are eight glyph segments on one row with Sync | Hz; Rate is one knob,
  stepping in Sync through the note values with their triplet and dotted forms ordered by length (slowest left), in Hz
  continuous; Retrig and Snap are prefixed menus. The Pump's trigger row shows its own setting in place (Grid: Rate,
  MIDI note: Note, Sidechain: nothing) and Lookahead is its fifth knob. The Arpeggiator has two rows (mode segments
  and Latch; Order ▾, Ends ▾, Oct − n +, direction ▾), Rate with the knobs and Retrig ▾ at their end; Order dims outside
  Notes mode. Every knob shows caption then value on two lines; every prefixed menu ends in ▾. The "~" chip is solid
  accent with a dark glyph. Documents saved before review round 2 lose their macro modulations on open. `UI/DESIGN.md`
  updated.

D59.5 review round 1 (2026-11-05): a drag from the browser onto the rack row was refused everywhere except an empty rack's graph (JUCE asks a target's interest with the drag's start point, which lay inside the browser), so an instrument preset such as Strings layer could not be placed; the row now checks the hover point on move and drop, and an instrument preset's bar marks the Plugin slot, before the first rack. Delete rack: in the ⋯ menu, the command "FX Racks: Delete rack" (assignable, no default key) and Delete with nothing selected in the focused rack; no confirmation, one undo step; an instrument rack leaves the Plugin slot empty. "Move to Trash" stays: it is the macOS Trash, restorable with the Finder's Put Back. Board 13 does not draw the menu's contents. Evidence: ProjectSession checks drive the row's interest with a browser start point, a template and an instrument template dropped on the row, Delete and Delete rack with undo; all five suites pass; the app launches and stays up. Not checked by hand: the drag gestures and the menu.

D59.5 (2026-11-05):
- Automatic: `RackPresetChecks` (in ProjectSessionTests): library (categories as folders, save, Keep both name,
  Overwrite in place, move and rename never overwriting, `/` kept); preset round trip through a file onto another
  track (name, slot, node positions with new IDs, cables, fold state, plugin state, macro with pin and mapping,
  mod cable, snapshot A), loading twice, one undo step and redo; New rack filled by a template in its slot, refused on
  a rack with nodes, undo; templates (Crossover and captioned Empty nodes, cables, kinds); Empty replaced by a plugin
  and a plugin node dropped on an Empty, both keeping place and cables, one undo each; instrument preset in a free and
  an occupied Plugin slot (refused unasked, replaced when asked, undo restores); missing plugin keeps a pin each way
  and its cables, Replace keeps place and cables and drops the state; save and reopen keep Empty nodes and captions.
  Render: M/S EQ with Empty nodes nulls below −90 dB, multiband keeps the level within 0.2 dB, parallel is +3.01 dB
  ± 0.1, a preset whose plugin is missing nulls against dry. UI: browser at 248 px with four templates; Show rack
  browser folds to 32 px and back (stored per user); insert from the list focuses the new rack; New rack then a
  template filling it; an instrument template on a taken slot asks, Cancel leaves it; Save rack as preset dialog,
  New category…, the taken name's Overwrite / Keep both / Cancel and Keep both writing "M/S EQ 2"; search lists flat;
  inline rename; the picker opens on an Empty node; Replace missing plugin… disabled without a missing node. Command
  count 246. `RackChecks`' fold UI check now measures the row against its viewport. All five suites green
  (`ctest`). `RackBrowser.png` (`COMPOSER_NODE_SNAPSHOTS`) checked against board 13.
- GUI launch: the app starts and stays up. Gestures by hand (drag from the list, Finder reveal, Trash), listening and
  hardware: not yet.
- 2026-12-09: rack undo/redo — Tracktion EditItem patch (a rebuilt item keeps its ID; the older object no longer erases
  it) and `RackUndoPlayback` (`TransportTests --rack-undo`). CI run 48274474087 green on f849ddc (branch
  `d59-rack-undo`).

2026-12-23 — automated morph in offline renders (audit of the engine). `followMorphs()` reads the morph at the
transport's position, which does not move in an offline render: a morph automated from A to B over 4 s rendered at A
throughout. `MorphRender` gives the macros the curve the morph describes while a render, bounce or freeze runs, then
takes it back. `TransportTests --offline-effects`: knob, toggle and node power, the whole project, a range past the
switch and a freeze, levels within 0.3 dB; racks, macros and undo history unchanged afterwards. Listening: not checked.
