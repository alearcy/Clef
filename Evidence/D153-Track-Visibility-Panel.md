# Evidence — D153 Track Visibility Panel & Saved Views

## 2026-12-28 — Approval, implementation, automated checks and snapshot

- **Composer approval:** spec and interactive mockup (`UI/Mockups/D153/VisibilityPanel.html`) approved 2026-12-28 ("Mockup approvato, dammi la possibilità di associare alle view un comando da tastiera o un comando MIDI per poterle richiamare al volo").
- **Kit build and tests:**
  - `rtk proxy cmake --build build-style-kit -j 8 && rtk proxy ctest --test-dir build-style-kit --output-on-failure` — **PASS (1/1)** (`ComposerStyle`, including `Icon::visibility` glyph check).
- **App build and tests:**
  - `rtk proxy cmake --build build-tracktion-matched --target ClefApp ProjectSessionTests -j 8` — **PASS**.
  - `rtk proxy ctest --test-dir build-tracktion-matched -R "^(VisibilityPanelUI|AppSymbolVisibility|TrackIcons|AudioEditingUI|LinkedTracksUI|InstrumentOutputsUI)$" --output-on-failure -j 4` — **PASS (6/6)**.
  - `rtk proxy ctest --test-dir build-tracktion-matched -R "^ProjectSession$" --output-on-failure` (run outside sandbox for CoreAudio) — **PASS (1/1)** (includes `CommandChecks` with 653 registered commands and `ChromeAndToolsChecks` verifying status bar layout with `VISIBILITY | ASSISTANT | BROWSER` across 1024–2560 px widths).
  - `VisibilityPanelUI` verifies:
    - `Show visibility panel` command registration, discoverability, and right-dock mutual exclusion with Browser and Assistant.
    - Status-bar ordering (`VISIBILITY | ASSISTANT | BROWSER`) with no overlap.
    - Hierarchical folder/track tree, tri-state folder checkboxes, single-step undo, vertical drag-paint across tracks in one atomic undo step, and panel-only case-insensitive search filtering without hiding project tracks.
    - All Visibility Agents (`With Parts`, `Audio Only`, `MIDI Only`, `Routing Only`, `Show All`, `Hide Muted`, `Hide Disabled`, `Invert`) with single-step undo.
    - Saved Views (`Save`, `Rename`, `Delete`, active-match dot, undo/redo, and save/reopen persistence without schema bump).
    - Per-view keyboard shortcut assignment via `commands.manager.getKeyMappings()` and live dispatch recall.
    - Per-view MIDI Learn capture and MIDI Trigger recall (Note On, CC rising edge >= 64, Program Change, device filtering) via the lock-free/allocation-free `ViewTriggerHub` MIDI-thread listener.
- **Real-component snapshot comparison:**
  - Rendered via `rtk proxy build-tracktion-matched/ProjectSessionTests_artefacts/Debug/ProjectSessionTests --visibility-panel-ui /tmp/d153-renders` and saved to `UI/Library/snapshots/visibility-panel.png`.
  - Visually inspected against `UI/Mockups/D153/VisibilityPanel.html`: matches header (`Visibility`, `5 / 8` counter, close button), `SearchField`, `All` + `Agents ▾` controls, hierarchical tree with tri-state checkboxes, colour stripes, track/output icons, muted badge, disabled text state, `ROUTING` section, pinned `VIEWS · 3 / 10` footer with `+ Save`, active dot, keyboard shortcut (`^⌥1`) and MIDI trigger chips (`CC 21`, `C3`, `PC 4`), and right-aligned status bar (`VISIBILITY | ASSISTANT | BROWSER`).
- **Native GUI / physical hardware MIDI:** composer verified the Visibility panel, saved views and bindings in the running app (`Clef.app`) on 2026-12-28 ("tutto perfetto"); no audio DSP changes.

## 2026-12-29 — Texts below 11

- `InterfaceScale` (D145) failed on `main`: the `VIEWS` and `ROUTING` headings and the muted badge were 10.5, 10 and 9.5. They now use
  `metrics::small` (11). `InterfaceScale` and `VisibilityPanelUI`: passed. New snapshot inspected: nothing is cut.
