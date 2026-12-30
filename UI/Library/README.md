---
name: Clef UI Library
kind: index
version: 1.0.0
updated: 2026-11-11
---

# Clef UI Library

The single UI authority for Clef: a native macOS (Windows later) DAW for film, neo-classical
and orchestral composers, written in C++ with JUCE and Tracktion Engine. This library replaced
`UI/DESIGN.md` and `PRODUCT.md` on 2026-11-11 ([UI10](../../Specs/UI10-Component-Library.md)).

It is written for any reader, human or AI model, with no tool-specific syntax. If you are an AI model
building or changing UI in this repository, read this file, then `foundations.md`, then only the
component and view files your change touches.

## Authority, in order

1. `UI/ComposerStyleKit/Source/ComposerStyle*.h/.cpp` — the C++ that actually paints. Constants and
   painters there win over any prose.
2. `UI/ComposerStyleKit/tokens.json` — machine-readable copy of colours and metrics, checked against
   the C++ by the kit tests.
3. This library — what each component and view is, when to use it, its states and rules.
   `foundations.md` restates the token values; the kit tests check that it does so correctly.
4. `Specs/` and `Evidence/` — what each task decided, and the history of why. A spec may describe something later
   superseded; the library holds the current rule.

Images in `UI/ComposerStyleKit/References/` and `UI/Mockups/` are illustrative only.

## Layout

- `foundations.md` — colour roles, typography, metrics, depth, separation, states, accessibility,
  pointer, commands. Read it first, always.
- `components/` — reusable building blocks (buttons, knobs, faders, chips, menus, meters, notes …).
- `views/` — composed surfaces (window, transport, track header, channel strip, mixer strip, piano
  roll, rack, drawers, settings …). A view lists the components it is made of.
- `snapshots/` — PNGs rendered from the real components (kit gallery and the app's
  `--render-commands` renders). A file whose `snapshot` is `pending` has no image yet; its prose and
  the kit C++ are the reference.

## File template

Every component and view file starts with YAML frontmatter:

```yaml
---
name: Knob                       # display name
kind: component                  # component | view
kit: composer::style::LookAndFeel::drawRotarySlider   # C++ symbol(s)
status: kit                      # kit | app-local | mixed | deprecated
source: [Source/ChannelStrip.cpp] # where the app builds it today, if app-local or mixed
tokens: [cap, capDark, field]    # colour roles from foundations.md
used-in: [channel-strip, mixer-strip, rack-node]
snapshot: pending                # snapshots/<name>.png once rendered
---
```

Status meanings: **kit** — lives in ComposerStyleKit, reuse it as is. **app-local** — built in
`Source/`, documented here; if a second surface needs it, move it into the kit first (do not copy
it). **mixed** — the kit paints it, the app wraps behaviour around it. **deprecated** — do not use
in new work.

Then these sections, in this order: Purpose · Anatomy · Metrics · States · Behaviour · Do / Don't ·
Code. Omit a section only when it would be empty.

## Rules for every UI change

1. Reuse a library component before drawing anything. If none fits, extend one, or add a new one to
   the kit and document it here in the same change. Never paint a one-off control.
2. Colours only through roles (`composer::palette` in `Source/ComposerTheme.h`, or
   `composer::style::colours` inside the kit). Never a literal colour in `Source/`.
3. Sizes only through `composer::style::metrics` / `roll` constants or values stated in the component
   file. A new recurring size becomes a token.
4. Never separate regions with a rule (see foundations, Separation).
5. Every user action goes through the shared command registry: Actions / keyboard shortcuts,
   Commands search, user-assignable keystroke, live shortcut in menus and tooltips, context-aware
   enablement. A glyph or button never owns an action of its own.
6. Before implementing a new or changed surface, prepare a mockup (Claude Design when working with
   Claude, a written proposal with Codex or other models) and get the user's approval; link it from
   the task spec; compare a real-component snapshot with it before claiming visual acceptance.
7. Update the component or view file in the same change as the code. A file that disagrees with the
   C++ is a bug.

## Index

### Components

