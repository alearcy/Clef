---
name: Icons
kind: component
kit: composer::style::Icon, drawIcon, drawTrackIcon, trackIcon, toolCursor, toolCursorImage, stretchCursor, stretchCursorImage
status: kit
tokens: [text, accent, secondary, disabled]
used-in: [tool-row, transport-bar, track-header, mixer, fx-rack, side-drawers, scroll-zoom-bars]
snapshot: snapshots/kit-gallery.png
---

# Icons

## Application identity

The [Clef logo](../../Brand/Clef-Logo.svg) uses the B3 tenor clef and B5 horizontal lines.
The [macOS icon](../../Brand/Clef-Dock.svg) keeps the Composer Dark colours `peacock`,
`text` and `solo` in every theme. The yellow line is the fourth staff line from the bottom.
Use the [small drawing](../../Brand/Clef-Dock-Small.svg) at 16 and 32 physical pixels.
The [box](../../Brand/Clef-Installer.svg) is reserved for the installer.

## Purpose
One vector glyph set for every glyph-only control. Glyphs carry no fill tile, border or label.

## Anatomy
`enum class Icon`: select, draw, erase, paint, folder, chevronRight, chevronDown, plus, close, play,
stop, record, rewind, loop, settings, metronome, punch, minus, fitWidth, fitHeight, marker,
arrangement, chain, chainBroken, sendPre, sendPost, panelLeft, scissors, conductor, shape, capture,
search, warning (D88: a triangle with its mark, drawn in `danger` for a quarantined plugin), chord
(D06: three stacked note heads on a stem, the chord lane's header glyph), hidden (D101: an eye
crossed out, a view-preset-hidden track shown by a search), triplet and dotted (D102: a bracket over
a 3, and a note with its dot — the feel toggles of the MIDI functions drawer and step input), trackMidi
transpose (D78: an arrow up beside an arrow down, the Transpose lane and, crossed in `danger`, a track that plays as written), gainLine (D77: a line dipping between two ringed points, the Show Gain Lines toggle) and trackAudio (D100: a keyboard with two black keys and a five-bar waveform, the track kind leading the
name in a track header, drawn in `secondary`; never a lamp), and reverse (D72: an arrow running back to a start
bar, the reversed audio part's name-row badge in the part's ink at 75 %, 11 px), muted (D106: a speaker
crossed out, after a muted part's name), layers (D106: two stacked parts, the "N muted below" badge of a
part that covers muted pieces) and glue (D79: a glue tube tilted 45°, nozzle down-left, one solid drop at its tip; the
arrangement's Glue tool, its cursor hotspot on the drop).
range (D112, updated 2026-12-28: a classic single vertical I-beam with top and bottom serifs, the Range tool and its cursor).
`drawIcon(g, icon, area, colour)` strokes the glyph into `area`.

Compact navigation uses `sequencer` (three clip rows), `editor` (notes
beside keys), `racks` (two rack units), `orchestra` (one line that divides into
three, D154), `mixer` (three faders), `visibility`
(open eye, counterpart to `hidden`, for the D153 Visibility drawer), `assistant`
(speech bubble) and `folder` (Browser). [Navigation](tabs.md) supplies
the active fill. Tools retain bare glyphs.

## Disclosure arrows (UI19)
Every expand/collapse arrow is the kit chevron: `drawDisclosure(g, area, open, colour, size)` (chevronRight closed,
chevronDown open) at 16 px in list rows, headers and node folds, 14 px in tight places (take-lane menu, Render
folders, assistant call rows, the REC mode chip). The CC Remap node's "from, to" mark is the closed
chevron too, 14 px in `secondary`. `text` colour at rest, `accent` on hover, `disabled` when off. A
glyph-only opener is `style::DisclosureGlyphButton` (`setOpen`); a row opener with a name is drawn by the row. Never a
▸ or ▾ character: at 10 px it reads as a dot. Menu buttons keep "▾" in their label text; the kit draws it as this chevron
(`drawMenuCaption`, also used by the ComboBox and by custom captions), so never paint that character with `drawText`.

## Instrument output (D150)
`Icon::trackOutput`, an arrow leaving a box, is the kind glyph of an instrument's output channel, where MIDI and audio tracks have
`trackMidi` and `trackAudio`. A channel whose output is missing shows the warning glyph in `danger` instead.

## Metrics
18-pixel glyph inside a 28-pixel target (`toolTarget`) for tools and transport; 14-pixel glyphs in
lane headers (`laneHeaderButton`). Cursors are 26-pixel artwork with a dark halo.

## States
Colour is the only state: `text` normal, a lifted tone on hover, `accent` (or lamp colour) active,
`disabled` disabled.

## Behaviour
`toolCursor(icon)` returns the cached cursor for draw, paint, erase, scissors, shape, glue and range; select returns the platform
arrow. `toolCursorImage` gives the same artwork for documentation.
`stretchCursor()` (D71) is the part-edge stretch pointer shown while Control is held over a part's edge band:
a horizontal double arrow with a compressed zigzag in the middle, black (1.6 px) on a white halo (3.6 px) like
the platform's resize cursors, 24 points drawn at 2× (`stretchCursorImage`, 48 pixels), hotspot at its centre.

## Track icons (D149)
The second set, for what a track or folder *is*: 137 original drawings in 12 families, 88 of them also as an ensemble
(`snapshots/track-icons.png`). `drawTrackIcon(g, id, area, colour)` (`ComposerStyleTrackIcons.h`) draws one in the largest
square centred in `area` and returns false for an identifier it does not know, so the caller draws its kind glyph instead.
- An icon is a text identifier that projects store ("violin", "violin.ensemble"): never rename or reuse one.
- An ensemble is two copies at 82 %: the rear one at 62 % opacity, cut away around the front one. Instruments drawn on the
  rising diagonal put the rear copy up and left, the others up and right.
- One colour, `secondary` on tracks and the folder's own colour on folders; 16 px in headers, 20 px in the mixer and channel strip, 26 px
  in the [picker](callout.md#track-icon-picker-d149-sourcetrackiconpickerh).
- `trackIcon::all()`, `families()`, `matches()` (the search) and `fromName()` ("Horns 1-4" gives the horn ensemble) share one table of
  English and Italian names.
- The drawings and the names are generated: edit `UI/Mockups/D149/make_icons.py` (drawings) or `make_kit.py` (names), run both, and never
  edit `ComposerStyleTrackIconData.inc` by hand. A new icon stays inside the 20 × 20 grid; the kit test checks it.

## Do / Don't
- Do add a new glyph to the kit enum and `drawIcon`, with a test, when a surface needs one.
- Don't draw a glyph inline in an app component (today `DetachButton`, `PowerButton`, `TapButton`
  and `TrackStateButton` still do; UI10.3 moves them into the set).
- Don't use emoji or text characters as glyphs, except the documented ▾ ▸ ✕ ~ ◆ marks in chips and
  menus.

`freeze` (D81): a snowflake, three crossing arms with a tick at the top and the bottom; in the freeze button and the freeze point row.
