# D87 — ARA 2 support: edit audio parts in Melodyne and other ARA plugins

Status: DONE 2026-11-14. Automatic acceptance passes; the user confirmed the GUI and listening checks with Melodyne
after two passes ("ok funziona tutto"). The slow open of ARA projects is postponed in `TECH_DEBT.md`. Interviewed and spec approved 2026-11-14 ("poi approvo e fai il mockup"), open
points 1–3 included.
Mockup (Claude Design, approved 2026-11-14, "Approvo tutto"): https://claude.ai/artifact/348XW3KKYWjvwpLsSwXPtH —
board 1 ARA parts in the arrangement (name-row badge, missing-plugin badge and tooltip), board 2 the editor panel
with the plugin, board 3 the panel when the plugin is unavailable, board 4 part menu, Commands search and the
render question.

Builds on [E02](E02-ARA-Probe.md) (Tracktion's ARA host drives Melodyne; its findings are requirements here),
[D05](D05-Audio-Editing.md) (audio parts, project package), [D14](D14-MIDI-Editor-Panel.md) (the bottom editor
panel), [D71](D71-Part-Edge-Time-Stretch.md) (edge stretch), [D72](D72-Strip-Silence-Normalise-Reverse.md)
(audio processes), [D88](D88-Plugin-Sandboxing.md) (quarantine; ARA stays in process) and
[D17](D17-Commands-And-Keybindings.md) (commands). It replaces an in-house pitch editor: none will be built.

## Interview (2026-11-14)

- **Editor**: the ARA plugin's editor opens in the plugin's own window (see D123, "ARA editor window"; this replaced the editor panel).
- **Plugins**: any scanned ARA 2 plugin can be chosen; only Melodyne 5 is installed and verified.
- **Activation**: per part. A command puts the selected audio parts in ARA; another takes them out.
- **Coexistence**: edge stretch is done by the ARA plugin; fades, slip and gain stay the DAW's. A process that
  cannot run on an ARA part asks to render the part first.
- **Leaving ARA**: two commands — render to audio (edits kept in a new file) and remove (edits discarded).
- **Missing plugin**: the part plays its original audio and is flagged; its ARA state is kept.
- **Appearance**: the part shows a badge with the plugin's name; the waveform stays the original file's.
- **Alignment tools**: enabled by design (one ARA document per project per plugin), declared unverified.

## Goal

A composer corrects the pitch and timing of a recorded voice or solo instrument without leaving the project:
select the part, open it in Melodyne in the editor panel, edit, and hear the result in context at once.

## Behaviour

### Entering ARA

- **Edit with ARA plugin** (`audio.ara.edit`): on one or more selected audio parts. With one ARA plugin
  scanned it is used directly and the menu item reads "Edit with Melodyne"; with several the item is a submenu
  of plugin names and Commands search lists one entry per plugin. Unavailable with no ARA plugin scanned, with
  no audio part selected, or when every selected part is already in ARA with that plugin.
- Entering ARA is one undo step for all selected parts. The parts keep position, length, offset, fades, gain,
  colour and name. The editor panel opens on them.
- A stretched part (D71) keeps its length: the stretch ratio is handed to the plugin, which now does the
  stretching. A reversed part (D72) is already a rendered file and enters ARA as that file.
- Parts already in ARA with a different plugin are switched only after a confirmation, because that discards
  their edits in the first plugin (undoable).

### Editing

- Double-click on an ARA part, or **Open editor** with it selected, shows the plugin's editor in the bottom
  panel; double-click on a non-ARA audio part keeps its current behaviour.
- The panel shows one editor per ARA plugin. Selecting ARA parts in the arrangement tells the plugin which parts
  are selected, so its view follows the arrangement; parts of several tracks can be shown together when the
  plugin supports it.
- The panel has a header with the plugin's name and the detach button of the kit; detaching moves the editor to
  a floating plugin window (D08's window), re-attaching puts it back.
- The editor needs a minimum height the plugin dictates. The panel grows to it when opened and cannot be
  dragged smaller while the editor is shown; the previous height returns when the panel shows MIDI again.
- Keyboard: while the plugin's editor has focus, keys go to the plugin, except the transport keys the DAW keeps
  (play/stop, record, locate) as D17 defines for plugin windows.
- Edits made in the plugin are heard immediately on playback and are part of the project's state. They are
  saved with the project and restored on reopen. They are **not** steps in the DAW's undo history: the plugin
  keeps its own undo, as in every ARA host. The DAW's undo covers entering, leaving, moving, trimming,
  stretching and deleting the part, and restores the plugin's edits with it.

### Arrangement operations on an ARA part

- Move, copy, duplicate, split, trim, slip (D104), fade and crossfade (D70), gain, mute, colour and rename work
  as on any audio part. A copy carries its own copy of the plugin's edits.
- Edge stretch (D71): same gesture and limits; the plugin stretches, no proxy is rendered.
- Reverse, strip silence and normalise (D72) on an ARA part ask: "Render ARA edits first?" — Render and
  continue, or Cancel.
- Signal order: plugin output, then the part's gain and mute, then its fades. A per-note gain set in the
  plugin and the part's gain therefore add up and never overwrite each other; Render ARA to audio writes the
  plugin's output only, and the part keeps its gain and fades as editable values.
- Tempo, meter and key changes reach the plugin. A part stays where the DAW puts it; the plugin does not
  re-stretch content by itself when the tempo changes.

### Leaving ARA

- **Render ARA to audio** (`audio.ara.render`): renders each selected ARA part through the plugin into a new
  file in the project package, at the file's sample rate and channel count, and replaces the part with a normal
  audio part on that file, same position, length, fades and gain. One undo step; undo restores the ARA part
  with its edits.
- **Remove ARA** (`audio.ara.remove`): the part returns to the original file and the plugin's edits are
  discarded. One undo step; undo restores them.

### Appearance

- An ARA part shows a badge with the plugin's name in its header strip; the waveform is the original file's.
- **Missing or quarantined plugin**: the part plays the original file, its badge takes the `danger` treatment
  D88 uses for a damaged slot, and its tooltip names the plugin. The ARA state stays in the project untouched
  and becomes live again when the plugin is available. Opening the editor shows a notice in the panel instead
  of an editor. Remove ARA stays available; Render ARA to audio does not.
- A sleeping part, or one whose file is missing, carries its own copy of the plugin's stored edits, so it gets them back
  whenever it wakes, whatever was saved meanwhile. Every piece of a file keeps its edits when the project is moved,
  renamed or copied.
- Opening restores only the parts in ARA: the time does not depend on the number of plain audio parts.

### Commands

`audio.ara.edit`, `audio.ara.render`, `audio.ara.remove` go through the shared registry: Actions list, Commands
search, assignable keystrokes, the part context menu (D16) and the native menu bar (F05), with live bindings
and context-aware availability. No default keystroke.

## Invariants

- Tracktion's ARA host and model only; no Tracktion or JUCE patch. The app builds with
  `TRACKTION_ENABLE_ARA=1` and `JUCE_PLUGINHOST_ARA=1` and the ARA SDK pinned as in E02; the SDK path becomes
  a required configure option for the app, documented where the build is.
- An ARA part never uses a stretch proxy (`setUsesProxy(false)`, E02 finding); leaving ARA restores proxy use.
- ARA plugins are always hosted in process (D88). A crash guard entry is written before an ARA plugin is
  instantiated, so D88's quarantine catches a plugin that brings the app down on open.
- All ARA model changes happen on the message thread. The audio callback never blocks on them: while the
  document is being edited the part outputs silence for that block (Tracktion's try-lock), never a glitch
  elsewhere, and no allocation or lock is added to the callback.
- Offline render (D80 later) and the D72 render path read ARA parts through the plugin.
- Project compatibility: ARA state lives in Tracktion's Edit state inside the `.composer` package. A project
  without ARA parts is byte-compatible with today's; no schema bump. A project with ARA parts opened by a
  build or computer without the plugin keeps that state on save.

## Edge cases

- Recording takes (D76 later) and MIDI parts: the commands are unavailable.
- An ARA part whose source file is missing (D05) shows the missing-media state first; ARA resumes with the file.
- Deleting the last ARA part of a plugin closes its editor; the panel returns to its previous content.
- Plugin analysis in progress: the part plays through the plugin as soon as the plugin allows; no DAW progress
  UI beyond what the plugin shows in its editor.
- Two parts on the same file each get their own edits (separate audio modifications).
- Rescanning plugins while ARA parts exist does not drop their state.

## Acceptance

Automatic (app tests, skipped — never passed — when Melodyne is not installed):

- Entering ARA on a part keeps position, length, offset, fades and gain, disables its proxy, and is one undo
  step; undo and redo restore the non-ARA and ARA states.
- An ARA part renders offline with signal where the part sits; moving it moves the signal.
- Save and reopen restores ARA parts with their plugin and the same analysed notes without re-analysis.
- Edge stretch of an ARA part to 150 % yields rendered signal 1.5 times as long, with no proxy file created.
- Render ARA to audio produces a normal part on a new file inside the package whose content matches the ARA
  render within tolerance; undo restores the ARA part.
- Remove ARA returns a normal part on the original file; undo restores ARA.
- With the plugin description made unavailable, the project opens, the part plays the original file, is flagged,
  and a save keeps the ARA state.
- Command availability follows the selection for the three commands; each appears in the registry.

GUI (the user, with Melodyne):

- Editor in the bottom panel shows the part's notes; detach and re-attach work; the panel restores its height.
- Listening: a note raised in the plugin's amplitude tool is louder than its neighbours; lowering the part's
  gain then lowers all notes together and keeps that difference.
- A pitch drag is audible on playback; the plugin's cursor follows the transport; selecting another ARA part in
  the arrangement changes the plugin's view.
- Badge, missing-plugin treatment, menus and tooltips match the approved mockup (real-component snapshot
  compared before visual acceptance).

Not verifiable here, declared as such: alignment plugins (VocAlign, Auto-Align), any ARA plugin other than
Melodyne 5, AU ARA, Windows.

## Out of scope

In-house pitch or timing editor; drawing analysed notes on the part; audio-to-MIDI from ARA notes; ARA on
tracks instead of parts; chord and key exchange beyond what Tracktion's host already sends; D75 algorithm choice
for ARA parts; freeze and bounce (D81, D82).

## Open points for approval

1. Plugin edits are outside the DAW's undo history (standard ARA behaviour). The alternative, snapshotting the
   plugin's archive on every change, is heavy and fights the plugin's own undo.
2. The ARA SDK becomes a required build dependency of the app, not an option.
3. No default keystroke for the three commands.

## Later decisions

Decisions taken during feedback. Where they differ from the text above, they win.

- Render is reversible (replaces "Render … replaces the part with a normal audio part"): **Edit with <plugin>** on a rendered part restores the original file and edits; **Remove ARA** keeps the rendered file. The badge stays, fainter.
- Play/Stop, Stop and Go to start work from inside the plugin editor; Record stays with the plugin. The editor hides while a question or Commands search shows.
- Quarantine commands also act on the selected ARA part's plugin. Render shows an overlay with part names and a sweep bar.

## Evidence

[History and evidence](../Evidence/D87-ARA-Support.md).
