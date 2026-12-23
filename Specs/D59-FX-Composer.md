# D59 — FX composer and macro racks

Status: DONE. D59.1 DONE 2026-11-02; D59.2 DONE 2026-11-02; D59.3a DONE 2026-11-03; D59.3b and D59.4 DONE 2026-11-05
(user confirmed the review list, "tutto confermato, chiudi"); D59.5 DONE 2026-11-05.
Interviewed 2026-11-02; mockups accepted the same day
(https://claude.ai/artifact/LyNxXbKmBtQNC1qAitpPPk, boards 1–6 and their comment threads).

## Interview (2026-11-02)

- **Goal**: custom routing inside a track's chain, as in Bitwig Grid, Waveform racks or Studio One
  splitters: split by frequency band or Mid/Side, put plugins on each branch, parallel FX, layer
  several instruments, and drive many parameters from one macro (Ableton racks).
- **Container**: a rack is a plugin in the track chain: an insert, or the instrument ("Plugin")
  slot for an instrument rack. A track may hold several racks; the signal runs through them in
  slot order (Out of one rack feeds In of the next; no cable is drawn between boxes).
- **Editor**: a free graph with cables. Lower panel tab **FX Racks** beside Piano Roll and Mixer; one
  box per rack of the selected track, in chain order, each box holding its own graph and its macro
  strip; a "New rack" box at the end (empty, template, preset).
- **Native nodes**: an accepted exception to "no built-in plugins": routing utilities, MIDI FX,
  the arpeggiator, modulators and the pump. Third-party plugins keep their own editor windows.
- **Macros**: belong to the rack and travel with its preset; 1 to 16 per rack, knob, toggle or
  momentary button; always visible in the box's strip; pinnable to the track header and the mixer.
- **Pinned macros** (comment threads, final): track header: horizontal rows under the name that
  wrap, as many per row as fit (4 at the 160 px minimum header width); one header toggle hides or
  shows all rows; hidden, a compact "N macros ▸" indicator remains. Mixer: a narrow vertical column
  beside the target strip, opened and closed from the strip, open by default on the selected track.
- **Presets**: a rack browser with user-created categories.
- **Colours** (accepted): audio pins and cables `accent`, MIDI `#C08A4E` (new kit role `midi`),
  sidechain `sidechain` lavender, modulation a dashed `capDark` cable with a hollow pin.
- **Envelope**: Follow, AD, ADS, ADSR, AHDSR (hold between attack and decay, standard naming).
- **Crossover**: shows a live FFT of its input with the bands under the split lines (accepted).

## Engine (all phases)

- A rack is a Tracktion `RackType` (in `edit.getRackList()`) with one `RackInstance` in the track's
  plugin list. Connections are Tracktion rack connections; a stereo pin in the UI is two channel
  connections, a MIDI pin is pin 0. Several cables into one input are summed by Tracktion's
  `ConnectedNode`, which also aligns branch latencies with latency nodes, so there is no Sum node.
- Every edit (node, cable, position, macro, mapping, snapshot) is one undo step through the
  Tracktion undo manager and is saved with the project.
- Native nodes are `tracktion::Plugin` subclasses registered with the engine's plugin factory, each
  with a stable `xmlTypeName`, allowed in racks only (`canBeAddedToRack`), never in a plain slot.
- Macros are the rack's `MacroParameterList`; a mapping is a Tracktion modifier assignment
  (offset, range, curve, invert) on the target parameter. Modulators are Tracktion modifiers in the
  rack's `ModifierList` where one exists (LFO, envelope follower), native otherwise.

## Phases

### D59.1 — Racks and graph

- Commands (registry, Commands search, assignable keystroke, context-aware availability):
  "Toggle FX racks" (tab), "FX Racks: New rack on selected track" (appends an insert),
  "FX Racks: Bypass selected nodes", "FX Racks: Add node" (the node menu at the pointer). The shared
  Delete selection removes the selected nodes or cables while focus is inside the tab.
- Tab: kit tabs (`peacock` active). With no selected track it says so; with a track without racks it
  shows only the "New rack" box. Boxes scroll horizontally; box header: power glyph (rack bypass),
  slot label (PLUGIN, INSERT n), editable name, total latency.
- Graph: Rack In (MIDI and audio outputs) and Rack Out (MIDI and audio inputs) are fixed nodes; a new
  rack has no cables (its In and Out are wired by hand). Rack In's sidechain output arrives with the Pump in D59.4.
  Nodes are dragged; a drag from an output pin to a compatible input pin makes a cable; dropping on
  an incompatible pin or a cycle does nothing; a cable is selected by click and deleted with the
  delete command; deleting a node removes its cables. Selection takes the shared accent edge.
  Power glyph bypasses a node (cables dim). Double-click on a plugin node opens its window.
- Node menu (right-click on empty graph or the command): Plugin… (the existing VST3/AU picker),
  Gain, M/S Encode, M/S Decode, Crossover, Mix.
- Native utility nodes:
  - **Gain**: gain (dB fader), pan, width, phase invert L/R.
  - **M/S Encode**: L/R in, Mid and Side out. **M/S Decode**: Mid and Side in, L/R out.
  - **Crossover**: 2–5 bands, Linkwitz-Riley 24 dB/oct, phase-coherent sum (allpass compensated),
    one stereo output pin per band, split frequencies editable.
  - **Mix**: Dry and Wet stereo inputs, one Wet knob, equal-power law; compact box.
- Review round 1 (2026-11-02, user feedback on the first build):
  - Crossover as in the mockup: a live FFT spectrum of its input (moved here from D59.4), bands
    shaded alternately and named, split lines dragged in the display, split frequencies in fields
    with units ("250 Hz", "3.20 kHz"; typing "3.2k" works). Every knob readout carries a unit.
  - Hosted plugins name their pins after their buses (Input, Sidechain…), labels never overlap the
    body, and the plugin's format (VST3 / AU) is a large centred badge.
  - Each graph is a canvas without edges (its first screenful 1800 × 1000; stored positions outside
    0..1 lie beyond it) that scrolls both ways inside its box (wheel, trackpad,
    middle button or Alt drag); In and Out follow the left and right of the nodes between them.
  - Duplicate (context menu and the shared Duplicate selection, ⌘D) copies nodes with their values
    and the cables among them; a marquee on empty canvas and Shift-click select several nodes,
    which move, duplicate, bypass and delete together, one undo step each.
  - A right-aligned glyph in the box header detaches the rack into its own resizable window (in
    front of the project, keys passed on like a plugin window); the tab keeps its box too.
  - While the transport plays, dots travel each active cable from source to destination, in the
    cable's colour; stopped, cables are still.
- Review round 2 (2026-11-02): flow dots are text-white with a dark rim, readable on any cable; the
  graph grows to fill a viewport larger than its canvas (the canvas centred), so a full-screen window
  shows the grid to its edges; In and Out are no longer boxes but rails pinned to the visible left and
  right edges (pins and labels only), following the scroll.
- Review round 3 (2026-11-02): the detached window takes the app's look and feel (kit scroll bars, not
  JUCE blue); the dots also run while the track sounds with the transport stopped (an instrument
  played live), held half a second past the last signal.
