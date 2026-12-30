---
name: Window
kind: view
kit: composer::style::layoutWorkspace, WorkspaceRects
status: mixed
source: [Source/ProjectTabs.cpp, Source/MainComponent.cpp, Source/MainComponentLayout.cpp]
components: [project-tabs, transport-bar, tool-row, tabs, chip, menus]
snapshot: snapshots/ui17-light.png, snapshots/ui17-dark.png, snapshots/ui17-grey.png, snapshots/window.png, snapshots/ui15-compact.png
---

# Window

## Anatomy, top to bottom
1. macOS system menu bar (File, Edit, View, Window; Check for Updates and settings in the app menu; the Window menu also holds [About and Licenses](about.md)). On Windows a flat
   in-window menu row (`menuBarHeight` 28) with the project name, Commands… and the settings glyph.
2. [Project tabs](../components/project-tabs.md), 30, always shown (D111). Everything below belongs to the front tab's project.
3. [Transport bar](transport-bar.md), `transportHeight` 46, flat with 12 px of clear space below and between the left drawer and Sequencer.
4. Body:
   - **Left drawer**: the [channel strip](channel-strip.md) at `inspectorWidth` 208, full height from
     below the transport to the status row. Hidden, it gives its width back.
   - **Centre** (D121): the arrangement's area shows one of three views, chosen by the view switch in
     the [transport bar](transport-bar.md): **Sequencer** (the [arrangement](arrangement.md) with its
     [tool row](tool-row.md), 28), **Editor** (piano roll, the [ARA editor](ara-editor.md) for an ARA
     audio part, or the [audio editor](audio-editor.md) for a plain one) or **FX Racks**. Editor and FX
     Racks lie over the timeline right of the track column, which stays to choose tracks, always under
     the tool row and the timeline header (ruler and global lanes). A project with an orchestration has a fourth view,
     [Orchestra](orchestra.md) (D154), over the whole area. In the Editor the roll's tools take
     the row and the roll follows the arrangement's ruler: one ruler, one tool row. A hybrid track (MIDI and
     audio parts) shows MIDI | AUDIO (`TextToggle`, as the view switch) at the right end of the track band. Below a 6-pixel drag
     divider the **lower panel** holds only the [mixer](mixer.md), open or closed on its own, at most
     42 % of the body (never below 160).
   - **Right drawer**: Playlist, Monitor FX, Visibility, Assistant or Browser, one at a time, full height ([side drawers](side-drawers.md)).
5. Status row, `statusHeight` 24: the channel-strip toggle glyph at the left, the status message,
   the optional release-update pill (`ReleaseUpdateBadge`, D138, shown only when a newer GitHub release is available and not dismissed; `accent` tint and edge, crossed by a translucent [sheen](../components/sheen.md), D147; `snapshots/update-badge.png`),
   the MCP indicator when connected, then VISIBILITY, ASSISTANT and BROWSER at the right. [Navigation](../components/tabs.md) uses icons in narrow windows.
   At minimum width the view switch and Mixer follow the channel-strip toggle.

## Metrics
Use 12 px outer padding. On macOS the top inset sits above the project tabs.
The active tab touches the transport. Leave 12 px below the transport and
between the Inspector and track column. Use 6 px outer corners on the main
panels, keeping internal joins square. The reserved scrollbar column uses the Inspector surface so the gap remains 12 px when the bar is hidden.
The native window has a 1040 × 770 minimum,
including the 30 px tab row, in Clef's units: 1560 × 1155 on the screen at 150 % ([interface scale](../foundations.md)). Changing
the scale leaves the window where it is. Tests also exercise the project content at 1024 px.

## Rules
- Regions are separated by spacing and background roles only, never rules.
- The project name lives in the window title on macOS.
- Open issue: the app still keeps its own grid instead of `layoutWorkspace` (tracked since UI03).
- Motion (UI13): the channel strip and the right dock slide in and out over `slow` and the centre
  resizes with them; the mixer panel opens, closes and changes height over `slow` (a divider drag
  stays one to one). D121: a view switch takes `slow`; Sequencer to Editor opens the new view through a
  window growing from the selected parts, other switches cross-fade. The new view is laid out before
  the old picture fades, so the first switch is as smooth as the later ones. Between the Sequencer and the piano roll the
  grid glides (UI14): the ruler's zoom runs from one view's to the other's over `slow`. A window resize never animates.
