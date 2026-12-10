# T58 — Remove Take Gain

- **Status** — Done — closed on 2026-12-10 at the user's request after local verification
  and approval of the implementation. The [evidence record](../evidence/T58-remove-take-gain.md)
  records the outstanding live checks and CI status at closeout.
- **Priority** — Started after T57 at the user's request.
- **Task** — [T58](../../TASKS.md)
- **Evidence** — [T58 history and verification](../evidence/T58-remove-take-gain.md)

## Goal

Remove the volume fader in the header of each audio take lane and the per-take gain parameter
it controls. Keep the existing audio clip gain workflow.

## Requirements

1. Remove audio take gain as an editable parameter and as a factor in audio playback and
   rendering. Preserve ordinary audio clip gain and its existing editing behavior.
2. Open supported legacy projects with stored take gain values and ignore those values silently.
   Treat each legacy take gain as unity. Preserve clip gain, source media, take regions, comp edits,
   and fades. Opening the project leaves its saved files intact. Subsequent saves omit per-take
   gain data and reopen with the same result.
3. Remove the volume fader and its value readout from the audio take lane header. Remove
   Reset Take Gain from the lane menu, command search, and keyboard shortcut settings.
   Retain the existing Solo Take behavior.
4. Preserve Flatten Comp's rendered result under the new playback rules. Take to New Track
   still creates a track with the selected take's regions at their original timeline positions.
5. Update [T27](T27-audio-comping.md), the affected [T20 scenarios](T20-regression-harness.md),
   and the track lanes view documentation and UI index.

## UI proposal

```text
audio take lane
  header
    row: existing lane name and linked-track indicator
    row: existing S lamp
    row at 64 points and above: existing Plays readout
  timeline: existing take waveform, comp sections, and cut marks
  context menu: existing lane commands with Reset Take Gain removed
```

Reuse the existing header primitives for inline rename, link glyph, Solo Take lamp, readout,
and shared command menu. The lamp uses its existing off and lit states, accessible name, and
keyboard path. The current lane heights, resize behavior, and remaining controls apply at
both standard and narrow widths. Review regular and soloed lanes at 1024 and 760 points using
the existing gallery scenes and update the affected snapshots.

[Regular lane, 1024 points](../UI/snapshots/egui/t27-takes-lanes-1024.png) ·
[Regular lane, 760 points](../UI/snapshots/egui/t27-takes-lanes-760.png) ·
[Soloed lane, 1024 points](../UI/snapshots/egui/t27-takes-solo-1024.png) ·
[Soloed lane, 760 points](../UI/snapshots/egui/t27-takes-solo-760.png)

## Acceptance

- **Compatibility.** Open a legacy fixture with non-zero take gains and non-zero clip gain.
  Compare rendered audio with a fixture whose take gains are unity and whose clip gain is
  identical. Save and reopen, compare the rendered result again, and verify that the saved
  project omits per-take gain.
- **Comping.** Preserve tests for Slip, Solo Take, project replacement, and the affected
  T20 workflows M63 and M68. Verify that Flatten Comp matches the comp render and that Take
  to New Track transfers the selected take's regions.
- **UI.** Verify that the removed controls are absent from the lane and command surfaces,
  the Solo Take lamp stays reachable, and the lane has no overlap, clipping, or widget ID
  warnings at either documented width.
- **Manual.** Open a legacy project and verify playback with the old take gain ignored and
  clip gain retained. In a new project, verify the clip gain control and exercise Solo Take,
  Flatten Comp, and Take to New Track.
- **Closeout.** Record local automated checks, GUI and playback evidence, and green CI.

## Decisions

- The user requested removal of take gain during T20 on 2026-12-09.
- On 2026-12-10 the user chose to ignore legacy values, keep clip gain, remove the take-gain
  controls, and use the proposed manual acceptance scenarios.

- Keep project format version 10. The shared reader accepts the legacy field and discards its
  value. The serialized audio part structure omits the field.
