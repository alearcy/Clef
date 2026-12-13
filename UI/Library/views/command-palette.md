---
name: Command palette
kind: view
status: app-local
source: [Source/Commands.h (CommandPalette)]
components: [text-field, list-row]
snapshot: snapshots/command-palette.png
---

# Command palette

App-local, Spotlight-style search over the whole command registry (⌘⇧P on macOS, Ctrl-Shift-P
elsewhere, plus the Commands… button). A 13 px bold search field over 13 px result [rows](../components/list-row.md)
with each command's live shortcut right-aligned in 11 px `secondary`. The owner restores the originating
focus and context before invoking, so context-aware commands act where the user was.

A command may offer results of its own for the typed query (D61.3: one per automation parameter). An offer marked
as replacing its command stands in for the command's own row (D87: "Edit with Melodyne", one per scanned ARA
plugin, instead of "Edit with ARA Plugin").
