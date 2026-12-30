---
name: Orchestra
kind: view
kit: paintVoiceNumber, paintRangeBar, drawTrackIcon, DetachButton, NoticeBox
status: app-local
source: [Source/OrchestraView.cpp, Source/MainComponentOrchestra.cpp, Source/Orchestra.cpp]
components: [voice-number, range-bar, text-button, checkbox, segmented-control, mute-solo, menus, detach-button, notice-box, selection-edge]
views: [window, arrangement, piano-roll]
snapshot: snapshots/orchestra.png
---

# Orchestra

## Purpose
Share the voices of one part among tracks (D154). Rules of behaviour: [spec](../../../Specs/D154-Orchestra-View.md).
Mockup: https://claude.ai/artifact/6Fet28vyA9o6DeDus8TL6F. Today the source is a MIDI part; the audio source and the rest of
Expression & Output come with the next steps of the spec.

## Place
A centre view over the arrangement's whole area, its track column too. ORCHESTRA is in the view switch only while the project has
an orchestration. The detach button moves the view to its own window, and closing the window brings it back. Escape returns to the
Sequencer. While it has the keys, no key reaches the parts and tracks under it.

## Anatomy
Three columns, separated by space and tone:
- **1 · Source & Clean-up** (`surface`): the source card, whose menu lists the project's orchestrations and has Clear Corrections and
  Remove Orchestration; the three clean-ups, each a row with its time (dragged, or typed after a double-click) and a checkbox;
  the count of notes kept, removed and corrected; Show removed notes. A narrow panel leaves out the state chip.
- **2 · Voices & Players** (on the background): number of voices, Follow lines | Top down, detach; the voices beside their notes,
  with bar numbers; the keyboard shared by the rows below, with the notes at the playhead or at the bar clicked; the players in
  their folders, 31 px a row: icon, name, M and S, [range](../components/range-bar.md), octave, double and range state;
  + New Track, + Ensemble, All tracks | In use.
- **3 · Expression & Output** (`surface`): Source part Muted | Plays, the count of tracks and what needs attention, the link state
  and the primary button, Write to Tracks or Link Again.

## Behaviour
- Click a voice, or press its number, to pick it; click a range to give it or take it back; drag a number to move it to another
  row, with Option to share it.
- Notes: click, Shift-click or drag a band to select, then press a number or click a voice. The voice in hand is bright, the
  others quieter; removed notes are outlines.
- A click on a name selects the track; a double-click opens its part in the Editor.
- Rows are components only while in view, so a template of hundreds of tracks costs nothing.

## In other views
- [Arrangement](arrangement.md): a linked part has a dashed edge in the label colour and the `chain` glyph before its name.
- [Piano roll](piano-roll.md): a linked part is read-only; the track band above it says "This part follows its source." with
  Open in Orchestra and Write This Part.
