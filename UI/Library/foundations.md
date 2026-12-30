---
name: Foundations
kind: foundations
kit: composer::style::colours, composer::style::metrics, composer::style::roll
tokens-file: UI/ComposerStyleKit/tokens.json
---

# Foundations

The default look is **Composer Dark**; UI16 adds **Composer Light** and **Composer Grey**, sharing the
same layout, controls, typography and visual hierarchy with live switching across open Clef windows.
Minimal, calm and dense, with flat faders and precise counters giving it character. Near-black petrol-tinted
surfaces in Composer Dark, neutral light-grey surfaces with dark text in Composer Light, and neutral
charcoal surfaces with grey accents in Composer Grey. Large areas stay quiet. No heavy bevels, glossy
panels, decorative cards, neon, gradients for decoration or stock JUCE looks. It is a native desktop
workstation, not a web page: no CSS, no HTML implementation, no web fonts.

All sizes are JUCE logical pixels (the platform scales them). Values below are checked against the
C++ by the kit tests; if they disagree, the C++ wins and this file must be fixed.

## Colour roles

Use the role, never the hex. In `Source/` the roles are `composer::palette::<role>`
(`Source/ComposerTheme.h`); inside the kit they are `composer::style::colours::<name>`.

| Kit name | App role | Hex | Use |
| --- | --- | --- | --- |
| background | background | #101A1C | Window and gaps between strips/regions |
| panel | surface | #172326 | Panels, headers, strips, drawers, menus' hosts |
| canvas | canvas | #111C1F | Editing surfaces: timeline, roll grid, rack graph |
| field | field | #1F2F32 | Controls: buttons, fields, chips, menus, slot rows, selected list rows (1.16:1 on panel, the lightest that keeps danger and disabled text above their floors) |
| text | text | #E3E8E5 | Primary text and glyphs |
| secondary | secondary | #A4B5AE | Captions, units, inactive values, shortcut hints |
| disabled | disabled | #74847D | Disabled text and glyphs, unavailable data (3.5:1 on field) |
| accent | accent | #78B5AA | Active control glyph, focus, selection edge, play lamp, audio pins |
| peacock | content | #336A64 | Filled active control (primary button, lit segment, lit chip and every lit transport button: READ, 1 BAR, TAP, MONITOR FX), highlighted menu row, default content; text on it 5.0:1 |
| oxblood | selection | #882820 | Selected points and segments fill, mute lamp, FX role accent (piano-roll notes: white outline since 2026-11-13) |
| danger | danger | #C7847C | Readable error/destructive text, record lamp, Write mode, punch |
| solo | — (kit) | #D8B23C | Solo lamp (dark label) and the Loop button and locator-band row |
| divider | divider | #2B3B3D | Menu and call-out edges, separators, a disabled control's edge. Never a region rule |
| grid | grid | #243236 | Beat and subdivision lines |
| barLine | barLine, controlEdge | #3A4D50 | Bar lines, dashed empty-node edges; as `controlEdge` the hover edge of field controls and the checkbox box (1.8:1 on panel) |
| rollGrid, rollBarLine | rollGrid, rollBarLine | grid at 45 %, barLine at 60 % | The piano roll's beat, subdivision and bar lines over the pitch rows (and the articulation lane's grid) |
| cap | cap | #CCD3D1 | Neutral cap colour |
| capLight | — (kit) | #EDF1EF | Light detail ink |
| capDark | modulation | #8C9994 | Modulation cables and arcs, LFO curves |
| globalHeader | globalHeader | #203034 | Global band (tempo, markers, arrangement) headers |
| globalLane | globalLane | #203034 | Global band lanes |
| automationHeader | — (kit) | #070D0F | Recessed lane headers under a track (automation, takes, CC) |
| automationLane | — (kit) | #0C1416 | Recessed lane bands |
| automationOutside | — (kit) | #070D0F | Region lane outside every part |
| outOfScale | — (kit) | #C75A50 | Piano-roll row outside the scale in force (D06.3, revised 2026-11-13): a 3-pixel edge at the row's visible left, the row tinted at 5 % |
| sidechain | sidechain | #A98BD0 | Sidechain outlines, pins and cables only |
| midi | midi | #C08A4E | MIDI pins and cables, velocity bars in nodes, range bands |
| create | create | #E0913A | The track band's "+" (create a track) only (D101) |