- Mixer insert slot shows the rack's name; clicking it opens the FX Racks tab on that box. The
  insert menu offers "New rack"; removing the insert removes the rack (one undo step restores both).

### D59.2 — Macros and pinning

Interview (2026-11-02): macro automation lanes wait for D61 (macros are already automatable
parameters); MIDI learn listens to any MIDI input; a macro maps only parameters of its own rack;
plugin parameters are mapped by touch or from a list; a new rack has 8 macros; the mapping editor is
a callout on the macro; one pin per macro shows it in both the header and the mixer column.

- Macro strip in every box, under the header: "Macros N ▾" sets 1–16 (a new rack has 8; lowering
  the count removes the highest macros with their mappings, one undo step). Each macro is a knob,
  toggle (0 % / 100 %) or momentary button (100 % while held); name and value shown; a click
  selects it (the target of the macro commands); double-click on the knob resets to its default.
- Map mode ("Map" in the strip or the command, on the selected macro): mappable controls of the
  rack show a dashed accent edge; a click on a native node control maps it; moving a parameter in
  a plugin window maps it; Esc or Map again leaves. Mapped controls show a solid edge and an arc
  spanning the mapped range. "Params ▾" on a plugin node picks parameters exposed as small knobs on
  the node (saved with the node), mappable with a click like native controls.
