---
name: Settings
kind: view
status: app-local
source: [Source/SettingsPanel.h, Source/AudioSettingsPanel.h, Source/StartupChooser.h (StartupModeChoice)]
components: [list-row, text-field, segmented-control, menu-button, checkbox, caption-and-heading]
snapshot: snapshots/settings.png
---

# Settings (D96)

One Settings… window. A `panel` sidebar (180) with the search field and categories (Audio, MIDI,
Plugins, Editing, Automation, Keyboard shortcuts, Startup, Appearance, General, Render, Assistant); the selected one a `field` row with the
selection edge; a match count in 11-px `secondary` while searching. On `background`, the page under a
13-px bold heading, or "Results for …" grouped by 11-px `secondary` category names. Rows: a 160-pixel
`secondary` label, a control up to 400 px wide, an optional 11-px caption 4 px below it on one or two lines.
The settings rows have 12 px between them. The 28 px sidebar rows use bold type for the selected category. Spacing, never rules.

## Appearance page (UI16)
One row, **Theme**: a three-way [segmented control](../components/segmented-control.md)
(`Composer Dark`, `Composer Light`, `Composer Grey`) with a caption. Applying a choice updates all
open Clef windows immediately, saves as an application preference independent of projects, and
matches the three Appearance theme commands in the shared registry.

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

## Assistant page (D89)

Rows: Chat (On), Provider (two segments), API key (masked value, Add…/Replace…, Remove in `danger`),
Endpoint (editable for OpenAI-compatible), Model, MCP server (On, with the connection state), Client
configuration with Copy, Access token (New token).
