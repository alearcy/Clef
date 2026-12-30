# D79 — Glue tool: MIDI to MIDI, audio to bounce, hybrid to audio

Status: CLOSED 2026-11-19. Automated checks pass (see Evidence); the composer ran the GUI and listening checks
(TEST_GUI.md, Colla), including the glue under a transposition ("OK il glue funziona perfettamente"; "Ascoltato, chiudi D79"). Spec approved 2026-11-19 ("Approvo, fai il mockup"), including the three open points with their
recommendations. Mockup (Claude Design, approved 2026-11-19, "Approvo, ma il glifo del tool lo vorrei più simile
a quello di logic"; the glyph was redrawn as a glue tube tilted 45°, nozzle down-left with one drop, pointer
hotspot on the drop): https://claude.ai/artifact/RsZTGfnWfnPs2H6nKv9uKE —
board 1 the Glue stroke across MIDI, audio, hybrid and single-part tracks (spans and outcome chips), board 2 the
result after release, the hybrid question (two wordings) and the render status row, board 3 the glyph, part and
Edit menus, Commands search and the refusal lines. The board's two question wordings are both kept: the first
for a single hybrid track, the second (one line per track) when a gesture renders more than one track.
Builds on [D92](D92-Scissors.md) (the stroke tool it mirrors), [D66](D66-MIDI-Takes.md) (MIDI join keeps takes),
[D76](D76-Audio-Takes.md) (audio take hosts), [D70](D70-Fades-And-Crossfades.md), [D71](D71-Part-Edge-Time-Stretch.md),
[D72](D72-Strip-Silence-Normalise-Reverse.md), [D73](D73-Audio-Quantise.md), [D75](D75-Audio-Stretch-Algorithms.md),
[D77](D77-Gain-Trim-Automation.md) (what an audio part sounds like), [D59](D59-FX-Composer.md) (the instrument
in the Plugin slot) and [D17](D17-Commands-And-Keybindings.md) (commands).

## Interview (2026-11-19)

- Gesture: a pointer tool **and** a command. The tool works by dragging through parts (D92 stroke style).
- Audio to audio: one new rendered file with everything the part does before the track: part gain, gain curve,
  fades and crossfades, stretch/warp/quantise, reverse, silence in the gaps. Fader, pan, inserts and sends excluded.
- Hybrid (MIDI and audio parts together): the composer is warned that everything becomes audio; the MIDI parts
  are rendered through the track's instrument and the result is one audio part with the other audio.
- MIDI render source: the instrument (or instrument rack) only, before inserts, fader, pan and sends.
- Instrument tails past the last part are cut: the result covers exactly the glued range.
- MIDI gaps are included, overlapping notes kept as they are.
- The originals are replaced; one undo step restores them. Original audio files stay in the project's pool.

## Behaviour

### Gesture

- Sixth arrangement tool, after Scissors: **Glue** (new glyph `Icon::glue`; the pointer carries it). Arrangement
  only: the piano roll has no Glue tool (Legato, D47, joins notes).
- Press on a part and drag: every part the pointer crosses, on every track it crosses, is collected and drawn
  highlighted while dragging. Release glues, **per track**, the crossed parts of that track into one part. A track
  with fewer than two crossed parts is untouched. A click on a single part glues it to the next part on its track
  (a gesture that would glue nothing does nothing and leaves no history).
- Overlapping parts are crossed together: the pointer collects every part under it, the ones hidden below the
  visible part included. A click on a pile of overlapping parts therefore glues the pile (not the next part). Of
  parts that start together, the visible one gives the name and colour. Covered **muted** parts (the pieces a
  recording replaced, D106) are left out and stay.
- If the pressed part belongs to the selection, the selected parts of the crossed tracks are glued too (as
  Scissors treats a selection).
- Command **Glue Parts** (default **Cmd+J**): glues the selected parts per track (tracks with fewer than two
  selected parts are skipped). Tool command **Arrangement: Glue tool** (default **J**). Both in the shared
  registry, the Actions list, Commands search, assignable, with live bindings in menus and tooltips; Glue Parts
  also appears in the part context menu and the Edit menu, greyed out when it would glue nothing.

### Per track, by the kinds of the glued parts

- **All MIDI → one MIDI part**, from the start of the first to the end of the last; gaps stay empty; every note
  and controller keeps its project time, overlaps included; notes hidden by a part's offset stay hidden (they are
  outside the new part's range only if they were outside their own). Takes kept per index and comp sections kept
  (D66); where overlapping parts play different takes, the notes of both keep playing. Articulation
  directions (D63) and region automation (D61.2) move into the glued part at their project time. Name, colour and routing of the first part. No render, no question.
- **All audio → one audio part on a new rendered file** covering the glued range: each part sounds exactly as it
  plays now (part gain, D77 gain curve, D70 fades and crossfades between the glued parts, D71/D73/D75 stretch and
  warp, D72 reverse); gaps are silence. The new part has neutral part gain, no gain curve, no fades, no warp, no
  reverse: it is all in the file. Fades of the first part's start and the last part's end stay audible in the file;
  a crossfade with a part **not** glued is kept as a D70 fade on the new part's edge. Name and colour of the first
  part. No question.
