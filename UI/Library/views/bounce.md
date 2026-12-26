---
name: Bounce in Place
kind: view
status: app-local
source: [Source/BounceDialog.h, Source/BounceDialog.cpp, Source/ProjectSessionBounce.cpp, Source/MainComponentRender.cpp (openBounceDialog, runBounce), Source/Arrangement*.cpp]
components: [text-button, fader, callout, menus]
snapshot: snapshots/bounce-dialog-new-track.png
snapshots: [snapshots/bounce-dialog-replace.png, snapshots/bounce-dialog-post-fader.png, snapshots/bounce-new-track.png]
---

# Bounce in Place (D82)

Approved boards: https://claude.ai/artifact/7tp6RpJgAFyX2FZGekfMdr (1 dialog, 2 arrangement, 3 progress, menus and
Commands search).

## Dialog (board 1)
`Bounce in Place…` (⌃B) opens the dialog in its own window (native title bar "Bounce in Place"), 372 wide and as
tall as what it shows, on `panel`, on the project's last choices (New track · Post-insert · 2.0 s the first time).

- **Header**: "Bounce in Place" at 13 bold; right, the 11-px `secondary` count ("3 parts on 2 tracks"). Under it, only
  when some targets are left out, an 11-px `danger` line: "Skipped: Harp (frozen) · Choir (no instrument)".
- **Rows**: a 76-pixel `secondary` label, controls after 12, rows 14 apart. Choices are flat
  [text buttons](../components/text-button.md) side by side, the chosen one `peacock`.
  - **Destination**: Replace part · New track.
  - **Signal**: Instrument · Post-insert · Post-fader, then an 11-px `secondary` caption (250 wide, wrapped) saying
    what is printed and what stays live or is copied. With Replace part only Instrument is available: the other two
    are disabled, Instrument is lit and their tooltip says "Post-insert and Post-fader need New track: on the same
    track the audio would pass through the inserts again." The signal chosen for New track comes back with it.
    Post-fader adds "Sends are not copied." on a `field` chip under the caption (the window grows by its height).
  - **Tail**: a [value slider](../components/fader.md#value-slider), 0–30 s, "2.0 s".
- **Footer**: **Cancel** and the primary **Bounce ↩** (`peacock`; disabled with nothing to bounce, its tooltip the
  reason). Return bounces, Escape cancels.

## Result (board 2)
- **Replace part**: an audio part in place of each part, same start, name and colour; a tail stops where the next
  part starts.
- **New track**: "<track> Bounce" directly below the source, same colour and folder, an audio track; one audio part
  per source part; the source parts are [muted parts](arrangement.md) (the track is not). The new parts are selected.
- A target that cannot be bounced says why in a [call-out](../components/callout.md) at the pointer when nothing is
  left to bounce (the status row repeats it), and opens no dialog: "Track is frozen. Unfreeze to edit.",
  "<track> has no instrument to bounce.", "<instrument> feeds other channels: bounce with Instrument."

## Progress, menus and commands (board 3)
- The [render](render.md) card: tag "BOUNCE · RENDERING", "Bouncing N of M", one row per part ("Track · Part"),
  the caption "Cancel leaves the project as it was; no file is kept." No summary: the status row says
  "Bounced 3 parts to 2 new tracks." or "Bounced 1 part in place."
- Part menu (both kinds): **Bounce in Place…** and **Bounce in Place Again**, a group of their own between Glue
  Parts and Delete. Track menu, Play and Record section, on part tracks: the same two rows; from there the selected
  tracks are bounced whole, whatever part is selected. Edit menu: both, after Glue Parts.
- Commands: Bounce in Place… (⌃B) and Bounce in Place Again (no default key; unavailable before the project's first
  bounce), category Arrangement, in Actions and Commands search. Unavailable with no part and no part-holding track
  selected. `Cancel Render` cancels a running bounce.

## Differences from the boards, resolved
- The Tail slider is the kit's value slider (thumb on a travel, the value to its right), not the board's filled bar.
- The board's "about 6 s left" and per-row bar are the render card's own; nothing is drawn differently for a bounce.

## Linked MIDI tracks (D151)
Bounce is refused with the [call-out](../components/callout.md) that leads to Render: "Violas plays the instrument of Strings".
