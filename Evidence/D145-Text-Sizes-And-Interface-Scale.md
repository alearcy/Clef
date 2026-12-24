# D145 — history and evidence

Specification: [D145](../Specs/D145-Text-Sizes-And-Interface-Scale.md).

## 2026-12-23 — reconnaissance and interview

- From the 2026-12-23 audit. About 125 places draw text at 9, 9.5 or 10.
- The kit's sizes are JUCE font heights (ascent plus descent). For the macOS system font that is 1.178 times the point size
  (measured with AppKit), so 9, 10, 11, 12 and 13 are 7.6, 8.5, 9.3, 10.2 and 11.0 pt.
- The composer chose, among the options shown: a minimum of 11 (not one step up everywhere, not 12 for details); the whole interface
  scales, not only the text; 100, 110, 125 and 150 %; third-party plugins keep their own size, Clef's own effects follow.
- Composer's display: 2560 × 1440 at 1x, 144 Hz. At 150 % the window is worth 1707 × 960.

Approved by the composer the same day ("Approvo, procedi"), with the mockup.

## 2026-12-23 — implementation

- Sizes: every 9, 9.5 and 10 in `Source/` and the kit became `metrics::small`; `caption` and `tiny` are gone. Room added for the
  locator rows (12 px), readout units, role chips, the rack's "Colour" column, the velocity-split readout and the clef-kind label. The freeze
  point's line is left out when under 8 px of it would show.
- Before/after renders of 32 test modes were compared: no cut text found in the surfaces looked at.
- Found while testing: at a scale other than 100 % JUCE's default constrainer stopped a plugin window 512 px short of the right edge
  (its limits are in scaled units). Own-size windows now carry their own limits; the test drags one to the edge.
- Two older checks assumed a 30 px locator band (`TrackColourChecks`, `FitViewChecks`): the first now follows `locator::bandHeight`, the second
  has a view 6 px taller, so the note area is as high as before. The command count went from 634 to 640.
- `ProjectSessionTests --interface-scale` (CTest `InterfaceScale`) PASS on the 2560 × 1440 display: source sizes, values, preference, commands,
  Settings, main window, plugin windows, Clef's effect window, an embedded editor (a generic one in the ARA holder, not a real ARA plugin).
- Kit: `ComposerStyleTests` PASS. Debug suite (`build-tracktion-matched`, `ctest -j4`): 115 of 115 PASS. Not run: `LoadTemplate` (real
  plugins, up to an hour), `PlaylistTiming` (real time; playback is untouched). The Release build and the app itself were not run.
- With a render folder, `--audio-process-ui` and `--ara-ui` fail ("the call-out is open", "snapshot written"); the binary from before D145
  fails the same way, and both pass in CTest.
- Library snapshots: 63 renewed from the tests and two added. Left as they were because the present test render no longer shows their
  subject: `audio-gain-badges`, `stretch-badge`, `strip-silence-preview`, `piano-roll-transpose`, `glue-stroke`. Those with no test
  render (arrangement, mixer, transcription, score layout and window pictures) were not renewed.

## 2026-12-24 — first check by the composer

- Text sizes: approved ("i testi vanno molto bene"). Still to check: 125 and 150 %, and the plugin windows.
- Opening and closing the Browser and the Mixer felt slow in the Debug build and is smooth in `build-release` (RelWithDebInfo).
- Measured with `ProjectSessionTests --ui-performance-project <copy of Audio.composer> panels` (2560 × 1440, software paint of the whole
  window), Debug against RelWithDebInfo: the call that opens 66 / 23–35 ms (Browser) and 80 / 25–34 ms (Mixer); one frame, layout
  and paint, 25 / 12 ms and 38 / 12 ms. The code from before D145 was not measured.
- Composer, the same day, asked to check 125 and 150 % (drags, menus, call-outs, tooltips) and, at scale, a third-party plugin window,
  one that resizes itself and Melodyne in its panel, in `build-release`: "tutto a posto, chiudi D145".
