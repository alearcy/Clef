# T27 — Audio Comping, Take Lanes, and Fades

**Status:** Done 2026-11-23. Implemented in phases 1–6, fixed after two user check rounds, and
confirmed by the user ("tutto testato e funzionante"). Specification approved 2026-11-23 ("Approvo, fai la UI"); UI proposal approved
2026-11-23 ("Approvo, implementa").
**Priority:** P2.
**Date:** 2026-11-18 (planning draft); interview 2026-11-23.
**Task:** [T27](../../TASKS.md)
**Roadmap:** [Post-T03 backlog](../planning/post-T03-backlog.md)
**Depends on:** T14 audio tracks, recording, and media storage (done 2026-11-23); T26 take and
comp model (done 2026-11-19); T08 undo/redo; T09 clip editing.

## Reference decisions

The product decisions come from the external Composer DAW project. It is not part of this
repository and is never an API:

- `~/Documents/ChatGPT/DAW/Specs/D76-Audio-Takes.md` — audio takes and crossfaded comping.
- `~/Documents/ChatGPT/DAW/Specs/D70-Fades-And-Crossfades.md` — fades and crossfades on audio
  parts (brought into T27 by the 2026-11-23 interview).
- `D106-Audio-Recording.md` is the reference T14 already implemented.
- [Track lanes](../UI/views/track-lanes.md), [arrangement](../UI/views/arrangement.md), and
  [settings](../UI/views/settings.md) are the Clef UI references.

Clef inherits the behavior, not the C++ implementation. Tracktion's `WaveCompManager`, clip
fades, and the Composer storage format are historical references: Clef owns its take model,
fade path, and comp playback in Rust.

## Goal

Record several audio passes, keep every pass as a take, and assemble a click-free comp with
selection and crossfades, without flattening or deleting source media. Give every audio part
fades and automatic crossfades so edits join without clicks.

## Interview decisions (2026-11-23, user)

- **Scope:** the complete reference in one task: record modes for audio, takes and comp, comp
  crossfades per cut, slip, take gain, solo take, take groups, Flatten comp, Take to new track.
- **Record mode:** audio and MIDI keep **separate** global modes. The transport keeps
  `MIDI REC` and gains an `AUDIO REC` chip (Merge / Replace / New take). A track's own mode row
  (Global / Merge / Replace / New take) follows the chip of its own kind when on Global.
- **Fades:** D70 is brought into T27 in full: fade handles, four curve shapes, automatic
  crossfades on overlap, the fade commands, Crossfade Selected Parts, and the anti-click
  setting.
- **Overlap:** where two audio parts overlap with a crossfade, the lower part fades out and the
  upper part fades in across the overlap; outside the overlap the T14 covering rule holds.
  Removing a crossfade returns the overlap to covering (the upper part plays alone), not to a
  sum.
- **Existing parts:** T14 projects keep their overlapping and muted parts as ordinary parts; no
  migration and no "make takes" command. Takes come only from New take recording.
- **Hybrid tracks:** not adopted. Audio take lanes live on audio tracks with T26's grammar.
- **Values:** as the reference: Comp crossfade 10 ms default, 0–200 ms; Equal power default;
  take gain −30 to +12 dB in 0.1 dB steps; anti-click 5 ms and Crossfade Selected Parts 20 ms,
  fixed.
- **Take groups, partial pass:** when a New take pass records only some members of a group,
  the group stays linked: every unrecorded member receives an empty take at the same index so
  indices and the comp stay aligned (differs from the reference, which unlinks).
- **Keystrokes:** no default keystroke for any new command.
- **Anti-click setting:** an application preference (all projects), off by default, not saved
  in the project and never an undo step.

## Requirements

### Record modes for audio

R1. **Modes.** The project owns an audio global mode (Merge by default), saved and undoable,
    refused while a take is in progress, like T26's MIDI global mode. An audio track's
    effective mode is its own mode, or the audio global mode when the track is on Global. The
    recording target freezes every effective mode at Record. MIDI keeps T26's rules unchanged.
R2. **Merge.** T14's current behavior: a new part on top; the covered piece of an older part
    becomes a muted part. Loop: T14 R20a unchanged.
R3. **Replace.** As Merge, but the covered pieces are removed instead of muted; their files
    stay. Loop: the last complete pass replaces the loop range. A track that recorded nothing
    removes nothing.
R4. **New take.** The recording becomes a new take of the audio part under it. A recorded range
    touching several audio parts of the track first joins them into one part; their content and
    the gaps between them become take 1. The part grows to cover the recorded range; older
    takes are silent in the grown span. On empty space a new ordinary part is created. Loop:
    one take per complete pass, in one part covering the loop range, the last pass active.
    Punch: the take covers the punch range.
