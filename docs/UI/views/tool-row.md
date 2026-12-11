---
name: Tool row
kind: view
reference: ToolButton, Icon
status: mixed
impl: app
reference-source: [Source/MainComponent.cpp]
components: [tool-button, icons, menus, search-field]
snapshot: snapshots/egui/t59-arrangement-1024.png, snapshots/egui/t59-edit-760.png
---

> **Legacy reference (C++).** The symbols and code here describe the original Composer
> implementation; they are not in this repository and are not an API. Clef builds this in
> Rust + egui. See [README](../README.md) and the [UI contract](../contract.md).

# Tool row

## Clef T59 shared editing toolbar

The toolbar stays under the transport when switching between Arrangement and Edit. It combines
track search and creation, the Arrangement and Edit glyphs, then Pointer, Draw, Spray, Eraser,
Glue, and the waveform menu glyph. Pointer starts active. The active tool uses the tool-button
accent, and each glyph exposes a tooltip and accessible name. The waveform popup lists Sine,
Square, Triangle, Saw Up, and Saw Down. It opens Volume and Pan lanes beneath selected
source tracks in Arrangement and targets MIDI CC lanes in Edit.

The right-aligned arrangement fits remain visible while space is available. The edit toolbar
stays visible with the track list at 760 points. The Edit viewport owns its snap, follow, MIDI
functions, fit, and detach controls.

See the [T59 specification](../../specs/T59-editing-toolbar.md) and
[Arrangement](../snapshots/egui/t59-arrangement-760.png) and
[Edit](../snapshots/egui/t59-edit-760.png) gallery renders.

## Legacy layout reference

The 28-pixel row above the arrangement and above the piano roll. Left: Select, Draw, Paint, Erase,
Shape (sine glyph, `peacock` while armed) and the "Shape: Sine · Grid ▾" menu button. Then the snap
controls: the arrangement shows the project grid after a `secondary` "Snap" label; the roll its value
and feel boxes. Right end: `fitWidth` and `fitHeight` glyphs (lit `accent` while pressing again
returns to the previous view); in the lower panel also the close glyph. Arrangement and roll tool
states are independent; both rows keep the same order.

**Heights** (composer, 2026-11-12): every bodied control of a tool row — menu buttons, combo boxes,
toggle and text buttons, chips, fields, the readout well — is `metrics::controlHeight` (24) tall,
centred in the 28-pixel row; only the tool, fit and close glyphs keep their 28-pixel `toolTarget`
square. The piano roll's row: tools, the Shape menu, a 1-pixel `divider`, SCALE (CHORD TONES retired 2026-11-13), then
the snap and length controls (Legato moved into the MIDI functions drawer, D102, 2026-11-13); the
Selection readout sits right before the fits.

**Step input** (D103, composer 2026-11-12): the **STEP** chip (52 wide, `peacock` while on) follows
Length. While it is on, Length gives its place to the step controls: the step length menu
(64 wide, "1/8 ▾", STEP is its caption), the triplet and dotted [glyph toggles](../components/glyph-toggle.md)
and "Velocity: Keyboard ▾" (140 wide: From keyboard, Fixed values, Other…). The status row shows the
step state and the rest, tie and back keys with their live bindings. Snapshot `step-input.png`.

## Clef T41 arrangement tool row

The arrangement's 28-point row sits under the transport, above the arrangement. Over the track
headers (the header width): **+ Track** (Add Instrument Track) and a [search field](../components/search-field.md)
"Find tracks" that filters the track rows by name, case-insensitive; Escape or the clear glyph
shows every track again. Over the lanes: Snap and the Fit Width / Fit Height glyphs.

The fit glyphs are toggles in both rows (arrangement and piano roll): the first press saves the
view and fits, the glyph turns `accent`; a second press restores the saved view. A manual zoom of
that axis ends the fit and discards the saved view (`arrangement::FitToggle`).

### T41 round 2 order

Over the track headers: the track search, then the create glyph (`CREATE` "+", 24 points like the
field; opens New Tracks…). The fit toggles sit at the right end of the row. Snap moved to the
[transport](transport-bar.md).

## Clef T41 round 3

[T41 round 3](../../specs/T41-session-window-layout.md#round-3--gui-review-2026-11-22): the arrangement tool row is hidden while the lower panel is at full height. The piano roll's
tool row puts its fit toggles right-aligned before the lower-panel controls (S5).
