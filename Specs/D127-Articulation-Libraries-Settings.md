# D127 — Settings › Articulation Libraries

Status: spec and mockup revision 1 approved by Arcy 2026-12-14. Implemented: `Source/ArticulationLibraries.h` (store), `Source/ArticulationForm.h` (form model), `Source/ArticulationLibrariesPage.h` (page), commands in `MainCommands.cpp`. Pure parts tested on Linux; the page and commands compile-checked only as far as the page header, not yet built or run on macOS. Known gap: the title-bar close button of the Settings window does not ask about unsaved edits (Escape and category changes do). History: [Evidence/D127-Articulation-Libraries-Settings.md](../Evidence/D127-Articulation-Libraries-Settings.md).

## Purpose

Part of the Suno stems → articulated MIDI feature ([D126](D126-Articulation-Map-Schema.md) first, then D128 onwards in `TASKS.md`). The composer manages sample-library articulation maps in a form inside Settings: import a JSON file, see what it holds, edit it, create a library from a template, and never hand-edit JSON or risk a formatting error. D128 later picks a library from this list in the Articulation Split node.

Predecessor: D126 (schema, loader, canonical serialiser, `describeFailure`, `userFolder()`, `scan`). This task adds no new file format.

## User decisions (interview 2026-12-14)

- A settings interface imports and shows each library's data in a simpler UI than JSON.
- The node (D128) uses the libraries loaded here; when the one it needs is missing it asks the composer to import one, opening these Settings.
- Errors are shown as a native alert dialog.

## Behaviour

- A new Settings category, **Articulation Libraries**, in the existing Settings window ([views/settings.md](../UI/Library/views/settings.md)). Libraries are application data: the `.json` files in `~/Library/Application Support/Clef/ArticulationMaps/`, not part of any project.
- **List**: one row per file, in file-name order: library name, vendor, number of articulations. A file that fails validation stays listed with its first error in the `error` colour and cannot be edited, only revealed in Finder or deleted.
- **Import…**: a native file chooser for `.json`. The file is validated with D126; on failure an alert dialog shows `describeFailure` and nothing is copied. On success it is saved to the user folder, never overwriting: a name that exists gets a numeric suffix. Warnings (unknown fields) are shown in the same page after import.
- **New**: a library from a template with the six articulations (keyswitch triggers C0–F#0, no delays, nothing measured). **Duplicate**, **Delete** (with a confirmation dialog) and **Show Folder** complete the list actions.
- **Form** for the selected library, with these sections, one control per schema field, each validated as the composer types with the D126 rules (an invalid value shows its reason in a caption and cannot be saved):
  - Library: name, vendor, applies to (comma separated), notes.
  - Keyswitch defaults: lead time, velocity, length.
  - One block per articulation of the fixed set, each with an enable checkbox (an articulation can be left out): trigger type and its fields, an optional extra event (`requires`), delay mode (fixed or velocity zones) with its values or zone table (add, remove), skip first note, "velocity sets legato speed".
  - Gain compensation: reference and one offset per articulation; an empty field means "not measured".
  - Classifier hints: the five thresholds.
- Empty numeric fields that the schema allows to be `null` stay `null`; the form never writes a made-up number.
- **Save** writes the canonical JSON atomically (temporary file then rename) and keeps the previous file when the write fails (alert dialog). **Revert** discards unsaved edits. Leaving a page, closing Settings or selecting another library with unsaved edits asks Save / Discard / Cancel.
- Library files changed outside the app are noticed when Settings opens or regains focus; a library open with unsaved edits is never silently replaced.
- Changing a library never alters a project: D128 embeds a copy in the project.

## Commands

Every new action goes through the shared command registry, Actions, Commands search and assignable keys, with live shortcut tooltips: Open Articulation Libraries Settings, Import Articulation Library, New, Duplicate and Delete Articulation Library, Show Articulation Libraries Folder, Save and Revert (context-aware: enabled with a library selected or unsaved edits). Native text editing in the fields is preserved.

## UI contract

Authority: `UI/Library/` and `UI/ComposerStyleKit`. Reuse list rows, text fields, menu buttons, segmented controls, checkboxes, text buttons and caption/heading; no new components unless a second surface needs them. Mockup (revision 1, approved 2026-12-14): [Claude Design canvas](https://claude.ai/artifact/UzKZdNpHdDimpLcaFNjWc4), sources in [UI/Mockups/D127/](../UI/Mockups/D127/). It is a design preview, not a running component. Once approved it is the implementation reference; the approved mockup is compared with a real-component snapshot before visual acceptance, and the library file `views/settings.md` gains the page in the same change.

## Out of scope

Loading a library on a node (D128); calibration writing measured values back (D134, which will reuse Save); sharing libraries between machines.

## Acceptance

- Automated: library store (list, import with each failure, never-overwrite naming, duplicate, delete, atomic save and failed save keeps the old file, external change detection), form model validation matching D126 for every field, command availability.
- GUI by the composer: import the CSS file, edit a trigger, a zone and a null offset, save, reopen Settings and see the values; import an invalid file and see the dialog; unsaved-edit prompts.
- CI green on the merged commit. Evidence in `Evidence/D127-Articulation-Libraries-Settings.md`.
