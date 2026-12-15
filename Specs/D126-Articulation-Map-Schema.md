# D126 — Articulation map: schema and loader

Status: approved 2026-12-14. Implemented in `Source/ArticulationMap.h` (pure, header-only); automated checks in `Tests/ArticulationMapTests.cpp` (CTest `ArticulationMap`, fixture `Tests/Fixtures/css-articulation-map.json`). Awaiting the CI run on macOS. History: [Evidence/D126-Articulation-Map-Schema.md](../Evidence/D126-Articulation-Map-Schema.md).

## Purpose

First task of the Suno-stems → articulated orchestral MIDI feature (D126–D134 in `TASKS.md`). A library's articulations are described by one JSON file, the same schema for every library. This task defines the schema and loads it into an immutable, validated C++ value. It has no UI, no playback change and no connection to the Articulation Split yet (that is D128).

Reference input: the Cinematic Studio Strings map supplied by the composer (kept as a test fixture).

## Decisions (interview 2026-12-14)

- One file per library or patch, in the user folder `~/Library/Application Support/Clef/ArticulationMaps/`. The repo carries only the CSS file, as a test fixture, not as a preinstalled library.
- The abstract set is fixed: `sustain`, `legato`, `staccato`, `spiccato`, `marcato`, `pizzicato`. A map may omit any of them; an omitted articulation is never assigned by the classifier. `pizzicato` is never inferred (manual only) and has low priority.
- Articulation state lives in the existing D63 directions on the timeline, not in a per-note store.
- Errors are shown as a native alert dialog (`juce::AlertWindow::showMessageBoxAsync`), as the startup failure already does. There is no message log.
- `sustain` and `legato` may share one keyswitch and differ only by `requires` (CSS: CC64 turns legato on or off). The schema allows `requires` on any articulation.

## Schema, version 1

Top level: `schema_version` (integer, required), `library` (string, required), `vendor`, `applies_to` (string list), `notes` (free text), `gain_compensation`, `articulations`. The file holds only what is specific to the library; Clef's own tuning values (keyswitch lead time, length and default velocity, the classifier thresholds) live in the engine, never in the file (decision 2026-12-14). A first-draft file that still has `keyswitch_defaults` or `classifier_hints` loads and those blocks are ignored without a warning.

- `schema_version` is the file-format number. A file with a higher number than this build supports is refused with a clear error, so a future format never loads half-understood.
- `gain_compensation`: typed by the composer in Settings (D133, `source` "manual") or written by Clef's own measurement (D134): `method` (only `cc7`), `reference` (default `sustain`), `offsets_db` per articulation (number or `null`), `source`. Offsets are measured at equal dynamics and applied on a CC7 lane, so an `ff` staccato after a `pp` legato still plays louder.
- `articulations.<name>`:
  - `trigger` (required): `type` is `keyswitch` (`note`, optional `velocity`), `cc` (`cc`, `value`), `program_change` (`program`, 1–128 as instruments list them) or `channel` (`channel`, 1–16).
  - `requires`: optional extra event; only `cc` or `program_change`.
  - `delay`: `mode` `fixed` (`ms`) or `velocity_zones` (`zones`: `velocity` [min, max], `ms`, optional `speed`; ranges must be within 0–127, ordered and not overlapping); `skip_first_note` (default false); `first_note_of_phrase_ms`; `source`. Delays are ≤ 0 (the note plays early) and at most 500 ms early, the limit of the existing Advance field.
  - `velocity_role`: optional, `legato_speed`; absent means ordinary dynamics.
  - `dynamics` (D132): optional, `velocity`, `cc1` or `cc11`: what makes this articulation louder; never CC7. Absent means sustain and legato `cc1`, the others `velocity`; the default is not written back.
- A map needs at least one articulation. `velocity_role` accepts only `legato_speed`; `gain_compensation.method` only `cc7`; offsets are −96…96 dB or `null`.
- `null` means "not measured yet". It is accepted, kept as an empty optional, and later written back by the phase 2 calibration. Note names follow Clef (C3 is middle C), parsed with the existing trigger parser.
- Unknown fields are ignored and reported as warnings; unknown articulation names are an error.

## Behaviour

- Loading uses `juce::JSON`. The result is an immutable value built off the audio thread and off the message thread's hot paths; nothing in this task reaches the audio thread.
- A file that fails validation loads nothing and the error names the field path and the reason. `describeFailure` builds the text with the file name; the caller that imports or loads a map (D127, D128) shows it in an alert dialog, so this task shows no dialog itself. The previous state is untouched.
- A directory scan lists valid and invalid files separately, so one bad file never hides the others.
- Saving a map back (phase 2) is out of scope, but parse then serialise must round-trip the CSS fixture, `null` values included.

## Acceptance

- Automated tests: the CSS fixture loads and round-trips; defaults are filled; each rule above has a failing fixture (wrong version, bad note name, overlapping zones, delay > 0 or < −500, unknown articulation, inconsistent thresholds, malformed JSON); warnings for unknown fields; directory scan with a mix of good and bad files.
- No GUI, listening or hardware check applies. Evidence goes in `Evidence/D126-Articulation-Map-Schema.md`.
- CI green on the merged commit.