R5. **Activation.** A new take becomes active over its recorded range; the rest of the comp is
    unchanged.
R6. **Undo.** Stop commits the whole pass (audio and MIDI, takes, joins, comp, groups) as one
    undo step, `Record`.
R7. **Recording onto a part with takes.** Merge and Replace treat a part with takes as any
    part: the covered piece is split off and muted (Merge) or removed (Replace), keeping its
    takes and comp in the remaining pieces.

### Takes and comp

R8. **Take.** A take is what one pass recorded on that part: one or more audio regions (media,
    source offset, position in the part, length). Take 1 of a joined part keeps its former
    parts as regions, including their fades and crossfades.
R9. **Comp.** A part with two or more takes plays its comp: half-open sections, each a range
    assigned to one take. Inside a section the active take plays; where that take has no audio
    the comp is silent. The comp is virtual, as in T26: takes are the only stored source and
    playback and drawing resolve the comp from them. No rendered comp file exists.
R10. **Time base.** Audio take regions, comp sections, cuts, fades, and crossfades are
    measured in sample frames of the part's content (frame 0 is the part's start minus its
    offset), so they stay locked to the audio under tempo changes and move, trim, and split
    carry them. Grid snapping converts the grid's tick to a frame at the gesture.
R11. **Comp crossfade.** Every cut between two sections plays a crossfade centered on the cut.
    The default length is a project setting, **Comp crossfade**, 10 ms, 0–200 ms (0 = hard
    cut), saved with the project, one undo step `Comp crossfade`. A cut keeps the default until
    its own length is dragged; then it keeps its own value. Each cut has its own shape, Equal
    power (default) or Equal gain. A crossfade never extends past the neighbouring cut's
    crossfade or the part's edges; it shortens to fit.
R12. **Take lanes.** The `T n` chip, track-wide lanes, comp by Select drag, cut dragging, Use
    whole take, Delete take, Flatten comp, Take to new track, lane names, and lane heights work
    on audio tracks as T26 defines them for MIDI, with the same view-state rules.
R13. **Cut drag.** Clamped at the neighbouring cut with one grid step minimum; Option frees it
    with a one-frame minimum. The cut's crossfade moves with it. One undo step,
    `Move comp cut`.
R14. **Cut crossfade length.** On the track row the cut shows the crossfade X; dragging its
    edge changes only that cut's length, with a millisecond readout. One undo step,
    `Comp crossfade`.
R15. **Flatten comp.** The comp becomes ordinary audio parts: one per section (per region
    inside a section), at the same times, the cut crossfades becoming ordinary crossfades
    (R26) of the same length and shape. The rendered result is sample-identical to the comp.
R16. **Take to new track.** Creates an audio track below the owner, with the owner's channel
    format and no inserts, sends, or automation copied, holding the take's regions as ordinary
    parts at the same times. The lane name becomes the track name.
R17. **No file deletion.** Delete take and Flatten remove takes from the model only; media
    files are never deleted or rewritten.
R18. **Edit Take.** Audio has no editor in Clef yet; Edit Take and double-click on an audio
    lane are unavailable for audio parts, with the reason in the command's tooltip.

### On a take lane

R19. **Slip.** Cmd-drag on a take's audio on a lane moves that take's audio inside the part
    without moving the part or the comp; snapped to the grid, Cmd-Option free. Audio slid
    beyond the take's file is silence. One undo step, `Slip take`.
R20. **Take gain.** A value slider in the lane header, −30 to +12 dB, 0.1 dB steps,
    double-click resets to 0 dB. It applies to that take index wherever it plays, in every
    part of the lane. One undo step, `Take gain`; shown as a readout chip when not 0 dB. Unlike
    lane names and heights, take gain is project state and undoable.
R21. **Solo take.** An S toggle in the lane header. While on, the track plays that take over
    the whole of every part instead of the comp; one solo lane per track. View state only: not
    saved, not undoable, the comp unchanged. It ends on any comp edit of the track, undo, redo,
    save, or by toggling.
R22. **Part operations.** Fades on the part's outer edges, move, copy, paste, duplicate,
    split (every take and the comp split), resize, delete, and mute work on a part with takes
    as on any part. Resizing a part with takes is bounded by the union of its takes' regions.
R23. **Refusal.** Any later processing that would rewrite a part's source (reverse, normalize,
    quantize, stretch, gain to file, ARA) is refused on a part with takes with the reason
    "<part> has takes. Flatten the comp first." Clef has none of these processes today; the
    rule binds the tasks that add them.

