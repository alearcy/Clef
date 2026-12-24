# D121 — Editor in place: evidence

## 2026-12-11 — Interview

- Seed decisions from the UI13 interview: see [UI13 evidence](UI13-Motion.md).
- D121 round: keyboard beside the track column, lanes at the bottom of the editor area ("Keyboard
  beside the column"); MIDI, audio and ARA editors all move in place, the lower panel keeps Mixer and
  FX Racks ("Everything moves in place"); several tracks show in one pitch grid in track colours with
  D46 states ("Single grid, track colours").
- Feedback on the spec: FX Racks also go in place of the sequencer, with the editor, to work on nodes
  and cables in a larger view. The former D122 is folded into D121; the lower panel keeps only the Mixer.
- The composer approved the spec ("Approvo, fai il mockup"). Mockup: https://claude.ai/artifact/YAeusphBX8bqLTfUNV1TEK
- Mockup feedback: the lone Mixer button in the status row looks wrong. The view switch and the Mixer toggle move together to the right of the transport bar (as Eclectic keeps its view switches in the main toolbar).
- The composer approved the mockup ("Approvo"), noting the first switch stutters in the mockup and later ones are smooth: recorded as a requirement (no stutter on the first switch).

## Implementation (2026-12-11)

- GUI feedback 1: the MIDI functions drawer split the timeline header from the grid, and the sequencer
  showed behind the editor. Fixed: the drawer sits under the roll's header rows; the roll covers the area.
- GUI feedback 2: the tools had disappeared, and everything opened in place must stay under the
  timeline and the tool row (tools are one set). Fixed: views start under the arrangement's header; the
  roll's tools take the row; the roll locks to the arrangement's ruler (one ruler, as in the mockup).
- GUI feedback 3: collapsing MIDI functions left the grid detached from the keybed. Fixed: the timeline
  lead-in follows the keybed.
- Automated: `ctest -E LoadTest -j 4` 76/76 (LoadTemplate skipped: needs-plugins), after updating checks
  that encoded the old lower-panel tabs (BrowserChecks, RackChecks, MixerChecks, ChordChecks,
  MidiFunctionChecks, MultiPartChecks, ChromeAndToolsChecks, ArticulationLaneChecks, ProjectSessionTests).
- GUI (Clef, Examples/Arrangement-D03.composer): Sequencer, Editor and FX Racks switch from the transport
  bar and View menu; the reveal and cross-fade were caught mid-way; Esc returns to the Sequencer; selecting
  Traccia 2 opens its part; FX Racks and the Mixer coexist; fit on entry aligns bar 1 with the keybed.
- Not yet verified: first-switch smoothness by eye, Reduce Motion on, E08 100-track fluidity, ARA editor,
  real-component snapshot against the mockup.

## FX Racks feedback (2026-12-11)

- Composer: cables do not follow a dragged node smoothly; nodes feel boxed in the graph. Cause: the UI13
  eased follow restarted on every pointer event; drags were clamped to the fixed 1800×1000 canvas (stored
  positions 0..1). Fixed: cables stay on the pins; the canvas has no edge (positions outside 0..1 are kept,
  saved and reopened), the view auto-scrolls during a drag, the scroll range grows around the nodes.
- Automated: `ctest -E LoadTest -j 4` 76/76; RackChecks saves and reopens a node at (1.6, -0.4) and refuses NaN.
- GUI: the composer dragged nodes in Clef and confirmed it ("Works well").

## Audio.clefproject feedback (2026-12-11)

Composer, testing `Examples/Audio.clefproject`: (1) animations slowed down; (2) the master is not sticky at
the bottom; (3) hybrid tracks open only their MIDI in the Editor; (4) the audio editor does not change with
the selected track.
- (1) The transition overlay was transparent, so every frame repainted the waveforms beneath. Now it
  takes the after-picture once and blends two images on an opaque overlay; the entry fit and exit
  restore are instant under it.
- (2) Pre-existing (D29): the bottom block hugged the view only while every track fitted; in a longer
  list it sat after the last track. Now sticky; scrolling rows' headers, controls and parts are hidden
  under it and it takes the clicks. TrackHeightChecks clicks moved to the music still in view.
- (3) Composer chose a MIDI | AUDIO choice in the tool row for hybrid tracks; design to approve.
- (4) Track selection opened only MIDI parts. Now audio-only tracks open their audio parts; a part
  selection that covers the selected tracks stays (AudioQuantiseUIChecks: double-click keeps the group).
- Rack positions beyond 0..1: Tracktion's setPluginPosition clamps; the node state is written directly.
- Automated: `ctest -E LoadTest -j 4` 76/76. GUI: master sticky and clean in Audio.clefproject; the audio
  editor opens for the selected audio track. Switching tracks by click and the transition speed: to be
  confirmed by the composer.

## Second Audio.clefproject round (2026-12-12)

Composer: (1) the animation no longer shows; (2) resizing tempo/marker lanes lifts the sequencer and shows
tracks behind the Editor; (3) a stray "Selection" in the tool row; (4) MIDI | AUDIO wanted at the right end of
the track band (screenshot).
- (1) Rendering the after-picture of a heavy view took most of the 250 ms; the fade now starts after it.
- (2) Views under the header were laid out only on window layout; the arrangement now reports a header
  height change and the window lays out again (MixerChecks).
- (3) It is the D06.3 chord readout of the selected notes (empty with no chord): asked the composer.
- (4) Built as asked; AudioQuantiseUIChecks covers MIDI first, AUDIO remembered per track, MIDI again.
- Automated: `ctest -E LoadTest -j 4` 76/76 (command count 581).
- (3) Composer chose "Only with selection": the Selection readout and its caption show only while notes
  are selected (D06 rule 8; ChordChecks). GUI: MIDI | AUDIO seen at the track band's right on Track 1;
  "Show audio parts" opened its four audio parts. Suite 76/76.

## Transition smoothness measured (2026-12-12)

Composer: the animations are less fluid than the mockup, above all in Audio.clefproject. Temporary timing logs
(Debug build, 2304×1182 area), switches from the View menu:
- Before: of the 250 ms fade only 250 ms minus (wait + after-picture) showed: 93–200 ms, once 6 ms (a cut).
  Pictures cost 25 ms (a view already drawn) to 130–160 ms (Sequencer or Editor full of audio); the
  fade itself ran at 8–13 ms per frame. Editor <-> FX Racks never animated.
- Cause (a): macOS keeps the oldest vertical blank while the message thread is busy; the animator took
  that stale time as its start. `motion::Tween` now steps frames to the time they run.
- Cause (b): `showView()` changed FX Racks before `setEditorOpen()` read the view shown, so both were
  the same. It now passes the view shown; the Sequencer zoom also returns after Editor -> FX Racks ->
  Sequencer (MixerChecks).
- After: seven switches, including Editor <-> FX Racks, each 21–23 frames over 254–260 ms. Picture cost
  left as is. Automated: `ctest -E LoadTest -j 4` 76/76. Logs removed.

## 2026-12-24 — FX Racks keeps the tool row and the ruler

- The 2026-12-23 audit proposed hiding the Sequencer's tools, snap and ruler in FX Racks (about 205 px at 2560 × 1348).
- Composer: the ruler is needed to place the playhead and play while working on a rack; then "lascia com'è, non tocchiamo
  tool e timeline su fx rack". No change to the app; point 3 of the spec, which still asked to hide them, now says so.
