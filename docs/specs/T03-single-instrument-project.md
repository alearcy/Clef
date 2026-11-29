# T03 — Single-Instrument Project

**Status:** Done — approved workflow implemented and verified 2026-11-17.
**Date:** 2026-11-17
**Task:** [T03](../../TASKS.md)

## Goal

Turn the T02 validation path into a usable macOS Rust/egui application: create a
project, add one instrument track, play it from a physical MIDI input, save it as
one file, and reopen it with its instrument state and routing restored.

## Confirmed Requirements

The user confirmed the following in the T03 interview:

- One instrument track, with live playing only. No MIDI recording, clips or piano roll.
- One project file rather than a project directory.
- Save the track name, plugin state, MIDI input and audio output selection.
- Discover installed VST3 and CLAP plugins through scanning and present a selectable list.
- Select audio and MIDI devices in the interface, including audio sample rate and
  buffer size among supported configurations.
- Open projects with audio stopped; require an explicit command to enable audio.
- Protect unsaved changes with Save / Discard / Cancel before closing or replacing a project.

## Proposed Behavior

The details below are part of the specification proposal, not additional interview decisions.

### Project Lifecycle and Persistence

- New creates an unsaved empty project. Add Instrument Track creates its single
  track; creating a second track is unavailable in T03.
- New, Open, Save, Save As and Close share command handling and keyboard access.
- The project stores a versioned document, track name, plugin identity including
  format, complete host-supported plugin state, MIDI input, audio device/output
  pair, sample rate and requested buffer configuration in one file.
- Plugin libraries and external sample libraries remain external. A single project
  file does not imply packaging commercial plugin content or installed binaries.
- Save captures a consistent plugin state and publishes the completed file
  atomically. Capture/write failures preserve the previous file and unsaved state.
  Save As requires confirmation before replacing an existing file.
- Validate the document before replacing the current project. Invalid or unsupported
  documents report an actionable error without discarding the current project.
- Save / Discard / Cancel protects modified projects on New, Open and Close.
  Failed or cancelled saving does not continue the destructive transition.
- Plugin edits must be covered by unsaved-change protection; do not rely solely on
  track/routing changes to detect a modified project. Confirm the backend's change
  notifications and use a conservative policy where notification is incomplete.

### Plugin Discovery and Hosting

- Scan standard macOS VST3/CLAP locations and identify instrument entries, including
  multiple entries in one bundle. Display name and format; provide Rescan.
- Run plugin inspection outside the application process, with bounded waiting.
  Report failures and continue scanning other candidates; a broken plugin must not
  crash or indefinitely block the application. Reuse existing isolation where it fits.
- Selecting an instrument loads it in an isolated worker. Its original editor opens
  through the established eframe embedding path and retains T02 resize behavior.
- Missing plugins retain their saved identity and state in the project. Show the
  reason audio cannot start rather than silently substituting another instrument.
- Worker failure stops audio, reports the failure and offers an explicit restart
  from the last saved state, with a warning that unsaved plugin edits are lost.
- Replacing an instrument is an explicit operation with confirmation of state loss.

### Live Audio and MIDI

- Select a physical MIDI input and a stereo output pair on an audio output device.
  Preserve the T02 MIDI gesture coverage: notes, sustain, pitch bend and modulation.
- Audio settings expose supported sample rates and buffer configurations; reject
  unsupported combinations with an explanation. Display the actual active
  configuration so a request is not mistaken for a guaranteed device setting.
- Enable Audio and Disable Audio provide explicit live-session control. No timeline
  Play/Record controls or scheduled T02 demonstration sequence belong in this UI.
- Opening a project never starts audio automatically. Missing or disconnected
  devices leave audio stopped and preserve saved choices for explicit reassignment.
- Stop and clean up notes before device, plugin or routing changes. Reconfiguration
  leaves audio stopped, ready for explicit activation. Prevent stuck notes and stale
  packets crossing session boundaries.
- Keep the T02 callback, process isolation, deadline, state and failure invariants;
  UI, scanning and persistence must not enter the audio callback.