| File | What | Status |
| --- | --- | --- |
| [icons](components/icons.md) | Vector glyph set and tool cursors | kit |
| [tool-button](components/tool-button.md) | Borderless glyph button, tool and transport lamps | kit |
| [text-button](components/text-button.md) | Flat field button, primary (peacock) variant | kit |
| [checkbox](components/checkbox.md) | Toggle with label | kit |
| [menu-button](components/menu-button.md) | Combo box and "Name: value ▾" prefixed menu button | kit |
| [segmented-control](components/segmented-control.md) | Row of 2–4 exclusive segments | mixed |
| [glyph-toggle](components/glyph-toggle.md) | Glyph-only flat toggle: triplet and dotted feels | kit |
| [text-field](components/text-field.md) | Native text field, inline rename, typed value | mixed |
| [search-field](components/search-field.md) | Filter field: search glyph, live hint, clear button, match wash | kit |
| [fader](components/fader.md) | Linear slider with flat cap and contrasting index | kit |
| [knob](components/knob.md) | Rotary control | kit |
| [knob-cell](components/knob-cell.md) | Knob with caption and value on two lines | app-local |
| [width-knob](components/width-knob.md) | Stereo width fan | kit |
| [mute-solo](components/mute-solo.md) | The two lamps: mute oxblood, solo yellow | kit |
| [freeze-button](components/freeze-button.md) | D81 freeze: the snowflake in a button like M and S, lit accent, "!" when out of date | kit |
| [disable-button](components/disable-button.md) | D83 disable: the power glyph in a button like M and S, lit grey, a folder mark when a folder disables it | kit |
| [track-state-button](components/track-state-button.md) | Record arm, monitor, inline notes | kit |
| [power-button](components/power-button.md) | Bypass / on-off glyph | kit |
| [slot-button](components/slot-button.md) | Insert, instrument and send slot | kit |
| [tap-button](components/tap-button.md) | Send pre/post-fader glyph | kit |
| [chip](components/chip.md) | Small toggle chips: A n, T n, ◆N, LIST, READ, ~ | kit |
| [automation-mode-chip](components/automation-mode-chip.md) | Read / Touch / Latch / Write chip | mixed |
| [detach-button](components/detach-button.md) | Open-in-window glyph | kit |
| [menus](components/menus.md) | Context, pop-up and menu-bar menus | kit |
| [list-row](components/list-row.md) | Rows in browser, playlist, pickers, chooser | app-local |
| [callout](components/callout.md) | Anchored editing pop-over | app-local |
| [notice-box](components/notice-box.md) | Once-on-open notice: quarantined plugins, missing audio | kit |
| [dialog](components/dialog.md) | Questions, text prompts and warnings, in app | kit |
| [colour-picker](components/colour-picker.md) | The one colour chooser | app-local |
| [scroll-zoom-bars](components/scroll-zoom-bars.md) | Scroll bars with zoom buttons | mixed |
| [project-tabs](components/project-tabs.md) | Open-project tab row | kit |
| [tabs](components/tabs.md) | Tab buttons | kit |
| [level-meter](components/level-meter.md) | Peak / hold / clip meter | kit |
| [segment-display](components/segment-display.md) | Flat seven-segment counter | kit |
| [performance-readout](components/performance-readout.md) | CPU / Disk | kit |
| [note](components/note.md) | MIDI note, seven states | kit |
| [range-overlay](components/range-overlay.md) | Marquee and range selection | kit |
| [selection-edge](components/selection-edge.md) | The one selected-row/strip cue | kit |
| [shadows](components/shadows.md) | Lift shadows | kit |
| [sweep-bar](components/sweep-bar.md) | Indeterminate progress bar (loading screen, ARA render) | kit |
| [sheen](components/sheen.md) | Translucent light that crosses a surface: background work, update notice | kit |
| [voice-number](components/voice-number.md) | D154: number of a voice on its colour | kit |
| [range-bar](components/range-bar.md) | D154: an instrument's range over a shared keyboard | kit |
| [value-bar](components/value-bar.md) | D154: a value with its name inside the bar that sets it | kit |
| [hierarchy-rail](components/hierarchy-rail.md) | Folder rails in the header gutter | kit |
| [caption-and-heading](components/caption-and-heading.md) | Section heading, caption, readout text | app-local |
| [project-overview](components/project-overview.md) | Footer horizontal project overview minimap with playhead, loop and viewport drag/zoom | app-local |

