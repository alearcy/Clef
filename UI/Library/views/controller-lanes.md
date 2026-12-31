---
name: Controller lanes
kind: view
kit: layoutLaneStack, layoutLaneHeader, paintLaneHeader, paintVelocityLane, paintControllerLane, controllerLanePosition, controllerName, isSwitchController
status: mixed
source: [Source/PianoRollViews.h (Velocity, Controller, RegionLane, LaneHeaders)]
snapshot: snapshots/kit-gallery.png
---

# Controller lanes

- Velocity opens the stack and is always present (72 default); one lane per MIDI controller follows
  it downwards (64 default, 40–240), each opened by a 4-pixel resize gutter. A new lane appears
  directly under velocity; "+ Add lane" is the last strip of the stack; its menu also holds
  "Dynamics (notation)" and "Score", ticked while the [dynamics or score lane](score-lane.md) is shown.
- Lane headers live in the keybed column (as wide as the longest name): name with number
  ("Modulation CC1"; a custom name replaces only the controller part), top/bottom scale values
  aligned vertically with the lane's plotted max/min (6 px inset from top and bottom) flush at the
  right edge, collapse chevron, and remove target when removable (centred vertically on the right
  edge when expanded so it never displaces the top scale label, and on the title row when collapsed).
  Name click focuses, double-click renames, Tab moves on. Resize by the header's top border.
  Collapsed lanes keep a curve preview.
- Use 11 px bold names and range values. Paint the existing 4 px resize gutters in the workspace background across both header and data.
- Headers on `automationHeader` (`panel` while focused) over an `automationLane` band.
- Shape carries meaning: continuous = filled curve with points and bend handles; switch (64–69) =
  held steps, no handles. Points are 7-px dots (8 px selected); the hollow bend handle is 4 px, so
  position reads before curvature. Every lane uses the part's track colour; `accent` marks only focus and
  selection. No data renders an explicit empty state.
- Region automation lanes of the shown part follow, with a REGION caption (11-px `accent`).
- Values crossing the kit are normalised 0…1; the host converts 0…127.
