# D154 — Orchestra view

Status: spec and mockup approved by Arcy 2026-12-29 ("Approvo"). All four steps of the order of work are built;
the composer's trial on a real Suno stem is still open.
[Mockup](https://claude.ai/artifact/6Fet28vyA9o6DeDus8TL6F) (source in `UI/Mockups/D154/`; the first round of three
proposals is in `first-round/`). History: [evidence](../Evidence/D154-Orchestra-View.md).

Builds on [D139](D139-Dettato-Transcription.md) (transcription and its kept analysis), [D146](D146-Stem-Separation.md)
(stems), [D68](D68-Split-Chord-To-Tracks.md) (voices to tracks), [D128](D128-Articulation-Split-Loads-Library.md)
(articulation libraries), [D132](D132-Articulation-Classifier.md) (Classify, Write Dynamics),
[D133](D133-Level-Matching.md) (level match), [D149](D149-Track-Icons.md) (instrument from the track name),
[D110](D110-Project-Templates-And-Track-Presets.md) (track presets), [D121](D121-Editor-In-Place.md) (centre views) and
[D17](D17-Commands-And-Keybindings.md) (commands). They stay true unless changed here.

## Goal

Turn one part, typically an ensemble stem made with Suno, into an orchestra: clean it, find its voices, share them
among tracks that exist and new ones, and give each the right articulations and dynamics, in one place and without
submenus.

Words used here: the **source** is the audio or MIDI part being orchestrated; a **voice** is one line found in it; a
**player** is a track that plays one or more voices; a **linked part** is a part Clef writes on a player and keeps up
to date.

## Decisions (interview and feedback 2026-12-29)

- A tool of its own, organised by tracks (proposal A).
- Voices go to existing tracks and to new tracks in the same operation.
- One source at a time; no orchestration that changes from section to section.
- Players stay linked to the source until the composer writes them.
- No rhythm patterns or arpeggios: they are added later in the FX Rack.
- Three sections, left to right: Source & Clean-up, Voices & Players, Expression & Output.
- Audio source: the Dettato controls, with a live preview of the notes and of the voices they make. MIDI source: three
  clean-ups.

## Opening

1. **Orchestrate…** acts on one selected audio or MIDI part and opens the view **Orchestra**, a centre view beside
   Sequencer, Editor and FX Racks. Its name is in the view switch while the project has an orchestration. A detach
   button opens it in its own window.
2. A source has at most one orchestration. Orchestrate… on a source that has one opens it. The project may hold several;
   the source card's menu chooses which is shown.
3. An audio part not yet transcribed starts Dettato first: a dialog asks what the audio is (Detect instruments is not
   offered: the source is treated as one ensemble), the strip of D139 shows the progress and can cancel it, and the view
   opens with the result. A part already transcribed in this session uses its kept analysis at once, with the settings
   it was transcribed with. A part warped before it was transcribed (D73) is heard again for the orchestra.
4. The transcription made here creates no track of its own and does not change the project tempo. To set the tempo from
   the audio, the composer uses Transcribe to MIDI… first (D139).

## 1 · Source & Clean-up

5. The card shows the name, the range and, for audio, where it comes from (the stem of D146, the instrument told to
   Dettato). The source itself is never changed.
6. **Audio.** Sensitivity, Note length, Shortest note and Clean-up (Off, Gentle, Std, Strong), with D139's ranges and
   meaning; Advanced… shows D139's advanced values; Reset restores its defaults. Every move decodes the kept analysis
   again: notes, voices and linked parts change together, within 1 s for a 4-minute part (the first move of a session also
   loads the model). Undo before the change is in the project takes back the change itself.
7. After the project is reopened the analysis is gone. The notes are kept in the project, so everything else works; the
   Dettato controls are disabled and **Transcribe Again** brings them back. The same happens when the part is lengthened
   beyond what was heard, or plays another file. The notes are kept at their place in the original file, so they follow the
   part when it is moved, trimmed, stretched, reversed or warped, and when the tempo changes.
