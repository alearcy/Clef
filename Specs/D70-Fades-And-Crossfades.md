# D70 — Fades and crossfades

Status: CLOSED 2026-11-13 — automated session, window and render checks and real-component snapshots pass;
user acceptance after the hand-driven checks and the follow-up fixes: "Funziona, fai il commit", then
"Sì, chiudi D70". Interview 2026-11-13; spec approved 2026-11-13
("Approvo, fai il mockup"), including the open points below; mockup approved 2026-11-13 ("Approvo tutto").
Builds on [D05](D05-Audio-Editing.md) (audio parts, the left and right trim bands, split), [D34](D34-Part-Resize.md)
(edge resize), [D92](D92-Scissors.md) (split), [D16](D16-Part-Context-Menu.md) (part menu),
[D96](D96-Settings-Window.md) (Settings window) and [D17](D17-Commands-And-Keybindings.md) (commands).
Mockup (Claude Design, approved 2026-11-13, "Approvo tutto", with the 12-px name inset and the dashed end of a
summed overlap): https://claude.ai/artifact/8cNxVaNrXFtBMAjsB4rSW2 — board 1 fades and
crossfades on audio parts (handles, drag readout, Cmd snap, the four shapes and the Option-drag chip, Equal power
and Equal gain crossfades, a removed crossfade, a missing part with fades), board 2 the audio part menu, Commands
search and Settings › Editing.

## Goal

Shape the start and end of audio parts and join overlapping audio parts without clicks, with the gestures a film
composer expects from Logic or Cubase. Audio parts only: MIDI parts have no fades. An audio part on a MIDI track
(D100) fades like one on an audio track.

## Behaviour

### Fades

- Every audio part has a **fade in** and a **fade out**, both zero by default. A fade is drawn over the part as
  a curve from the edge to the fade's length, the audio outside the curve dimmed.
- **Handle**: a small square inside each top corner of the part, under the name row's height, shown on hover
  and on a selected part. It sits inside the D05 trim band's height but above it, so the corner's handle
  fades and the rest of the edge band still trims. Dragging the handle towards the centre sets the fade's
  length; dragging it back to the edge removes it. A readout chip shows the length while dragging
  (`s.sss s`, the D05 trim readout's style). One gesture = one undo step.
- **Snap**: free by default (audio parts are locked to absolute time); holding **Cmd** snaps the fade's end to
  the adaptive grid (D39).
- **Several at once**: on one of several selected parts, or on a part of one of several selected tracks (with the parts
  of the others that start with it for a fade in, end with it for a fade out), the handle and Option-drag set every one of
  them to the same length or shape, in one undo step; each fade stops at its own part's limit, MIDI parts and
  crossfaded edges are left out.
- **Limits**: a fade never exceeds its part; fade in + fade out never exceed the part's length (the dragged
  fade stops at the other one). Trimming or splitting a part shortens a fade that no longer fits.
- **Split** (D92, Split at playhead): the left piece keeps the fade in, the right piece keeps the fade out; the
  cut edges get no fade.
- **Curve shapes**: Linear, Convex, Concave, S-curve. A new fade is Convex. **Option + vertical drag** on the
  fade's curve (or its handle) steps through the four shapes, the curve redrawing live; release commits one undo
  step. The part's context menu lists *Fade in shape* and *Fade out shape*, each with the four shapes ticked,
  on a part that has that fade.

### Crossfades

- When an edit makes two audio parts on the same track overlap (move, edge resize or trim, paste, duplicate,
  import, the Crossfade command), the overlap becomes a **crossfade** automatically: the earlier part fades out
  and the later part fades in across exactly the overlap. Its length is always the overlap; it changes only by
  moving or trimming the parts' edges.
- **Shapes**: Equal power (default) and Equal gain. Option + vertical drag on the crossfade toggles between them;
  the context menu of either part lists *Crossfade shape* with both, ticked.
- Drawn as one X-shaped pair of curves over the overlap, the later part's audio on top.
- **Removing** a crossfade (Remove Fades) leaves the overlap in place and both parts sound summed there, as
  before D70. A later edit that changes that overlap turns the crossfade back on.
- When the overlap ends (the parts are moved apart), the fades that formed the crossfade are removed from both
  edges. A part's own drawn fade on that edge, replaced when the overlap formed, is not restored (undo restores
  it).
- More than two audio parts overlapping at one point: each adjacent pair crossfades by its own overlap; a part
  entirely inside another is summed and gets no crossfade.
- An overlap between an audio part and a MIDI part on a MIDI track is not a crossfade: they play side by side,
  as in D100.

### Anti-click edge fades (Settings)

- **Settings › Editing** gets a toggle, *Anti-click fades on audio parts*, off by default, with the caption
  "Adds a 5 ms fade to every audio part edge that has no fade." It is an application setting: it never dirties a
  document, never enters the undo history, and is not saved in the project. It applies to playback and render
  at once, is not drawn, and never changes the length a drawn fade shows.

