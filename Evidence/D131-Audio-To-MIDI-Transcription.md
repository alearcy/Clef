# D131 — history

2026-12-14: probe before implementation (approved by Arcy), muscriptor medium f16 (SHA-256 checked) on Metal, against Suno's own MIDI for the strings and brass stems of one song of the composer's (about 3.7 minutes each).

- Automatic instrument selection labelled the strings stem mostly as piano and guitar and the brass stem as organ. Restricted to the string or brass groups the labels are sections of that family.
- Time, model load included: strings 55 s, brass 23 s.
- Notes (muscriptor / Suno): strings 3028 / 2970, brass 2267 / 434.
- Share of notes whose fundamental shows in the stem's spectrum (heuristic, not ground truth): strings 93% / 73%, brass 87% / 87%. Share of spectral peak energy explained: strings 85% / 87%, brass 82% / 65%. Suno figures with its MIDI moved 0.2 s later, which scores better than as exported.
- Same pitch and onset (100 ms) in both: strings 33%; brass 13% of muscriptor's notes, 69% of Suno's.
- Same pitch and onset on two instrument tracks of muscriptor's output: strings 1060 of 3028, brass 1237 of 2267.
- Nobody had listened at this point.

2026-12-14: Arcy tried both in Clef and judged the extraction good enough for now ("meglio di niente"); approved going on. The proposals on families and doubled notes were listed in the spec's open points and not objected to.

## 2026-12-14 — engine and tests

- Audio parts have no pitch setting, so "pitch" in the input rule was replaced by "reverse".
- The engine returns nothing for synthetic steady tones (sine, harmonics with vibrato); struck decaying notes give
  the right pitches and times. `TranscriptionWeights` uses them; it passed on this Mac with the Medium model.
- `ProjectSession.h` was over 2,500 lines: nested types moved to `ProjectSessionTypes.h` first, in its own commit.

## 2026-12-14 — composer's check in the app

The audio part menu row did nothing: the menu forwards only the command ids it lists. Fixed with a regression check.
After the fix the composer reported "ok funziona". The listening judgement on strings, brass and woodwind stems is
not recorded yet; CI has not run.

## 2026-12-15 — notation dynamics instead of CC1

- The composer: no CC1 from the transcription; velocity plus the existing D86 Dynamics lane, which D132 turns into velocity, CC1 or CC11 per articulation.
- `ctest -LE needs-`: 78/78 passed; `--transcription-weights` passed (4 notes, medium model).
