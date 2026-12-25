---
name: Settings
kind: view
status: app-local
source: [Source/SettingsPanel.h, Source/RecordingLatencyViews.h, Source/ArticulationLibrariesPage.h, Source/TranscriptionViews.h, Source/AudioSettingsPanel.h, Source/StartupChooser.h (StartupModeChoice)]
components: [list-row, text-field, segmented-control, menu-button, checkbox, caption-and-heading]
snapshot: snapshots/settings.png
---

# Settings (D96)

One Settings… window. A `panel` sidebar (180) with the search field and categories (Audio, MIDI,
Plugins, Editing, Automation, Keyboard shortcuts, Startup, Appearance, General, Render, Assistant, Articulation Libraries,
Transcription); the selected one a `field` row with the
selection edge; a match count in 11-px `secondary` while searching. On `background`, the page under a
13-px bold heading, or "Results for …" grouped by 11-px `secondary` category names. Rows: a 160-pixel
`secondary` label, a control up to 400 px wide, an optional 11-px caption 4 px below it on one or two lines.
The settings rows have 12 px between them. The 28 px sidebar rows use bold type for the selected category. Spacing, never rules.

## Articulation Libraries page (D127)
Two columns under the heading and a 11-px `secondary` caption naming the folder. Left, 270 wide: a list of the
library files in 40-pixel rows (library name 13 px, articulation count right in `secondary`, vendor below in 11 px
`secondary`; the selected row `field` with the selection edge; a file that fails validation shows its name in
`disabled`, "Invalid" and its first error in `danger`), then **Import…** (primary), **New**, **Duplicate**,
**Delete** and **Show Folder** [text buttons](../components/text-button.md). Right: the form of the selected library
on `background`, scrolling, sections with a 13-px bold heading (Library, Keyswitch defaults, Articulations, Gain
compensation, Classifier hints); label 150 px, controls from x = 158, controls 24 high, rows 34 apart. Each articulation
is a row with a [checkbox](../components/checkbox.md) (on = in the map), a disclosure button (the kit chevron, 16 px, with the name in bold) and a one-line `secondary`
summary (switch, plays early), at x = 466 a 60-wide numeric **Level** field in dB (D133, −24 to 24, empty = not set, followed by a `secondary` "dB"; the reference articulation shows "Reference" instead) and, at x = 562, a 100-wide **Dynamics** menu (Velocity, CC1, CC11; D132) with a
`secondary` caption under the list saying what it does; expanded it shows Trigger (menu, then its fields), Also send (menu, then its fields), Delay (menu, then the
millisecond field, or the velocity-zone table with Add zone and Remove zone) and the first-note and legato-speed
checkboxes. A refused value keeps its typed text, gets a `danger` edge and its reason in `danger` 11 px beside it; Save is
disabled while any value is refused. Footer: **Save** (primary) and **Revert**, then "Unsaved changes" or the refusal notice
in 11 px. Dialogs use the kit [dialog](../components/dialog.md): import error, Save / Discard / Cancel, delete confirmation.
Approved mockups: `UI/Mockups/D127/`, Dynamics menu `UI/Mockups/D132/Library.dc.html`.

## Audio page: recording latency (D137)
Under the device selector, in the same scrolling column: a 13-px bold **Recording latency** heading, then the
160-pixel `secondary` label "Corrections" and a table (11-px uppercase captions Buffer, Correction, Source, Date,
Spread; 26-pixel rows). Buffer in `text`, bold with "· in use" for the current buffer, "· low-latency" in `secondary`;
the correction a 64-wide right-aligned numeric field followed by "samples · n ms" in `secondary`; Source in `text`;
date and spread in `secondary` (a manual row shows "—" in `disabled`); an uncalibrated row has an empty field and
"Not calibrated" in `disabled`. A refused value gets a `danger` edge and its reason as tooltip. An 11-px caption,
then **Calibrate Recording Latency…** and **Reset…** (`danger` text) [text buttons](../components/text-button.md),
and, for a calibrated device on a buffer without a correction, an 11-px `danger` warning with a triangle:
"Recording latency not calibrated for this buffer" (also a second line in the record-arm tooltip). The calibration
uses the kit [dialog](../components/dialog.md) in three steps: setup (buffer list, Output and Input choices,
Start ↩), measuring (status line and one line per buffer, Stop) and results (Buffer, New correction, Now; refusals in
`danger`; Apply ↩ / Cancel). Approved mockup: `UI/Mockups/D137/`; snapshots from `ProjectSessionTests --recording-latency-ui <dir>`.

