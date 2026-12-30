# D39 — Grid: adaptive note value, triplets and dotted values · evidence

[Specification](../Specs/D39-Adaptive-Grid.md)

## Validation

2026-10-28, Debug build with the paired `.dependencies/tracktion_engine/modules/juce` checkout.

- `rtk cmake --build build-tracktion-matched --parallel 6` succeeded and
  `rtk ctest --test-dir build-tracktion-matched --output-on-failure` passed 5/5.
- `Tests/GridChecks.h`: steps for straight/triplet/dotted/Bar; Auto resolution by pixels per beat;
  1/4 targets and lines restarting at every 7/8 bar; triplet and Bar targets after a mid-song 3/4
  change; Free never snaps; invalid values refused; the setting is not a document edit; save, new and
  reopen; in the piano roll Auto goes 1/16 → 1/64 zooming in and → 1/8 zooming out while the
  remembered note length stays 0.5.
- `Tests/CommandChecks.h`: 102 registered actions; the six grid actions are in Commands search;
  Auto, triplet, coarser and free update the session and both menus, including the live Auto label.
- `Tests/ChromeAndToolsChecks.h`: arrangement end resize snaps to a 1/4 project grid; Alt bypass and
  the existing D32–D37 piano-roll checks still pass with the new grid API.

Not claimed: native gestures, key presses with focus in each surface, VoiceOver, listening, Release
and Windows.

## 2026-12-30 — Grid lines lost under the playhead

Composer: with the Editor open, the grid sometimes vanishes where the playhead passes and returns on stop or on a note
move. A partial repaint asked for the grid lines from its exact left edge, so a line just left of it, which rounds onto
its first column, was not drawn again. The piano roll and the Sequencer now ask from one pixel earlier. `--playhead-ui`
repaints 10 px strips on every column and compares them with a whole paint: 12 of 300 columns differed on both
surfaces before the fix, none after. Not yet checked by the composer in the app.
