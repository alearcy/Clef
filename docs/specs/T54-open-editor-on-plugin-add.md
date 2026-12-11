# T54 — Open the Plugin Editor When a Plugin Is Added

- **Status** — Done, completed 2026-12-11. Raised during T20 manual checks on 2026-12-09. Behavior and UI proposal approved on 2026-12-10.

## Goal

When the user adds a plugin to a track (instrument slot or insert), its original editor window
opens as soon as the plugin is loaded, without a separate Open Editor action.

## Approved Requirements

- Open the original editor when an explicit instrument or insert addition or replacement
  is ready. This covers track instruments and track, bus, and Master inserts.
- New Tracks with an instrument opens only the last new track's editor for each batch.
- Undo, redo, and opening a project do not request automatic editor opening.
- Use the existing loading and error feedback. An editorless plugin loads successfully
  without an editor window. Automatic opening has no preference.

## UI Proposal

The existing picker and track creation dialog keep their layouts and controls. A qualifying
action requests the existing [original plugin editor](../UI/views/plugin-window.md) when its
instance is ready. The editor uses the current eframe viewport and plugin-owned content.
The host attaches and sizes the view before revealing and focusing the window, as required by
the [interaction frame contract](../UI/contract.md#interaction-frame-regressions).

Insert replacement uses the existing slot context menu. Add `Replace Effect…` below
`Open Effect Editor`, using the same menu row and effect picker as the existing insert commands.
It is available for any occupied slot, including missing or failed effects. Selecting an effect
replaces that slot in one undo step and retains its bypass setting. Dismissing the picker keeps the current effect. The picker,
slot, and editor layouts are otherwise unchanged. The menu proposal was approved on 2026-12-10.

## Acceptance and Verification

- Verify that each approved entry point opens the editor for the instance created by that
  action, including when several instances of the same plugin exist.
- Verify that cancelling a selection, removing the instance before it is ready, or switching
  projects while an opening is pending does not reveal a stale editor.
- Verify loading and failure behavior for the cases decided in the interview. Check manual
  editor open, close, and reopen through the existing controls.
- Verify that automatic opening does not add an undo step of its own. Changes made inside the
  editor use the existing plugin-state history behavior.
- Use focused automated tests for asynchronous readiness and stale requests. Use the T20
  launched-app harness for editor lifecycle and verify the first visible frame and focus on macOS.

## Completion Gates

The implementation and local Rust tests passed. The user accepted the visual verification on
2026-12-11, and macOS CI passed on task revision `87ab118` and merge `2221120`. The T20
launched-app smoke reached all editor lifecycle checkpoints and encountered an AppKit exception
at application exit; the same exception was reproduced on the pre-T54 revision. See the evidence
archive for details.

## Evidence Archive

See [T54 evidence](../evidence/T54-open-editor-on-plugin-add.md).
