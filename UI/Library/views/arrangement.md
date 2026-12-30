---
name: Arrangement
kind: view
kit: paintFolderPreview, folderPartBounds, paintGlobalHeader, trackBandHeight, SearchField, paintMatchHighlight, paintRangeOverlay, paintLiftShadow, paintNote
status: mixed
source: [Source/Arrangement*.cpp, Source/GlueRenderBar.h, Source/ArrangementLane.cpp, Source/MarkerLanes.cpp, Source/ChordLane.cpp, Source/TransposeLane.cpp, Source/TempoLane.h, Source/AudioImportViews.h]
components: [note, range-overlay, shadows, chip, colour-picker, scroll-zoom-bars, search-field, menus, notice-box, callout]
views: [track-header, timeline-rulers, track-lanes, tool-row, chord-lane, transpose-lane]
snapshot: snapshots/arrangement.png
---

# Arrangement

## Anatomy, top to bottom
1. [Timeline rulers](timeline-rulers.md) with the locator band.
2. **Global band**: tempo, marker, [chord](chord-lane.md), [transpose](transpose-lane.md) (D78) and arrangement lanes. Headers painted by `paintGlobalHeader`
   (`globalHeader`, the lane glyph, uppercase caption), lanes on `globalLane`. The arrangement track is a 24-pixel lane of rounded blocks in their colour, with a
   chain chip (welded/broken), LIST and "+" right-aligned in its header; marker headers carry "+".
   The rulers and global lanes share a continuous surface with 6 px outer corners.
   Their role colours match within each theme and contrast with the editing canvas.
