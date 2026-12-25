---
name: Sweep bar
kind: component
kit: composer::style::paintSweepBar, composer::style::sweepPhase
status: kit
tokens: [field, accent]
used-in: [startup, ara-editor, audio-editor]
snapshot: pending
---

# Sweep bar

## Purpose
Indeterminate progress for work whose length is not known: the session loading at launch (D97) and Render ARA to
Audio (D87), and finding the markers in the audio editor (D73).

## Anatomy
A 4-px `field` track with 2-px corners; a highlight 30 % of its width, `accent` fading to nothing at both ends,
crosses it left to right once every 1.6 s (`sweepSeconds`), eased at both ends.

## Behaviour
The owner repaints only the bar, 60 times a second, and passes the phase (0…1 through one sweep). It pauses while
the message thread is blocked. The audio editor's marker band refreshes its bar 25 times a second.

## Do / Don't
- Don't use it where a proportion is known (an import, a stretch being prepared): show that proportion.

## Code
```cpp
style::paintSweepBar(g, bar, style::sweepPhase(startedMs));
```
