---
name: Track header
kind: view
kit: composer::style::layoutHeaderControls, HeaderColumns, HeaderSlot, HeaderRowKind, paintGroupRail
status: mixed
source: [Source/ArrangementTimeline.h (Controls::resized, ~line 289)]
components: [mute-solo, track-state-button, chip, automation-mode-chip, slot-button, level-meter, hierarchy-rail, text-field, selection-edge]
snapshot: snapshots/track-header.png
snapshots: [snapshots/track-kinds-headers.png, snapshots/track-names-headers.png, snapshots/track-header-hover.png]
---

# Track header

## Purpose
The fixed left column of every arrangement row: identity and the controls of track, folder, bus,
FX return and master rows. It stays fixed during horizontal scroll.

## Anatomy
- 4-pixel track-colour stripe at the left (4-pixel folder colour/accent stripe with a tinted folder surface and subtle top highlight on folders), then the hierarchy gutter
  with one recessed tinted [rail](../components/hierarchy-rail.md) per enclosing folder and a bottom bracket foot on the last visible child; nested rows step right
  14 pixels per depth as a whole.
- Name ([inline rename](../components/text-field.md) on double-click), 13 px bold at both densities, including inline rename. D144: a track, routing or folder name without enough room is
  [abbreviated](../foundations.md), and the header's tooltip then says it whole; a search washes the match, or the whole shown name once the match is cut. D100: on MIDI and audio tracks the kind glyph (`trackMidi`, `trackAudio`, in
  `secondary`, never a lamp) leads the name, 16 px on rows of 30 and taller, 14 px otherwise, 6 px
  before the name (`snapshots/track-kinds-headers.png`). D149: a track with an [icon](../components/icons.md#track-icons-d149) shows it instead, same place, size and
  colour, and a folder with one shows it at 16 px in the folder's colour (`snapshots/track-icons-headers.png`); its tooltip says "Violin Ensemble, MIDI track", and a double-click on
  the icon or the glyph opens the [picker](../components/callout.md) instead of the name. Settings can turn either off. Folder rows add a chevron and `Icon::folder` glyph (in the folder's colour/accent), name on the top line, subtitle under it. User-pinned tracks and folders (D50) show a small `Icon::pin` glyph (11 px, `accent`) before the name.
- Controls, right to left before the meter: Solo, Mute (MONO on master), monitor, arm, inline edit (`notes`),
  A n (automation), T n (takes). Input, Output, FX, ARA, freeze, disable, automation mode and pinned macro slots are omitted from track headers (they live in the left channel strip, mixer and track context menu). No overflow button: since UI10
  Fix 6 the row's context menu holds every track action.
- A 9-pixel stereo [level meter](../components/level-meter.md) fixed at the right edge, full height,
  8 pixels clear of the last control, with no frame around its two bars.
- The list always keeps the arm and monitor columns, since the master's MONO spans them; a list
  with only the master never lets MONO cover the mode chip.
- Selected: the full header fills with a `peacock`-tinted `panel` surface and carries the 1.5-pixel `accent`
  [selection edge](../components/selection-edge.md), keeping the left track-colour stripe and controls legible. Its lane
  across the timeline takes a faint `accent` wash (7 % light, 9 % dark) between `accent` hairlines at 45 %
  (composer request 2026-12-21: the tint alone did not show which track was selected).
- D78: a MIDI or audio track that plays as written (its own Follow off, or a folder around it) while the project is
  transposed shows `Icon::transpose` in `secondary`, crossed by a 1.3-pixel `danger` diagonal, 6 px after its name
  ([transpose lane](transpose-lane.md)).

## Density
Below 30 px the header uses compact names. The standard state controls
are 22 × 20 with 2 px gaps. With at least 480 px available after the
meter reserve, they get 28 px columns and 4 px gaps. They grow to 24 px
high if the line permits. Multi-line headers keep 20 px controls.
A search match on a hidden track keeps its crossed eye. The HIDDEN caption
yields before it would crowd the name or overlap the controls.
The crossed transposition glyph reserves its own space after the name.

## Rules
- Controls occupy fixed columns, so they line up down the whole track list.
- Controls that do not fit leave for the track context menu, which offers the same commands.
- Every channel header carries the meter; controls always sit left of it.

## Controls on hover
Automation (A n) and inline edit (`notes`) are the only controls that wait for the pointer (composer, 2026-12-24):
- They show while the pointer is on the row's header, and while a control of the row holds the focus given by Tab.
- A n also stays without the pointer while at least one parameter has a curve; an open lane without a curve does not
  count. `notes` never stays, not even while inline editing is on: the row's keybed and notes already show it.
- Otherwise they are transparent in their own column: nothing moves, the name keeps its room, and keyboard order and
  accessibility are unchanged. An open menu or callout keeps the row it came from.
- Every row kind follows the rule for A n. All the other controls are always visible.
Snapshot `snapshots/track-header-hover.png`: pointer on the third row, inline editing on in the fifth (no button), a curve in the seventh.

## Layout (UI10.5)
`layoutHeaderControls` places every control on the name line in fixed right-aligned columns, right
to left, ending 8 pixels before the meter: S, M (22 each), monitor, arm, inline notes (22 each), A n
(32), T n (30), 2 pixels apart. The arrangement computes the list's
`HeaderColumns` once (arm and notes if any track takes input, T n if any has two takes) and every
row keeps those columns, so a row without a control leaves its column empty.
Inline notes stays beside arm with `needs = 0` so its column is always kept at the default 380-pixel
header width; A n (240) and T n (280) leave whole from the end as the list's header narrows while
the name keeps 72 pixels; nested rows use the list's width, so the indent never removes a column.
Targets are 20 pixels on every D18 height, centred on the name line (the name line is 22 pixels
with 8 pixels of top padding on rows of 70 and taller, the whole row otherwise). Track headers carry no second line of route/FX/ARA
slots (those live in the left channel strip and context menu). Each track has one monitor button:
MIDI monitoring on a MIDI track, audio monitoring on an audio track (lit while monitoring, `A!`
badge when its input is unavailable). An audio track shows no notes glyph and no T n; its arm stays
in its column and arms it for audio recording (D106): audio tracks arm independently, any number at
once, while a MIDI arm replaces the previous MIDI arm only; a recording track squares its target.
Folders show M, S and A n; routing rows show M, S and A n; the master shows MONO across the arm and
monitor columns, M and A n. The default header column is 380 pixels (user decision, 2026-12-28; previously 320).
Hidden controls stay in the track context menu as the same commands.

## Context menu (UI10 Fix 6, grouped 2026-12-28)
Right-click on a header (or a mixer strip) opens one compact menu, `Arrangement::trackMenu`, with primary actions at the top level and secondary groups in submenus:
the track's name (`Rename Track`, `Track Height ▸`, `Appearance ▸` holding Track Colour, Reset, Random and — on part tracks — Track Icon, Icon from Name, Remove Icon); **Play and Record** (`Mute`, `Solo` or `MONO Listening` on the master, `Disable Track`, `Record Enable`, `MIDI/Audio Monitoring`, `Follow Global Transposition`, then submenus `Freeze & Render ▸` for Freeze, Bounce in Place, Bounce in Place Again, Merge Mono and Resample, `Recording & Takes ▸` for Record Mode ▸, Show Take Lanes and New Take, and `Audio ▸` for Import Audio… and Default Stretch Mode ▸); **Input** (`MIDI Input…` on MIDI tracks; `Audio Input…` and `Configure Audio Input Groups…` on audio tracks); **Routing** (`Plugin…` on MIDI tracks, `Audio Effects…`, `Sends…`, `Output…`, and `Routing & Links ▸` for Linked MIDI actions, Instrument Outputs, Audio Interface Output…, Route to New Bus and Send to New FX Track; the master only its effects and output); then `Inline Editing ▸` (MIDI tracks: Inline Note Editing, Inline Velocity Lane) and `Organise ▸` (Save Track as Preset…, Hide Track, Pin to Top, Group in New Folder, Move to Folder…);
finally `Delete Track` in `danger` (or `Remove Output Channel` on output channels; never on the master). On/off entries carry a tick, every entry is a
registry command with its live shortcut (see [track state button](../components/track-state-button.md)).

## Empty space (D100)
Below the last track row: double-click creates a MIDI track, Cmd+click an audio track, right-click
opens the creation menu at the pointer (New MIDI Track, New Audio Track, separator, New FX Track,
New Bus Track, New Folder (groups the selection), separator, Add Multiple Tracks…), each a registry
command with its live binding. The mixer bank's empty space takes the same three gestures; the
FX/bus dock takes none.

## Freeze (D81)
Headers carry no [freeze button](../components/freeze-button.md) (see Anatomy). A frozen track's arm and monitor are disabled. The context menu's Play and
Record section carries Freeze Track / Unfreeze Track (ticked while frozen). Snapshot `snapshots/freeze-headers.png`.

## Disable (D83)
Headers carry no [disable button](../components/disable-button.md) (see Anatomy). A disabled row draws its name (and a folder's
disclosure) `disabled`, its parts attenuated like frozen ones (still editable); arm and monitor are unavailable. The
context menu carries Disable Track / Enable Track (Disable Tracks / Enable Tracks for a selection) after the freeze
row, unavailable while a folder disables the track; the folder menu carries Disable Folder / Enable Folder. Snapshot
`snapshots/disable-headers.png`.

## Bounce in Place (D82)
On part tracks the context menu's Play and Record section carries Bounce in Place… and Bounce in Place Again after
the freeze row; they act on the selected tracks' parts, whole. See [bounce](../views/bounce.md).

## Instrument outputs (D150)
Snapshot `snapshots/instrument-outputs-headers.png`. An instrument with output channels has a 16-px disclosure arrow before its glyph; while
any track of the list has one, every MIDI and audio track keeps that column, so the names stay aligned. The channels are rows one step in, with a
[rail](../components/hierarchy-rail.md) in the instrument's colour, the `trackOutput` glyph, M, S, A n and the meter. Closed, "3 outputs" follows
the name in 11-px `secondary`. A missing output shows the warning glyph in `danger` and "No output 5" after the name. The arrow neither selects
the track nor changes the mixer. The menu of an output channel leaves out what would part it from its instrument (hide, pin, folders, disable,
delete, record, preset) and ends with Remove Output Channel in `danger`.

## Linked MIDI tracks (D151)
[D151](https://claude.ai/artifact/LriNwLTwd4vrSxro5vDbYo); snapshots `snapshots/linked-tracks-rows.png`, `linked-tracks-muted.png`, `linked-tracks-soloed.png`, `linked-tracks-lost.png`. A MIDI
track that plays another track's instrument says which after its name, in 11-px `secondary`: "Strings · Ch 3", or "Strings muted" while its
instrument silences it (its own M stays off). It has no level meter: the sound is on the instrument's track. Without an instrument the glyph is
the warning in `danger`, the note is "No instrument · Ch 3" in `danger` and the tooltip gives the reason. Its parts are attenuated like a disabled
track's while the instrument is muted or lost, or while only other tracks of the same instrument are soloed. The menu leaves out effects, sends,
outputs, Resample and audio import, and has Play Another Track's Instrument…, Set Linked MIDI Channel… and Unlink Instrument in `danger`.
