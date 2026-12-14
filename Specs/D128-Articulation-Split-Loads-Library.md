# D128 — Articulation Split loads a library

Status: spec and mockup approved by Arcy 2026-12-14. Implemented and seen working on macOS; listening check done; awaiting CI. History: [Evidence/D128-Articulation-Split-Loads-Library.md](../Evidence/D128-Articulation-Split-Loads-Library.md).

## Purpose

Part of the Suno stems → articulated MIDI feature ([D126](D126-Articulation-Map-Schema.md) schema, [D127](D127-Articulation-Libraries-Settings.md) libraries in Settings). The Articulation Split node ([D63](D63-Articulation-Lanes.md)) fills its rows from one of the libraries in the Settings list, so the composer never types keyswitches, channels or advance times per library.

## User decisions (interview 2026-12-14)

- The node uses the libraries loaded in Settings; when the one it needs is missing it asks the composer to import one by opening Settings.
- Loading a library asks before it replaces rows that already exist.
- Edits made to a row in the node stay in the project and never touch the library file.
- A project keeps its own embedded copy of the library; a later change to the library file does not alter the project by itself, the node offers an update instead.

## Behaviour

- **Library menu** in the node header (kit menu button): lists the libraries of the Settings folder by name, with "None" first (no library: the rows stay as they are, the embedded copy and the chips are dropped) and "Import Library…" (opens Settings › Articulation Libraries) last. Valid libraries only; broken files are not listed.
- **Settings button**: a gear (kit tool button) beside the Library menu runs "Settings: Articulation Libraries…" (registry command, assignable key, in Actions and Commands search).
- **Loading** builds one row per enabled articulation, in the file's order (at most 16, the node's limit). If the node already has rows that differ from a fresh library load, an alert dialog asks Replace / Cancel first; a node still at its default rows, or at an earlier load of the same library unedited, loads without asking. The whole load is one undo step.
- **Row mapping** (library field → node row):
  - name: the articulation name; Sends: the trigger (keyswitch note, CC and value, program change, channel) in the existing Sends grammar; `requires` appended as one more message; keyswitch velocity is the engine default (100, hidden).
  - Advance: a fixed delay becomes the row's Advance (the library's negative milliseconds shown as positive, 0–500 ms as today); velocity zones become a per-row zone table (new, below); `skipFirstNote` sets the row's existing "skip first" checkbox; `firstNoteOfPhraseMs` is a second advance used for the first note after a gap (new, below). Gain is not mapped: levels are measured by Clef (D133/D134).
- **Velocity-zone advance (new engine behaviour)**: a row may carry up to 8 zones `{low, high, advanceMs}`; a note takes the advance of the zone holding its velocity, otherwise the row's fixed Advance. The advance is still applied per note at any tempo through the existing ClipAdvance path and stays within the 500 ms limit.
- **First-note advance (new)**: a note that starts a phrase (no sounding note on the row's track for at least the engine's phrase gap, an engine value) uses `firstNoteOfPhraseMs` instead of its normal advance.
- **Embedded copy**: the node stores the loaded library as its canonical JSON (D126 `serialise`) plus its name, in the project file. Rows are the node's own data after loading; the copy is only the reference for "unchanged", for "update?" and for re-import.
- **Changed library**: when the Settings file with the same library name differs from the embedded copy, the node header shows a small "Library changed" chip. Choosing Update asks before replacing rows if they were edited, then reloads. Nothing changes without the composer's click.
- **Missing library** (project opened on another Mac, file deleted, or never imported): the node keeps working from its rows and shows a "Library missing" chip; its menu offers "Import Library…", which opens Settings. Once a library with that name exists the chip goes away (and "Library changed" is checked).
- **Edits in the node** (name, trigger, Sends, Advance, skip first, zones if exposed) work as today and are saved with the project; a row that no longer matches the library is marked as edited in the node's tooltip, not in the file.
- Errors (unreadable embedded copy, load refused) are native alert dialogs.

## Engine and safety

- The per-row zone table and first-note advance are read on the audio thread: fixed-size arrays in the node's existing bound state, no allocation or locking in `applyToBuffer`; they are written from the message thread through the node's existing settings path with undo.
- Project compatibility: projects without the new properties load as today; the new state is only written when a library is loaded.
- Because this changes real-time MIDI scheduling and project persistence, D128 goes in its own pull request (AGENTS.md).

## Commands

Import Library… and the settings button run the registry command "Settings: Articulation Libraries…". None and Update are also the registry commands "Articulation Library: None" and "Articulation Library: Update" (Mixer category, no default key), acting on the selected Articulation Split; Update is available when the Settings library differs from the project's copy, as the chip shows. The library entries are chosen from the node's menu. Native text editing is unchanged.

## Acceptance

- Loading the Cinematic Studio Strings fixture fills the rows with its triggers, advances, requires messages and skip-first flags; undo restores the previous rows in one step.
- Replacing edited rows asks first; an unedited node loads silently.
- Zone and first-note advances move notes at different velocities and after a gap earlier (verified by hand by Arcy, 2026-12-14; no automated test covers the velocity zones or the first note).
- Save/reopen keeps rows, edits and the embedded copy; a project with the library missing shows the chip and still plays.
- Changing the library file shows the update chip and changes nothing until the composer accepts.
- Automated checks and GUI checks reported separately; CI green on the merged commit.

## UI contract

Authority `UI/Library/` and `UI/ComposerStyleKit`: menu button, alert dialog, status chip (reuse the existing chip look). Mockup (2026-12-14): [Claude Design canvas](https://claude.ai/artifact/TEV75X5n3T7SHZcD7Wrf82), sources in [UI/Mockups/D128/](../UI/Mockups/D128/); it shows the node header with the library menu, both chips and the two dialogs. It is approved by the composer before implementation, then compared with a real-component snapshot; `UI/Library/views/rack.md` is updated in the same change.

## Resolved points

- Whether the velocity-zone table and first-note advance are editable in the node or only come from the library (proposal: library only in D128, read-only summary in the row tooltip).
- Meaning of `velocityIsLegatoSpeed` in the node: proposal is that it only changes how the zones are labelled, since the zone table already carries the advance.