`roleColour(role)` in `ComposerTheme.h` gives routing channels their accent: FX oxblood, bus peacock,
master accent, tracks secondary. Role accents tint only a name box, a fader cap and cables, at 10 %
when used as a wash.

### Appearance themes (UI16)

`composer::style::Theme` (`dark`, `light`, `grey`) updates the live `colours::*` / `palette::*`
references, refreshes registered `LookAndFeel` instances and open Clef windows immediately, and is
stored as an application preference independent of projects.

| Role | Composer Dark | Composer Light | Composer Grey |
| --- | --- | --- | --- |
| background | #101A1C | #E4E6E6 | #181A1B |
| panel | #172326 | #F1F2F2 | #242627 |
| canvas | #111C1F | #EAEBEB | #1C1E1F |
| field | #1F2F32 | #D5DADA | #303334 |
| text | #E3E8E5 | #202829 | #E5E7E7 |
| secondary | #A4B5AE | #3D494B | #B6BABA |
| disabled | #74847D | #667173 | #848888 |
| accent | #78B5AA | #286C64 | #78B5AA |
| peacock | #336A64 | #286C64 | #336A64 |
| oxblood | #882820 | #A33329 | #8E2E26 |
| danger | #C7847C | #9B2C24 | #D48E86 |
| divider | #2B3B3D | #C1C7C7 | #3E4244 |
| grid | #243236 | #D3D7D7 | #2D3032 |
| barLine | #3A4D50 | #A8B0B0 | #4F5456 |
| selectedPart | #BCDDE4 | #B9E4EE | #BCDDE4 |

`selectedPartMuted` is `selectedPart` moved 60 % towards `canvas`. `barShade` lies over the canvas on every
other bar of the arrangement grid: black at 10 % on Dark and Grey, #202829 at 2.4 % on Light: just enough to tell the bars apart, never a visible stripe.

Text on filled `peacock` or `accent` controls uses `foregroundFor(fill)` so every theme meets at
least 4.5:1 contrast. Piano-roll black keys stay dark on Composer Light, and white pitch rows stay
lighter than black pitch rows. Native window chrome, native dialogs and third-party plugin editors
keep their own appearance.

### Track colours

Nine muted hues (`colours::tracks`), minimum pairwise CIELAB distance 19.4, each with at least a
4.9:1 label: Peacock #2E7D6E, Ochre #A8703A, Slate blue #4A6BA8, Lavender #8B6FA8, Sage #5E8F62,
Oxblood #A83C2C, Steel blue #6E9AB8, Brass #8F8A34, Dusty rose #B06A7C. Users may also choose any
colour through the [colour picker](components/colour-picker.md) — never a fixed swatch list.

A track colour appears on: the 4-pixel stripe at the left of its arrangement header, its parts,
unselected notes, velocity bars, controller curves, folder previews, the mixer name box tint. It
never washes a track header, channel strip or mixer strip background. A child without a colour
shows its nearest coloured folder's.

### Voice colours

Eight light hues (`colours::voices`, D154), one per role of a voice, minimum pairwise CIELAB distance 18, each with a
4.5:1 dark label: Melody #DB8A72, Second #D9AE52, Third #C48BC4, Middle #86B878, fifth #C9D3A0, sixth #B09A8C,
Tenor #5FB4BC, Bass #8FA5DE. They colour the notes, keys and [numbers](components/voice-number.md) of the
[Orchestra view](views/orchestra.md) and nothing else. The number is always shown beside the colour.

### Lamps and state colour

