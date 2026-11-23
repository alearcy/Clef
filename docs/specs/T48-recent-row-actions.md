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

## Evidence

- Automated:
  - `selected_recent_row_carries_open_and_remove_and_the_chooser_keeps_open_other` (ui):
    only the selected row exposes Open, "Open…" is gone, "Open Other…" exists, and clicking
    the in-row Open and Remove runs one command each on the selected project.
  - `startup_accessible_controls_fit_both_review_widths` (ui), updated: at 760 and 1024 the
    missing case exposes Locate…, Remove, Open Other… and New Project inside the window; the
    incompatible case exposes Open disabled.
  - `chooser_keyboard_selects_and_opens_the_selected_recent_project` (ui) unchanged and passing.
  - Running `record_with_armed_audio_asks_only_for_an_untitled_project` no longer changes the
    modification time of the user's `recent-projects.json` (checked by hand before and after).
  - 2026-11-23: `cargo test --locked` 345 passed, 35 ignored (17 suites); `clef-ui` 127
    passed after the last edit; `cargo clippy --all-targets --locked -- -D warnings` clean;
    `cargo fmt --all --check` clean.
- GUI: the T07 gallery was re-rendered at 1024 and 760; the `t07-startup-*` and
  `t07-recovery-later-*` snapshots in `docs/UI/snapshots/egui/` show the new row. Not checked
  by eye in the running app.
