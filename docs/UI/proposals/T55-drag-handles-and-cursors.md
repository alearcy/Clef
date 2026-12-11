# T55 — Drag Handles and Pointer Cursors

Approved 2026-12-11. [Task specification](../../specs/T55-drag-handles-and-cursors.md).

![Annotated mockup comparing current and proposed note grips, low zoom, clip edges, and locator bands](T55-drag-handles-and-cursors.png)

## Layout and primitives

```text
Piano roll note       [ start grip |       move       | end grip ]
MIDI clip             [            move              | loop  ↔  ]
                      [            move              | trim  ↔  ]
Audio part            [ trim       |       move       | trim     ]
Loop / Punch band     ··· draw ··· [ start |   move   | end ] ··· draw ···
```

Extend the [Note](../components/note.md) primitive, the existing
[arrangement](../views/arrangement.md) clip and part handles, and the shared
[locator band](../views/timeline-rulers.md). The schematic shows interaction zones. Audio fade
and crossfade targets retain their current positions and take precedence where they overlap trim.

## States

| State | Pointer | Handle cue |
| --- | --- | --- |
| Rest | Current tool cursor | Primary notes show a light grip at each eligible edge. Existing clip, audio and locator grips use their current rest states. |
| Body hover | Open hand | The current selection and item fill identify the body. |
| Edge hover | Horizontal resize | The actionable grip strengthens. In the piano roll, this also reveals the grip on an unselected note. On MIDI clips only the active trim or repeat grip strengthens. |
| Moving | Closed hand | The existing move preview follows the pointer. |
| Resizing | Horizontal resize | The active grip follows the edited edge and keeps its hover emphasis. |
| Empty ruler area | Existing draw/default cursor | Existing range drawing and preview. |
| Keyboard focus, disabled or unavailable | Existing pointer behavior | Existing focus and availability cues. |

Use a 2-point `text` mark at rest for eligible primary note grips and `accent` for the targeted
note grip on hover or resize. Use the existing role for each locator band, with a thicker grip at
the targeted locator. Use existing theme roles for clip and audio edge highlights. Keep cues inside
the visible item and distinguish the active grip by thickness as well as color where adjacent hues
can be similar. Use the current specialized cursor when a fade, crossfade or alternate tool owns
the gesture.

## Hit areas

- Notes have up to 5 points per edge, from the current 3. Cap each edge at one-third of the note
  width. Below 9 points, the note body is the move target.
- MIDI clips and audio parts have up to 8 points at each currently editable edge, from 6. Cap each
  edge at one-third of the visible item width and retain each surface's existing minimum width for
  an edge to be actionable. MIDI clip repeat stays in the upper half of the right edge and trim in
  the lower half. A clipped viewport boundary cannot act as an item edge.
- Loop and Punch retain their current 5-point distance on either side of a locator. The closest
  locator wins when both are in reach. An exact tie goes to the start locator. The remaining
  interior moves the range and the remaining exterior draws one.

Standalone take-lane gestures, separators and mixer controls are outside this proposal.
