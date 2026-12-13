# D125 — Project overview minimap and toggleable status info box

## Goals

Give the composer an always-visible horizontal project overview in the bottom footer bar — between the left drawer controls and the right `ASSISTANT` / `BROWSER` buttons — so orientation, scrubbing across the arrangement, and horizontal zooming are always one drag away. Move non-error status messages out of the footer into a compact, toggleable info box under the channel strip, and promote error messages to Clef's modal dialog so errors are never missed when the info box is closed.

## Approved behaviour and UI proposal

### 1. Footer layout
From left to right in the 34 px bottom footer strip:
1. **Inspector toggle** (`inspectorButton`, 24 × 24 px, left margin 18 px).
2. **Status info toggle** (`infoButton`, 24 × 24 px, 6 px right of `inspectorButton`): a `ToolButton` with a crisp `i` info glyph. Lit (`peacock` / `accent` lamp) while the status info box is open. Wired through the shared command registry (`command::toggleStatusInfo`, "View: Toggle Status Info", searchable in Commands, user-assignable keystroke, live shortcut in tooltip).
3. **Project overview minimap** (`ProjectOverview`, height 26 px, vertically centred in the footer): spans the full remaining horizontal space from `infoButton.getRight() + 12` to `(mcpIndicator.isVisible() ? mcpIndicator.getX() : assistantButton.getX()) - 12` (when `viewsBelow` is active on narrow windows, starts 12 px right of `mixerButton`). Always visible; no hide toggle.
4. **Right controls**: `mcpIndicator` (when active), `ASSISTANT`, `BROWSER` — unchanged.

### 2. Project overview minimap (`ProjectOverview`)
- **Surface**: flat `canvas` background with a 1 px `divider` border (`controlRadius` corners), matching the arrangement surface across Composer Dark, Composer Light and Composer Grey.
- **Time span**: `[0, overviewEnd]` where `overviewEnd` is the maximum of the last part end, the loop end, the current playhead, the visible arrangement right edge, and a minimum floor (e.g. 16 bars) so an empty project still shows a sensible strip.
- **Content**:
  - **Parts**: thin horizontal bars (1–3 px tall depending on musical track count, distributed top-to-bottom in track order) drawn in each track's colour (`part.muted` at reduced alpha).
  - **Loop range**: when loop is enabled and loop length > 0, a subtle `accent` translucent band across the top edge (or full height at low alpha) spanning `[loopStart, loopEnd]`.
  - **Visible viewport window**: a crisp rectangle representing the arrangement's current visible beat range `[visibleStart, visibleEnd]` (subtle `field` / `text` translucent fill with a 1 px `secondary` / `accent` border, minimum visual width 12 px so it remains grabbable even at deep zoom).
  - **Playhead**: a 1.5 px vertical line in `text` (or `danger` while recording) tracking `displayPositionInBeats()` live on every timer tick.
- **Interactions**:
  - **Click outside the viewport window**: centres the arrangement view on the clicked beat and begins a pan drag immediately if the pointer stays down.
  - **Drag inside the viewport window**: pans the arrangement horizontally (`arrangement.scrollViewTo(...)`).
  - **Drag left or right edge of the viewport window** (5 px hit zone on each edge, `LeftRightResizeCursor`): zooms the arrangement horizontally by updating `[visibleStart, visibleEnd]` via `arrangement.showBeats(...)` (clamped to valid zoom limits and minimum span).
  - **Double-click anywhere on the overview**: fits the entire project width (`arrangement.fitWidth()` / `showBeats(0, contentEnd)`).
  - When the composer pans or zooms via the overview during playback, `followPlayhead` yields until the playhead re-enters the visible range (same freedom-of-movement rule as manual scrolling).

### 3. Status info box and error dialogs
- **Status info box**: a compact panel anchored immediately under the channel strip (at the bottom of the left inspector column when the inspector is open, or floating cleanly above `infoButton` when the inspector is closed), displaying the latest status message (and optional recent history lines) in `panel` surface with a 1 px `divider` border.
- **Default state**: closed by default so the footer stays uncluttered; toggled via `infoButton` or `command::toggleStatusInfo`.
- **Error messages**: calls to `showStatus(text, /*isError=*/true)` still record the message in the status info box, and additionally present a Clef `style::Dialog::notify` (when the window is showing and no other `style::Dialog` is already open) so errors are always immediately visible to the composer.

### 4. UI Library updates
- Add `UI/Library/components/project-overview.md` documenting the minimap anatomy, states, interactions and colour roles.
- Update `UI/Library/views/window.md` (or the relevant footer view doc) for the `infoButton`, status info box and footer overview.

## Edge cases
- **Empty project**: shows an empty `canvas` strip with the viewport rectangle and playhead at bar 1; double-click is a safe no-op.
- **Deep zoom (sample depth)**: viewport window clamps to a minimum 12 px grab width while preserving accurate centre/edge mapping.
- **High track count (100+ tracks)**: part bars compress cleanly to 1 px rows without overlapping outside the strip bounds; painting stays lightweight (cached or direct rectangle loop, no allocations per frame).
- **Automated / headless tests**: `style::Dialog::notify` for errors only opens when `isShowing()` is true (never blocking headless test runs).

## Acceptance
- The overview minimap is always visible in the footer between the left `i` button and the right `ASSISTANT`/`BROWSER` controls in Sequencer, MIDI Editor, Audio Editor and FX Racks.
- Parts appear in their track colours, the loop band reflects active loop state, the playhead tracks playback smoothly, and the viewport box reflects both scroll and zoom in real time.
- Clicking/dragging pans, edge-dragging zooms horizontally, and double-clicking fits the project.
- The `i` button (and `View: Toggle Status Info` in Commands/Actions with assignable shortcut) toggles the status info box under the channel strip; error messages surface via `style::Dialog::notify`.
- Verified across Composer Dark, Composer Light and Composer Grey via automated tests, real-component snapshots, GUI interaction, and a green CI run on the branch merged to `main`.

Evidence and verification history: [Evidence/D125-Project-Overview-Footer.md](../Evidence/D125-Project-Overview-Footer.md).
