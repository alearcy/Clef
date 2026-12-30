---
name: Range bar
kind: component
kit: composer::style::paintRangeBar
status: kit
source: [Source/OrchestraView.cpp] (callers)
tokens: [controlEdge, field, accent, disabled]
used-in: [orchestra]
snapshot: snapshots/orchestra.png
---

# Range bar

## Purpose
The range of an instrument over a keyboard that runs from left to right (D154). Rows that share the keyboard can be compared
by eye, and a [voice number](voice-number.md) sits on it at its pitch.

## States
- Plays: the full bar.
- Rests: faint, with "Rests" inside.
- Over: slightly lighter; a click gives or takes the voice in hand.
- Target: an accent edge while a voice is dragged over it.
