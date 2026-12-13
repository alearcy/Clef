---
name: Shadows
kind: component
kit: composer::style::paintLiftShadow, paintRegionShadow; slider LookAndFeel
status: kit
tokens: [background]
used-in: [piano-roll, arrangement, transport-bar, fader, knob]
snapshot: snapshots/kit-gallery.png
---

# Shadows

- **Lift**: under notes or parts while a move drag displaces them; paint it, then the lifted shapes.
- **Region**: the short falloff a chrome region casts into the margin or adjacent surface on one side (transport bar downward, following its 6-pixel rounded corners; track header column rightward onto the sequencer, Editor and FX Racks views).
- **Contained**: caps and knobs carry a short shadow inside their own bounds; black keys on the deck.

Never on menus, popups or cards; never as a separator.
