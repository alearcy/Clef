# D156 — Draw and duplicate with a modifier · evidence

## Interview, 2026-12-30

The composer asked for a modifier that draws in place of the Draw tool in the sequencer and the editor, and for
duplicating notes by dragging with a modifier and a cursor that says so. Choices: Cmd for both (over Option for the
copy), the macOS copy cursor (over two drawn by Clef), the press decides (over live switching), drawing also in the
controller and automation lanes (over notes and parts only).

The composer approved the specification on 2026-12-30.

## Implementation, 2026-12-30

- `ProjectSession::duplicateNotes` shares `editNotes`' path, so each copy goes into its original's part, with the same
  growth, locks and single transaction.
- `PianoRoll::quickModifier` and `Timeline::quickModifier` decide the gesture at the press; `Editor::quickDraw` serves the
  automation lanes of both views. Cursors follow a held modifier through `modifierKeysChanged`.
- Automated: local CTest 122/122 (`needs-*` labels not run). New checks in `MultiPartChecks`, `InlineEditingChecks`,
  `ControllerLaneChecks` and `AutomationChecks`: drawing on each surface, copies from two parts, press-decides, toggle,
  return to start, Escape, undo, part growth, Shift marquee, Control swap, cursors.
- A snapshot of the real roll during a copy drag was inspected: plain originals, outlined copies.

## Acceptance, 2026-12-30

The composer tried the optimised build and accepted the task ("Funziona, chiudi D156").
