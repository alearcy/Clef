---
name: Startup
kind: view
status: app-local
source: [Source/StartupChooser.h, Source/MainComponentDocument.cpp (StartupLoadingView)]
components: [list-row, text-button]
kit: composer::style::paintStartupBackdrop, paintStartupPanel
snapshot: snapshots/startup-chooser.png
---

# Startup (D97, D98)

- **Backdrop and panel** (approved 2026-11-11, board "Startup · framed panel and background texture" of
  [Settings and Startup Loading](https://claude.ai/artifact/Hq7LePESbpfweCnZLE7aFC)): both screens paint
  `paintStartupBackdrop`, `canvas` with a damask of one symmetric line ornament (outlines only, half-drop,
  60 × 79 tile) in `text` at 2 %, so faint it reads as a surface; the content sits in
  `paintStartupPanel`, `panel` with a 1-pixel `divider` edge and 4-pixel corners, no shadow, padded 22 × 20.
  This panel is the app's one bounded container, an explicit exception to "no decorative cards"; never
  reuse either on the workspace.
- **Chooser**: a 760-pixel centred column, "Clef" 13 bold; "Recent sessions"
  (440 wide, caption 11) of 44-pixel rows (name 13, path 12 `secondary`, date 12 `secondary`; the
  selected row `field` with the selection edge, its date replaced by a `peacock` **Open ↩** and a
  close glyph; missing files `disabled` "(Not found)"); right of it the selected session's details
  and plugins; bottom right `field` buttons Audio/MIDI settings…, Open…, New session with live
  bindings.
- **Templates** (D110, approved 2026-12-02, [canvas](https://claude.ai/artifact/AEz5toWviPFUykjMZVBp8M)): the list caption
  becomes a [segmented control](../components/segmented-control.md) **Recent | Templates**. Templates lists Empty, then
  each category as a 11 bold `secondary` heading with its templates (name 13, "Structure only" or "Includes parts"
  12 `secondary`, "Default" right); the details show name, category, parts and the active plugins. The same panel is
  the Cmd-N panel (Cancel Esc, New session) and the Edit Template panel (Cancel Esc, **Edit ↩**). Context menus manage
  the library. Snapshot of the real component: `snapshots/startup-templates.png`.
- **Session recovery** (D108, [approved proposal](../../../Specs/D108-Session-Recovery.md#ui-proposal)):
  the same panel and list show recovery copies before the configured startup mode. Rows carry the session name,
  original path when available and local checkpoint time. The details show interrupted recording, unavailable
  inputs and a warning for a copy that failed to open at the previous launch. The footer has a peacock
  **Open recovery copy**, plus field buttons **Continue** and **Discard recovery copy…**. The three buttons
  invoke the shared registry and display their live shortcuts. Continue keeps all copies. Discard confirms
  removal of the selected copy with the [notice box](../components/notice-box.md). Open uses the loading screen and returns to an unsaved session with a Save As
  reminder and details of partial takes. See [the recovery snapshot](../snapshots/session-recovery.png).
- **Loading**: a 440-pixel column, "Opening last session" 11, the name 13 bold, the path
  11, a `field` track 4 high with an indeterminate `accent` sweep (a 30 % highlight with soft ends crosses
  it every 1.6 s, eased at both ends, only the bar repainting at 60 Hz; it pauses while one plugin
  instantiates on the message thread), active plugins at 13 in 26-pixel rows (place at 12
  `secondary`), at most twelve then "… and N more".