- **MIDI and audio → one audio part** (hybrid): a confirmation first — "Glue to audio: the MIDI parts are played
  through *<instrument>* and replaced by audio, together with the audio parts. Undo restores them." —
  **Glue to Audio** (default) / Cancel. The MIDI parts are rendered through the track's Plugin slot (instrument or
  instrument rack) alone, with the track's tempo, transposition (D78) and articulation output as heard; the audio
  parts as above; the two are summed into one file. Tails past the range end are cut. One question per gesture,
  listing the instruments when several tracks are hybrid.

### Under a transposition (D78)

- The rendered file holds the **written** pitch: the track plays as written while it renders (MIDI passes the
  transposition node unchanged, audio parts play their copies without the shift, prepared first). The glued part
  then follows the Transpose lane like every audio part, so an offset is heard once and a later change of the lane
  still reaches it. A track that already plays as written renders as it plays. Composer, 2026-11-19 ("Sì, correggi").
  Trade-off: in a hybrid glue the instrument's part is then pitch-shifted audio, no longer notes played transposed.

### Refusals (a notice, no history)

- Recording in progress; a glued audio part with missing media; an ARA part not yet rendered ("Render ARA to
  audio first", D87); a hybrid track with no instrument in its Plugin slot, or a quarantined one (D88).
- Parts on a frozen or disabled track, once D81/D83 exist.

### The rendered file

- Written to the project's Audio folder as "<first part name> Glue.wav" (unique name), 32-bit float, the project
  sample rate, stereo when any source is stereo or the instrument is, mono otherwise.
- Rendered offline on the message thread with a progress notice and Cancel; cancel or failure deletes the file and
  leaves the project untouched. The project changes only after the file exists: one undo step "Glue".
- Undo removes the new part and restores the originals; the file stays in the pool (as every recorded file does)
  until the project's unused-media cleanup removes it.

## Invariants

- Tracktion model and undo, no second model. One gesture or command = one transaction; refused or cancelled
  glues leave no history.
- MIDI glue never renders and never loses a note, controller, take, direction or automation point.
- Audio glue: the glued range renders sample-identically (within float rounding) to playing the originals with
  the track's inserts, fader and sends bypassed. Nothing runs on the audio thread beyond Tracktion's offline
  render; the live graph is not touched while rendering.

## Architecture

- **Gesture**: `Arrangement` gains the Glue tool beside Scissors and reuses its stroke collection; per-track
  grouping is a pure function of the crossed parts (testable).
- **MIDI**: `ProjectSession::joinParts` (D66, already used by take recording) becomes the single join; it is
  extended to move region automation and to keep the first part's name, colour and routing.
- **Audio and hybrid** (as specified; the implementation took the fallback, see Implementation): render in a scratch Edit, as `renderAraPart` does: copy the glued parts' clip states
  (with their clip plugin lists, so D77's PartGainPlugin plays) at their offsets into a single-track scratch Edit,
  and render with track and master plugins off. Hybrid copies the track's Plugin-slot state (plugin or rack) into
  the scratch track as its only plugin. The first implementation step is a **probe** that renders both a glued
  audio range and a hybrid range and compares them with a render of the live track with inserts bypassed; if
  copying the instrument state is not faithful (plugin state, latency, rack modulators), the fallback renders the
  live Edit's track with `allowedClips` and a temporary insert bypass, stopped transport, inside one restore scope.
- **Persistence**: none new; the result is ordinary parts and an ordinary audio file. No schema bump.

## Acceptance

Automatic (Tests): stroke grouping per track; MIDI glue keeps notes, gaps, takes, directions and region
automation and restores in one undo; audio glue of parts with gain, gain curve, fades, crossfade, stretch and
reverse renders equal (within -90 dB residual) to the originals; hybrid render of a test instrument equals the
live render with inserts bypassed; tails cut at range end; refusals leave no history; commands registered with
defaults `J` and `Cmd+J`. GUI (the stroke highlight, the hybrid question, menus) and listening are recorded
separately.

## Out of scope

- Including track inserts, fader or sends in the render (that is D82 Bounce in place and D80 Render).
- Gluing across tracks into one track; gluing in the piano roll.
- Keeping audio takes through an audio glue: a take host renders its current comp (see open point 1).

## Open points (recommendations)

1. Audio take hosts (D76) in an audio glue: **render the current comp, other takes are dropped** (undo restores
   them); alternative: refuse until the comp is flattened.
2. Hybrid with an instrument that has latency: **compensate** (the file is aligned to the timeline) — the render
   must remove the plugin's reported latency.
3. Default keys `J` / `Cmd+J`: **free today**; `G` is Grid: Auto.

## Evidence

[History and evidence](../Evidence/D79-Glue-Tool.md).