- Mute, solo, freeze and disable are the filled lamps of headers and strips: mute oxblood, solo yellow with a dark
  label, freeze (D81, the composer's choice) `accent` with a dark snowflake, disable (D83) `secondary` grey with a
  dark power glyph.
- The transport owns the two global lamps: play accent green, record danger red, painted as the
  glyph's own colour while running or recording. A lit lamp stays lit while its button is disabled.
- Loop is the third lamp: yellow (`solo`) on the transport button and the locator-band row.
- Every other active glyph is accent (tools, punch, metronome, fit buttons). Never turn a lamp
  into a filled tile, border or underline (the freeze and disable buttons are the exceptions above).
- Selected piano-roll notes keep their track colour with a white (`capLight`) outline (composer,
  2026-11-13); the arrangement's inline notes are filled white when selected; points and segments take the oxblood selection fill; arrangement parts keep their colour and
  add an outline/handles. The interface accent never follows the selected track's hue.
- Label colour on any fill comes from `foregroundFor(fill)` (`foregroundOn` in the app): relative
  luminance picks dark or light. Never hard-code white on a track colour.

## Typography

System sans (SF Pro on macOS, its 700 weight for bold), resolved by the kit `LookAndFeel`; no
surface may fall back to Lucida Grande or ship a web font. `composer::style::font(size)`.

| Token | Size | Use |
| --- | --- | --- |
| heading | 13 | Bold panel titles and track names, regular popup rows and list names |
| body | 12 | Buttons, editable values, shortcuts and control text |
| small | 11 | Labels, ruler rows, bold section headings, secondary details, chips and scale values; the smallest text |
| — | 16 / 14 | Seven-segment position / device readouts |

**Nothing is smaller than 11** (D145). Where 11 does not fit, the room grows; a text whose size follows the zoom is hidden when its
row is too low. Only letters that are part of a glyph (the "A" of automatic monitoring, the "!" marks) take
`metrics::glyphMark` (9), beside music engraving and the seven-segment counters. `ProjectSessionTests --interface-scale`
reads the sources and fails on a smaller literal size.

**Interface scale** (D145). The composer enlarges the whole interface to 110, 125 or 150 % (Settings › Appearance). Every size
in this library is in Clef's own units at 100 %: draw at them and never multiply by the scale. Third-party plugin editors keep
their own size; a component that holds one undoes the scale (`interfaceScale::Dependent`, `Source/InterfaceScale.h`). At 150 %: `snapshots/interface-scale-150.png`.

Numbers that the composer reads (dB, ms, samples, beats) always carry their unit and stay readable
beside the control; nothing is truncated — a node or column grows instead, and an ellipsised name has
a full tooltip.

**Text is never squeezed** (UI11). The kit `LookAndFeel` sets the minimum horizontal scale to 1: text
that does not fit keeps its shape and ends in "…". `style::TooltipWindow` shows the whole text of a
button or label that has no tooltip of its own.

**Shortened track names** (D144). In the track headers and the mixer a name that does not fit is abbreviated by
`style::shortenName` (one line) or `shortenNameLines` (up to two), never cut at its end: "Vln. I Leg.", "Vln. II Leg.".
Violins, violas, cellos, contrabasses and contrabassoons take `Vln.` `Vla.` `Vc.` `Cb.` `Cbn.`; then the longest words lose
letters, down to three and a full stop, then further without stops. Numbers and Roman numerals are never cut; "…" in the
middle is the last resort. The full name is in the tooltip.

## Metrics

Window and chrome (`composer::style::metrics`):

| Token | Value |
| --- | --- |
| body / small / heading (font) | 12 / 11 / 13 |
| toolTarget | 28 |
| controlHeight | 24 |
| toolGlyph | 18 |
| controlRadius | 4 |
| panelRadius | 6 |
| sectionGap | 12 |
| nesting | 16 |
| stripe | 3 |
| channelWidth | 92 |
| channelGap | 1 |
| minimumHeaderWidth | 160 |
| folderHeight | 24 |
| transportHeight | 46 |
| menuBarHeight | 28 |
| inspectorWidth | 208 |
| statusHeight | 24 |
| tabHeight | 28 |
| workspacePadding | 12 |
| minimumWindowWidth | 1024 |
| minimumWindowHeight | 640 |
| railWidth | 2 |

Piano roll (`composer::style::roll`):

| Token | Value |
| --- | --- |
| keybedWidth | 56 |
| rulerHeight | 24 |
| pitchRowDefault / Minimum / Maximum | 12 / 6 / 24 |
| handleWidth | 3 |
| playheadWidth | 1 |
| velocityLaneHeight | 72 |
| controllerLaneHeight | 64 |
| laneMinimumHeight / laneMaximumHeight | 24 / 240 |
| laneGutterHeight | 4 |
| laneHeaderButton | 14 |
| velocityBarWidth | 3 |
| minimumGridPixels | 7 |

Ordinary field controls use `controlRadius`. The two channel surfaces share `sectionGap`. Track heights step through the D18 presets
(Micro 24, Mini 30, Normal 38, Big 76, Jumbo 152); a resize drag snaps to the nearest.

## Depth

Modern Studio (UI17) uses flat surfaces across all themes. The transport and
track headers cast no shadows. Keep the 12 px workspace margins clear. Use
8 px panel insets and 4–6 px between related controls where space permits.
Compact columns retain their own insets to preserve hit targets.

- Buttons, fields, parts and notes share a 4 px radius (`controlRadius`); a shape lower or narrower
  than 8 px rounds to half its side. Buttons and fields use a body 2 px shorter
  than the hit target for baseline alignment. Leave the bottom strip clear.
- Use fill for state, `controlEdge` for hover, `accent` for focus and
  `panel` with a `divider` edge for disabled controls.
- Sliders and knobs use flat colour and contrasting indicators. See
  [shadows](components/shadows.md) for floating content.

## Separation

**Never separate regions with a rule.** No long thin line between chrome rows, panels, the channel
strip and the arrangement, or between rolled surfaces. Surfaces already differ: use margins and
background roles. A line is allowed only as a
control's own edge (field or meter outline, fader travel slot, meter ticks, fader index), a menu
separator, and a bounded hierarchy guide inside a track header. Sections inside a panel are grouped
with spacing, never section rules. Leave a 12 px workspace gap after the global lanes.
The pinned block retains its 2 px seam.

## States

| State | Rendering |
| --- | --- |
| normal | Role colours as specified per component |
| hover | Glyph or text tone lifts slightly; rows lift to `field`. Field controls show their hover edge. Fades in and out (`fast`, [Motion](#motion)) |
| down | Glyph tone deepens |
| active / on | Glyph turns `accent` (or its lamp colour); filled controls use `peacock` |
| selected (row, header, strip) | The [selection edge](components/selection-edge.md): 1.5-pixel `accent` at 80 % inside the bounds; headers and strips keep `panel`, text-only rows add `field` |
| selected (content) | Arrangement parts: `selectedPart` content under a title band in the track colour ([arrangement](views/arrangement.md)); piano-roll notes: white outline over the track colour; inline notes: white fill; points, segments: oxblood fill |
| focus (keyboard) | A separate focus circle or ring, only for keyboard navigation (`showsFocusRing`: a focus given by a click draws none, since the click already changes the control's state and colour; text fields keep their focus edge while typing); never used as selected decoration |
| disabled | `disabled` colour, still semantically disabled for accessibility |
| unavailable data | Dash or "unavailable" in `disabled`/`secondary`, never a fake value |
| destructive | Menu entries starting with Delete, Remove, Clear (and Replace/Write where marked) in `danger` |

Contrast (kit-tested): primary and secondary text at least 4.5:1 on every surface, text on
`peacock` at least 4.5:1, active non-text glyphs at least 3:1, `disabled` at least 3.5:1 on `field`
(readable but clearly below `secondary`), and the hover edge at least 1.8:1 on `panel`.

## Motion

UI13, `composer::style::motion` (`ComposerStyleMotion.h`, on `juce_animation`), durations in
`tokens.json` `motion`:

| Token | ms | Use |
| --- | --- | --- |
| fast | 120 | Hover, press, lit and focus fades; exits of dialogs, removed notes, parts and cables |
| base | 180 | Menus and dialogs in, tab and project cross-fades, notes and parts added, cables drawn, zoom commands and fits |
| slow | 250 | Drawers and the mixer panel opening, closing and changing height; view switches (D121) |

- One ease-out curve, cubic-bezier(0.2, 0, 0, 1), for entries and moves; ease-in, cubic-bezier(0.4,
  0, 1, 1), for exits. No springs, bounce or overshoot.
- The model changes at once; only the picture interpolates. Input during a transition acts on the
  final layout, and a new target retargets from where the picture is (`Tween`).
- A press lands at once and lifts with a fade. Wheel and trackpad zoom, scroll, drags, marquees and
  divider drags stay one to one with the pointer; a window resize never animates.
- macOS Reduce Motion makes every move instant and keeps the `fast` colour fades.
- One motion repeats: the translucent light of background work and of the update pill ([sheen](components/sheen.md), D147).
  Reduce Motion removes it.
- Off screen (renders, snapshots, tests) every transition lands at once, so snapshots stay
  deterministic. Above 500 notes or parts a change is instant.
- Not animated: the playhead, meters, audio-driven displays, scrolling during playback, plugin windows. The playhead and
  continuous scrolling move with the engine on every display frame (D143); only the catch-up that centres a playhead away
  from the centre glides, over `slow`.
- Use the kit: `motion::shown` for state fades in a painter, `Tween` for a value, `crossFade` for a
  content switch, `reveal` for a view that opens out of a region (D121), `fadeIn` for a window or overlay. No ad-hoc timers.
  `crossFade` and `reveal` blend a before and an after picture on an opaque overlay: the content
  under them is not repainted per frame, so what changes during the switch should land at once.
  `showLive` keeps the new content live under `reveal`'s fading picture (UI14): the Sequencer ↔ piano roll switch
  uses it, so the ruler's zoom glides and the grid widens or narrows; it costs one live frame per vertical blank.

## Pointer

The armed tool is the cursor over editing surfaces (pencil, brush, eraser from `toolCursor`), drawn
dark with a white halo (matching macOS pointers and the stretch cursor); Select keeps the platform arrow. Resize edges, the ruler hand and text fields keep
their own cursors; Control over a part's edge band shows the kit's stretch cursor (D71, [icons](components/icons.md)).

## Interaction conventions

- A level control returns to its documented default on double-click and on Option-click.
- Alt bypasses snap on every drag; Escape cancels a drag or staged preview.
- A completed gesture is one undo step; view state (fold, visibility, sizes, scroll) never creates an
  undo step and never dirties the document unless stated.
- Context menus are short projections of the command registry; command search covers discovery.
  Never hide frequent editing behind deep menu trees.
- Numeric parameters are [value sliders](components/fader.md#value-slider): drag, ⇧-drag fine, double-click the value to type it, double-click the travel to reset. Never a bare input field for a number (composer, 2026-11-13).
- Native text fields keep native editing (selection, clipboard, IME).
- OS window chrome, native file dialogs and plugin-owned editors are never restyled.

## Commands

Every user action is a command in the shared registry (`Source/Commands.*`, `MainCommands.cpp`):
listed in Actions / keyboard shortcuts and in Commands search, with a user-assignable keystroke,
context-aware enablement, and the live binding shown in menus and tooltips (omitted when unbound).
A button, glyph, chip or menu row invokes a command; it never carries private behaviour.

## Accessibility

Every control has an accessible title and description; glyph-only controls name themselves in their
title and tooltip. Labels are available independently of colour. Keyboard focus order follows the
visual order; Tab walks inline-renamable names in row order.
