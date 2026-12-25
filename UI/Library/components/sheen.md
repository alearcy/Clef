---
name: Sheen
kind: component
kit: composer::style::paintSheen, composer::style::motion::Sheen
status: kit
tokens: [accent, capLight]
used-in: [stem-separation, transcription, window]
snapshot: snapshots/stem-strip-light.png
---

# Sheen

## Purpose
A translucent light that crosses a surface from edge to edge, so the composer notices work running in the
background (`JobStrip`) or a notice that waits (`ReleaseUpdateBadge`). D147.

## Anatomy
A band that fades to nothing at both ends, clipped to the surface's rounded shape, over its body and under its text
and buttons.

| Where | Light | Width | Crossing | Rest |
| --- | --- | --- | --- | --- |
| Progress strip | `accent` 30 % | 35 % of the strip | 2.4 s | none |
| Update pill, dark and grey | `accent` 35 % | 45 % of the pill | 1.6 s | 1.6 s |
| Update pill, light | `capLight` 70 % | 45 % of the pill | 1.6 s | 1.6 s |

## Behaviour
- `motion::Sheen` is its clock: it repaints its component at most 60 times a second, only while the light crosses.
- It runs with the job, or while the notice shows; on the pill it stops under the pointer.
- No light under Reduce Motion, off screen, in renders and in snapshots. The surface must read without it: the strip
  keeps its text and bar, the pill its `accent` tint and edge.

## Do / Don't
- Don't use it as decoration, or on more than one kind of surface for the same event.
- Don't lay it over text: the text stays at least 4.5:1 with the light behind it.
- A wide surface that uses it is opaque, so what lies under it is not repainted on every frame.

## Code
```cpp
style::motion::Sheen light { *this, 2400.0 };
light.setRunning(true);
if (const auto phase = light.phase()) style::paintSheen(g, bounds, 4.0f, *phase, palette::accent.withAlpha(0.3f), 0.35f);
```
