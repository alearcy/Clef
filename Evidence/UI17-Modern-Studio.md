# UI17 — Modern Studio

[Specification](../Specs/UI17-Modern-Studio.md) · [Approved mockup B](../UI/Mockups/UI17-Modern-Studio.png)

## 2026-12-13

The composer chose B and approved the spacing correction. The UI15 layout
already left a 12 px gap. The transport blur painted into that space.
Removing the blur leaves the full margin clear. The Inspector now paints
the reserved scrollbar column as panel space, preserving the visible gap
when the scrollbar is idle.

### Implementation

- Shared flat control painter for buttons, fields, selectors and chips.
  Removed the obsolete depth modes, cap shadows and stationary region blur.
  Kept the lifted drag cue and the keyboard's local black key cue.
- Transport and device format use bold tabular figures. Faders retain their
  existing travel, hit bounds, role colours and meter alignment. Bipolar
  knobs draw from zero. The width fan keeps its own shape.
- The arrangement reuses visible meter bars to distinguish subdivisions.
  Changes are confined to drawing and layout, with no change to snap positions.
- Relative to B, retain the actual command set, panel sizes and native title
  bar. Use 2 px between transport tools below 1040 px to keep the bar usable
  at 1024 px. Narrow channel columns keep 5 px insets. The Inspector header
  and transport have 8 px insets. Menus use platform window elevation.

### Local verification

- `rtk proxy graphify update .` completed with a partial parse warning for
  ProjectSession.h. Checked painters and callers in source.
- `rtk proxy cmake --build build-style-kit --parallel 4` and
  `rtk proxy ctest --test-dir build-style-kit --output-on-failure` passed
  (1/1). Coverage includes button and field parity, cap fill, tabular figure
  stability, bipolar arcs, transparent popup corners and clear margins.
- `rtk proxy cmake --build build-tracktion-matched --target ClefApp ProjectSessionTests --parallel 5`
  passed. The build reported deprecation warnings outside the changed files.
- Initial checks referenced retired LCD masks and the old fixed 2 px gap.
  Replaced those expectations with rendered glyph, punctuation and spacing checks.
- Opened the Debug app. Clef restored the existing project. Observed the
  Light editor at 2560 px with the clear transport margin, tabular figures,
  flat controls, arrangement headers, piano roll and channel strips.
  No edits to the project or listening checks were performed.
- `rtk proxy build-tracktion-matched/ProjectSessionTests_artefacts/Debug/ProjectSessionTests --render-commands /private/tmp/clef-ui17-final`
  passed (exit 0) outside the sandbox with device access. Tested the clear
  margin, command bindings, counter glyphs and layouts from 1024 to 2560 px.
  The Debug log also contains non-fatal assertions in juce_Component.cpp:3087
  (offscreen focus), juce_LookAndFeel.cpp:82 (lifetime), juce_String.cpp:314
  (ASCII), tracktion_NodePlayerUtilities.h:122 and tracktion_ValueTreeUtilities.h:162.
  Their origin relative to this change has not been established.
- Compared real Sequencer renders in [Light](../UI/Library/snapshots/ui17-light.png),
  [Dark](../UI/Library/snapshots/ui17-dark.png) and
  [Grey](../UI/Library/snapshots/ui17-grey.png) against B. They show matching
  spacing, a flat bar and faders, clear position figures and quieter subdivisions.
  The test project has one MIDI part. Also inspected the compact transport
  and the kit's menu and Light gallery renders.
- `rtk git diff --check` passed.

## Second review — 2026-12-13

The first renders excluded the project host and missed the tab seam. The
composer also flagged the timeline boundary, square strip and missing digital
figures. Updated the spec and compared the full host with B.

- Joined the front tab to the transport and retained 12 px below the bar.
  Matched the main panels at 6 px radius. Grouped the global lanes above a
  6 px gap and restored seven-segment counters and audio format figures.
