# UI15 — Composer Dark refresh

## 2026-12-13

- The composer approved the [workspace spacing proposal](../Specs/UI15-Composer-Dark.md#workspace-spacing-proposal): align the left edges and use 12 px between the main sections.
- Workspace spacing: `rtk proxy cmake --build build-release --target ProjectSessionTests ClefApp -j 7` passed; `ProjectSessionTests --render-commands /private/tmp/clef-spacing-render` passed outside the sandbox, including chrome checks at 11 widths. The sandbox run failed at transport playback with a CoreMIDI error. Compared [the 1440 px component capture](../UI/Library/snapshots/ui15-workspace-spacing.png) with the approved spacing proposal; this capture excludes the separate project tab row. Composer review remains open.
- Baseline `0513375`. Graphify refreshed from the root. Verified the paint and
  layout paths in the source after the partial parse of ProjectSession.h.
- The 14 px scroll corner gives the waveform only 8 px inside ToolButton.
  At 1024 and 1240 the primary counter overlaps the view switch. The existing
  chrome check compares it only with Commands and Monitor FX.
- CMake enables `JUCE_COREGRAPHICS_RENDER_WITH_MULTIPLE_PAINT_CALLS=1`.
  The pinned macOS peer tries CoreGraphicsMetalLayerRenderer when supported.

- The composer approved the details with the existing digital counters and
  requested evaluation of icons for view and drawer selectors.
- A temporary native DocumentWindow probe linked against the app build's
  libComposerStyle.a reported CAMetalLayer on Apple M4 Pro.
- Baseline ComposerStyle tests passed. In the sandbox CoreMIDI failed, the
  transport check failed and the snapshot process exited with signal 11.
  Both --render-commands and --library-snapshots passed outside the sandbox.

## Implementation and comparison

- The [proposal](../UI/Mockups/UI15-Composer-Dark.png) shows proportional
  digits. The approved exception keeps the seven-segment counters and
  format display. At [1440](../UI/Library/snapshots/transport-bar.png)
  six navigation controls switch to icons with titles and shortcut hints.
  At [1920](../UI/Library/snapshots/ui15-transport-wide.png) labels fit.
  At [1024](../UI/Library/snapshots/ui15-compact.png) the view switch and
  Mixer follow the inspector in the status row. The main counter stays visible.
- Compared the real [track headers and waveform](../UI/Library/snapshots/waveform-zoom.png)
  with the detail board. The five peaks fit an 18 px glyph inside a 24 px
  square with 4 px between zoom buttons. Roomy headers follow the board.
  Compact columns preserve the existing shortcuts and density presets.
- Checked [mixer and inspector](../UI/Library/snapshots/ui15-mixer.png),
  [step input](../UI/Library/snapshots/step-input.png),
  [MIDI settings](../UI/Library/snapshots/settings.png), Browser, FX Racks,
  startup and dialogs in real-component captures. Fixed truncated monitoring
  choices and a clipped Gain name next to the folded node's modulation chip.
- Increasing the zoom strip exposed a lost pitch at 900 × 520 and left
  only 64 px of grid at 1024 with MIDI functions and the inspector. The
  empty articulation message now takes a single 24 px line. The track
  column yields to the grid, restoring its preferred width when possible.
  The compact render now has 160 px of grid. The 130 px track column floor
  still applies when several drawers compete for space.
- The sticky master moved over two fixed test click coordinates. The
  gesture fixtures preserve their original 250 px viewport, including the
  same horizontal and vertical scroll offsets and selection assertions.

## Local verification

- `rtk proxy cmake --build build-release --target ProjectSessionTests ClefApp TransportTests -j 7` passed (RelWithDebInfo).
- `rtk proxy cmake --build build-style-kit --target ComposerStyleTests -j 4` and
  `rtk proxy ctest --test-dir build-style-kit --output-on-failure` passed, 1/1.
- `rtk proxy env COMPOSER_NODE_SNAPSHOTS=/private/tmp/ui15-rack ctest --test-dir build-release -j 4 --output-on-failure`
  passed outside the sandbox. 79 passed, zero failed, LoadTemplate skipped
  without CLEF_LOAD_TEMPLATE. This includes LoadTest100, the five Melodyne
  checks and the real-time check.
- ProjectSessionTests with `--audio-editing-ui`, `--render-commands` and
  `--library-snapshots` produced the UI captures. Chrome checks cover
  11 widths from 1024 to 2560.
- Launched the built Clef.app on macOS with `rtk proxy open -g`.
  The process remained active. A filtered `rtk proxy heap` summary found
  four CAMetalLayer objects in Clef. A short idle sample did not capture
  a drawing stack. This checks Metal layer creation, not GPU frame timing.
- Local comparison is complete. Manual review on the composer's display
  and CI on the merge revision are open.