2a. **Track band** (D101): the sticky 42 px band includes a 12 px workspace gap and
   a 30 px `panel` strip with rounded upper corners. The vertical divider skips both.
   In the
   header column the [search field](../components/search-field.md) ("Find track", ⌘F right-aligned; 6 px inside the
   column), then a flat `plus` glyph in `create` orange (never confused with a lane's "+"), in the
   global lanes' "+" column, that opens the Tracks menu's creation commands (New MIDI, New Audio, FX, Bus, separator,
   Add Multiple Tracks…) with live bindings (`trackCreationMenu::build`, shared with the D100
   empty-space menu). While filtering, "N of M tracks · Esc clears" sits in
   `secondary` beside it, and an empty result reads "No tracks match "…"". Enclosing folders show open.
3. **Pinned block**: pinned root tracks and folders, sticky under the band, ending in a 2-pixel seam.
4. Track rows ([track header](track-header.md) + timeline) with their [lanes](track-lanes.md). A header dragged within 24 px of
   the top or bottom of the visible rows, or past it, scrolls them until the pointer comes back or the list ends.
5. Bottom block: buses, FX returns and master, sticky at the bottom of the view; the music scrolls under it (a view too short for both lets it follow the content).

## Timeline
`canvas` with the project grid (`grid`, bar lines `barLine`, nothing closer than 8 pixels). The fixed column meets the canvas without a shadow. Subdivisions use 45% grid ink, meter beats full grid ink. Every other bar is
darkened with `barShade` (zoomed out, every other group of bars between two lines); the bottom block continues the same grid and shading. Parts
have the button's 4-pixel corners (`controlRadius`), keep their track colour and carry their name in a 16-pixel title band closed by a 1-pixel line, its capitals centred between the band's top and the line. A selected
part, alone or with others, keeps the band in the track colour with a bold name, and its content turns
`selectedPart` (one neutral light blue on every track) with dark notes or waveform and a 1-pixel edge in the
track colour. A muted or missing part takes the quieter `selectedPartMuted`. A part under 28 pixels high has
no band: selected, it turns whole inside a 2-pixel edge in the track colour. A MIDI part resizes
from a 6-pixel right end band on the project grid (Alt free; a trim that would cut a note is refused with a
status message) and trims non-destructively from its 6-pixel left edge band (snapping to the project grid, Alt free;
shortening hides earlier notes via clip offset with the same 22 % trimmed-away preview and peacock readout as audio,
lengthening reveals them or opens empty pickup space down to beat 0). Folder stripes carry members' parts as dimmed miniatures (45 %), one band per
member, clipped to the stripe, never editable. When two parts overlap on the same track (MIDI or non-crossfaded audio),
each cut edge of the higher part casts a 10-pixel directional [overlap shadow](../components/shadows.md) onto the exposed
stretch of the lower part (`snapshots/part-overlap-shadow.png`; omitted on an audio edge carrying an active D70 crossfade,
and on touching parts that do not overlap). A Select drag from empty space draws the
[range overlay](../components/range-overlay.md); a click there, or Esc, deselects every part. Parts lift with a shadow while dragged. Cmd-drag copies instead (the part, or the whole selection when the pressed part is in it, to any track that takes it): the originals stay drawn at 35 % of their track colour with a 1-pixel edge under the lifted copies; Cmd-click without a drag still toggles the part. With Select, Cmd on empty space of a MIDI track shows the pencil and draws a part; on an inline note it shows the macOS copy cursor and drags a copy, on empty inline rows it draws a note; in an automation lane it draws off every point (D156). Shift extends a marquee. Dragging a selected track's header moves every selected track with it, in their order; a click without a drag selects that track alone.
- **Several selected tracks** (composer, 2026-12-17): a gesture on a part of one of them acts on all of them, in one
  undo step, and leaves them selected. A move and a fade in take the parts that start with it, a fade out the parts
  that end with it, Option-drag on a fade's curve the same parts; the scissors and Split at Playhead cut every part under
  the line, and Fade In to / Out from Playhead act on every audio part the playhead is inside. Linked parts are selected while
  pressed; a click without a drag selects that one part and its track. A part on another track is alone.
  Several selected parts fade together too, as they move and cut.
- Motion (UI13): parts an edit only adds fade in (`base`), parts it only removes fade out (`fast`);
  a move, a split or their undo do not. Zoom commands and Fit glide the view (`base`); wheel and
  trackpad zoom stay direct.

## Range selection (D112)
Approved boards: [Range Selection (D112)](https://claude.ai/artifact/55M3QaNcCScFYE5vXdboAP). Snapshots:
`snapshots/range-selection.png`, `range-cursor.png`.
- **Range**: the [range overlay](../components/range-overlay.md) (focused) on every row of its contiguous tracks, gaps
  included, and its stretch of the ruler in `accent` at 22 %. A `peacock` readout chip (the D70 fade chip) at the
  foot of the last row, left-aligned to the start: "3 tracks · 2.1.000 → 3.1.000 · 1.0.000".
- **Cursor** (zero length): a 1-pixel `accent` line on one row with 7-pixel caps; the chip at the top of the row
  reads position · clock time · the Tab target.
- **Status bar**: for a range, "Range N tracks", then Delete, Delete and close gap, Cut, Copy and Duplicate with
  their live bindings, and "Esc Clear". A cursor clears it.
- **Gestures**: the Range tool; with Select, Control + drag, or the upper half of a part when the part-zones setting
  is on (the Range glyph above, hand below). The Range tool's pointer is its glyph; Control keeps the arrow. Edge bands and fade handles keep trim, stretch and fade.

## Timeline selection (D113)
Approved boards: [Timeline Selection (D113)](https://claude.ai/artifact/MymSN641W82wXUy4i6uFmV). Snapshot:
`snapshots/timeline-selection.png`.
- **Selection**: one [range overlay](../components/range-overlay.md) (focused) from the top of the ruler to the foot of the
  rows, over the ruler, the global lanes and every row, from the label column rightwards, under the playhead. A `peacock`
  readout chip (the D70 fade chip) at the top of the rows, left-aligned to the start: "Timeline · 2.1.000 → 3.3.000 · 1.2.000".
- **Gesture**: a drag on the ruler. The pointer over the ruler is the Range glyph; within 5 pixels of the playhead it is
  the pointing hand, and a drag from there scrubs. A click without a drag locates the playhead on release. Locate and scrub land on the grid (the project grid at this
  zoom; Free leaves them free); Alt places the playhead freely.
- **Status bar**: "Timeline", then Delete, Delete and close gap, Cut, Copy and Duplicate with their live bindings, and "Esc Clear".

## Audio parts (D05)
Approved boards: [Audio Editing (D05)](https://claude.ai/artifact/YAjpNzUt5aBSYYRVLAejvM). Snapshots:
`snapshots/audio-parts.png`, `audio-trim.png`, `audio-drop.png`, `audio-import-progress.png`, `audio-refused.png`,
`audio-missing-notice.png`.
- An audio part keeps the part grammar: track-colour fill, the 11-px name top left in `foregroundFor(fill)`,
  the same 1-pixel selection outline as a MIDI part. The waveform replaces the notes, in `foregroundFor(fill)`
  at 75 %, in the area under the name. From the Big height (76) upward a stereo file shows each channel in
  its own half with a faint seam (the same ink at 25 %); below that the channels draw as one combined
  envelope. The waveform is a filled, anti-aliased outline through each pixel column's peaks (a 3-column max,
  then a 5-column average, quadratic curves between columns), never per-pixel min/max lines; silence is a
  hairline at the centre (smooth waveform refinement, [board](https://claude.ai/artifact/LrruWW7ssXFAu4AACZuzpf),
  variant A).
- **Missing file**: the track colour at 20 % with a 1-pixel outline in the track colour, no waveform, the
  `warning` glyph (11 px, `danger`), the name in `text` and " · Not found" in `danger`; from 34 px of height
  a second line "Plays silence · Relink Missing Audio…" in 11-px `secondary`.
- **Trim**: the left and right 6-pixel bands of an audio part resize it (Alt free). While the left edge drags,
  the audio being cut away shows at 22 % of the track colour with its waveform at 55 %, and a `peacock` readout
  chip (11 px, 18 high, 21 px above the part) reads "Start h:mm:ss.mmm · offset +s.sss s". Neither edge passes
  the file's start or end.
- **Drops** (Finder, Browser Audio): the target lane gets a 1.5-pixel `accent` outline; a 2-pixel `accent` bar
  marks the start from the first ghost to the last; each file is a dashed `accent` ghost (10 % fill) as long as
  its audio, captioned name · h:mm:ss.s. Files beyond the first sit on "New audio track" ghost rows (Normal
  height, `background`, a dashed `barLine` header with the audio glyph) directly below the target, or below the
  last track over empty space. With several files a `field` badge by the pointer reads "N files · bar B". Over a
  track that refuses audio there is no ghost: a `field` chip by the pointer gives the reason in `danger`, which
  the status line repeats on drop.
- **MIDI drops** (D119, `.mid`): the same ghosts, one per file track and channel, captioned name · N bars and as
  long as the bars they fill, on "New MIDI track" rows; the badge reads "N parts · bar B". On release, if the files
  carry project data, a [dialog](../components/dialog.md) titled "Import from “file”" says where the parts go and
  offers one checkbox per kind (Tempo, Time signatures, Markers), with Cancel and the primary Import. The time
  signature box is disabled, and says why, off a bar line. Snapshots: `snapshots/midi-drop.png`,
  `midi-drop-dialog.png`.
- **Pending import**: each file waits at its place with the track colour at 30 % and a 55 % progress fill.
  After half a second the import call-out (`ImportProgressView`, 380 wide, panel with a divider edge and an
  arrow at the first pending part, kept inside the visible timeline, above the timeline in the arrangement)
  lists each file with its state and a groove for the running one, and Cancel import (Escape).
- **Refused files** after an import: a call-out (`RefusedFilesView`) with the warning glyph, "N files were not
  imported", how many did, FILE (`danger`) and REASON (`secondary`) rows and the primary OK.
- **Missing audio on open**: the kit [notice box](../components/notice-box.md) lists FILE, PARTS and LAST
  LOCATION with Later and the primary Relink… (Return); the status row keeps the one-line form.
- An audio part's menu has Copy, Rename Part..., Duplicate, Delete, the D70 fade rows (below) and Paste; double-click selects it and
  opens no editor.
- **Waveform zoom** (D05 refinement, board 4, `snapshots/waveform-zoom.png`, `waveform-zoom-callout.png`): one
  drawing scale, ×1 to ×16, for every audio part's waveform (the trim preview too; never a gain, never missing
  parts). Each channel area clips its waveform, so peaks past it are flattened at the edge. The `trackAudio`
  glyph uses five bars in an 18 px box in the 24 px corner between the [scroll bars](../components/scroll-zoom-bars.md), `secondary` at ×1 and `accent`
  above; its tooltip gives the scale and the live binding of Waveform Zoom…. A click opens a
  [call-out](../components/callout.md) (`WaveformZoomView`, 112 × 236): bold "Waveform", a vertical kit
  [fader](../components/fader.md) on a log₂ scale with ×1 … ×16 marks in 12-px `secondary`, and the ×-readout
  (12 px). It follows the fader live; double-click or Option-click resets to ×1.

## Audio recording and muted parts (D106)
Approved board: [D106 Audio Recording](https://claude.ai/artifact/Fog4bUWpYRKwRA6v371uyw), boards 1–3.
- **Recording region**: each recording audio track shows D15's region (`selection` at 35 %, 1-pixel `danger` outline,
  "Recording · <file>.wav" in 11-px `danger`) with the incoming waveform filled in `danger` at 75 %, growing to the
  playhead; from the Big height a stereo input draws its two channels with a 25 % seam. A loop take draws its current
  pass. With punch on, the region spans only punch in to punch out. Each pixel column reads a fixed stretch of the file
  (the waveform never slides while the file grows); columns not yet written stay empty. Stop replaces it with the
  committed part.
- **Muted part** (Mute Part, or the covered piece of an older part after a recording): the track colour at 22 % with a
  dashed 1-pixel outline (3 on, 3 off) in the track colour, its waveform or notes in `text` at 40 %, the name in `text`
  followed by " · Muted" and the `muted` glyph (11 px). Muted parts paint first, under the parts that cover them; they
  neither overlap nor crossfade (D70 ignores them). Both part menus (audio and MIDI) list **Mute Part** after Duplicate,
  ticked while the part is muted, a registry command with its live binding (unassigned by default).
- **Linked part** (D154): written and kept up to date by an [orchestration](orchestra.md). A dashed 1-pixel edge (5 on, 3 off) in
  the label colour at 75 % and the `chain` glyph (12 px) before the name.
- **"N muted below"**: a part that covers muted pieces shows, in its lower-left corner, a `background` 55 % box (15 high,
  4 in) with the `layers` glyph and "N muted below" in 11-px `text` at 75 %. It drops on a part under 34 px or too
  narrow for it.

## Fades and crossfades (D70)
Approved boards: [Fades and Crossfades (D70)](https://claude.ai/artifact/8cNxVaNrXFtBMAjsB4rSW2). Snapshots:
`snapshots/fade-drag.png`, `fade-shape.png`, `crossfades.png`, `crossfade-move.png`, `settings-anti-click.png`.
- **Sticky name** (UI11): when a part starts left of the view, its name (and the rename field) stays at the
  view's left edge, and leaves with the part's end; MIDI and audio parts alike.
- **Name**: an audio part's name starts 12 px in (D05: 7 px), clear of the corner handle; a fade in or a
  crossfade at the start pushes it to 6 px past its end, so the name never sits under a curve.
- **Fade**: a curve from the edge to the fade's length across the part's full height, in `foregroundFor(fill)`
  at 1.5 px; the audio outside it is dimmed with `canvas` at 45 %. The curve is Tracktion's own fade curve
  (`AudioFadeCurve::alphaToGainForType`), so the drawing is what plays. Shapes: Linear, Convex (a new fade),
  Concave, S-curve.
- **Handles**: a 7-px square in each top corner (fill the part's ink, 1-px `capLight` edge), on hover and on a
  selected part, at the fade's end once it has one; while dragged, `capLight` with an ink edge. The top 10 px
  of the edge band are the handle; the rest of the D05 trim band still trims. No handle on a part narrower than
  24 px or on a crossfaded edge.
- **Drag**: the fade's end follows the pointer's travel, free; with Cmd it snaps to the grid and the grid line
  lights in `accent` (1 px, the row's height). A `peacock` readout chip (the D05 trim chip) reads
  "Fade in 1.400 s", "· grid" when snapped.
- **Option + vertical drag** on a curve (within 8 px of it, or in the handle's 10-px band) steps through the
  shapes every 12 px, around the list; a `field` chip with a `divider` edge and the lift shadow shows a 16-px
  slot per shape (12-px glyph, the current one on `peacock`) and "Fade in · Concave" ("Crossfade · Equal gain"
  on a crossfade, two slots). Every fade chip sits above the part, or 3 px inside its top on the first visible
  row, where above would be under the band.
- **Crossfade**: across exactly the overlap of two audio parts on one track, the later part on top: the two
  curves cross in the part's ink, the overlap shaded with `canvas` at 18 %, the earlier part's end a 1-px ink
  line at 50 %. Hover shows the chip "Crossfade · Equal power · 0.800 s". Option-drag toggles Equal power /
  Equal gain. A removed crossfade sums: only the earlier part's hidden end, as a dashed 1-px ink line at 50 %.
  The overlap paints over both parts, so neither the earlier part nor a part being dragged hides it.
- **While parts are dragged** every audio part draws the fades the move would leave: the X forms as two parts
  meet, follows the overlap and disappears once they part, before the release (`crossfade-move.png`).
- A **missing** part keeps its fades: the curves in the track colour, no dimming. The waveform zoom never
  scales the curves. Anti-click fades (Settings › Editing) are not drawn.
- The audio part menu adds Fade In to Playhead, Fade Out from Playhead, Crossfade Selected Parts, Remove Fades
  (`danger`), then the Fade In Shape, Fade Out Shape and Crossfade Shape submenus, each row a registry command
  with its live binding, ticked on the shape the selection shares; a submenu is disabled without that fade.

## Part-edge time stretch (D71)
Approved boards: [D71 Part-Edge Stretch](https://claude.ai/artifact/MunZusFeJH89xRSmwgJvDv). Snapshots:
`snapshots/stretch-hover.png`, `stretch-midi.png`, `stretch-audio.png`, `stretch-badge.png`.
- **Target**: with Control held, a part's left and right 6-pixel edge bands (MIDI and audio alike) show the kit [stretch cursor](../components/icons.md) and the band lifts with the part's ink at
  18 %. A D70 fade handle keeps its place in the band. Without Control the band trims or resizes as before.
- **Drag**: Control + drag past 3 px stretches; Control-click without moving does nothing (D112: only the right
  button opens a menu on the arrangement timeline).
  The preview scales the content into the new bounds (notes drawn from the unstretched length, the waveform
  over the same file range, the fades scaled), a dashed 1-px ink line at 50 % marks where the dragged edge was,
  and a `peacock` readout chip (the D70 fade chip, 11 px, 18 high, 21 px above the part, inside its top on the
  first visible row) sits at the dragged edge, left-aligned to a left edge and right-aligned to a right one:
  "Stretch 125 % · 2.2.000 · grid" for MIDI (bars.beats.ticks length), "Stretch 125 % · 6.250 s" for audio,
  "· limit" once the 25–400 % bound stops it. A snapped edge lights its grid line in `accent` (1 px, the
  part's height plus 3 px each way). Escape cancels.
- **Badge**: a stretched audio part's name row adds `↔ 125 %` after the name in its ink at 75 % (the name
  ellipsises first; no badge under 24 px of spare row). MIDI parts keep no ratio and show none.
- **Preparing**: while the stretched copy is rendered (D75: a copy of the file, prepared off the audio thread) a
  2-pixel bar runs under the name row, the track at 22 % ink, the done fraction in full ink; the previous copy plays
  meanwhile. With nothing to play (a copy deleted outside the app, a dormant ARA part's proxy) the waveform drops to
  41 % ink as well (silent part). The waveform is drawn from the original file through the stretch at once.
- The audio part menu adds **Reset Stretch** in its own group after the fade shape submenus, a registry command
  with its live binding (none by default), disabled unless a selected audio part is stretched.
- D73 adds **Quantize Audio…** (⌥Q, opens the [audio editor](audio-editor.md) or applies its drawer), **Reset
  Warp** and **Guide Part** (ticked while every selected part guides; toggles the flag) right after Reset Stretch, registry commands with their live bindings.
  Double-click on a plain audio part opens the audio editor; a Slice leaves separate parts crossfaded by D70.
  A warped part's waveform is drawn from its original file through the warp map, so it never waits for its copy.

## Stretch modes (D75)
Approved boards: [D75 Audio Stretch Algorithms](https://claude.ai/artifact/68vWJEAYL8k4rKHxLp1sy7). Snapshot:
`snapshots/stretch-modes-arrangement.png`.
- The audio part menu adds **Stretch Mode ▸** after Reset Stretch: *Auto (Track: Polyphonic)* (what Auto resolves
  to; *Auto (each track)* when the selection's tracks differ), a separator, Polyphonic, Rhythmic, Light, Tape. The
  selection's own mode is ticked (Auto when it has none); a selection whose parts differ ticks nothing. Registry
  commands with live bindings (none by default); disabled for ARA parts and while recording. JUCE menus show no
  row tooltips: each mode's trade-off is its command description (Commands search, Actions) and the part tooltip.
- The track menu adds **Default Stretch Mode ▸** after Import Audio…: *Auto (Project: Polyphonic)*, the four modes,
  the track's own ticked. File adds **Project Stretch Mode ▸** after Export (the four modes, no Auto).
- **Name row**: a part that plays a copy (stretched or warped) in a mode other than Polyphonic adds ` · Tape` to its
  name (in the name's ink); Tape adds the pitch change to D71's badge: `↔ 200 % · −12 st` (one decimal when not
  whole, a true minus). The tooltip adds "· Tape — Resampling: …" (with "(Auto)" when the mode is inherited).

## Reverse, part gain, normalise and strip silence (D72)
Approved boards: [D72 Strip Silence, Normalise, Reverse](https://claude.ai/artifact/WVbhEKQzLmSgenbcg1M35P).
Snapshots: `snapshots/audio-reverse.png`, `audio-gain-badges.png`, `strip-silence-preview.png` (the call-outs:
[callout](../components/callout.md)).
- **Reversed**: the part's waveform draws its file region right to left; fades stay on the edges they were on.
  While Tracktion renders the reversed copy the part shows the D71 preparing bar and its waveform at 41 % ink.
- **Gain**: the waveform draws scaled by the part's gain, on top of the waveform zoom (peaks past a channel area
  flatten at its edge); 0 dB draws as before.
- **Badges** after the name, in the part's ink at 75 %, 6 px apart, in this order: the kit `reverse` glyph
  (11 px), D71's `↔ 125 %`, the gain (`+4.2 dB`, `−6.0 dB`, one decimal, a true minus). The name ellipsises first;
  badges then drop from the right (gain, stretch, reversed) once fewer than 24 px of row would remain.
- **Tooltip**: an audio part with a badge names them all: "Cello take 3.wav · Reversed · Stretch 125 % · Gain +4.2 dB".
- **Strip preview** (while the Strip Silence call-out is open): what would go is dimmed with `canvas` at 60 %, each
  new piece edge is a 1-px `capLight` line across the part, and the threshold is a dashed 1-px `accent` pair around
  each channel's centre, scaled like the waveform (zoom and gain). The document does not change until Strip.
- The audio part menu adds **Reverse**, **Normalise…**, **Reset Part Gain**, **Strip Silence…** in their own group
  after Reset Stretch, registry commands with their live bindings (none by default); Reset Part Gain is disabled
  unless a selected audio part has a gain.

## Gain lines (D77)
Approved boards: [D77 Gain-Trim Automation](https://claude.ai/artifact/N8Nar147QgKg46vieC4Hup), boards 1–3. Snapshots:
`snapshots/gain-lines.png`, `gain-drag.png`, `part-gain-callout.png` (the call-out: [callout](../components/callout.md)).
- **Show Gain Lines** (registry, View menu ticked, the tool row's `gainLine` [tool button](../components/tool-button.md)
  right after Paint, lit `accent` while on, `snapshots/gain-tool-row.png` (composer, 2026-11-19); the arrangement only —
  the audio editor has its own, Show Gain Lines in Audio Editor; document view state, off in a new document; turning it on puts the gestures in the status row) draws one line over every audio part's waveform area
  (`previewBounds`): the total level, part gain plus curve, on the gain line's scale (`gainCurve::positionOf`: 0 dB at
  70 % of the band, +24 dB at its top, silence at its bottom), 1.5-px `capLight`, sampled every 2 px through the part's
  stretch, warp and reverse, so the drawing is what plays. A dashed 1-px `text` 28 % line (3 on, 3 off) marks 0 dB.
- **Points**: 8-px circles, `canvas` fill with a 1.5-px `capLight` ring; selected `selection` (oxblood) fill; doomed
  (Erase, Paint) `danger`. A bent segment shows its 6-px hollow bend handle (`capLight` 75 %). A part without points
  shows a flat line at its part gain.
- **Waveform**: each column is scaled by the curve at its original-file second (on top of D72's part gain and the
  waveform zoom), live during a drag.
- **Gestures** (only while the lines are shown; the name row, trim edges, fade handles and Scissors keep their part
  gestures): Draw, Paint, Erase and Shape act anywhere on the waveform area; Select within 6 px of the line, a point or
  a bend handle — D61's editing (`automationLane::Editor`, key `ProjectSession::gainLaneKey`, part-local beats).
  Select on the flat line of a part without points drags its part gain (⇧ fine, one undo step, the D72 badge
  follows). Double-click a point types its level ("−6 dB", "-inf") and position. Shift- or Cmd-click adds a point to
  the selection; Delete (the key or the registry's Delete selection) removes the selected points before any part.
- **Readouts** (the D70 fade chip, `peacock`): "−14.5 dB · 3.2.240" beside a dragged point, "Part gain +4.5 dB" over the
  flat line's drag. While a point moves, the line before the drag stays dashed (`capLight` 50 %, 4 on, 3 off).
- **Missing part**: the line greyed (`disabled`) and dashed, edits refused with "Relink the file to edit its gain
  curve." An ARA part refuses with "Render the part's ARA edits to audio before drawing its gain." MIDI parts have no
  line.
- The audio part menu adds **Part Gain…** and **Reset Gain Curve** after Reset Part Gain, registry commands with live
  bindings (none by default).

## ARA parts (D87)
Approved board 1 and 4 of [ARA Support (D87)](https://claude.ai/artifact/348XW3KKYWjvwpLsSwXPtH). Snapshot:
`snapshots/ara-parts.png`. The editor is the [ARA editor](ara-editor.md).
- **Badge**: an audio part edited in an ARA plugin closes its name row with the plugin's name ("Melodyne") in the
  part's ink at 75 %, after the D71 and D72 badges; it is the first badge to drop on a narrow part. The waveform
  stays the original file's. A part that follows its track's ARA slot (D123) shows no badge (the header's
  `ARA:` chip names the plugin); its tooltip reads "· ARA: Melodyne (track)". A part with its own plugin keeps it.
- **Plugin unavailable** (not scanned, or quarantined): the part plays its original file and the badge leads the
  row instead (it drops last): a 14-px `field` pill, 2-px corners, with the D88 1.5-px `danger` outline, the kit
  `warning` glyph (10 px) and the plugin's name at 11 px, both in `danger`.
- **Rendered** (Render ARA to Audio, while the part can still return to the plugin's edits): the plugin's name
  stays, in the part's ink at 45 %; the tooltip ends "· ARA: Melodyne, rendered" (`snapshots/ara-rendered-part.png`).
  Edit with that plugin returns the part to its edits; Remove ARA forgets them and the badge goes.
- **Tooltip**: "Verse take 3.wav · ARA: Melodyne" after the other badges; unavailable,
  "BV double.wav · ARA: VocAlign Ultra is not installed · Plays the original audio" (or "is quarantined").
- The audio part menu adds, in their own group after Delete: **Edit with <plugin>** when one ARA plugin is scanned
  ("Edit with ARA Plugin", disabled, when none is), or the submenu **Edit with ARA Plugin** with one row per
  plugin, the part's own ticked; **Render ARA to Audio**; **Remove ARA** (`danger`, as every Remove row). They are
  registry commands with their live bindings (none by default). Commands search lists "Edit with <plugin>" once
  per plugin in place of the generic row.
- An ARA plugin is in no slot, so the same group ends with D88's **Quarantine plugin** on a live ARA part and
  **Release plugin from quarantine** on a part whose plugin is quarantined.
- Double-click on an ARA part opens its editor; on any other audio part it does nothing, as before.
- An edge stretch (D71) of an ARA part shows no preparing bar: the plugin stretches, no proxy is rendered.

## Slip editing (D104)
No mockup (waived by the composer); every visual reuses an existing one. Snapshots: `snapshots/slip-midi.png`,
`slip-audio.png`, `slip-audio-limit.png`.
- **Target**: with Cmd + Option held (no Control), a part's body, clear of its 6-pixel edge bands and the D70 fade
  handles, shows the JUCE dragging-hand cursor. Without both keys the body behaves as before.
- **Drag**: Cmd + Option + drag past 3 px slides the content under fixed edges; Cmd + Option-click without moving
  is the Cmd-click toggle. The part's own notes or waveform draw where the slip puts them, clipped to its edges
  (no ghost beyond them: it overlapped neighbouring parts). The D71 readout chip sits above the part's left edge:
  "Slip +0.1.240" for MIDI (bars.beats.ticks), "Slip −0.512 s · −0.1.024" for audio, "· limit" once the file
  (audio) or the part's start (MIDI's first event) stops it, "· grid" with Shift, which lights the grid line the
  grabbed point snapped to in `accent` as D71 does. Escape cancels.

## Sample zoom (D105)
Mockup: https://claude.ai/artifact/AcwED72hqk1mM1NRAivNJ2 (approved 2026-11-14). Snapshots:
`snapshots/sample-zoom-dots.png`, `sample-zoom-peaks.png`, `sample-zoom-split.png`.
- **Depth**: the horizontal zoom reaches 384 000 px per beat (16 px per sample at 48 kHz, 120 bpm). The axis is a
  window of at most 4 194 304 px that moves with the view, so positions stay exact three hours in; the
  [scroll bars](../components/scroll-zoom-bars.md) span the whole arrangement.
- **Waveform**: from 256 samples per pixel up, the saved overview as before; from 1 to 256, the same filled shape
  from the file's own peaks (a 5-column max keeps a single-sample click at full height); below 1 sample per pixel, a
  1.25-px line through the samples in the waveform ink, a 0.5-px zero hairline at 37 % of the ink, and a 2.25-px
  dot on each sample once samples are 6 px apart. Stereo halves draw one line each; the combined area draws the
  channels' mean.
- **Sample snap**: once a sample is 2 px wide, audio trims, resizes, moves, splits, slips, fade ends and edge
  stretches land on whole samples of the project clock; Alt frees them (the slip's Shift still snaps to the grid);
  MIDI keeps its grid.
- **Readouts**: the trim chip adds the sample ("Start 2:59:10.0211 · sample 516 001 011 · offset +0.0021 s"); the
  scissors at sample depth show the pointer as a dashed `text` line at 35 % beside the `accent` cut line and a
  `peacock` chip "Split · h:mm:ss.ssss · sample n" at the cut. The mockup's ring at the cut point is not drawn: the
  line and chip already mark it.
- **Ruler**: rows keep their format; Bars adds beats, then sixteenths and ticks between bars ("24.3", "24.3.240");
  Time reaches tenths of a millisecond; Timecode adds subframes (80 per frame, "…:ff.40"); Samples reaches single
  samples.

## Glue (D79)

Mockup (approved 2026-11-19): https://claude.ai/artifact/RsZTGfnWfnPs2H6nKv9uKE.

- **Stroke**: the Glue tool (after Scissors; pointer the `glue` glyph, hotspot on the drop) presses on a part and drags.
  The stroke is a 1.5-pixel `accent` line with a 7-pixel dot at the press; every part it crosses is outlined
  `capLight` at 1.5 px. Per track with two or more crossed parts, an `accent` band at 12 % with 1-pixel `accent`
  top and bottom edges spans the first crossed start to the last crossed end, gaps included (the glued part's range).
- **Chip** (11 px, `panel` fill, 2-pixel corners) 8 px right of the band, at its bottom: "→ 1 MIDI part",
  "→ 1 audio part · rendered" or "→ asks · MIDI rendered with the audio", with an `accent` edge; a track with one
  crossed part gets "1 part crossed · nothing to glue" in `secondary` with a `divider` edge and no band.
- A press on a selected part brings the selected parts of the crossed tracks; a click glues a part to the next one
  on its track, or, where parts overlap, all the parts under the pointer (covered muted pieces excepted). A press off every part acts as Select (marquee).
- **Question** (MIDI with audio): the [notice box](../components/notice-box.md) question form, "Glue <track> to
  audio?", Cancel and "Glue to Audio ↩"; several rendered tracks get one line per track (hybrid tracks with their
  instrument, then audio tracks).
- **Render** (`GlueRenderBar`): the window takes no input; a 40-pixel `panel` row at its bottom with a `divider`
  top edge: "Rendering <track> · i of n tracks" (11 px `text`), a 240 × 4 `field` track filled `accent` to the known
  proportion (never the sweep bar), the percentage in `secondary`, a "Cancel  Esc" text button and, right-aligned in
  `secondary`, "Cancel deletes the file; nothing in the project changed."
- Part menu (both kinds) and Edit menu: Split at Playhead and Glue Parts, with live bindings, greyed when unavailable.
- Part menu (both kinds) and Edit menu: Bounce in Place… and Bounce in Place Again (D82), a group after them. See [bounce](bounce.md).
- Real-component snapshots: `snapshots/glue-stroke.png` (board 1), `snapshots/glue-question.png` (board 2), `snapshots/glue-tool-row.png`.

## Rules
Visual folders and summing-bus folders are distinct roles; never convert implicitly. Folder collapse
is view state.

## Frozen tracks (D81)
A frozen track's parts are drawn in their track colour mixed 58 % towards `canvas` and take no gesture: they are not
selected, moved, resized, split, erased or opened. A click on one selects its track and shows a call-out at the
pointer, "Track is frozen. Unfreeze to edit." (the status row repeats it). See [freeze](freeze.md).