### Take groups

R24. **Group.** Audio tracks recorded in the same New take pass form one take group. Their
    parts made by that pass share take indices and the comp: a comp drag, cut move, cut
    crossfade length or shape, Use whole take, Delete take, and Flatten on any member act on
    every member over the same time range, in one undo step. Slip, take gain, and solo stay per
    track.
R25. **Later passes.** A later New take pass onto a group's parts adds the take to every
    member. Members that did not record receive an empty take at the same index (silent where
    the comp selects it), so the group stays linked. **Unlink Takes** dissolves the group of
    the selected parts; each keeps its comp. Copy, paste, and duplicate produce parts outside
    any group; moving or trimming one member out of time alignment unlinks it in the same undo
    step. The lane header shows a link glyph with the number of linked tracks while a group
    exists.

### Fades and crossfades (D70)

R26. **Fades.** Every audio part has a fade in and a fade out, zero by default, drawn as a
    curve with the audio outside dimmed. A handle inside each top corner, shown on hover and on
    a selected part, sets the length; dragging it back to the edge removes the fade. Free by
    default; Cmd snaps to the grid. A readout chip shows the length (`s.sss s`). One gesture is
    one undo step. A fade never exceeds its part; fade in plus fade out never exceed the part's
    length; trim and split shorten fades that no longer fit. Split: the left piece keeps the
    fade in, the right piece the fade out; cut edges get none.
R27. **Shapes.** Linear, Convex, Concave, S-curve; a new fade is Convex. Option + vertical drag
    on a fade's curve or handle steps through the shapes live; release commits one step. The
    part menu lists Fade in shape and Fade out shape on a part that has that fade.
R28. **Crossfades.** When an edit makes two audio parts on one track overlap (move, resize,
    trim, paste, duplicate, import, Crossfade Selected Parts), the overlap becomes a crossfade:
    the lower part fades out and the upper part fades in across exactly the overlap. Its length
    is the overlap; it changes only by moving or trimming edges. Shapes: Equal power (default)
    and Equal gain, toggled by Option + vertical drag or the part menu. Drawn as one X over the
    overlap.
R29. **Removing and ending.** Remove Fades on a crossfade returns the overlap to covering (the
    upper part plays alone); a later edit that changes that overlap turns the crossfade back
    on. When the overlap ends, its fades are removed from both edges; a drawn fade the
    crossfade replaced is not restored (undo restores it).
R30. **Several overlaps.** Each adjacent pair crossfades by its own overlap; a part entirely
    inside another covers it and gets no crossfade. Muted parts take no part in crossfades.
R31. **Older projects.** Overlaps in projects saved before T27 keep covering until an edit
    changes them.
R32. **Anti-click fades.** An application preference, *Anti-click fades on audio parts*, off
    by default: adds a 5 ms fade to every audio part edge (and comp region edge) that has no
    fade. It applies to playback at once, is not drawn, and never changes a drawn fade's
    length.
R33. **Missing media.** A missing part keeps and shows its fades and plays silence; take
    regions on missing media follow T14's missing-media and relink path.

### Commands

R34. Every command uses the shared command registry, Commands search, and assignable
    keystrokes with live bindings; none has a default keystroke.

- T26 commands extended to audio: Track record mode, Show/hide take lanes, Use whole take,
  Delete take, Flatten comp, Take to new track, Rename take.
- Audio record mode: Merge / Replace / New take (global).
- Solo Take, Reset Take Gain, Unlink Takes, Comp Crossfade Shape: Equal Power / Equal Gain
  (on the cut pressed or pointed at last).
