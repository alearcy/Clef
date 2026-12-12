# UI14 — Smooth rendering: scroll, view transitions, rack drag

## Status

Specified 2026-12-12 from the composer's report on `Examples/Audio.clefproject`; spec approved 2026-12-12. Builds on
[UI13](UI13-Motion.md) (motion tokens) and [D121](D121-Editor-In-Place.md) (views in place), whose uncommitted
work it keeps. History: [Evidence/UI14-Smooth-Rendering.md](../Evidence/UI14-Smooth-Rendering.md).

## Goal

The app keeps up with the composer's display: an external 2560×1440 monitor at 144 Hz, so one frame is 6.9 ms.
Horizontal scroll stays fluid over any track, views switch with the mockup's motion, and dragged nodes and cables
stay under the pointer.

## Causes measured

- **Scroll.** One sideways step over Audio.clefproject costs about 21 ms (median), with spikes of 60–370 ms
  (RelWithDebInfo, headless, `--ui-performance-project`). About 43 % of it repaints the track headers' buttons,
  which sit inside the scrolled timeline although they do not move; about 20 % shapes each part's caption text
  again on every frame. The Drums (9 tracks × 82 short parts) put hundreds of captions on screen, hence the
  slowdown there. Waveforms are cached and cheap.
- **Transitions.** The switch blends two still pictures. Taking the picture of a view full of audio costs
  130–160 ms before the fade starts, and nothing moves: the ruler does not glide and the grid does not widen.
- **Rack drag.** One drag event and its repaint cost under 1 ms. The lag the composer saw came from an old
  build (the eased cable follow D121 removed); an optimised build of today's code with today's renderer drags
  smoothly (composer, A/B test). The renderer (`JUCE_COREGRAPHICS_RENDER_WITH_MULTIPLE_PAINT_CALLS`) stays.

## Behaviour

1. **Frame budget.** Scroll, zoom, drag and transitions paint a frame in under 6.9 ms on Audio.clefproject at
   2560×1440, measured headless at that size and confirmed by eye on the composer's monitor.
2. **Track column.** The headers are a sibling of the scrolled timeline, so a horizontal scroll never repaints
   them; a vertical scroll moves both together.
3. **Captions.** A part's caption is laid out once per name, font and width and reused until one of them
   changes.
4. **No spikes.** No scroll step above 2 frames; the causes of today's 60–370 ms steps are found and removed.
5. **Transitions as in the mockup** ([D121 mockup](https://claude.ai/artifact/YAeusphBX8bqLTfUNV1TEK)):
   - Sequencer → Editor (`slow`, 250 ms, ease-out): bar lines, ruler labels and notes glide from the
     Sequencer's zoom to the fitted zoom, so the grid widens; the Editor opens from the selected parts'
     rectangle to the whole area and fades in (`base`); the Sequencer fades out.
   - Editor → Sequencer: the reverse; the grid narrows back to the Sequencer's zoom and scroll.
   - To or from FX Racks: the two views cross-fade (`slow`); the ruler fades out or in.
   - Live views, not pictures: no pause before the motion starts. Input during the transition acts on the
     final view. Reduce Motion makes every switch an instant cut.
6. **Rack drag.** Stays as it is now: nodes and cables move with the pointer; covered by the `rack-drag` budget.

## Implementation

- Measure first and after each step: `ProjectSessionTests --ui-performance-project` (steps `arrangement-scroll`,
  `rack-drag`), at 2560×1440, with `sample` for the breakdown.
- Track headers move out of `Arrangement::Timeline` into a column component beside the viewport, sharing the row
  layout; their controls stop being repositioned on horizontal scroll.
- A caption cache in the timeline (glyphs per name/font/width), trimmed like the waveform outlines.
- Transitions: the time axis interpolates the zoom and scroll (one `motion::Tween` on the arrangement's view)
  while both views paint live; the Editor's opening is a clip on its component. `motion::reveal` and its
  pictures are removed once nothing uses them.
- UI Library: `foundations.md` (Motion) and `views/window.md`, `views/arrangement.md` updated in the same change.

## Edge cases

- A transition started while another runs retargets from where it is.
- Scroll during playback (the playhead follows) keeps the frame budget.
- Window resize and full screen never animate.
- A project with 100 tracks (E08) keeps today's frame rate or better.

## Acceptance

- Headless at 2560×1440 on Audio.clefproject: median scroll step under 6.9 ms, none above 13.8 ms; rack drag
  step under 6.9 ms; transition frames under 6.9 ms.
- By eye on the composer's 144 Hz monitor: scroll over the Drums as fluid as elsewhere; nodes and cables stay
  under the pointer; the three transitions match the mockup, Reduce Motion on and off.
- Existing checks pass; CI green.
