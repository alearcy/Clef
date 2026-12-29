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