- Fade In to Playhead, Fade Out from Playhead, Remove Fades, Crossfade Selected Parts (touching
  parts extended 10 ms each way into the audio beyond their edges; refused with "No audio
  beyond the edge to crossfade" or "The parts do not touch").
- Fade In Shape and Fade Out Shape: Linear / Convex / Concave / S-curve (eight); Crossfade
  Shape: Equal Power / Equal Gain (two), on the selected parts.
- Anti-click Fades (toggles the preference).

Take gain and the Comp crossfade setting are value sliders, not commands.

## Model and persistence

- Schema version 3 (shared with T26); every new field is defaulted, so T14 and T26 projects
  open unchanged and round-trip without loss.
- `Project` gains the audio global record mode and the Comp crossfade default.
- `AudioPart` gains fade in/out (frames and shape), its crossfade state on each edge, and
  optional takes: take identities with their regions and slip, comp sections, each cut's own
  length (or none for the default) and shape, and an optional take-group identity.
- Take gain is stored per track and take index in project state (undoable), beside but not in
  T26's `TakeLanes` view state.
- Bounds: takes, regions, sections, and groups count against the existing audio part and
  project limits; exceeding them fails the edit with a reason.
- Save stays atomic; media files referenced by any take, muted part, or region stay in the
  package.

## Playback and realtime

- The device callback does not change. T14's per-track reader thread already renders audio
  ahead of the callback; T27 extends the plan it reads from flat, disjoint segments to a
  bounded list of segments with gain envelopes (fade shapes, take gain, comp crossfade ramps,
  anti-click edges), summed where they overlap. The plan is prepared off the audio threads
  when parts, takes, sections, fades, take gains, solo, or the anti-click preference change.
- Crossfades are sample-accurate. Equal power keeps the summed power within 0.1 dB on
  uncorrelated material; Equal gain keeps the summed amplitude within 0.1 dB on correlated
  material; 0 ms is a hard cut with no step beyond the material's own.
- Plan changes during playback follow T14's existing part-edit path; no partial plan is
  heard. PDC, latency compensation, and the anti-click bypass path are unchanged.
- Flatten, Take to new track, and every comp edit are model operations off the callback.

## Undo and view state

- Each recording, comp drag, cut move, crossfade length or shape change, Comp crossfade
  default change, slip, take gain, rename, delete, flatten, unlink, take-to-track, fade,
  fade-shape, crossfade, and Remove Fades action is one undo step. A refused command leaves no
  step.
- Lane visibility, names, and heights follow T26's view-state rules; solo take is unsaved view
  state.

## Out of scope

Warp and time-stretch; ARA (T29); automatic alignment of takes; whole-track playlists; a
rendered comp file; cleaning unused media; comping across tracks not recorded together; hybrid
MIDI/audio tracks; an audio editor and Edit Take for audio; fades on MIDI parts; curve tension;
a crossfade editor window; crossfades across tracks; converting existing overlapping parts into
takes; punch combined with loop recording (T14).

## Differences from the reference

- Separate global record modes for MIDI and audio.
- A removed crossfade returns to Clef's covering rule, not to a sum.
- A partial New take pass keeps the group linked with empty takes instead of unlinking.
- No hybrid tracks; no audio editor, so the read-only comp view and audio Edit Take are absent.
- Time positions of takes, cuts, and fades are sample frames, matching T14 parts.

## Open questions

None remaining from the interview. The UI proposal (below) is still to be written and approved.

## UI proposal

Status: **approved by the user on 2026-11-23** ("Approvo, implementa"). Mockup:
[T27-audio-comping.html](../UI/proposals/T27-audio-comping.html) (eight states, switch at the
top). Derived from [track lanes](../UI/views/track-lanes.md),
[arrangement](../UI/views/arrangement.md), [track header](../UI/views/track-header.md),
[transport bar](../UI/views/transport-bar.md), and [settings](../UI/views/settings.md). It
composes existing primitives; the new visuals are the audio lane header's second row (U4), the
comp cut X on the part (U5), and the slip preview (U6).

### Already designed — reused as written

| Surface | Source |
| --- | --- |
| `T n` chip, take lane band, header name, `Plays …`, three-dot menu, seam, rename, comp drag, cut grab | [track lanes](../UI/views/track-lanes.md) T26 |
| Fade curves, handles, drag readout, Option shape chip, part crossfade X, drag-time preview, missing part with fades, D70 part-menu rows | [arrangement](../UI/views/arrangement.md#fades-and-crossfades-d70) D70 |
| Audio part, waveform, muted part, "N muted below", missing part | arrangement D05/D106, T14 |
| Record mode chip and menu (`MIDI REC Merge ⋮`) | [transport bar](../UI/views/transport-bar.md), T26 |
| Record mode row in the inspector | T26 UI proposal |

**Clef difference for D70:** a removed crossfade does not sum; the upper part covers the
overlap as in T14, so the D70 "dashed hidden end" of a summed overlap is not drawn. The curve is
Clef's own fade function, shared by drawing and playback.

### New or changed surfaces

**U1 — Transport: AUDIO REC.**

```text
… ● · MIDI REC Merge ⋮ · AUDIO REC New take ⋮ · Punch · Loop · Metronome · Count-in …
```

A second record-mode chip, identical in form to `MIDI REC`, sets the audio global mode
(Merge / Replace / New take, current ticked). It is disabled during count-in, recording, and
pending transport transitions. Below 860 points both chips move to Transport Settings, as
count-in and Metronome already do. Tooltips: "MIDI record mode: Merge", "Audio record mode:
New take", with live bindings of the three commands each.

**U2 — Audio inspector: Record mode.** In the audio TRACK block, after Monitor:

```text
    Record    [ Global ▾ ]        menu: Global (Audio REC: New take) · Merge · Replace · New take
```

The row is the T26 menu row; on Global its value reads "Global · New take" so the effective mode
is visible. MIDI tracks keep their row unchanged (Global follows `MIDI REC`).

**U3 — Audio track header.** The `T n` chip sits beside the audio arm target as on MIDI
tracks, hidden below two takes. While a take is soloed (U4) the chip draws `accent`.

**U4 — Audio take lane header.**

```text
take lane header (audio, ≥ 40 pt)
  row 1: stripe · "Take 2" (11 bold) · ⛓ 2 (link glyph + linked tracks, secondary) ……… ⋮
  row 2: [S] · ═══●══ take gain slider ═══ "−3.0 dB"        (or "Plays 1.3–2.1" when ≥ 56 pt)
take lane header (audio, 24–36 pt)
  row 1: stripe · "Take 2" · "−3.0 dB" chip (only when not 0 dB) · ⛓ 2 · [S] · ⋮
```

- **S** is the mute/solo lamp (25 × 20), `field` off, `accent` on with dark ink; tooltip "Solo
  take — listen to this take alone; the comp is unchanged". One lane per track can be on;
  turning on another moves it.
- **Take gain** is the kit value slider (horizontal fader, 96 pt groove, value text to its right
  in `text`, `secondary` at 0.0 dB). Drag, arrows, Shift-arrows; double-click or Option-click
  resets to 0 dB. Below 40 pt the slider is hidden and the value shows as a `field` chip only
  when not 0 dB; the lane menu's Take gain… opens the same slider in a call-out.
- **Link glyph** (`link`, 11 px) with the number of linked tracks, shown only while the take's
  clips belong to a group; tooltip "Linked with Room, Overheads — comp edits apply to all".
- `Plays …` moves to a third row at heights ≥ 56 pt; below that it is the header tooltip.
- A click on the header outside its controls is Use whole take (T26); the controls have their
  own hit areas.

**U4a — Audio lane band.** Each clip's take regions draw their waveform in the track colour:
full strength on the sections the comp plays, ink at 40 % elsewhere, on the T26 8 % / 24 %
bands. Gaps inside a take (no audio) are empty `canvas`. Regions on missing media draw as the
missing part (`danger` edge, no waveform). Comp cuts stay the T26 dashed `accent` lines; the
cut's crossfade is drawn on the clip in the track row (U5), not on the lanes.

**U5 — Part with takes on the track row.**

- The name row reads "Vocal 01 · 3 takes"; the waveform is the comp, as it plays.
- Each cut draws the D70 crossfade X across its crossfade width (both curves in the part's ink,
  `canvas` 18 % shade); a 0 ms cut is a 1-px ink line at 50 %; a cut whose X is narrower than
  4 px draws only the line.
- Hover on the X: chip "Comp crossfade · Equal power · 10 ms · default" (or "· own").
- The X's left and right edges are 3-pt grab bands with the horizontal-resize cursor; dragging
  widens or narrows it symmetrically around the cut, free (sample precision), with a `peacock`
  readout chip "Comp crossfade 24 ms" and "· limit" when it reaches a neighbour or the clip
  edge. Escape cancels; release is one `Comp crossfade` step.
- Option + vertical drag on the X toggles Equal power / Equal gain with the D70 two-slot chip
  "Comp crossfade · Equal gain".
- While a take is soloed, the name row adds "· Solo Take 2" in `accent` and the cut X marks are
  hidden (the comp does not play).

**U6 — Slip on a lane.** Cmd + drag on a take's audio on its lane shows the hand cursor; the
take's waveform slides inside the fixed clip and section bands; a dashed 1-px ink line at 50 %
marks the start position; a `peacock` chip by the pointer reads "Slip +0.050 s · grid"
(Cmd-Option: no "· grid", sample precision). Audio slid past the file's ends leaves empty
`canvas`. Escape cancels; release is one `Slip take` step.

**U7 — Menus.**

```text
audio take lane ⋮            audio part menu (part with takes; D70 rows follow)
  Rename…                      Copy · Rename Part… · Duplicate · Mute Part · Delete
  Solo Take              ✓     ─ takes ─
  Take gain…                   Flatten Comp
  Reset Take Gain              Unlink Takes            (only in a group)
  Use Whole Take               ─ fades (D70) ─
  Unlink Takes                 Fade In to Playhead · Fade Out from Playhead
  Delete Take                  Crossfade Selected Parts · Remove Fades (danger)
  Flatten Comp                 Fade In Shape ▸ · Fade Out Shape ▸ · Crossfade Shape ▸
  Take to New Track            Comp Crossfade Shape ▸  (on the cut pointed at last)
                               Paste
```

Edit in editor is absent from audio lane menus; the Edit Take command is disabled for audio
with the tooltip "Audio takes have no editor yet". Every row is a registry command with its
live binding.

**U8 — Settings: Editing.** Clef has one settings window, Audio/MIDI Settings, whose
"Applies to" scope and Apply button restart audio. T27 adds an **EDITING** section below the
audio settings, outside that scope and applied at once (no restart):

```text
EDITING
  Anti-click fades   [✓] On     "All projects. Adds a 5 ms fade to every audio part edge without one."
  Comp crossfade     ═══●═══ 10 ms   "This project. Used by every comp cut without its own length."
```

The window title becomes **Settings**, and its Commands entry stays "Audio/MIDI Settings…"
plus a new "Editing Settings…" opening the same window scrolled to EDITING. The checkbox runs
the Anti-click Fades command; the slider is a value slider (0–200 ms, 1 ms steps, double-click
resets to 10 ms) and each release is one `Comp crossfade` undo step.

**U9 — Refusals and notices.** Crossfade Selected Parts refusals appear in the status row in
`danger` ("No audio beyond the edge to crossfade", "The parts do not touch"). A comp edit beyond
the project limits shows the T26 refusal in the status row. No take-group notice is needed: a
partial pass keeps the group.

### Accessibility

`Take n, plays <range>, gain −3.0 dB, linked with 2 tracks`, `Solo take, on/off`,
`Take gain, −3.0 dB`, `Comp crossfade at <position>, 10 ms, Equal power`,
`Fade in, 1.400 s, Convex`, `Audio record mode, New take`. Lane controls are reachable by
keyboard as in T26; every action is in Commands search.

### Out of scope for this proposal

An audio editor and the read-only comp view; hybrid-track lanes; a crossfade editor window;
named playlists.

### Acceptance (UI)

Gallery cases and goldens for the lane header rows at 40, 24 and 56 pt (S off/on, gain 0 and
−3 dB, link glyph), the cut X (rest, hover chip, length drag, limit, shape chip), the slip chip,
fade handles and shape chip, and the `AUDIO REC` chip; surface snapshots at 1024 and 760 points
for: audio take lanes open, cut crossfade drag, slip, solo take, fades and crossfades, the lane
and part menus, transport and inspector record modes, and Settings › Editing.

## Verification intent

- Merge records as T14; Replace removes covered pieces with files kept; New take adds a take
  active over the recorded range, joins touched parts, creates an ordinary part on empty
  space; loop New take gives one take per complete pass; punch limits the take.
- Comp selection and Use whole take play the expected take; each cut crossfades at the project
  length, sample-checked in an offline render of the reader plan; a dragged cut length and a
  shape change apply to that cut only; 0 ms is a hard cut; crossfades shorten to fit.
- Cut drag snaps to the grid; Option is free; the crossfade moves with it.
- Slip, take gain, and solo match the render; solo leaves the comp and undo history untouched.
- Two audio tracks recorded together comp together, sample-aligned; a partial pass keeps the
  group with an empty take; Unlink dissolves the group.
- Flatten yields ordinary parts and crossfades whose render equals the comp's; Take to new
  track; Delete take; no file deleted.
- Fades: each shape sample-checked; overlap crossfades in both shapes; Remove Fades returns to
  covering; separated parts lose their crossfade; anti-click on gives no step at a hard split,
  off is sample-identical to T14.
- One undo step per action, redo; save/reopen keeps takes, comp, cut lengths and shapes, slip,
  gains, groups, fades; T14 and T26 projects open unchanged.
- No allocation, lock, or I/O added to the callback; PDC unchanged.
- Commands in the registry with live bindings; real-component snapshots compared with the
  approved boards.
- Automated, GUI, listening, and hardware evidence stay separate.

## Implementation plan

| Phase | Scope |
| --- | --- |
| 1 | Model: fades, joints and reconciliation, takes, comp sections and cuts, take gains, Comp crossfade, groups, the painted piece list, every T27 part edit, the audio record mode |
| 2 | Engine: the disk plan renders the painted pieces with their gain ramps, summed where they overlap |
| 3 | Session: fade, crossfade and comp edits as undo steps, the anti-click preference, solo take |
| 4 | Recording: audio Merge / Replace / New take, loop and punch, take groups |
| 5 | UI: transport and inspector modes, lanes, cut crossfades, slip, fades, menus, Settings › Editing |
| 6 | Commands, UI documentation, snapshots, verification |

## Progress

- **Phase 1 (2026-11-23).** `crates/model/src/audio/` becomes a module: `fade.rs` (curves,
  crossfade shapes, joints, ramps), `takes.rs` (takes, regions, sections, cuts), `play.rs` (the
  painted piece list), `edits.rs` (reconciliation and the T27 edits). Decisions taken while
  implementing:
  - A crossfade is remembered on the upper part's edge as a joint with the overlap it was made
    for. After every edit the overlaps are compared with those before it: a new or changed one
    turns on (replacing both own fades), an unchanged one keeps its state, so an overlap saved
    before T27 keeps covering with no migration step.
  - Parts gain a sub-tick `nudge` (frames after the start tick) so flattened comps and
    Crossfade Selected Parts keep exact sample positions, and a `gain` (tenths of a dB) that
    carries a flattened take's gain; no control edits it in T27.
  - Take sections address takes by index; take gains and the Comp crossfade live with the audio
    parts, so each change is one audio-parts undo step.
  - Evidence: `cargo test -p clef-model` 77 passed, including sample-level checks that a cut
    crossfade keeps equal power, that 0 ms is a hard cut, that crossfades shorten to fit, and
    that Flatten renders identically to the comp (`tests_t27.rs`).

- **Phases 2–3 (2026-11-23).** The engine's disk plan (`crates/engine/src/disk.rs`) now takes
  the painted pieces: it indexes them into spans of the voices sounding together and the reader
  thread sums them with their ramps; each voice reads through its own file cache, so two passes
  of one loop file can crossfade. The device callback and the broker are unchanged. The session
  adds `Action::SoloTake`, `Action::SetAntiClick` (saved in `editing.json` beside the audio
  preferences), `Action::AudioTakeToNewTrack`, and `TransportAction::SetAudioRecordMode`; an
  audio edit that changes nothing records no step; Delete Take shifts the lane view state of
  the tracks it touched; a change to a track's takes, undo, redo, and save end its solo.
  Evidence: `cargo test` 367 passed (engine `a_crossfade_sums_both_parts_with_their_ramps_in_one_span`,
  session `t27_audio_edits_are_undo_steps_and_a_comp_edit_or_undo_ends_the_solo`), clippy clean.

- **Phase 4 (2026-11-23).** Recording freezes each audio track's effective mode at Record
  (its own, or the audio global mode). Merge is T14's placement; Replace removes the covered
  pieces and keeps the last complete pass; New take joins the touched parts into one part
  whose take 1 is what they played (as heard: several joined parts' own takes are not kept as
  separate takes), keeps an existing part's takes and appends to them, grows the part over the
  recorded range, and adds one take per complete pass (a loop pass cut short by Stop is dropped
  when an earlier pass is complete). Hosts made in one pass form a take group; members of an
  existing group that did not record get an empty take at the same index. Evidence:
  `new_take_joins_the_part_under_it_groups_tracks_and_fills_absent_members`,
  `replace_removes_the_covered_piece_and_loop_new_take_keeps_complete_passes`; `cargo test`
  369 passed, clippy clean. Recording through a real input stays hardware evidence.

- **Phases 5–6 (2026-11-23).** UI (`crates/ui/src/audio_takes.rs`, `audio_parts.rs`,
  `arrangement.rs`, `primitives/timeline.rs`, `transport.rs`, `audio_import.rs`, `lib.rs`): the
  record-mode chips, the audio inspector's Record row, the `T n` chip and lanes for audio tracks,
  audio lane bands, header rows, slip, cut drag, part fades, crossfade and cut X marks with their
  gestures and readouts, the part and lane menu rows, Settings › Editing, 24 registry commands
  (no default keystrokes) and the `link` icon. UI documentation updated: track lanes,
  arrangement, transport bar, settings, icons, index. Gallery stage `t27` (`examples/t27_gallery.rs`)
  renders `docs/UI/snapshots/egui/t27-takes-{lanes,solo,fades,settings}-{1024,760}.png`.

### Differences from the approved UI proposal

- **U1:** a project without audio tracks shows only `MIDI REC` (as before). With audio tracks,
  from 1100 points both chips show; below 1100 one `REC` chip holds both menus (the proposal moved
  them into Transport Settings below 860 points; at 1024 points two full chips do not fit).
- **U4:** the S toggle is the shared solo lamp (lit in the solo colour, not `accent`); the take gain
  is the shared value slider's track form (96 points, a 0 dB mark, the value beside it) rather
  than a groove with a cap. An audio take lane is at least 48 points (the user found the 24-point
  minimum pushed the S lamp out of the lane), so the two-row header always shows and the 24-point
  one-row form and gain chip are gone; `Plays …` shows from 64 points. There is no Take gain…
  call-out (Reset Take Gain is in the menu).
- **U5/D70:** Option + vertical drag steps shapes from the fade handle only (not anywhere on the
  curve); a fade, shape or cut-crossfade drag draws its result live, but fades and crossfades are
  not previewed while parts are moved; there is no hover chip on a part crossfade.
- **U7:** the shape choices are captioned rows in the part menu (the menu primitive has no
  submenus).
- **U8:** as proposed, but the Comp crossfade slider is 96 points.

## Verification — 2026-11-23

Automated (all on macOS arm64, `rtk cargo` with `--locked`):

- `cargo test` — 370 passed, 35 ignored (17 suites); `cargo clippy --all-targets -- -D warnings`
  clean; `cargo fmt --all --check` clean.
- Model: equal-power and equal-gain sums at comp cuts and part crossfades, 0 ms hard cut,
  crossfade fitting, Flatten sample-identical to the comp (`tests_t27.rs`), Crossfade Selected
  Parts extension and refusals, reconciliation keeping pre-T27 overlaps covering, groups, slip,
  take gain, solo, Delete Take down to an ordinary part, JSON round trip.
- Engine: summed voices and ramps in one span (`disk.rs`); the reader streaming test passes.
- Session: one undo step per audio edit, no step for a no-op, solo ended by a comp edit and by
  undo, Take to New Track and its undo, audio record mode separate from MIDI, the anti-click
  preference saved; recording commits in Merge, Replace and New take including joins, loop
  passes and groups (`audio_take.rs` tests).
- UI: every gallery control named (including the new stage), transport and session layouts fit
  at 760 and 1024 points, lane strip splitting.

GUI evidence: the gallery renders above, compared by eye with the approved mockup (differences
listed above). Not yet checked by the user.

### For the user to check (GUI, listening, hardware)

1. Record two New take passes on one audio track over an existing part; open `T n`; comp by Select
   drag; drag a cut; listen across cuts at 10 ms and 0 ms; drag a cut's X edge on the track row and
   Option-drag it to Equal gain.
2. Record two audio tracks together in New take; comp one and hear both follow; Unlink Takes.
3. Slip a take with Cmd-drag; change its take gain; Solo Take and back; save, reopen.
4. Drag fade handles, step shapes with Option, move one part over another and hear the crossfade;
   Remove Fades; Crossfade Selected Parts on two split parts.
5. Toggle Anti-click fades in Settings › Editing and hear a hard split; change Comp crossfade and
   undo it.
6. Flatten Comp and hear it unchanged; Take to New Track; Delete Take down to one.
7. Loop-record New take passes; Replace over an existing part.

### User check round 1 — 2026-11-23

The user reported four problems; all fixed:

1. **Take lane header unlike the mockup** (no gain slider): the take gain is now the value
   slider's track form with a 0 dB mark and the value beside it.
2. **`Autosave failed: invalid audio track state`**: project validation still rejected take lanes
   on audio tracks (a T14 rule). Every audio part edit validates the project, so this was also
   the cause of 3.
3. **Select drag on a take lane made no comp**: the comp edit failed that same validation once
   the lanes were shown.
4. **A fade appeared only on release**: the lane now draws the edit a fade, fade-shape,
   crossfade-shape or cut-crossfade drag will make, while the pointer moves.

Round 2: the user confirmed comp, fades and Flatten work, and asked for a taller minimum lane
height because the S lamp spilled out of short lanes. Audio take lanes are now at least 48 points
(`Track::take_lane_height`; MIDI lanes keep 24).

Also fixed: an audio take lane consumed Escape on every frame. Regression tests:
`audio_tracks_and_parts_round_trip_and_audio_tracks_hold_no_instrument` (model),
`t27_audio_edits_are_undo_steps_and_a_comp_edit_or_undo_ends_the_solo` with shown lanes
(session), `dragging_on_an_audio_take_lane_comps_the_range`,
`dragging_on_an_audio_take_lane_in_the_app_sends_a_comp` and
`a_fade_drag_previews_its_edit_until_release` (UI). Snapshots re-rendered.

## Approval gate

Both gates were passed on 2026-11-23. On 2026-11-23 the user ran every check above in the app
(GUI, listening and hardware) and reported "tutto testato e funzionante"; T27 is complete.
