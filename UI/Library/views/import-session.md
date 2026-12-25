---
name: Import from Clef Session
kind: view
source: [Source/ImportSessionView.h, Source/MainComponentImport.cpp]
snapshot: snapshots/import-session.png
---

# Import from Clef Session

D148. A kit [dialog](../components/dialog.md) with its own body, opened by **File › Import from Clef Session…**
after the native chooser. Heading "Import from “Name”".

- Caption TRACKS (11 px, uppercase, `secondary`), then one 28-px row per folder and track on `canvas` with `divider`
  rules, at most 8 rows before it scrolls: [checkbox](../components/checkbox.md), colour stripe, name (`secondary`
  when unticked), kind right-aligned (Folder, MIDI, Audio, FX, Bus). Children are indented by `nesting`. The name
  ticks the row too; ticking or unticking a folder carries to the rows under it.
- Caption INCLUDE, then five checkboxes in three columns: Parts, Automation, Mixer settings, Inserts, Sends.
- An 11-px `secondary` note on position and FX tracks.
- Buttons: Cancel and **Import ↩**, disabled while nothing is ticked.
- A file that is not a readable project shows a one-button notice instead.