- Mapping editor: a callout anchored to the macro (double-click on its name, or "Edit mappings…"),
  closed by Esc or a click outside. Type (knob, toggle, momentary), name, default, MIDI (learned CC
  and channel, Learn, Clear); one row per mapping: target ("Node › Parameter"), value at 0 % and at
  100 % (typed in the parameter's own units), curve, invert, remove. Every edit is one undo step.
- Curves are Tracktion assignment shapes: Linear (no bend), Exponential and Logarithmic (opposite
  bends), Equal power (a bend close to the sine law), Step (the input range narrowed to the
  midpoint, so the target jumps between its two values at 50 %).
- MIDI learn: Learn arms the selected macro; the next CC from any MIDI input is stored (CC, channel,
  device) with the rack; that CC then moves the macro, transport running or not.
- Pinned macros: "Pin macro" shows it on the track header and in the mixer column. Header: rows
  under the name, as many per row as fit (4 at the 160 px minimum width), wrapping; one header
  toggle per track (saved) hides or shows all rows; hidden, or when the track is too short for every
  row, a compact "N macros ▸" indicator remains. Mixer: a narrow vertical column beside the track's
  strip with the pinned macros stacked, opened and closed from the strip, open by default on the
  selected track.
- Commands (registry, Actions list, Commands search, assignable keystroke): FX Racks: Map selected
  macro, MIDI learn selected macro, Pin selected macro, Edit macro mappings, Rename selected macro,
  Reset selected macro; Tracks: Show pinned macros; Mixer: Toggle macro column.
- Out of this phase: macro automation lanes (D61), recording macro moves (D62).
- Review round 1 (2026-11-02, user feedback on the first build), superseding the pinning above:
  - Macro and node knobs take the channel strip's size (34 px); name and value each keep their own
    line, never overlapping.
  - The pin is "Pin in track" / "Unpin from track".
  - Pinned macros no longer sit in the track header: they live in a **macro lane**, a row of its own
    under the track, its header holding the cells in rows as wide as the header, its height growing
    so every pinned macro is visible at any track height. The lane's timeline part is a recessed band
    (D61 will draw macro automation there). A "◆N" chip left of the M/S block, at every track height,
    shows or hides the lane; lit while open.
  - Mixer: a closed column leaves nothing beside the strip; a "Macros ▸" row under the strip's
    inserts opens it, "◂" in the column (or the same row) closes it.
- Review round 2 (2026-11-02):
  - Map mode stays on while the user moves between macros: a click on another macro arms it, and
    every control touched next maps to that macro. Esc or Map leaves.
  - Every macro view (rack strip, lane, mixer column, mapped node controls) follows a value moved
    anywhere (another view, a controller) at its timer rate, without a rebuild.
  - The In and Out rail labels sit on their pins.
  - The graph's scroll range covers the nodes with room to drag further (480 px across, 320 px down),
    so moving or deleting nodes shrinks it again; the view keeps its spot. A dragged node goes anywhere:
    the view auto-scrolls when the pointer nears its edge, and its cables stay on its pins.
  - Mixer: the column toggle is a "◆" beside M/S, never scrolled away (replacing the insert row);
    a short mixer wraps the column into more 72 px columns so no macro is hidden. 16 macros per rack
    stay: the lane and column wrap, and a track can pin from several racks anyway.
  - A node's power (bypass) is mappable: on at or above half way between the mapped values; while
    mapped it takes no direct switch. Undoing a macro move restores the value and the switch.
- After acceptance (2026-11-02): lowering the macro count over macros that carry mappings, learned
  MIDI or pins asks first ("Macros 9–16 have 12 mappings, 1 pin. Remove them…?"); over empty macros
  it changes at once. Removal stays one undo step.
- A macro with exactly one mapping shows that parameter's value in its own units ("-6.0 dB", "On")
  under its control, in the rack, the lane and the mixer; with none or several, its percentage.

### D59.3 — MIDI FX and instrument racks

Interview (2026-11-03): delivered in two parts, each with its own review. MIDI nodes live only in
instrument racks (inserts follow the instrument, where MIDI no longer matters). Splits crossfade by
scaling velocity. Pitch-dependent nodes take their key from the node for now (see Debt).

#### D59.3a — Instrument racks and MIDI routing nodes

- Instrument rack: the Plugin slot menu (inspector and mixer strip) offers "New instrument rack"
  (no cables) and, when the slot holds an instrument, "Wrap in rack": the same
  plugin instance moves into a new rack, cabled MIDI In → instrument → Rack Out, state and window
  kept. One undo step each. The FX Racks tab shows the instrument rack first, slot label PLUGIN.
  Removing the slot removes the rack (one undo step restores both).
- Choosing an instrument from the slot while it holds a rack adds the instrument to the rack.
- Adding an instrument to an instrument rack (slot choice or the node menu's Plugin…) cables it:
  MIDI In → instrument, its main output → Rack Out (summed with the others). An In → Out passthrough
  (drawn by hand or saved by an older project) is replaced, not summed with. Extra outputs of a multi-out
  instrument stay free. One undo step.
- Node menu in an instrument rack: Plugin… (instruments, audio effects, MIDI effects), the D59.1
  audio nodes, and a MIDI section: Key Split, Velocity Split, Velocity Curve, MIDI Filter,
  Transpose, Channel, MIDI Merge. Insert racks keep the D59.1 menu.
- MIDI pins and cables in `midi` (#C08A4E). A node with MIDI out has a MIDI output pin; hosted
  plugins that produce MIDI (MIDI effects, arpeggiator plugins) get one too.
- Native MIDI nodes (controls as in the "MIDI FX nodes" mockup board, kit knob, field, flat button):
  - **Key Split**: 2–8 zones, one output pin per zone (2: Low/High; more: Zone 1…N); split points
    as notes ("C3"), dragged on a keyboard view or typed; an overlap width in semitones around each
    split; in the overlap the note reaches both zones, each velocity scaled by the position in the
    overlap (equal power or linear law). Lowering the zone count removes the cables of the zones
    that go, one undo step.
  - **Velocity Split**: Soft and Loud outputs; overlap low and high (velocity 1–127); in the overlap
    both outputs play, velocity scaled by the law (equal power or linear); outside it only one.
  - **Velocity Curve**: curve (−100 % compress … +100 % expand), min and max output velocity,
    random (± up to half the min–max range at 100 %, seeded so a render from the same start repeats).
  - **MIDI Filter**: Pass or Block the checked kinds: Notes, Pitch bend, Aftertouch (channel and
    poly), Program change, and a list of CC numbers (+ CC, remove).
  - **Transpose**: −48…+48 semitones; Scale lock (tonic + mode: major, natural/harmonic/melodic
    minor, dorian, phrygian, lydian, mixolydian, locrian, major/minor pentatonic, blues): an
    out-of-scale note goes to the nearest scale note, ties downward.
  - **Channel**: Listen (All or 1–16; other channels are dropped), Send on (Keep or 1–16).
  - **MIDI Merge**: one more input pin than connected cables (from 2), one output.
- Every node keeps note-on and note-off paired: a note-off goes where its note-on went, whatever
  was changed in between (zones, transpose, channel, filter). Bypass passes MIDI unchanged (a
  bypassed split sends every note to every zone). Numeric values (splits, overlap, velocities,
  curve, random, semitones) are `AutomatableParameter`s, so macros map them; modes, switches,
  keys and CC lists are plain node settings (one undo step each).
- Commands: none new; node menu, bypass, delete and duplicate are the D59.1 commands. "New
  instrument rack" and "Wrap instrument in rack" join the registry (Actions list, Commands search,
  assignable keystroke) on the selected track.

- Review round 1 (2026-11-03): an instrument chosen from the graph's Plugin… menu goes through the slot's
  loader (it waits for a hosted instrument to finish loading, then cables it), so its audio reaches Rack Out;
  cabled on arrival, it replaces an In → Out passthrough instead of summing with it.

#### D59.3b — Articulation, range, CC and arpeggiator nodes

Interview (2026-11-03). Four more MIDI nodes in the instrument rack's MIDI section, same rules as
D59.3a (note-on/off pairing, bypass passes MIDI unchanged, numeric values are
`AutomatableParameter`s, modes and lists are plain node settings, one undo step each).

- **Articulation Split** replaces expression maps: articulations, their sound and their timing
  live in the rack; D63 only adds the piano-roll lane that drives it.
  - Rows (1–16), each with a name, a trigger and one output pin. Trigger: a note (keyswitch), a CC
    number and value, a program change, or an input channel. Layering and cross-library patches are
    plain cabling: one output can feed several nodes (e.g. Violins I, and Transpose −12 → Violins
    II); legato from one library and staccato from another are two outputs.
  - The first row plays by default. A row stays active until another trigger arrives (latch).
    Trigger messages are eaten; a note in the keyswitch range that matches no row passes through
    as a note.
  - Keyswitch out (interview 2026-11-04, for one multi-articulation instrument fed by several
    outputs): each row has an Out field, a note, a CC and value or a program (empty sends none; a
    channel is refused). Until typed it follows the row's trigger (a channel trigger sends none). The
    first note-on after a switch, in the order the instrument hears them, takes its row's keyswitch
    just before it at the note's own (advanced) time, on that row's output; a note keyswitch is a
    note-on and note-off at velocity 100. It goes again after a start, jump or stop. Rows with no Out
    leave the last keyswitch sent standing.
  - Rows (review 2026-11-04): column captions Trigger, Sends, Articulation, Advance over the rows;
    each row has its own × that removes that row, its output and its cables (later rows move up with
    their names, triggers, keyswitches, advances and cables; the active row follows; one undo step;
    the last row stays). "− Row" is gone; "+ Row" adds at the end.
  - The active articulation is also an automatable parameter (stepped, one step per row), so a
    macro and its automation lane switch it. A change applies from the next note-on and never cuts
    a held note; between trigger and automation the latest event wins.
  - Each output has an advance in ms (0–500, plays early; no positive delay). It applies to clip
    playback and render only; live input passes at once. Mechanism (as built): the track's clips
    are also read 500 ms ahead for the first Articulation Split on the instrument's path, which
    plays each clip note at its time less its output's advance and drops the normal-time copy;
    every other MIDI path keeps the clip MIDI at its normal time, so only the split's outputs move.
    The split must take its MIDI straight from Rack In (with a node before it nothing is advanced).
    An Arpeggiator after an advanced output moves its grid early by that advance. Notes whose early
    start falls before the playback start play at once.
- **Range Guard**: an instrument preset (one range per orchestral instrument) or editable lowest
  and highest note. An out-of-range note folds to the nearest octave inside the range; when none
  fits (range under an octave) it goes to the nearest limit note. The piano roll highlights notes
  outside the range of the first Range Guard on the track's instrument path.
- **CC Remap**: a list of rows CC → CC (+ row, remove); the value passes unchanged and the source CC
  is replaced. A source CC appears in one row only (a duplicate is refused). No pitch bend or
  aftertouch conversion, no modulation output: macro MIDI learn covers it, and a learned CC still
  reaches the instrument, so a clash with a CC in use stays audible.
- **Arpeggiator**: mode Notes / Chord / Bass + chord; note order up, down, up-down, down-up,
  zigzag, as played, random (seeded so a render from the same start repeats); Ends repeat or once;
  rate with triplet and dotted; octaves 1–4 up, down or both; gate, swing, strum, retrigger, latch;
  1–16 steps, each with velocity, rest and tie. Locked to the project grid and tempo, transport
  running or stopped.
- Piano roll (D63, not here): articulation directions in a lane like punch in/out and loop,
  snapping to the edges of the notes above so ranges do not overlap needlessly.
- Commands: none new (node menu, bypass, delete, duplicate are the D59.1 commands).

#### Debt

- Scale lock takes its key from the node (Range Guard and the Arpeggiator need none). When global
  transposition, scales and chords land (D06, D69, D78), each pitch node gets a "follow project
  key" button beside the manual key.

### D59.4 — Modulators, pump, snapshots

Interview (2026-11-04). Board 7 of the D59 canvas ("D59.4", revising board 6) is the mockup for this phase;
accepted 2026-11-04. The Crossover spectrum listed here earlier shipped in D59.1.

- **Modulation cable**: a modulator node has a hollow "mod ▸" pin. Dragging it onto a modulatable
  control makes a dashed `capDark` cable and an assignment with its own bipolar amount (−100 %…+100 %
  of the target's range), curve and invert, edited in the same callout as a macro mapping (D59.2),
  opened by double-click on the cable; dragging the end of the knob's arc sets the amount directly.
  Several sources on one control add up and are clamped to its range. Deleting the cable (select,
  shared Delete) removes the assignment. One undo step each.
- **Targets**: native node controls, plugin parameters exposed with "Params ▾", and other modulators'
  controls. Macros and the morph take no mod cables (review 2026-11-04: a cable must always be seen, and the
  strip is outside the graph). A connection that would close a modulation loop is refused, as a cycle is in
  D59.1.
- **Display**: a modulated control keeps its knob on the base value and shows a thin arc of the
  summed swing plus a live dot at the modulated value, at the macro views' timer rate.
- **Running**: modulators run with the transport stopped or playing; synced ones lock to the project
  grid and tempo while playing and run free at the current tempo while stopped.
- **LFO**: shapes Sine, Triangle, Saw up, Saw down, Square, Random (sample and hold), Smooth random,
  Custom; rate synced (1/64 to 8 bars, triplet and dotted) or free in Hz; depth; phase 0–360°;
  retrigger Free, On play or On note (note-ons on its MIDI pin). Custom: draggable points in the
  shape box, a segment bends by dragging it, optional snap to 1/8–1/32 of the cycle, double-click adds
  a point, Delete removes the selected one; first and last point stay at the cycle edges.
- **Envelope**: Follow, AD, ADS, ADSR, AHDSR (Hold only in AHDSR, Sustain from ADS up). Follow tracks
  the level of its audio pin (sidechain included). The shaped modes take a trigger: Audio (the input
  crosses the threshold, release when it falls back under) or MIDI (note-on on its MIDI pin attacks,
  note-off releases); retrigger on or off.
- **Pump**: audio in, audio out, MIDI pin, mod out. Trigger Grid (rate 1/1–1/16, no input needed),
  Sidechain (kick on its sidechain pin, fed by Rack In's sidechain output, which this phase adds) or
  MIDI note (note-ons on its MIDI pin, any note or one chosen note). Depth in dB, attack, release,
  curve; lookahead 0–10 ms, reported to the track's PDC (D38). The mod out sends the same curve.
- **Snapshots**: A and B per rack hold every macro's value. "Store A" / "Store B" capture the
  current macros (one undo step). The morph is a horizontal kit fader in the macro strip and an
  automatable parameter of the rack (pinnable like a macro); neither a macro nor a mod cable moves it. It interpolates knobs linearly, toggles and momentary buttons switch at 50 %.
  A macro moved by hand keeps its value until the morph moves again.
  An automated morph moves the macros in offline renders, bounces and freezes as it does in playback. A node's
  power cannot follow it there: the node keeps the state of the range's start, and a render whose range crosses
  the switch reports it and suggests real time.
- Commands (registry, Actions list, Commands search, assignable keystroke, available while a rack
  is shown): FX Racks: Store snapshot A, Store snapshot B, Morph to A, Morph to B. Node menu,
  delete and bypass stay the D59.1 commands.

### D59.5 — Rack browser

Since [D94](D94-Browser.md) the panel is the Browser's Racks segment in the right dock (`RackBrowser` became `PresetList`, `RackLibrary.h` became `PresetLibrary.h`); the rules below stand.

Interview (2026-11-05). Mockup: board 13 of the D59 canvas ("D59.5", proposal 2026-11-05), to be accepted before code.

- **Library**: `~/Music/Composer DAW/Racks`, created on first use. A category is a folder in it, a
  preset is one `.composerrack` file in one category. The Finder sees the same tree.
- **Preset content**: the whole rack: graph, node positions, rack name, every third-party plugin's
  full state, macros, mappings, modulators and their assignments, snapshots A/B and morph, and which
  macros are pinned to the header and the mixer. Instrument or effect rack is recorded in the file.
- **Browser**: a resizable side panel in the FX Racks tab, folded by ◂ in its header to a 32 px spine (folder glyph, vertical "Rack browser"), like a folded rack; a click on the spine unfolds it. The tab bar is unchanged: its left end already holds the channel strip toggle. Categories and their presets,
  a name search across all categories, and a read-only **Templates** group at the top. Double-click
  or drag onto the box row inserts.
- **Load**: an effect preset becomes a new rack at the end of the selected track's chain; an
  instrument preset goes in the Plugin slot, and an occupied slot asks "Replace the instrument X?"
  first. One undo step. Dropped on the graph of an empty rack, a template or preset fills that rack
  instead of adding one (board 13 review, 2026-11-05).
- **New rack** (board 13 review, 2026-11-05): the "+ New rack" box at the end of the row reads only
  "New rack", with no choices under it and no menu. A click adds an empty, uncabled rack at the end of
  the chain at once and focuses it, one undo step (command FX Racks: New rack). What goes in it is
  decided later: a template or preset dragged onto its graph, whose empty state reads "Drag a template
  or preset here, or right-click to add a node", or nodes added by hand.
- **Save**: "Save rack as preset…" from a box's menu: name and category (existing or new). A name
  already in that category asks Overwrite / Keep both ("Name 2") / Cancel.
- **Manage**: new, rename and delete category; rename, delete and move preset (drag between
  categories too); Reveal in Finder for a preset or category. Delete moves files to the macOS Trash;
  a non-empty category asks first.
- **Templates** (native nodes only, read-only; saving one stores a user preset): Multiband compressor
  3 bands (Crossover, an Empty node per band), M/S EQ (M/S Encode, Empty on Mid and Side, M/S Decode),
  Parallel compression (dry branch and an Empty branch into Mix), Strings layer (instrument rack:
  three Empty instrument nodes summed to Out).
- **Empty node**: a new native node that passes its audio and MIDI through and reads "Drop a
  plugin". Clicking it picks a plugin, or a plugin is dropped on it; the plugin takes its place,
  position and cables. One undo step.
- **Missing plugin**: keeps its node, state and cables, passes audio through, and its menu offers
  "Replace…": the installed plugins of the same kind (effect or instrument) with search. The
  replacement keeps position and cables; the old state is dropped. One undo step.
- Commands (registry, Actions list, Commands search, assignable keystroke): FX Racks: Show rack
  browser, New rack, Save rack as preset…, Replace missing plugin…. Preset/category management stays in the
  panel's own context menus and native text editing.
- Acceptance: automatic: preset round trip (graph, positions, plugin state, macros, mappings,
  modulators, snapshots, pins) through file and reload, overwrite / keep both, instrument load into
  an occupied slot, New rack adds an empty rack and a preset dropped on it fills it, each template builds and passes audio unchanged with Empty nodes, Empty
  replacement keeps cables, missing plugin passes audio and Replace keeps cables, commands counted.
  GUI: panel, search, drag insert, save dialog, Finder reveal, Trash delete. Listening: a saved preset
  reloaded on another track sounds the same; recorded only when heard.

## Out of scope

Racks on clips, nested racks, audio-rate modulation, cables between rack boxes, polyphonic
modulation, MIDI output to hardware from a rack.

## Acceptance (per phase, recorded separately)

- Automatic: rack create/delete on a track with undo/redo; node add/remove/move; legal and
  illegal connections (cycle, wrong type); stereo pin = two channel connections; save/reopen keeps
  graph, positions, bypass; Crossover band sum nulls against the input through the split allpasses
  below −90 dB, M/S encode + decode nulls against the input;
  Mix law; commands registered and counted; later phases add their own model checks.
- GUI: tab, boxes, drag connect, cable delete, bypass dim, plugin window from node.
- Listening: multiband split on orchestral material, M/S EQ; recorded only when heard.

## Later decisions

Decisions taken during feedback. Where they differ from the text above, they win.

- MIDI nodes label every value; arpeggiator and Range Guard controls follow the board. Keyswitch out is typed apart from the trigger. A split row can be removed with its ×.
- Node knobs use the darker `panel` body; every modulator knob has one readout. Macros and the morph take no modulation cables; modulation is edited from the "~" chip, the modulator's target rows or a double-click on the cable.
- FX Racks tab (board 12, supersedes one box per rack in a scrolling row): own saved height, opening at the tallest the window allows; the focused rack fills the width, the others fold to 32-px spines, "+ New rack" last; click or Focus next/previous swaps, Shift-click opens beside. Every node and rack folds (saved with rack and preset, not an undo step). Commands: Fold or unfold selected nodes, Fold all, Unfold all, Fold or unfold rack, Focus next rack, Focus previous rack.
- Delete rack: ⋯ menu, command "FX Racks: Delete rack", or Delete with nothing selected; no confirmation, one undo step.

## Evidence

[History and evidence](../Evidence/D59-FX-Composer.md).
