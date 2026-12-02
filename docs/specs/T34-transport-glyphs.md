# T34 — Transport Glyphs and Loop Colour

Status: Complete
Created: 2026-11-19
Completed: 2026-11-19
Depends on: T05, T06, T25

## Request

Begin replacing transport buttons with individual borderless glyph buttons that show state through colour. Record turns red when pressed. Loop and the loop band share the same yellow while looping is enabled.

## UI proposal

```text
transport row
  tool buttons: Return to Start | Play | Stop | Record
  record mode menu
  tool button: Loop
  wide only: Metronome tool button | 1 Bar | BPM and meter
  musical position | Transport Settings

timeline
  bars and beats ruler
  loop band: visible interval and endpoint grips
```

Use a 28-point click target and a 16-point vector glyph for each tool button. Return to Start uses a left-pointing triangle and start bar, Play a right-pointing triangle, Stop a square, Record a circle, Loop two repeat arrows, and Metronome a metronome outline. Each target has its own command, accessible name, tooltip with the current shortcut when assigned, and keyboard focus. The glyphs have no button frame or background tile. The existing keyboard-only focus cue remains separate from the frame.

| State | Glyph or band |
| --- | --- |
| Available | `TEXT` glyph, with hover and press tone feedback |
| Unavailable | `DISABLED` glyph. Record keeps its reason tooltip |
| Play or Metronome active | `ACCENT` glyph |
| Record pressed or recording | `DANGER` glyph during the accepted press and through preparation, count-in and capture. It returns to its idle or disabled colour when recording ends or the request is cancelled or rejected |
| Loop active | A shared yellow (`#E5C34F`, proposed `LOOP_ACTIVE` token) on the glyph, interval and endpoint grips |
| Loop inactive | Resting glyph and the existing dim band preview with accent grips |

The loop band uses the same active colour while the range is dragged, submitted, or confirmed. At compact widths Metronome stays in Transport Settings. The record-mode menu, count-in label, tempo and meter, position counter, and Transport Settings keep their current presentation. Transport commands, enablement, stop mode, snapping, range editing and range acknowledgement retain their current behavior.

## Acceptance criteria

- Each converted control has a separate target and dispatches its existing command through the command registry. Keyboard operation, accessible names, toggle states and shortcut tooltips are preserved.
- The converted buttons have no frame or tile at rest, on hover, or when pressed, active or disabled.
- Record is red on press and remains red for an accepted recording request through count-in and capture. Verify cancellation or rejection and Stop restore its state.
- The Loop glyph and visible band use the same yellow when enabled. Verify both toggle transitions and drag, release and range acknowledgement frames.
- Compare real egui renders at 1024 and 760 points with the approved layout and states. Check for overlap, clipping, and unrelated button flicker. Record automated and visual evidence separately.
- Update the transport bar, timeline rulers, tool button, icons, foundations and UI index alongside implementation.

## Approval

The user approved the six glyphs, the yellow and the Record lamp timing on 2026-11-19.
The user confirmed closure on 2026-11-19 after reviewing the transport screenshot.

## Evidence Archive

See [T34 history and verification](../evidence/T34-transport-glyphs.md) for progress,
commands, results, failures and verification limits.