8. **MIDI.** Three clean-ups, all on at first:
   - **Remove short notes**: shorter than 60 ms;
   - **Align chord onsets**: notes that start within 25 ms of each other start together, at their mean;
   - **Merge same-pitch overlaps**: a note that starts while the same pitch still sounds becomes part of it. When the
     overlap is short (the legato of behaviour 10) it is a repeated note: both stay, and the first ends where the second
     starts.
   The two times can be edited, 10–250 ms and 5–60 ms. A change made to the source in the piano roll updates the view.
9. **Show removed notes** draws what the clean-up left out as outlines. The section counts the notes kept, the notes
   left out and those corrected by hand.

## 2 · Voices & Players

10. **Finding voices.** Number of voices: Auto (the most that sound together, at most 8) or a fixed number.
    - **Follow lines** (default): notes that start within 25 ms count as one chord. An overlap up to a third of the
      note, and half a beat at most, is legato and does not count as another voice. Each voice then goes on from its own
      last note, choosing the smallest total movement and avoiding crossings; after a rest it resumes its line.
    - **Top down**: the highest note is voice 1, the next voice 2, and so on (D68's rule).
    - With fewer voices than notes, the note closest to a neighbour joins that neighbour's voice; the outer voices stay
      whole.
    - Notes are never cut or dropped by this step.
11. **Roles.** Voices are named from the top: Melody, Second, Third, Middle, Tenor, Bass, and Voice n beyond six. A
    player keeps its voice by role, so the basses keep the Bass when the number of voices changes. A role that
    disappears leaves its players resting, and brings them back when it returns.
12. **Correcting.** Select one or more notes and choose a voice, or press its number. A correction stays on that note
    when the clean-up or the number of voices changes, as long as the note exists. Clear Corrections removes them.
13. **Players.** The list shows the project's MIDI tracks that can play an instrument, in their folders and order;
    All tracks or In use. Each row has the icon, name, mute and solo of the track, and a bar for the range of its
    instrument, over a keyboard shared by all rows. The instrument comes from the track's icon or name (D149); a track
    whose instrument is not recognised has the full range and a menu to choose one.
14. **Giving voices.** Pick a voice and click a player's range, or drag its number from row to row. A player may have
    several voices and a voice several players. The numbers sit on the pitch each voice has at the playhead or at the
    bar clicked.
15. **Octave and Double.** Each player moves its voices by −3 to +3 octaves and may double them an octave above or below.
16. **Range.** Notes outside the instrument's range move to the nearest octave inside it. The row says how many, and the
    number of the voice is outlined.
17. **New tracks.** + New Track offers the orchestral instruments and the track presets (D110); + Ensemble creates a
    set (string section, string quartet, woodwinds, brass) and gives it the voices from the top. The track is created at
    once, in the source's folder. Without a preset it has no instrument, and its row says so.

## 3 · Expression & Output

18. **Articulation libraries.** One line for each folder of players that use the same library, and one for each other
    player: name, number of tracks, library. A track that already has an Articulation Split shows its library. Choosing
    one loads it as D128 does, for every track of the line, in one undo step; when rows were made or edited by hand it asks
    before replacing them. "No map" means the notes play without articulations; it leaves the track's split as it is and
    never blocks writing. New libraries are imported in Settings, which the menu opens.
19. **Classify articulations** (on): D132's rules on each player's notes, after voices, octaves and range. The box shows
    the share of each articulation for the selected player, or the first one that plays. When another part in the same bars
    asks the same split for different articulations, that part keeps its own and the linked part has none; the box says so.
20. **Dynamics → CC1 / velocity**: Write Dynamics (D132). For audio the marks come from its level, as in D131. For MIDI
    they are those of the source's Dynamics lane; without marks the option is unavailable and the source's velocities are
    kept. The level heard is stored with the notes, so it follows the part when it is trimmed, stretched or reversed. An
    orchestration made before this was stored has no marks until Transcribe Again.
21. **Level match (CC7)** (on): D133, with the levels of each library; it needs Dynamics. Off, Write Dynamics writes no
    CC7.
22. **Source part**: Muted (default) or Plays. Muted uses Mute Part, and the part returns as it was when the
    orchestration is written with Plays or removed.

## Linked parts

23. As soon as a player has a voice, Clef writes on its track an ordinary MIDI part with the source's position and
    length, and rewrites it at every change of the source, the voices or the options. Playback, mute, solo, freeze,
    bounce and render treat it as any other part.
24. A linked part has a dashed edge and a link glyph in the arrangement. It opens in the piano roll read-only, with
    **Open in Orchestra** and **Write This Part**. Moving the source moves its linked parts; they cannot be moved,
    trimmed or split alone.
25. **Material already on a track.** Nothing is deleted. The linked part is added over the parts of the same bars, both
    play, and the row warns "has a part here".
26. **Write to Tracks** releases every linked part: they become ordinary, editable parts. The orchestration stays.
    **Link Again** rewrites them from the source; when some were edited it asks Replace, Keep Edited or Cancel.
27. **Remove Orchestration** deletes the linked parts still linked and unmutes the source. Written parts and new tracks
    stay.
28. Deleting the source writes the linked parts first, so nothing is lost. Deleting a player only removes it from the
    list. A frozen player keeps its audio and shows that it is out of date; unfreezing brings it up to date.
29. Every action is one undo step, linked parts included; a drag of a control is one step.

## Commands

"Orchestrate…", "Show Orchestra", "Orchestra: Write to Tracks", "Orchestra: Link Again", "Orchestra: Remove
Orchestration", "Orchestra: Clear Corrections", "Orchestra: Transcribe Again" and "Orchestra: Give Voice 1…8 to Selected
Track", all in the shared registry, Actions and Commands search, with assignable keys and no default. "Split chord into
tracks" (D68) keeps its command and gains the Follow lines rule.

## Engine and safety

- Linked parts are normal Tracktion clips written on the message thread: no change to the audio thread and no new
  playback source. Finding voices takes about a millisecond per thousand notes and runs there too. Decoding the audio
  source runs on a worker, one decode at a time and then the newest settings, so a drag keeps showing results; a result is
  never applied while another gesture is in progress. Until the control is released the result is only a preview: the
  linked parts play it, but it is not in the project.
- Which part is linked, to what, and the settings are undoable; the notes of a linked part are derived from them after
  every change, undo included, and are no undo step of their own.
- Voice finding, clean-up and range folding are pure functions with no JUCE UI, beside `ChordNotes.h`. The view and its
  session code get their own files (`MainComponent.cpp` is near the size limit).
- Classify, Write Dynamics and Level match call the existing D132 and D133 code on the linked parts; no second copy.
- The project stores each orchestration: source, kept notes, clean-up settings, corrections, players and options.
  Older projects load unchanged. An older Clef sees the linked parts as ordinary parts.

## Order of work

Each step is usable and committed on its own.

1. Voice finding and clean-up, with Split chord into tracks using Follow lines.
2. The view with a MIDI source: voices, players, octave, double, range, linked parts, writing.
3. The audio source: Dettato controls with the live preview.
4. Expression & Output: libraries, classify, dynamics, level match.

## UI contract

Authority `UI/Library/` and `UI/ComposerStyleKit`. New view file `UI/Library/views/orchestra.md`; the range bar and the
voice number are new and enter the kit. Values, menus and buttons use the existing components. A snapshot of the real
view is compared with the mockup.

## Acceptance

- Automated: voices on fixtures (legato overlap, rest and return, crossing, held chord under a melody, fewer voices than
  notes, a bass that enters alone); each clean-up; corrections kept across changes; range folding; linked parts follow
  the source, write, link again and remove, each one undo step; roles kept when the number changes; source deleted;
  save and reopen; an old project unchanged; commands available when they should be.
- Playback, freeze and render of a linked part equal those of the same part written.
- Dragging a Dettato control on a 4-minute part updates notes and voices within 1 s without disturbing playback.
- The composer orchestrates a real Suno strings stem into sections and a soloist, on template tracks and new ones, and
  judges that the voices need only small corrections.

## Resolved points

1. Material already on the destination track: both play and the row warns (behaviour 25), approved 2026-12-29.
2. Repeated notes that overlap slightly stay two notes (behaviour 8), decided 2026-12-30.
