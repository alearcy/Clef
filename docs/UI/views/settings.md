---
name: Settings
kind: view
status: app
impl: app
reference-source: [Source/SettingsPanel.h, Source/AudioSettingsPanel.h, Source/StartupChooser.h (StartupModeChoice)]
components: [list-row, text-field, segmented-control, menu-button, checkbox, caption-and-heading]
snapshot: snapshots/settings.png
---

> **Legacy reference (C++).** The symbols and code here describe the original Composer
> implementation; they are not in this repository and are not an API. Clef builds this in
> Rust + egui. See [README](../README.md) and the [UI contract](../contract.md).

# Settings (D96)

One Settings… window. A `panel` sidebar (180) with the search field and categories (Audio, MIDI,
Plugins, Editing, Automation, Keyboard shortcuts, Startup); the selected one a `field` row with the
selection edge; a match count in 10-px `secondary` while searching. On `background`, the page under a
16-px heading, or "Results for …" grouped by 11-px `secondary` category names. Rows: a 160-pixel
`secondary` label, the control, an optional 11-px caption under it. Spacing, never rules.

## Audio page: Applies to (T39)
The current Audio/MIDI Settings window opens with an **Applies to** choice — All projects · This
project — implemented as two adjacent selectable labels (the segmented-control pattern, whose
primitive is still planned), then an 11-px `secondary` caption: "All projects saves Clef's audio
preferences. This project saves an override in the project file." and the line "Applying restarts
audio." It opens on This project when the project has an override, else All projects; applying All
projects removes an override. There is no Enable or Disable Audio command: audio starts with each
open project and restarts after every apply. A missing output falls back (override → global device
→ macOS default) and the message names the missing and the used device.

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
11-px caption; it runs the Anti-click Fades command (its tooltip shows the live binding). Snapshot:
`snapshots/settings-anti-click.png`.

## Clef T27: Editing section

Clef has one settings window, titled **Settings** since T27 (the Commands entry stays *Audio/MIDI
Settings*; *Editing Settings…* opens the same window). Below the audio settings, whose *Applies to*
and Apply keep restarting audio, an **EDITING** section applies at once:

- **Anti-click fades** — the checkbox labelled "On" runs the Anti-click Fades command (tooltip with
  its live binding); caption "All projects. Adds a 5 ms fade to every audio part edge without one."
  It is an application preference in `editing.json`, never in the project or the undo history.
- **Comp crossfade** — a 96-point value slider, 0–200 ms, 1 ms steps, double-click or Option-click
  resets to 10 ms; caption "This project. Used by every comp cut without its own length." Each
  release is one `Comp crossfade` undo step.

Snapshots: `snapshots/egui/t27-takes-settings-1024.png`, `…-760.png`.

## Clef T53: MIDI inputs

[T53](../../specs/T53-multi-track-midi-recording.md) R13 ([snapshot](../snapshots/egui/t53-midi-settings-1024.png)):
the audio settings replace the single MIDI input menu button with a **MIDI inputs** list: an
11-px caption, then one [checkbox](../components/checkbox.md) per connected device, labelled with
its name. A device that is enabled but not connected keeps its row, labelled
"MIDI input · Unavailable", so it can be disabled. With nothing connected and nothing enabled the
list reads "No MIDI input is connected." in `disabled`. At most eight inputs are enabled; past
that, unchecked rows are disabled and their tooltip reads "Clef opens at most 8 MIDI inputs."
The caption "Tracks choose among the enabled inputs. Applying restarts audio." follows. The list
belongs to the Applies to choice like the rest of the audio settings: All projects or a project
override. Snapshots: `snapshots/egui/t53-midi-settings-1024.png`, `…-760.png`.
