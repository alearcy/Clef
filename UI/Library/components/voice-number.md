---
name: Voice number
kind: component
kit: composer::style::paintVoiceNumber, colours::voices, voiceNumberSize
status: kit
source: [Source/OrchestraView.cpp] (callers)
tokens: [voices, canvas, text]
used-in: [orchestra]
snapshot: snapshots/orchestra.png
---

# Voice number

## Purpose
Names a voice of an orchestration (D154) wherever it appears: in the list of voices, on a player's range, under the mouse.

## Anatomy
A rounded square in the voice's colour with its number in bold dark text. 16 px (`voiceNumberSize`) on a range, 20 px in the list.

## States
- Filled: the voice plays.
- Outlined, number in the voice's colour: some of its notes are outside the instrument's range and play in another octave.
- Picked: a light edge, the voice in hand.

## Do / Don't
- Don't use the colour without the number: colours alone do not tell eight voices apart for everyone.
