# D18 — Fluid track resizing and five height presets · evidence

[Specification](../Specs/D18-Track-Heights.md)

## Evidence

### Implementation

- Logical-pixel presets: **Micro 24**, **Mini 30**, **Normal 38**, **Big 76**, **Jumbo 152**. Continuous range: **24–320**, rounded only to logical pixels, never to presets. Increase/Decrease change height by **4 px**, clamped to the limits. All seven commands default to Unassigned; assign keys in **Keyboard...** or invoke through **Commands...**.
- `Source/TrackHeight.h` defines the shared sizes. `ProjectSession::setTrackHeight` validates a live track, writes `composerTrackHeight` onto its Tracktion state, and creates one history transaction. Missing, malformed, fractional, non-finite and out-of-range values fall back to Normal. XML's numeric-string attributes remain readable; no schema bump is required.
- The timeline caches derived cumulative row geometry for painting/hit testing. Headers remain horizontally fixed; parts, note marks, recording overlays, track hits, part creation/movement and Add Track use the same geometry. Compact rows keep their name and clipped part label/note band; future D19 controls must use a compact layout/menu fallback rather than overlap these targets. Track... and Commands remain available at every height.
- Drag within 3 px of a track's lower edge (header or lane). A vertical-resize cursor identifies the target. Only a local geometry preview changes during dragging; mouse-up commits once. Escape cancels; a stationary gesture creates no history or modified state. Ordinary editing keys are consumed during a resize. MIDI-editor divider behavior is unchanged.
- Track Height contains exactly five presets, ticked only on exact matches, with live shortcut hints. It affects the clicked track, including inside a range selection; keyboard/search actions affect the selected track. Range selection and batch deletion retain their existing behavior.

### Automatic checks

- `cmake --build build-tracktion-matched -j 4` passed with local Tracktion Engine/JUCE 9.0.5. No dependency checkout was modified.
- `ctest --test-dir build-tracktion-matched --output-on-failure`: **4/4 passed**. The session gate covers preset/custom heights, independent tracks, invalid values/targets, save/reopen and schema-1 fallback, preview without project mutation, Escape, stationary gestures, one-step undo/redo, min/max clamping, both-axis scrolling/header hits, selection/movement/creation on unequal lanes, and existing editing regressions.
- `Tests/CommandChecks.h` verifies all **47** registered actions, five preset search/invocation paths, exact/custom ticks, live hints, remapping, height-binding persistence across restart, text-editing protection, limit availability and no-target rejection. New focused checks are in `Tests/TrackHeightChecks.h`.
- A three-repeat session gate passed during validation. The old Add Track Return test exposed its fixed 20 ms asynchronous-delivery assumption; it now waits up to 500 ms for the posted click instead of assuming delivery in one dispatch slice.
- Inspected the automated five-height component render at `/tmp/d18-heights.png`. It shows aligned headers/parts and note bands, including Micro. This is not a native-window gesture or VoiceOver test.

### GUI launch and manual acceptance

- Launched `build-tracktion-matched/ComposerDAWApp_artefacts/Debug/Composer DAW.app` with `open -n`; verified its running process. Native mouse/keyboard gestures, both-axis scrolling at minimum window size and VoiceOver were **not** exercised automatically.
- Check: create several tracks; drag lower edges to intermediate sizes; press Escape during one drag; verify one Undo/Redo per completed drag. Try all five presets, save/reopen and verify independent sizes. Move/create parts on short/tall rows; scroll both axes and check fixed headers and Add Track. Open/resize the MIDI editor separately.
- In Keyboard..., assign Increase/Decrease and a preset, confirm live menu hints and search invocation, test height limits and native text-field editing. Check Track... and command navigation with the keyboard and VoiceOver.

### Listening and hardware

Not required and not performed. No DSP, scheduling, routing or audio-thread code changed.

## 2026-12-12 — Stepped heights and multi-track commands

- Composer feedback: a height chosen from the context menu applied only to the clicked track, not the selection;
  heights should follow the five presets instead of being fluid.
- Change: menu and registry height commands act on every selected track in one undo step; Increase/Decrease and
  vertical zoom move one preset; the edge drag snaps to the nearest preset. Fit to view keeps computed heights.
- Automated: full `ctest` on `build-tracktion-matched`, 77/77 passed (LoadTemplate skipped, `needs-plugins`);
  TrackHeightChecks, CommandChecks and FitViewChecks updated to the stepped behaviour.
- GUI: checked by the composer in the app, accepted.
