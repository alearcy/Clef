---
name: Tool row
kind: view
kit: ToolRow, ToolButton, Icon
status: mixed
source: [Source/MainComponentLayout.cpp, Source/Arrangement.cpp]
components: [tool-button, menu-button, scroll-zoom-bars, glyph-toggle]
snapshot: snapshots/tool-row.png, snapshots/step-input.png, snapshots/glue-tool-row.png
---

# Tool row

The 28-pixel row above the arrangement and piano roll keeps the fits at
the right of the first line. ToolRow lays out whole groups 12 px apart.
The arrangement uses more compact fields below 990 px. Groups that
would hit the fits wrap with a 4 px vertical gap. Leave 8 px above the
ruler below the last line. Snap and Length use 12 px secondary text.

Left: Select, in the arrangement only Range (D112,
the `range` glyph, `X`), Draw, Paint, Erase,
Scissors (D92), Glue (the `glue` glyph, `J`: D79 in the arrangement; in the roll a click joins a note to the next note of
its pitch, or glues a multi-note selection), Shape (sine glyph, `peacock` while armed) and the "Shape: Sine · Grid ▾" menu button. Then the snap
controls: the arrangement shows the project grid after a `secondary` "Snap" label; the roll its value
and feel boxes. Right end: `fitWidth` and `fitHeight` glyphs (lit `accent` while pressing again
returns to the previous view). D121: in the Editor the roll's row takes the arrangement row's place. The arrangement's row adds, after the snap
tools, right after Paint, the D77 **Show Gain Lines** toggle (the `gainLine` glyph, lit `accent` while on). Arrangement and roll tool
states are independent; both rows keep the same order. After Snap the arrangement adds the D112 Tab target: a
`secondary` "Tab to" label and a combo box (Zero crossing, Transient or part edge; the latter by default).

**Heights** (composer, 2026-11-12): every bodied control of a tool row — menu buttons, combo boxes,
toggle and text buttons, chips, fields, the readout well — is `metrics::controlHeight` (24) tall,
centred in the 28-pixel row; only the tool, fit and close glyphs keep their 28-pixel `toolTarget`
square. The piano roll's row: tools, the Shape menu, SCALE and Fold (CHORD TONES retired 2026-11-13), then
the snap and length controls (Legato moved into the MIDI functions drawer, D102, 2026-11-13); the
Selection readout sits right before the fits.

**Step input** (D103, composer 2026-11-12): the **STEP** chip (52 wide, `peacock` while on) follows
Length. While it is on, Length gives its place to the step controls: the step length menu
(64 wide, "1/8 ▾", STEP is its caption), the triplet and dotted [glyph toggles](../components/glyph-toggle.md)
and "Velocity: Keyboard ▾" (140 wide: From keyboard, Fixed values, Other…). The status row shows the
step state and the rest, tie and back keys with their live bindings. Snapshot `step-input.png`.
