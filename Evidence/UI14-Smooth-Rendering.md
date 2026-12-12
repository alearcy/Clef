# UI14 evidence

## Report and measurements (2026-12-12)

Composer: "l'app non è fluida": horizontal scroll slows over the Drums in Audio.clefproject; transitions differ
from the mockup (the grid should widen/narrow Sequencer ↔ Editor); FX Racks nodes and cables chase the mouse.
Display: Samsung LC32G5xT, 2560×1440 at 144 Hz.

- Build: `build-release` (RelWithDebInfo). `ProjectSessionTests --ui-performance-project <copy>`: 26 tracks,
  834 parts; full arrangement paint 4.1 ms; heights fitted, zoomed 4×, sideways in 40 px steps: median 20.9 /
  20.5 ms, slowest 60 / 369 ms (1679 steps). `sample` over `arrangement-scroll`: of 6141 paint samples,
  header buttons ~2649, `Timeline::paint` 2265 (caption text ~460 shaping + ~340 drawing, audio parts 495,
  waveform paint 14).
- New profile step `rack-drag` (Tests/UIPerformanceChecks.h): track 0, 3 nodes, graph 1144×736: one 2 px
  drag event and its repaint 0.92 ms (median of 60).
- A/B builds for the renderer: `build-release` (A, Metal layer, 13 CoreGraphicsMetalLayerRenderer symbols) and
  `build-release-b` (B, configured with `-UJUCE_COREGRAPHICS_RENDER_WITH_MULTIPLE_PAINT_CALLS`, 0 symbols).
  Composer chose A ("ok per la A"); with A the rack drag is smooth ("no è fluido"). The earlier lag was an
  old running build.

## Scroll step 1 (2026-12-12)

- Track headers (`Controls`) are buffered to an image, so a horizontal scroll moves a picture instead of
  repainting ~26 rows of buttons and chips; `drawCaption` shapes a caption that fits once per font, text and
  height instead of once per width (a sticky name changed its width every step).
- Audio.clefproject, 1600×1000, `--ui-performance-project`: median sideways step 20.9 → 2.5 ms (pass 1 and 2);
  steps over 6.9 ms: 92 of 1679, over 13.8 ms: 50 (first-time costs: caption and outline caches filling, 
  pass 2 slowest 25 ms). Spikes of 60–370 ms before are down to the first pass only; to be chased in step 2.
- `ctest -E LoadTest -j 4` in `build-release`: 76/76.

## Transitions step 1 (2026-12-12)

- Release build: a view switch's call (old picture + layout) costs 11–29 ms (Audio.clefproject, 1600×1000), not
  the 130–160 ms measured on the Debug build in D121's evidence; a frame mid-transition 2.6–6.2 ms warm, 29 ms the
  very first Sequencer → Editor (cold caches).
- `motion::reveal` returns its overlay and `showLive` keeps the new content live under it; the Sequencer ↔ piano
  roll switch glides the arrangement's zoom/scroll over `slow` (`Arrangement::glideMs`) instead of landing it at once.
  Audio, ARA and FX Racks switches keep the once-taken after-picture.
- `ctest -E LoadTest -j 4` in `build-release`: 76/76. GUI check pending.
- Rack cables no longer animate (composer: no added value); UI13 spec item 5 and fx-rack.md updated. 76/76.