## Written UI Proposal — Awaiting Approval

- **Main window:** project name and modified indicator, project commands, Audio/MIDI
  Settings, and Enable Audio / Disable Audio with a readable status. The empty
  project offers Add Instrument Track. Its one track presents an editable name,
  instrument selector with format, MIDI input, stereo output pair and Open Editor.
- **Instrument picker:** searchable scanned instrument list with name and format,
  loading/scanning feedback, Rescan and readable scan failures. No full media browser.
- **Settings:** focused Audio and MIDI pages, with device selection, output pair,
  supported sample rate/buffer controls and actual active configuration. Do not expose
  unrelated legacy settings categories.
- **Feedback:** distinguish empty, loading, ready, audio active, unavailable plugin,
  unavailable device, worker failure and save failure. Errors state the next action.
- **Visual authority:** translate [foundations](../UI/foundations.md) and relevant
  [settings](../UI/views/settings.md), [plugin window](../UI/views/plugin-window.md),
  menu, button, text-field, list-row and notice components into egui. Preserve the
  Composer Dark palette, spacing-based separation, readable text and focus states.
  Do not inherit the legacy DAW's complete window layout or feature scope.
- Clef-owned windows and controls use egui/eframe. Original plugin editors retain
  their appearance. Every action uses shared command dispatch, discoverable shortcuts
  and context-aware availability in accordance with the UI library.
- Controls have accessible names, keyboard navigation, visible focus and labels
  independent of color. Compare the implemented UI with this proposal before visual acceptance.

## Acceptance and Verification

1. Through the UI, create an empty project, add one track, select a scanned VST3 or
   CLAP instrument, open its editor and play through selected MIDI/audio devices.
2. Rename the track, edit the plugin, save one project file, quit and reopen it.
   Verify name, instrument state and routing restoration; audio remains stopped.
   Exercise Pianoverse VST3, ZebraHZ VST3 and ZebraHZ CLAP separately.
3. Exercise supported audio configurations and reject unsupported requests; observe
   actual configuration and verify explicit stop/restart across configuration changes.
4. Exercise all unsaved-change choices, cancelled/failed saves, malformed documents,
   missing plugins/devices and device disconnection. Preserve the last valid file,
   recoverable state and user choices; never silently route elsewhere.
5. Exercise failed/hung plugin scanning and worker failure without losing the main
   application; restart from saved state with the documented unsaved-edit warning.
6. Add focused automated tests for document validation/round trips, atomic save
   failure, lifecycle decisions, scanning failures and session transitions. Reuse
   deterministic T02 fixtures and keep its regressions passing.
7. Run the repository's required check/build/test/fmt/Clippy commands. Update Graphify
   before implementation analysis and after changes, trace affected callers and
   verify source directly. Update UI documentation with implementation.
8. Record automated, GUI, user listening and physical MIDI evidence separately.
   The user confirms the complete save/reopen/play workflow and no audible dropout
   or stuck notes in the exercised configuration. This does not establish broad
   plugin compatibility or multitrack performance.

## Boundaries and Approval Gates

- No recording, timeline, clips, piano roll, multitrack operation, effects chain,
  mixer, export UI, AU hosting, autosave or content bundling in T03.
- Reuse the T02 implementation; do not select a replacement DSP or hosting stack.
  T01's final foundation adoption remains pending and must be resolved before
  implementation; completion of T02 alone is not that approval.
- The project container encoding, extension and bounded validation rules will be
  documented after inspecting existing persistence facilities. No new dependency
  or storage framework is selected by this draft.
- Specification and written UI proposal require user approval before implementation,
  per AGENTS.md and docs/UI/README.md. No application code has changed in this task.

## Approval — 2026-11-17

The user approved this specification, its written UI proposal and adoption of the
T02 foundations, and instructed implementation. T01 is now Done. Earlier approval
gate wording above records the draft state and no longer blocks implementation.

## Evidence Archive

See [T03 history and verification](../evidence/T03-single-instrument-project.md) for progress,
commands, results, failures and verification limits.
