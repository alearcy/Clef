# D70 — Fades and crossfades · evidence

[Specification](../Specs/D70-Fades-And-Crossfades.md)

## Implementation

- `Source/ProjectSessionFades.cpp`: a fade is Tracktion's own clip fade (`fadeIn`/`fadeOut` in seconds and their
  `AudioFadeCurve` types), so playback, render, copy, paste, split and save carry it; `writeFades` sets both
  without Tracktion's proportional rescale. A crossfade is the pair of fades two overlapping audio parts get
  across exactly their overlap (Tracktion's `autoCrossfade` stays off). Each part remembers the overlap it last
  crossfaded at its start and end (`composerCrossfadeIn`/`composerCrossfadeOut`); `reconcileCrossfades()` runs
  inside the undo step of every edit that can change an overlap (move, resize, left trim, paste, duplicate,
  delete, split, import, the arrangement-block edits, Crossfade Selected Parts): a new or changed overlap
  crossfades (a new one at Equal power, Convex on both sides; a changed one keeps its shape), an unchanged one
  is left as it is (a removed crossfade keeps summing), an ended one takes its fades away. `adoptCrossfades()`
  marks the overlaps a document opens with as remembered, with no undo step and no modified flag, so a document
  from before D70 keeps summing them. Equal power = Convex on both sides, Equal gain = Linear.
- Anti-click: `Source/AudioFades.h` holds the application setting (engine property `antiClickAudioFades`) as an
  atomic read by the build-local Tracktion playback TU: `cmake/TracktionMidiSafety.cmake` replaces the two fade
  reads of `createFadeNodeForClip` with `composer::audioFades::played(...)`, which gives an edge without a
  fade 5 ms. Changing it restarts the playback graph; renders build their own graph and follow it.
- `Source/Arrangement.cpp` (timeline): `fadeLayout`, `paintFades` (curves, dimming, the crossfade X, the
  dashed end of a summed overlap, handles), `fadeHandleAt`, `fadeShapeAt`, the fade and shape gestures and
  `paintFadeOverlay` (readout, shape chip, grid line, crossfade hover chip); the audio part menu rows.
- Commands (fifteen, registry with assignable keys, no defaults): Fade In to Playhead, Fade Out from Playhead,
  Remove Fades, Crossfade Selected Parts, the eight Fade In/Out Shape commands, Crossfade Shape: Equal Power /
  Equal Gain (category Arrangement), Anti-click Fades (Settings), which the Settings › Editing checkbox runs.

## Validation (2026-11-13)

- **Automated:** `rtk proxy cmake --build build-tracktion-matched -j8`; `rtk proxy ctest -j4` in
  `build-tracktion-matched`: 23/23 passed; `build-style-kit` 1/1.
  - `AudioFadesSession` (`ProjectSessionTests --audio-fades`, fails on any JUCE assertion): a fade's length and
    Convex default; the fade out stops at the fade in; one undo step per fade and per shape; shapes per edge and
    the menu's shared shape; no crossfade shape without a crossfade and none but Equal power/gain; a fade dragged
    back is gone; Fade In to Playhead (the fade out shortens), Fade Out from Playhead, refused outside the
    parts; Remove Fades and its refusal; a split keeps each piece's outer fade, the cut edges none; Crossfade
    Selected Parts extends touching pieces 10 ms each way into a 20 ms Equal power crossfade, leaves the outer
    fades, one undo step; a crossfaded edge refuses a fade of its own; a move changes the crossfade with the
    overlap; Equal gain on both sides; Remove Fades leaves the overlap summing; an edit that keeps the overlap
    keeps it summing, one that changes it crossfades again at its shape; moved apart, the fades go from both;
    one part and a gap are refused; a left trim shortens the crossfade; deleting a part ends it; a paste carries
    the fades but not the side of a crossfade; a part inside another does not crossfade; save and reopen keep
    every fade, shape and crossfade and opening is no edit; a document from before D70 opens with its overlap
    summed and unmodified, and an edit then crossfades it; the anti-click setting is no undo step and does not
    modify the document.
  - `AudioFadesUI` (`ProjectSessionTests --audio-fades-ui [folder]`): a handle in each top corner, the edge
    below still trims; a fade in dragged to 1.4 s with its preview, Convex, one undo step; with Cmd the fade
    out starts on a grid line; Option + drag on the curve (not the audio under it) steps Convex → Concave and
    three steps down wrap to S-curve, one undo step; the target follows the redrawn curve; the part menu ticks
    Concave under Fade In Shape (its row the registry command) and disables Crossfade Shape; Fade In to Playhead
    through the registry; an overlap crossfades; Option-drag on a crossfade sets both sides to Equal gain; a
    crossfaded edge has no handle; a move drag shows a changed overlap crossfaded with nothing committed,
    dragged apart the crossfade is gone before the release, overlapping from the other side it forms on the
    later part, and the release commits what was drawn; with that part first in the track's order its crossfade
    is still the Option-drag target with the shape chip above the part; Settings search finds Anti-click fades in Editing; the checkbox turns it on
    without modifying the document; the command turns it off.
  - `AudioFadesPlayback` (`TransportTests --audio-fades`, fails on any JUCE assertion): on a constant file each
    of the four shapes, in and out, follows Tracktion's curve within 2·10⁻³; full level between the fades;
    removed fades render sample-identically to the plain part; Equal power puts both sides at −3 dB in the
    middle; Equal gain keeps correlated material level; a removed crossfade sums; Crossfade Selected Parts on a
    split never dips and has no step; anti-click ramps both edges over 5 ms, and off the render is
    sample-identical to before.
  - Updated: `CommandChecks` counts 460 actions; the D05 audio part menu lists the D70 rows; the D96 "click"
    search also finds Anti-click fades.
- **Real-component snapshots** (`UI/Library/snapshots/`): `fade-drag.png`, `fade-shape.png`, `crossfades.png`,
  `crossfade-move.png` (mid-drag), `settings-anti-click.png`, compared with boards 1–2. The part menu was checked by its rows, not snapshotted.
- **App:** the Debug app built and launched with `open -n`; its process was verified. No gesture was driven by
  hand.
- **User checks:** the composer drove the gestures in the running app, asked for the two follow-up fixes
  (crossfade shape chip, live crossfade while moving) and accepted them: "Funziona, fai il commit"; closed with
  "Sì, chiudi D70".

## Risks

- Real-time and persistence: fades are Tracktion's clip state, built into the graph on the message thread; the
  anti-click flag is an atomic read only while a graph is built. The crossfade memory is two clip properties
  written inside the edit's undo step; a document opened in another Tracktion host plays the same fades.
- `parts()` and painting ask each audio part for its overlaps (linear in the track's audio parts), so a track
  with very many audio parts costs quadratic work per paint.

## 2026-12-05 — Drag preview slowed down large projects

Composer, on `Examples/Audio.composer` (24 tracks, 750 parts): audio parts drag very slowly, the app had to be
force quit. While parts were dragged, every painted audio part asked for its moved view separately, and each
answer walked every part of the project. The preview is now computed once per paint
(`ProjectSession::audioPartsMoved`). Measured headless on a copy (Debug, all tracks in view): about 1.0–1.2 s per
dragged frame before, 0.1–0.2 s after; not moving, a paint takes about 50 ms. Not yet confirmed by the composer.
Still slow and unchanged: the first paint after a drop (0.6–0.9 s), the drop itself (0.25 s), and about 17 % of the
message thread spent idle refreshing track headers.

## 2026-12-24 — gestures on several selected tracks

- Composer, 2026-12-17: with several tracks selected, a cut, a move and fades must act on all of them, as REC does.
- Reproduced with `ProjectSessionTests --selected-tracks-ui` ("a move takes the lined-up part of the other selected track"
  failed). Cause: pressing a part selects its track alone, so the gesture never knew about the others. Split at Playhead
  read the selected tracks itself; the scissors did not.
- Fixed in the gestures (`gestureParts`, `selectGestureParts`), `setAudioFades` and `playheadFadeParts`. `restoreSelection` also
  reduced several selected tracks to one after every cut and undo; it now keeps those that still exist.
- `ctest` in `build-release`: 109/109 without the `needs-*` tests and LoadTest100, which were not run except AraUI.
- Checked by the composer in the app the same day: "funziona tutto".