## Appearance page (UI16, D145)
Three rows. **Theme**: a three-way [segmented control](../components/segmented-control.md)
(`Composer Dark`, `Composer Light`, `Composer Grey`) with a caption. Applying a choice updates all
open Clef windows immediately, saves as an application preference independent of projects, and
matches the three Appearance theme commands in the shared registry.
**Interface scale**: a four-way segmented control (100 %, 110 %, 125 %, 150 %) with a caption. It applies at once to every Clef
window and matches the Interface scale commands. A value the main window's display cannot hold (its smallest size, 1040 × 770, at that scale) is
disabled, and the caption adds "150 % needs a larger display."
**Track icons** (D149): four [checkboxes](../components/checkbox.md) stacked at 24 px (Track headers, Folders, Mixer, Channel strip), all on
by default: where the icons of tracks and folders are shown. Applied at once, for every project. Snapshot: `snapshots/settings-appearance.png`.

## Plugins › Quarantined plugins (D88)
Between Preferred format and the scanned list: the 160-pixel `secondary` label with an 11-px caption,
11-px uppercase column captions (Plugin, Format, Reason, Since), 26-pixel [list rows](../components/list-row.md)
(five visible, then the list scrolls; the selected row `field` with the selection edge), then **Retry**
and **Release** [text buttons](../components/text-button.md), disabled with nothing selected, and an
11-px caption. Empty: "No plugin is quarantined." in `disabled`. The selected row is the target of
the Retry and Release commands the buttons run. Snapshot: `snapshots/quarantine-list.png`.

## MIDI page: automatic monitoring (D67)
Below Chase and the tap trigger, **Automatic MIDI monitoring** is a four-way segmented control
(Manual · Arm · Selection · Arm or selection) with its caption. The D67 board drew a menu button; the
segmented control wins because the library gives up to four exclusive choices to it.

## Editing page: anti-click fades (D70)
Below Chord gestures, **Anti-click fades** is a [checkbox](../components/checkbox.md) labelled "On" with its
12-px caption; it runs the Anti-click Fades command (its tooltip shows the live binding). Snapshot:
`snapshots/settings-anti-click.png`.

## Editing page: part zones (D112)
**Part zones** is a [checkbox](../components/checkbox.md) labelled "Upper half selects a range", off by default; an
application setting.

## Render page (D80)
A **Render** category with one row, **MP3 encoder (LAME)**: a native text field for the executable's path (empty
looks in /opt/homebrew/bin, /usr/local/bin and /usr/bin), committed on Return or focus loss, and a 12-px caption
that reports the encoder in use or "No LAME encoder found: MP3 is unavailable." An application setting, never in
the document.

## Freeze tail (D81)
The Render category's second row, **Freeze tail**: a [value slider](../components/fader.md#value-slider), 0–30 s in
0.1 s steps, default 2.0 s, with its caption. An application setting; it applies to the next freeze.

## Scrolling (D143)
The General category's second row, under Follow playhead: a two-segment
[segmented control](../components/segmented-control.md), *Page | Continuous*, default Page, disabled while Follow
playhead is off, with its caption. An application setting, also the command Continuous scrolling.

## Autosave
The General category's fourth row, **Autosave every**: a value slider, 1–30 min in whole minutes, default 5, with its
caption. An application setting: the interval between crash-recovery snapshots of a modified project (composer
request 2026-12-21: one minute was too often). There is no Off: the recovery snapshot protects unsaved work.

## Assistant page (D89)

Rows: Chat (On), Provider (two segments), API key (masked value, Add…/Replace…, Remove in `danger`),
Endpoint (editable for OpenAI-compatible), Model, MCP server (On, with the connection state), Client
configuration with Copy, Access token (New token).

## Transcription page (D139)
`snapshots/transcription-settings.png` (board 5). The intro line in `text`, then four rows of a `secondary` name
(130 wide) and a `text` value: Engine, Model revisions, Runs on, Licence (with its **Licence** link); the grouper's
data note in `secondary`. When D131's downloaded models are still on disk, a row names them with their size, the
folder in `secondary` and a **Remove** [text button](../components/text-button.md) (to the Trash).

The Transcribe and Adjust dialogs and the progress strip: [transcription](transcription.md).
