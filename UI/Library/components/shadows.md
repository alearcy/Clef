---
name: Shadows
kind: component
kit: composer::style::paintLiftShadow, composer::style::paintOverlapEdgeShadow
status: kit
tokens: [background]
used-in: [piano-roll, arrangement]
snapshot: snapshots/kit-gallery.png
---

# Shadows

- **Lift**: under notes or parts while a move drag displaces them; paint it, then the lifted shapes.
- **Part overlap cut (D152)**: `paintOverlapEdgeShadow` casts a soft 10-pixel linear shadow (dark: `black` 42 % → 0 % plus a 1-pixel 55 % edge hairline; light: 24 % → 0 % plus 30 % hairline) from an overlapping top part's left and/or right cut edge onto the exposed part underneath, clipped strictly to the lower part's rounded rectangle. Omitted on an audio edge with an active D70 crossfade and on adjacent non-overlapping parts.
- **Keys** retain a faint local cue on the piano keyboard.

Keep the transport, fixed columns, fields, faders and knobs flat. Native popup
windows may use the platform shadow. Never use a shadow to separate panels.