- The first two-project render at 1240 px revealed a flush search field and
  square lower Sequencer corners. Inset the field and rounded the viewport.
  Replaced the three linked snapshots above with 1920 px host renders so the
  tabs, both counters and audio format can be reviewed together.
- Inspected the running Debug app with ombre in Dark. Tempo, chords and
  arrangement read as one group above the track search. The playhead crosses
  the gap continuously. No project edits or saves.
- Style kit build and CTest passed (1/1). A pixel stability check found a
  one-level antialiasing difference when another digit changed. Painting
  each glyph independently fixed it.
- `rtk proxy cmake --build build-tracktion-matched --target ClefApp ProjectSessionTests --parallel 5`
  passed. ProjectTabs CTest passed (1/1), including the join before and after
  switching projects.
- `rtk proxy build-tracktion-matched/ProjectSessionTests_artefacts/Debug/ProjectSessionTests --render-commands /private/tmp/clef-ui17-review`
  exited 0. The same five assertion sites listed above still appear in
  `/private/tmp/ui17-review.log`. Their cause remains unverified.

## Typography and MIDI review — 2026-12-13

The composer approved the typography and MIDI refinements except changes to
the keyboard. Kept its geometry, key painter and shadows. Kept the macOS menu
bar, digital readouts, musical chord preview and notation faces.

- Updated the shared scale, title and track painters, sliders, menu rows,
  captions and the MIDI and audio drawers. Rounded the lower MIDI corners
  and used the existing resize gutters between Velocity and CC.
- The [popup test](../UI/Library/snapshots/menus.png) now installs the same
  default look and feel as the app and checks the resolved system typeface.
  The previous test reset the default before drawing the menu.
- Compared the running Grey editor with an initial 1500 × 900 component render.
  The first pass showed the full ± 10 ms but truncated Nearest. Redistributed
  choice widths when labels exceed an equal share. Verified [all sections](../UI/Library/snapshots/midi-functions-sections.png)
  and a [1600 × 1080 editor](../UI/Library/snapshots/ui17-editor.png) with a
  scrollbar, ± 100 ms, Nearest, Velocity and Modulation CC1. This test renders
  MainComponent without the project tab host.
- `rtk proxy graphify update .` completed with the ProjectSession.h parse warning.
  Rebuilt ClefApp and ProjectSessionTests using the command above. Rebuilt the
  kit and passed ComposerStyle (1/1), including menu type and timing width.
  `ProjectSessionTests --library-snapshots /private/tmp/ui17-typography`
  completed with nonfatal juce_Component.cpp:3087 assertions.

- CTest passed all ten selected checks (SessionRecoveryUI, ChordLane,
  MidiFunctionsSession, AudioEditingUI, ProjectTabs, AudioTakesUI,
  AudioQuantiseUI, RenderUI, BounceUI and Templates). Refreshed the host
  snapshots in all three themes. The running project had unsaved changes,
  so it was left open on the previous build.

- ProjectSessionTests --render-commands exited 0. The debug log
  `/private/tmp/ui17-type-session.log` still reports the five JUCE and
  Tracktion assertion sites above. The native plugin window was not tested.
  `rtk git diff --check` passed.

## Parts and notes take the button radius — 2026-12-25

- Composer: "Usare per parti e note lo stesso radius usato per pulsanti." Parts and notes went from 2 to 4 px;
  `roll::noteRadius` is removed and `metrics::controlRadius` is the single value.
- Two pixel checks sampled the white selection outline 2–4 px from a note's edge, now inside the curve. They sample
  the same outline 30 px in.
- `ctest` in `build-style-kit` 1/1; in `build-release` 35/35 of the selected session and interface tests.
- Compared `--render-commands`, `--library-snapshots`, `--part-selection` and `--audio-fades-ui` renders. A selected
  part without a title band showed its pale fill outside the 2 px frame; the frame now follows the part's corner.
  Not checked in the running app.

## Open

Composer feedback on readability and gestures, including native popup behaviour,
and green CI on the revision to merge remain outstanding.