### Views

| File | What |
| --- | --- |
| [window](views/window.md) | Window grid, chrome rows, drawers, lower panel, status row |
| [about](views/about.md) | About and Licenses dialogs (Window menu) |
| [import-session](views/import-session.md) | D148 Import from Clef Session dialog: tracks to tick and what comes with them |
| [transport-bar](views/transport-bar.md) | Global transport |
| [tool-row](views/tool-row.md) | Editing tools, snap, fit buttons |
| [track-header](views/track-header.md) | Track, folder, bus, FX and master rows |
| [arrangement](views/arrangement.md) | Timeline, MIDI and audio parts, drops, folders, pinned and global bands |
| [timeline-rulers](views/timeline-rulers.md) | Timeline rows and locator band |
| [chord-lane](views/chord-lane.md) | D06 Chords lane, scale row, chord editor and Write chords to track |
| [transpose-lane](views/transpose-lane.md) | D78 Transpose lane, its call-out, the excluded mark and the roll's Sounds badge |
| [track-lanes](views/track-lanes.md) | Automation, take and macro lanes under a track |
| [score-lane](views/score-lane.md) | D86 score lane of the MIDI editor and its notation dynamics |
| [musicxml-export](views/musicxml-export.md) | D117 Export MusicXML dialog: tracks, slurs and range |
| [transcription](views/transcription.md) | D139 Transcribe to MIDI and Adjust Transcription dialogs, progress strip |
| [stem-separation](views/stem-separation.md) | D146 Separate Stems dialog, its strip and the new tracks |
| [score-layout](views/score-layout.md) | D120 Score Layout window: instruments, page preview, document settings |
| [piano-roll](views/piano-roll.md) | Keybed, grid, notes, part column |
| [midi-functions](views/midi-functions.md) | D102 drawer: Quantize, Humanize, Transpose, Note operator; collapsed rail |
| [controller-lanes](views/controller-lanes.md) | Velocity, CC and region lanes |
| [articulation-band](views/articulation-band.md) | Articulation directions in the roll |
| [channel-strip](views/channel-strip.md) | Inspector channel strip |
| [orchestra](views/orchestra.md) | D154: the voices of a part shared among tracks |
| [mixer](views/mixer.md) | Mixer bank and strips |
| [fx-rack](views/fx-rack.md) | FX Racks tab: boxes, nodes, cables, macros, modulators |
| [plugin-window](views/plugin-window.md) | Plugin editor host and sidechain bar |
| [ara-editor](views/ara-editor.md) | ARA plugin editor in the lower panel, unavailable notice, render question (D87) |
| [audio-editor](views/audio-editor.md) | Audio editor for plain audio parts: transients, warp markers, Audio functions drawer (D73) |
| [side-drawers](views/side-drawers.md) | Browser (Tracks, Racks, Plugins, Audio), Playlist, Monitor FX |
| [settings](views/settings.md) | Settings window |
| [assistant](views/assistant.md) | D89 Assistant drawer, confirmations and MCP indicator |
| [render](views/render.md) | D80 Render dialog, progress and summary card, overwrite question |
| [freeze](views/freeze.md) | D81 frozen tracks: locked parts and slots, the freeze point, progress, the out-of-date question, the missing-file notice |
| [bounce](views/bounce.md) | D82 Bounce in Place: the dialog, the result in the arrangement, progress and menus |
| [merge-and-track-inputs](views/merge-and-track-inputs.md) | D127 Merge Mono Tracks to Stereo, tracks as audio input and Resample |
| [startup](views/startup.md) | Session chooser and loading screen |
| [command-palette](views/command-palette.md) | Commands search |
| [quarantine-notice](views/quarantine-notice.md) | Quarantined plugins on project open (D88) |

## Product context

Clef serves composers of film, neo-classical and orchestral music: MIDI writing, arrangement,
chords and a convenient piano roll come first, audio after. External instruments and effects
(VST3, AU, later CLAP); no built-in plugins for now. Not aimed at trap, hip-hop, DJ or lo-fi work.
The tone is a calm, dense, professional workstation, not a consumer app.
