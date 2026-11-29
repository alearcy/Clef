# T48 — Recent Project Row Actions and Test History Isolation

Status: Done (2026-11-23)

## Goal

On the startup chooser, make opening a recent project impossible to confuse with opening a
project that is not in the list, and stop the test suite from filling the user's recent
projects with temporary "Legacy" entries.

## Problems reported (user, 2026-11-23)

- The recent list showed many "Legacy — Not found" entries that had not been there before.
- The chooser's **Open** (the selected recent project) sat next to **Open…** (the file picker)
  and the two read as the same action.

## Decisions (user, 2026-11-23)

The user approved variant B of the inline mockup:

- The selected recent row carries its own actions at its right edge: **Open ↩** (primary) and a
  Close glyph that removes the entry from the list.
- A missing project shows **Locate…** in that place instead of Open.
- The chooser's bottom row keeps only actions that do not depend on the selection:
  Recovery… (when available), **Open Other…** (renamed from Open…) and New Project.

## Behavior

- Only the selected row shows actions; its name and path truncate before them
  (`ListRow::reserve`).
- Open ↩ has the accessible name "Open" and the tooltip "Open (Return)". It is disabled, not
  hidden, for an incompatible project. Return and double-click still open the selection.
- Remove has the accessible name and tooltip "Remove from Recent Projects".
- Focus order in the row: Open (or Locate…), then Remove.
- New Project stays primary while nothing is selected.

## Root cause of the Legacy entries

UI tests construct a real `App`, which spawned the session backend with Clef's real
Application Support directory. `record_with_armed_audio_asks_only_for_an_untitled_project`
saves a project named `Legacy.clef` in a temporary folder, so every test run added it to
`~/Library/Application Support/Clef/recent-projects.json`; the folder was then deleted and the
entry showed as Not found. The list keeps ten entries, so these test entries pushed real
projects out of it.

Fix: `Backend::spawn_in(support, …)` runs a backend whose history, preferences and quarantine
live in a given directory. Under `cfg(test)` `App::new` uses it with a per-app temporary
directory, which is removed after the backend stops. The session crate's backend test uses it
too. The application itself still uses `Backend::spawn`.

Entries already in the user's history are not removed by this change. They can be removed
with the new Remove control.

## Evidence Archive

See [T48 history and verification](../evidence/T48-recent-row-actions.md) for progress,
commands, results, failures and verification limits.
