# T51 — Open the Plugin Editor When a Plugin Is Added

- **Status** — Draft — 2026-12-09. Raised by the user during T20 manual checks; no interview yet.
- **Priority** — To agree.
- **Task** — [T51](../../TASKS.md)

## Goal

When the user adds a plugin to a track (instrument slot or insert), its original editor window
opens as soon as the plugin is loaded, without a separate Open Editor action.

## Open Questions

1. Does this apply to instruments, inserts, bus and Master inserts alike?
2. Should it apply to New Tracks with an instrument, to replacing a plugin, and to undo/redo
   or project open (presumably not on open)?
3. Plugins without an editor, and plugins that fail or are slow to load: what is shown?
4. Is a preference to turn it off wanted?

## Decisions

None yet. Interview the user before implementation. Reuse the existing egui editor-hosting
path and the T20 first-open reveal; launched-app control can verify the editor opens.
