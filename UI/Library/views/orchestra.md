---
name: Orchestra
kind: view
kit: paintVoiceNumber, paintRangeBar, ValueBar, drawTrackIcon, DetachButton, NoticeBox
status: app-local
source: [Source/OrchestraView.cpp, Source/MainComponentOrchestra.cpp, Source/Orchestra.cpp]
components: [voice-number, range-bar, value-bar, dialog, text-button, checkbox, segmented-control, mute-solo, menus, detach-button, notice-box, selection-edge]
views: [window, arrangement, piano-roll]
snapshot: snapshots/orchestra.png, snapshots/orchestra-audio.png
---

# Orchestra

## Purpose
Share the voices of one part among tracks (D154). Rules of behaviour: [spec](../../../Specs/D154-Orchestra-View.md).
Mockup: https://claude.ai/artifact/6Fet28vyA9o6DeDus8TL6F. The source is an audio or MIDI part.

## Place
A centre view over the arrangement's whole area, its track column too. ORCHESTRA is in the view switch only while the project has
an orchestration. The detach button moves the view to its own window, and closing the window brings it back. Escape returns to the
Sequencer. While it has the keys, no key reaches the parts and tracks under it.

## Anatomy
Three columns, separated by space and tone:
- **1 · Source & Clean-up** (`surface`): the source card, whose menu lists the project's orchestrations and has Clear Corrections and
  Remove Orchestration; the three clean-ups, each a row with its time (dragged, or typed after a double-click) and a checkbox;
  the count of notes kept, removed and corrected; Show removed notes. A narrow panel leaves out the state chip.
  For an audio source the card names its range, sample rate, stem and the instrument told to Dettato, and the clean-ups give way
  to DETTATO, LIVE: [value bars](../components/value-bar.md) for Sensitivity, Note length and Shortest note, Clean-up Off | Gentle |
  Std | Strong, Advanced… and Reset. The chip says Analysis kept, Transcribing or No analysis; without the analysis the controls
  are disabled and Transcribe Again takes the place of Advanced… and Reset.
- **2 · Voices & Players** (on the background): number of voices, Follow lines | Top down, detach; the voices beside their notes,
  with bar numbers; the keyboard shared by the rows below, with the notes at the playhead or at the bar clicked; the players in
  their folders, 31 px a row: icon, name, M and S, [range](../components/range-bar.md), octave, double and range state;
  + New Track, + Ensemble, All tracks | In use.
- **3 · Expression & Output** (`surface`): ARTICULATION LIBRARIES, a list on a field with one 26 px line per folder or player: its
  name, then the library in the accent, or "No map · Pick" in light `danger`, with a chevron; the line opens the menu of libraries.
  PERFORMANCE: Classify articulations, Dynamics → CC1 / velocity and Level match (CC7), each a row with a checkbox; under the first,
  a box on `canvas` with the selected player, its library and a bar of the share of each articulation, or the reason there is none;
  under the others a sentence, left out when the panel is short. OUTPUT: Source part Muted | Plays, the count of tracks and what
  needs attention, the link state and the primary button, Write to Tracks or Link Again.

## Behaviour
- Click a voice, or press its number, to pick it; click a range to give it or take it back; drag a number to move it to another
  row, with Option to share it.
- Notes: click, Shift-click or drag a band to select, then press a number or click a voice. The voice in hand is bright, the
  others quieter; removed notes are outlines.
- A click on a name selects the track; a double-click opens its part in the Editor.
- Rows are components only while in view, so a template of hundreds of tracks costs nothing.

- Audio source: Orchestrate… on a part not heard yet asks "What is this audio?" in a [dialog](../components/dialog.md); the strip at the
  bottom of the window shows the transcription, and the view opens with its result. While a Dettato control moves, the notes, the
  voices and the linked parts follow; releasing it makes one undo step. Advanced… opens Dettato's values in a dialog with the same
  live preview: Apply keeps it, Cancel takes it back.

## In other views
- [Arrangement](arrangement.md): a linked part has a dashed edge in the label colour and the `chain` glyph before its name.
- [Piano roll](piano-roll.md): a linked part is read-only; the track band above it says "This part follows its source." with
  Open in Orchestra and Write This Part.
