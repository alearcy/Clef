# Evidence — D154 Orchestra view

## 2026-12-29 — Interview

Request: a clear, friendly tool that builds an orchestra from a MIDI part, typically Suno stems such as an ensemble
strings track to split into sections and soloists. Today's voice split cannot be assigned to instruments or existing
tracks, and transcription, splitting and articulations are spread over submenus. References given: two Sonea videos
([Voice Groups](https://www.youtube.com/watch?v=VeP30l4ui0o),
[Section Player](https://www.youtube.com/watch?v=C6LnPGTryIA)).

Answers: existing and new tracks mixed; doublings and octaves, soloists and sections, articulations, rhythms and
arpeggios; players linked, then written; one part at a time.

## 2026-12-29 — First round and choice

Three proposals (`UI/Mockups/D154/first-round/`): A Orchestra view, B voices in the piano roll, C voice lanes in the
arrangement. The composer chose A: "un tool che si apre a sé e che permette di selezionare le voci e distribuirle tra le
tracce in essere o crearne di nuove". Changes asked: no patterns or arpeggios (added later as FX Rack); an output section
with articulation libraries and classification; for audio, a source and clean-up section with Dettato and a live preview
of the voices; for MIDI, a clean-up of short notes, chord onsets and same-pitch overlaps.

## 2026-12-29 — Second round

- Mockup: `python3 boards.py` in `UI/Mockups/D154/`. Rendered in headless Chrome with a stand-in runtime: no overflow or
  missing values; giving and correcting voices, the number of voices, the clean-ups, Dettato controls, libraries, new
  track and write were clicked through. The voices are computed live on an invented example, not on a real transcription.
- Finding: keeping a player's voice by number moved the bass to another track when the number of voices changed; the
  spec keeps it by role.
- Finding: with a held chord under an overlapping legato melody, today's `splitVoices` makes five voices of a four-part
  texture and spreads the melody over three; Follow lines makes four and keeps it whole (board "Finding the voices").
- No app code changed; nothing was built or listened to.

## 2026-12-29 — Approval

"Approvo", in answer to "Approvi mockup e specifica D154?", which also covered playing both parts when a track already
has one in the same bars.

## 2026-12-29 — Step 1: voice finding and clean-up

- `Source/VoiceLines.h`: `clean` (short notes, chord onsets, same-pitch overlaps) and `followLines`, pure functions. Split chord into
  tracks uses `followLines`; writing the chord track to tracks keeps D68's top-down rule. The clean-up has no user yet (step 2).
- The seventh-then-triad check of `ChordChecks` changed its expectation with the rule: an inner voice rests, the bass goes on.
- Debug build `build-tracktion-matched`; `ctest -R "^(ChordLane|Chords|VoiceLines|MidiFunctionsSession|ProjectSession|Transcription|Classify)$"`:
  7 of 7 passed. `VoiceLines` covers the fragment of the mockup, loose chords, a bass alone, fewer voices, 300 random parts and
  20 000 notes (23 ms).
- Not checked: the command in the running app, a real Suno transcription, listening.

## 2026-12-30 — Repeated notes

"Tieni le due note", in answer to whether slightly overlapping repeated notes should stay two notes or become one.

## 2026-12-30 — Step 2: the view with a MIDI source

- Session: `Source/Orchestration.h` (roles, voices, what a player plays), `Source/Orchestra.h/.cpp` (the stored orchestration, linked parts, writing).
  View: `Source/OrchestraView.h/.cpp`; window, menus, detached window and the piano roll's notice: `Source/MainComponentOrchestra.cpp`.
  Kit: voice colours, voice number, range bar, the `orchestra` glyph.
- Built as decided on the way: the notes of a linked part are derived after every change and are not undo steps; voice finding runs on the
  message thread (20 000 notes in 23 ms, Debug); the notice of a linked part sits in the track band above the roll, because over the
  grid it covered notes.
- Snapshot of the real window compared with the mockup's MIDI board: same three columns, list, notes, keyboard, rows and footer. Expression &
  Output shows only Source part, the summary and writing until step 4. Fixed after the comparison: size of the detach glyph, selected row
  without a wash, "No instrument" only on rows that play, the section title whole at 1024 px.
- Debug `build-tracktion-matched`, `ctest -j 4 -LE "needs-weights|needs-realtime"`: two failures, `Orchestra` (a new check that compared
  identities) and `ProjectSession` (the count of registered actions, 653 to 667). After that, `ProjectSession` found a real defect: Orchestrate…
  in the part menu read its shortcut outside a table. Fixed; the affected tests were run again and pass. `LoadTemplate` is skipped on this Mac.
  Kit: `ComposerStyle` passes.
- `Orchestra` also checks that a written part equals the linked one but for its identity, so it plays, freezes and renders the same.
- Not run: tests labelled `needs-realtime` and `needs-weights`. Not checked: the running app by hand, listening, a real Suno part.

## 2026-12-30 — Step 3: the audio source

"Vai col passo 3".

- Session: `Source/Orchestra.*` keeps the notes heard in the orchestration, in seconds of the original file, with Dettato's settings; a preview
  outside the history becomes one step on release. `Source/TranscriptionBackend.h` (`decodePart`) also returns the notes the clean-up leaves
  out; `Source/TranscriptionStore.*` gives the orchestra its own record, sharing the analysis. Host: `Source/MainComponentOrchestra.cpp`.
  Kit: `ValueBar`. Separate Stems now marks its parts with the stem's name; stems made before do not show it.
- Decided on the way: the question is a dialog and the progress is D139's strip, because there is no orchestration to show before the result;
  the mockup's "80 BPM" of the card is left out, because Clef does not know the tempo of an audio part.
- Snapshot of the real window compared with the mockup's audio board: same order, bars, buttons and texts; saved as
  `UI/Library/snapshots/orchestra-audio.png`.
- `Orchestra` and `OrchestraUI` (Debug, a fake engine whose decode obeys the settings): move, trim, stretch, reverse, warp, corrections kept,
  preview and undo, save and reopen, the question, the drag, Advanced, Transcribe Again. 2 400 notes over five players: 88 ms from a decoded
  result to the linked parts.
- `TranscriptionWeights` (the real models, a synthesized four-minute part): 0.38 s to decode with the notes left out. The first decode of a
  session took 1.34 s, model loading included.
- The library asks that every number can be typed: a double-click on a value bar's number does it.
- Debug `build-tracktion-matched`, `ctest -j 4 -LE "needs-weights|needs-realtime"`: 128 of 128, `LoadTemplate` skipped on this Mac. Kit: passes.
- Not run: `needs-realtime`. Not checked: the running app by hand, listening, a real Suno stem.

## 2026-12-30 — Step 4: expression and output

"Vai col passo 4".

- `Source/PartPerformance.h` and `dynamicsWrite::written` (`Source/DynamicsWriting.h`) hold what Classify Articulations and Write Dynamics
  do; both commands and the linked parts call them. `Source/Orchestra.*` derives articulations, dynamics marks, CC1, CC11, CC7 and velocity
  with the notes, outside the history. `Source/OrchestraLinks.h` lets the articulation checks know a linked part: its directions give way, so
  an articulation drawn by hand in another part of the same bars is never refused because of them.
- Found by the checks: loading a library on five tracks made more transactions than the history keeps, so it was several undo steps; it is
  now one transaction.
- `Orchestra` (new `Tests/OrchestraExpressionChecks.h`): library, No map, the three options, undo and redo, a part with its own
  articulations, save and reopen; after Write to Tracks, Classify Articulations and Write Dynamics change nothing. The level heard follows
  trim and reverse. `OrchestraUI`: the lines, the menu, the options, the question before replacing rows.
- 2 400 notes over five players with articulations and dynamics: 121 ms (Debug), from a decoded result to the linked parts.
- Snapshot of the real window compared with the mockup: same order, lines, bar and texts. Different on purpose: a chevron on every library,
  because each line opens the menu; a panel too short leaves out the two explanations and the number of tracks. Saved again as
  `UI/Library/snapshots/orchestra-audio.png` and `orchestra.png`.
- Debug `build-tracktion-matched`, `ctest -j 4 -LE "needs-weights|needs-realtime"`: 128 of 128, `LoadTemplate` skipped on this Mac.
- Seen in Debug: with several tracks that have a rack, Tracktion asserts that node identifiers are not unique (`SinkNode`). From the engine's
  source, the node keeps no state and nothing looks it up, so no effect is expected; the engine was not changed.
- Not run: `needs-realtime`, `needs-weights`. Not checked: the running app by hand, listening, a real library, a real Suno stem.