### Commands

Registered in the shared registry, listed in Actions and Commands search, with a user-assignable keystroke and no
default binding. Available when at least one selected part is an audio part (or as stated).

- **Fade In to Playhead**: on each selected audio part the playhead is inside, the fade in runs from the part's
  start to the playhead (the fade out shortens if needed). With several tracks selected, also on every audio part of
  those tracks the playhead is inside.
- **Fade Out from Playhead**: likewise, from the playhead to the part's end.
- **Remove Fades**: removes the fade in, fade out and crossfades of the selected audio parts.
- **Crossfade Selected Parts**: for each pair of selected audio parts on one track that touch or overlap, makes
  a crossfade. Touching parts are extended over each other by 10 ms each way around the boundary (a 20 ms
  crossfade), using the audio each file has beyond its edge; if a file has less, the crossfade uses what there
  is; if neither has any, the pair is refused with "No audio beyond the edge to crossfade". A pair with a gap is
  refused with "The parts do not touch". Already-overlapping pairs get their crossfade back on. One undo step.
- **Fade In Shape: Linear / Convex / Concave / S-curve**, **Fade Out Shape: Linear / Convex / Concave /
  S-curve** (eight commands), **Crossfade Shape: Equal Power / Equal Gain** (two): set the shape on the selected
  audio parts that have that fade or crossfade.
- **Anti-click Fades**: toggles the Settings checkbox (a checkbox invokes a registry command, per the library),
  available always.

## Edge cases

- Undo/redo restores lengths and shapes exactly. A refused command leaves no history step.
- A missing audio part (D05) keeps its fades and shows them; it plays silence.
- Copy, paste and duplicate carry the fades and shapes.
- Changing the tempo does not move a fade: fades are in seconds, like the audio parts (D05).
- Save and reopen keep every fade, shape and crossfade. Projects saved before D70 open with no fades, and their
  existing overlaps stay summed until an edit changes them.
- Waveform zoom (D05) scales the waveform only, never the fade curves.

## Acceptance

- Drag a fade in and a fade out on an audio part, change their shapes with Option-drag and from the menu, undo
  and redo; the render follows each shape (sample-checked against the curve).
- Move a part over another on the same track: the overlap crossfades with equal power, the summed level stays
  steady through the crossfade on correlated material for Equal gain and on uncorrelated material for Equal
  power; remove it and the overlap sums; move them apart and the crossfade is gone.
- Crossfade Selected Parts on two parts split from one file plays without a click and without a level dip.
- With the anti-click setting on, a hard split of a sine renders without a step at the cut; off, the render is
  sample-identical to D05.
- Save, reopen and find every fade, shape and crossfade intact.
- Every command is in the registry, Actions and Commands search, with an assignable keystroke and correct
  availability.

## Out of scope

Fades on MIDI parts, fades that bend in more than one dimension (curve tension), a crossfade editor window,
crossfades across tracks, fades as gain automation (D77), time-stretched fades, audio take comping crossfades
(D76).

## Points approved with the spec

- The Crossfade Selected Parts length (20 ms) and the anti-click length (5 ms) are fixed values, not settings.
- A part's drawn fade that a crossfade replaced is not restored when the parts move apart.

## Resolved points and differences from the mockup

- Anti-click Fades is a fifteenth command: the library's checkbox rule says a checkbox runs a registry command.
- A crossfade's Option-drag sets that crossfade only; the Crossfade Shape commands set every crossfade of the
  selected parts.
- Crossfade Selected Parts refuses the whole command, with no history, when any selected pair has a gap, lies
  inside another part, or has no audio beyond its edges; it does not do the valid pairs alone.
- The playhead commands skip an edge that is part of a crossfade (its length is the overlap).
- A fade handle's drag follows the pointer's travel from the press, so grabbing a corner does not jump the fade.
- Follow-up after the composer's first hand checks (2026-11-13): "quando faccio drag up col mouse e tasto
  modificatore per cambiare il fade, mi esce una finestrina [...] la stessa cosa devo vedere con il crossfade" and
  "vorrei vedere che si disegna in tempo reale appena le due parti convergono [...] e deve sparire in realtime".
  The crossfade's Option-drag target and hover now look at every part under the pointer (the later part may
  come first in the track's order), the shape chip moves inside the part's top on the first visible row (above
  it was under the band and clipped), the overlap paints over both parts, and a move drag previews the fades the
  move would leave (`ProjectSession::audioPartMoved`, the same overlap and crossfade rule the move's
  reconciliation writes).
- The app's arrangement zoom in the snapshots is narrower than the boards' 80 px per bar; the geometry is the
  same.

## Evidence

[History and evidence](../Evidence/D70-Fades-And-Crossfades.md).
