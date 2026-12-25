# F05 — Native macOS menu bar

## Status

Implemented 2026-11-02. Automated: `checkChrome` (menus, Window commands, every row bound to the
command manager, macOS chrome layout at 1024/1240/1440) and the full ctest suite pass; the app
launches. The GUI gestures below remain the composer's acceptance.

## Goal

On macOS the File, Edit and View menus live in the system menu bar, not in a drawn row inside the
window. The in-window menu row disappears and the editing area gains its height.

## Rules

1. **One model.** The existing `AppMenuModel` (a projection of the command registry) feeds the
   macOS bar through `juce::MenuBarModel::setMacMainMenu`. Names, enablement and live shortcut text
   still come from the registry only; no second action list.
2. **Menus:** File, Edit, View as today, plus **Window** with Minimise and Zoom. Minimise and Zoom
   are registry commands (Actions list, Commands search, assignable keystroke).
3. **App menu** ("Clef"): Check for Updates… ([D138](D138-Release-Update-Notice.md)), then the entries of
   the settings menu, with their live shortcuts. `⌘,` is the default binding for Audio settings when the key is free.
4. **The in-window menu row is removed on macOS.** Its contents move:
   - project name and modified mark: the window title only (already set by `onTitleChanged`);
   - the Commands… button and the settings glyph: the right end of the transport bar. The settings
     glyph still opens the settings menu under itself (F04 rules).
5. **Windows (later):** the drawn `MenuBarComponent` stays inside the window with the same model; the
   row layout there is today's.
6. The bar refreshes when bindings, enablement or focus change (`menuItemsChanged`), as the drawn bar
   does today.

Out of scope: new menus beyond Window (Transport, Track…), menu contents and order, a Help menu.

## Design

- `AppMenuModel` items get `commandManager = &commands.manager` (`bindToRegistry`), so the manager
  invokes them and the macOS bar sets each key equivalent from the live mappings;
  `menuItemSelected` is empty to avoid a second run. Keys still reach the focused component first
  (JUCE's `performKeyEquivalent`), so the context-aware dispatch and text editing win over the bar.
- `installMacMenu` calls `setMacMainMenu(model, settingsMenu)` after the registry exists and on every
  mapping change. `⌘,` was already Audio settings' default; `⌘M` is Minimise's.
- Zoom toggles the window between the display's usable area and its previous bounds.

## Design contract

`UI/DESIGN.md` §chrome (line ~117 and ~179) changes: on macOS the menus are the system bar; the
window chrome starts with the transport bar, which carries Commands… and the settings glyph at its
right end. Windows keeps the drawn menu row.

## Acceptance

- Automatic: the menu model returns File, Edit, View, Window; every item id resolves to a registry
  command; Minimise and Zoom are registered with names and are searchable.
- GUI (macOS): the system bar shows Composer DAW, File, Edit, View, Window; items show current
  shortcuts and greying follows focus; rebinding a key updates the menu text; no drawn menu row in
  the window; Commands… and the settings glyph sit at the right of the transport bar; `⌘,` opens
  Audio settings; Minimise and Zoom work from the menu and from Commands search.
