---
name: Render
kind: view
status: app-local
source: [Source/RenderDialog.h, Source/RenderDialog.cpp, Source/RenderStatusView.h, Source/MainComponentRender.cpp (runRender)]
components: [text-button, checkbox, fader, text-field, notice-box, caption-and-heading, menus]
snapshot: snapshots/render-dialog.png
---

# Render (D80)

`File > Render…` (⌥⌘R) opens the dialog in its own window (native title bar "Render — <project>"), on the last
settings of the project, else its first preset, else the defaults. Approved board:
https://claude.ai/artifact/9cYmQzSQ6rYjV4nLYXUV7P (boards 1–3).

## Dialog (board 1)
900 × 668 on `panel`. Header: "Render" at 13 bold; right, the 11-px `secondary` "Preset" caption, the preset
[menu button](../components/menu-button.md) (name of the matching preset or "Unsaved settings", ▾) and **Save**
(asks a name; the same name replaces).

- **Sources** (left, 300 wide): 11-px uppercase caption, **Selected tracks** and **None** text buttons; a `canvas`
  list of 24-pixel rows: checkbox box (`field`, `controlEdge` edge, `accent` tick), indentation 16 per folder level,
  a folder's ▾/▸ disclosure (view state only), the 3-pixel colour stripe, the name (the mix row bold "Master mix" on
  `field`), the 11-px `secondary` kind on the right ("stereo", "track", "bus · N", "FX return", "folder · N"). A muted
  channel: name and stripe dimmed, an oxblood **M** badge, kind "muted"; it starts unticked. Under the list:
  "N files per range · muted tracks start unticked · solo is ignored".
- **Settings** (right): a 120-pixel `secondary` label per row, controls after 12, rows 13 apart.
  Choices are flat [text buttons](../components/text-button.md) side by side, the chosen one `peacock` (never the
  recessed well; composer preference). Numbers are [value sliders](../components/fader.md#value-slider).
  Range (Project · Loop · Selection · Markers, an unavailable one disabled with its tooltip, an 11-px caption with
  the time span or the cue names); Tail (0–30 s); Mode (Offline · Real time, caption); Format (WAV · AIFF · FLAC ·
  MP3; 16-bit · 24-bit · 32-bit float, or for MP3 128 · 192 · 256 · 320 kb/s in their place; the rate menu button; Dither checkbox).
  Only WAV enables 32-bit float. AIFF and FLAC disable it with a format-specific tooltip and select 24-bit
  when switching from float or opening old float settings. See [AIFF state](../snapshots/render-aiff.png).
  Normalise (Off · Peak · LUFS; Target;
  Ceiling in LUFS mode or True peak in peak mode; One gain for all stems); Folder (read-only path field and
  **Choose…**); Name (native text field, token buttons `$project $range $source $index $date $time` that insert at
  the caret, the first three file names and "… N files in all"); After render (Import as new tracks, Reveal in
  Finder).
- **Footer**: "Master inserts are not in the stems." on a `field` chip when stems are chosen and the master has an
  active insert; **Cancel** and the primary **Render N files** (`peacock`; disabled with nothing to render).
  Return renders (outside the name field), Escape cancels.

## While and after (board 2)
`RenderStatusView` covers the window (35 % black) with a 440-wide `panel` card, 8-pixel corners and a `divider` edge:
an 11-px tag (PREPARING, OFFLINE · RENDERING, REAL TIME · RENDERING, SUMMARY), the bold heading ("Preparing audio…",
"Rendering N of M" with "about … left", then "Finishing N of M" while the range's files are measured and encoded), a 4-pixel bar (`content` fill), four file rows (✓ done in `accent`, › the
current one with its own bar, · waiting in `disabled`), **Cancel** (Escape) and its caption. The card owns the keyboard: it takes the focus as soon as its window is active (a key must never reach the control that had focus before, such as a track's S button). The summary: "N files
rendered", time and size, the format line, warnings in `danger`, **Reveal in Finder** and **Done ↩**. Snapshot:
`snapshots/render-summary.png`.

Files in place ask once with the [notice box](../components/notice-box.md)'s three-way question: **Cancel**,
**Keep both**, **Replace all ↩** (`snapshots/render-overwrite.png`).

## Menus and commands (board 3)
File menu: **Render…** (⌥⌘R), **Render Again** (no default key; unavailable before the project's first render),
**Cancel Render** (only while a render runs, the one command not suspended then). All three are in Actions and
Commands search and take any keystroke.

## Differences from the board, resolved
- "Force stereo" is not drawn: every channel is stereo (D26), so every file is stereo.
- The "plugin does not support offline" caption is not drawn: JUCE plugin hosting reports no such capability.
- MP3's encoder path lives in Settings › Render (the board's tooltip said Settings › Audio, whose page is a fixed layout).
- Import as new tracks is disabled for marker ranges ("Import works with one range.").

## Freeze (D81)
The same card shows a freeze's progress: tag "FREEZE · RENDERING", "Freezing N of M", one row per track, the caption
"Cancel keeps the tracks already frozen; the current one stays live." It has no summary: the status row reports the
count. See [freeze](freeze.md).

## Bounce in Place (D82)
The same card shows a bounce's progress: tag "BOUNCE · RENDERING", "Bouncing N of M", one row per part, the caption
"Cancel leaves the project as it was; no file is kept." No summary. See [bounce](bounce.md).
