# D153 — Right-side Visibility panel and saved views

Status: DONE 2026-12-28 — verified by composer in the running app (mockup `UI/Mockups/D153/VisibilityPanel.html` approved; real-component snapshot verified at `UI/Library/snapshots/visibility-panel.png`).
[History and evidence](../Evidence/D153-Track-Visibility-Panel.md).
Extends [D54](D54-Track-Visibility-Presets.md) (track show/hide flags and ten named view presets),
[D27](D27-Track-Folders.md) (folder hierarchy and collapse), [D17](D17-Commands-And-Keybindings.md) (shared command
registry), [D94](D94-Browser.md) (right-side drawer dock) and [D144](D144-Readable-Track-Names.md) (readable shortened
names).

## Goal

Give composers a persistent Cubase-style **Visibility** panel in the right-side dock — directly beside **Assistant** and
**Browser** — to show or hide individual tracks, folders and sections with checkboxes or vertical drag-paint, apply
quick visibility filters (Agents), and save, update, rename, delete and recall named track views without leaving the
workspace.

## Behaviour

### Dock and entry point

- **Status-row button:** `VISIBILITY` (`style::TextToggle` with new kit glyph `Icon::visibility`, an open eye matching
  `Icon::hidden`'s crossed eye) sits in the bottom status bar directly left of `ASSISTANT` and `BROWSER`. In narrow
  windows it collapses to its glyph just like `ASSISTANT` and `BROWSER`.
- **Right drawer:** opens in the shared right-side dock (`248 px` default width, resizable `200–400 px` from its left
  edge, animated with UI13 `slow` slide). Mutually exclusive with Browser, Assistant, Playlist and Monitor FX, like all
  right drawers.
- **Commands (D17):**
  - **Show Visibility Panel** (toggle; View menu, Actions, Commands search, assignable keystroke, live shortcut in
    tooltip and menu; unassigned by default).
  - Existing D54 commands (`Track visibility` popup, `Show All Tracks`, `Hide Selected Tracks`, `Save View Preset`,
    `Recall View Preset 1–10`) stay registered and act on the same Tracktion state.

### Panel layout (top to bottom)

1. **Header row:** bold title **Visibility**, visible/total channel counter (`"18 / 24"`, `secondary`), and close `×`
   button.
2. **Filter & Agents strip:**
   - Kit `SearchField` (`"Filter tracks…"`) filters rows inside the Visibility panel only (never hides tracks in the
     arrangement); enclosing folders stay shown while a child matches.
   - Compact action bar below search:
     - **All** button (invokes `command::showAllTracks`, disabled when every channel is already shown).
     - **Agents ▾** menu button with one-step undoable visibility actions:
       - *Show All Tracks*
       - *Show Selected Tracks Only*
       - *Show Tracks with Parts*
       - *Show MIDI Tracks Only*
       - *Show Audio Tracks Only*
       - *Show Routing & Master Only*
       - *Hide Muted Tracks*
       - *Hide Disabled Tracks*
       - *Invert Visibility*
3. **Hierarchical track & folder tree** (main scrollable list):
   - Reflects the project's arrangement order: pinned root tracks/folders first, musical folders and tracks in nested
     order (12 px indent per folder depth), then a `ROUTING` section for buses, FX returns and the master.
   - **Folder row:** disclosure chevron (`drawDisclosure`, collapses/expands the folder in the panel tree), 3 px folder
     colour stripe, folder icon/glyph, D144-shortened name (full name in tooltip), and a **tri-state checkbox**:
     - ticked = all descendant channels visible;
     - indeterminate dash = some visible, some hidden;
     - unticked = all hidden.
     Clicking a folder checkbox shows or hides every descendant channel in **one undo step** (all-visible → hide all;
     partial or all-hidden → show all).
   - **Track row:** 3 px track colour stripe, track icon or kind glyph (`trackMidi`, `trackAudio`, `trackOutput`),
     D144-shortened name (full name in tooltip), and a checkbox at the right (or left, matching Cubase's clean
     left-aligned checkbox column — see mockup).
     - Hidden tracks draw their name dimmed (`secondary`); visible tracks draw in `text`.
     - Clicking a checkbox toggles that track immediately (one undo step).
     - **Vertical drag-paint on checkboxes:** pressing on any track checkbox and dragging vertically across rows sets
       every swept track to the pressed track's new target state (show or hide) in **one atomic undo step** on release.
     - Clicking a track's name selects it in the arrangement; double-clicking a hidden track reveals it and selects it.
   - Hiding never mutes a track (D54 invariant preserved); mixer and arrangement both follow `trackHidden`.
4. **Saved Views section** (pinned footer under a 1 px `divider`):
   - Header row: uppercase `VIEWS` caption (with count, e.g. `VIEWS · 3 / 10`) and **`+ Save`** button.
   - Displays every populated slot among D54's 10 named document slots, ordered `1`–`10`.
   - Each view row (`24 px`) shows: slot number badge (`1`–`10`), view name, live shortcut and/or MIDI trigger badge
     (right-aligned in `secondary`, e.g. `⌥1`, `CC 21`, `C3`, `PC 4`; full device and channel in tooltip), and an
     `accent` dot when the project's current visibility matches that view. While learning MIDI for a slot, the row
     highlights in `accent` and reads `"Listening for MIDI…"`.
   - **Click** a view row: recalls that view (D54 `recallViewPreset`: one undo step for track visibility, restores folder
     collapse state).
   - **Right-click** on a view row:
     - *Update View* — overwrites that slot with the current visibility and folder collapse state, keeping its name (one
       undo step).
     - *Rename…* — renames the view (one undo step).
     - *Assign Keyboard Shortcut…* — captures a key combination in a compact dialog and assigns it to
       `command::recallViewPreset1 + slot - 1` in the shared D17 key mappings (updating menus, Actions, Commands search
       and tooltips live).
     - *Clear Keyboard Shortcut* — removes the key binding from that slot (enabled when bound).
     - *Learn MIDI Trigger* / *Cancel MIDI Learn* — listens on all physical MIDI inputs and binds the next Note On,
       CC (rising edge >= 64) or Program Change to that view slot (Escape cancels).
     - *Clear MIDI Trigger* — removes the MIDI binding from that slot (enabled when bound).
     - *Delete View* (`danger`) — clears that slot (one undo step).
   - **MIDI trigger recall:** stored per-user in application properties (`viewPresetMidiTrigger1`..`10`, matching D40's
     `tapTempoMidiTrigger`) so hardware controllers work across every project. Matching runs lock-free and
     allocation-free on the MIDI thread (`std::atomic<int>` packed trigger per slot) and recalls the view on the message
     thread. Only the front active tab listens.
   - **`+ Save`**: prompts for a view name and saves into the first free slot (`1`–`10`). When all 10 slots are occupied,
     lets the composer pick which slot to replace.
   - Empty state: compact hint `"No saved views yet"` so the track list keeps maximum vertical space.

## Model additions

Extends `ProjectSession` (reusing D54's existing XML attributes `composerHidden` and `composerViewPresets`, **no schema
bump**):
- `setTrackVisibility(const std::vector<juce::ValueTree>& show, const std::vector<juce::ValueTree>& hide, const juce::String& undoName)` — single undoable batch visibility transaction (used by Agents, folder toggles and drag-paint).
- `renameViewPreset(int slot, const juce::String& name)` — undoable rename of an existing slot.
- `deleteViewPreset(int slot)` — undoable removal of an existing slot.
- `viewPresetMatchesCurrent(int slot) const` — reports whether a saved view's hidden set matches the current project
  visibility (exact match on current visible/hidden channels so the active dot clears immediately once the composer
  tweaks a checkbox).

## Invariants

- Tracktion document and undo manager remain the sole authority; hiding never mutes or alters audio routing or playback.
- Zero audio-thread work; message thread only.
- Existing D54 `.composer` files reopen with all saved view presets intact and appear immediately in the panel's `VIEWS`
  section.
- Every user action (`Show Visibility Panel`, `Show All Tracks`, `Hide Selected Tracks`, `Save View Preset`, `Recall
  View Preset 1–10`) stays in the shared command registry with live bindings.

## Acceptance

- **Automated (`ComposerStyleTests` + `ProjectSessionTests` / new `VisibilityPanelUI` check):**
  - `Icon::visibility` renders cleanly in `StyleTests`.
  - `Show Visibility Panel` command is registered, toggles the right drawer, stays mutually exclusive with Browser and
    Assistant, and status bar buttons never overlap at 1024–2560 px widths.
  - Clicking a track checkbox toggles `trackHidden` without muting; vertical drag-paint toggles multiple tracks in one
    undo step; clicking a folder tri-state checkbox toggles all descendants in one undo step.
  - Visibility Agents (Selected Only, With Parts, MIDI Only, Audio Only, Invert, Hide Muted, Hide Disabled, Show All)
    produce exact visibility sets and undo in one step.
  - Saved Views: `+ Save` creates a view, click recalls it, `Update View` updates its hidden set, `Rename` renames it,
    `Delete` removes it; all survive save/reopen and undo/redo cleanly.
  - Per-view keyboard shortcut assignment and MIDI Learn / MIDI Trigger recall (Note On, CC rising edge >= 64, Program
    Change) recall views immediately and persist across reloads.
- **Visual snapshot & composer acceptance:**
  - Real-component snapshot (`UI/Library/snapshots/visibility-panel.png`) compared with the approved mockup
    (`UI/Mockups/D153/VisibilityPanel.html`), plus composer check in the running app.
