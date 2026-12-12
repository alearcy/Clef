# D123 — ARA with any plugin, on a part or on a whole track

Status: APPROVED 2026-12-12 ("approvo spec e mockup"), resolved points 1–5 included. Interviewed 2026-12-12. Mockup (Claude Design, approved 2026-12-12): https://claude.ai/artifact/J3GrSaABnEKpREQwiKMes7.

Builds on [D87](D87-ARA-Support.md) (ARA parts, editor, render and remove, missing plugin; all of it stays true
unless changed here), [D25](D25-Track-Inspector.md) and [D109](D109-Dual-Channel-Strip.md) (channel strip and its
slots), [D56](D56-Mixer-Bank.md) (mixer strips), [D88](D88-Plugin-Sandboxing.md) (quarantine),
[D110](D110-Project-Templates-And-Track-Presets.md) (track presets) and [D17](D17-Commands-And-Keybindings.md)
(commands).

## Interview (2026-12-12)

- **Plugins**: any VST3 ARA 2 plugin, not only Melodyne. Installed and to be verified: Melodyne, VocALign and
  RePitch (Synchro Arts). Also installed, not verified: SpectraLayers, Synthesizer V Studio 2 ARA, DynAssist,
  Eclectic Tempo Sync.
- **Track**: a dedicated **ARA slot** on the track, separate from the inserts, puts the plugin on the whole track.
- **Part**: right-click on a part adds an ARA plugin to that part alone; each part can use a different plugin.
- **Both at once**: allowed when feasible (Digital Performer does not allow it; Tracktion can, see Behaviour).
- **Format**: VST3 only for now.

## Goal

A composer picks the ARA tool that fits the job (Melodyne for pitch, VocALign to align a double to its guide,
RePitch for natural pitch and timing) and applies it to one part or to a whole vocal or solo track in one gesture,
without having to put every part in ARA by hand.

## Behaviour

### Plugins

- Every scanned VST3 plugin that Tracktion reports as an ARA 2 factory is offered, minus quarantined ones (D88).
  The UI and commands never name a specific plugin except as the user's choice; with one plugin the item reads
  "Edit with <name>", with several it is a submenu (D87, unchanged).
- A plugin whose scan does not report ARA is not offered. If an installed ARA plugin is missing from the list,
  rescanning plugins (existing command) is the remedy; the list updates without restarting.

### Track ARA slot

- Audio tracks (D100) get one **ARA** slot in the channel strip and in mixer strips, above the inserts: it is not
  an insert and cannot be reordered among them, because ARA acts on the parts before the track's signal chain.
  MIDI, bus and FX tracks have no ARA slot.
- The slot reuses the kit's slot button: empty reads **ARA**; loaded shows the plugin name; left click on an empty
  slot opens a picker listing only ARA plugins; left click on a loaded slot opens the plugin's editor in the
  Editor view (D121) on all parts of the track; right click opens the slot menu: Change plugin, Render ARA to
  audio, Remove ARA (track scope), plus D88's quarantine entries. No power (bypass) button: Remove and Render are the
  ways out, and the plugins offer their own A/B.
- **Set track ARA plugin** (`audio.ara.track.set`): sets the selected audio track's plugin. Every audio part on
  the track that has no plugin of its own enters ARA with it; parts with their own plugin keep it, except those already
  in this very plugin, which become followers and keep their edits (no badge: the slot already says it). One undo step.
- From then on, every audio part that lands on the track enters ARA with the track's plugin: recordings and
  takes (D76), imports and drops, pastes, splits, bounces in place and parts moved or copied onto the track.
- A part that follows the track has its own edits (its own ARA audio modification) in the track plugin's
  document, so an alignment plugin sees every part of every track that uses it.
- **Change plugin** on the slot asks for confirmation, because the parts following the track lose their edits in
  the previous plugin (undoable). Parts with their own plugin are untouched.

### Part ARA (own plugin)

- On a part, right click → **Edit with <plugin>** (D87's `audio.ara.edit`) gives the part its own plugin, even on
  a track with an ARA slot. The part then no longer follows the track: changing or removing the track's plugin
  leaves it alone. The part's badge shows its own plugin's name; parts following the track show no badge, the
  slot already says it.
- **Follow track ARA** (`audio.ara.part.follow`; the menu item does not name the plugin): on parts with their own plugin on a track with an ARA slot,
  returns them to the track's plugin (confirmation: their own edits are discarded, undoable). Unavailable when the
  track has no ARA slot or the parts already follow it.
- Remove ARA and Render ARA to audio on a part (D87) keep their meaning. On a track with an ARA slot, Remove ARA
  takes the part out of ARA and marks it as **excluded**, so it does not re-enter on its own; Follow track ARA
  brings it back.

### Leaving ARA on the track

- **Remove track ARA** (`audio.ara.track.remove`) asks: **Render all**, **Remove all**, Cancel. Render all renders
  every part following the track (D87 render, reversible as D87's later decisions say); Remove all returns them to
  their original files, discarding their edits. Parts with their own plugin are untouched. The slot becomes empty.
  One undo step.
- **Render track ARA to audio** (`audio.ara.track.render`) in the slot menu renders the parts following the track and leaves the slot loaded; new
  parts still enter ARA.

### Moving parts between tracks

- A part keeps its plugin and its edits wherever it goes. Moved or copied to a track whose ARA slot holds the same
  plugin, it follows that track. Otherwise it keeps the plugin as its own (and shows the badge). A plain part
  moved onto a track with an ARA slot enters ARA (rule above).

### Missing or quarantined plugin

- The slot takes the D88 quarantined or missing treatment; its parts are dormant as in D87 (play the original
  file, state kept). The slot menu keeps Remove track ARA (Remove all only) and D88's entries.

### Appearance

- The track header shows an **ARA** chip beside In and Out with the slot's plugin name ("ARA —" when empty); it opens
  the same picker and slot menu.
- ARA slot in channel strip and mixer strip; ARA-only picker; part badge only for parts with their own plugin;
  excluded parts on an ARA track show no badge. Exact look from the approved mockup.

### Commands

New: `audio.ara.track.set`, `audio.ara.track.render`, `audio.ara.track.remove`, `audio.ara.part.follow`. Existing D87 commands keep their
ids. All go through the shared registry: Actions list, Commands search (one "Set track ARA plugin: <name>" entry
per plugin), assignable keystrokes, the slot and part context menus and the native menu bar, with live bindings
and context-aware availability. No default keystroke.

## Invariants

- Tracktion's ARA host and model only; no Tracktion or JUCE patch. Tracktion's ARA is per clip: the track slot is
  a Composer property on the track (plugin identifier) that drives which clips use ARA and with which plugin. A
  part's own/follows/excluded state is a property on its clip. No new audio path: every ARA part still plays
  through its clip's ARA player as in D87.
- All D87 invariants hold (message thread for model changes, no blocking in the callback, no proxy, in-process
  hosting with crash guard, offline render through the plugin).
- Putting many parts in ARA at once (setting the slot on a long track) happens on the message thread in one undo
  transaction, with D87's render overlay style progress if it takes more than a moment; the audio callback is
  never blocked.
- Project compatibility: a project without a track ARA slot is byte-compatible with today's; D87 projects open
  unchanged (their ARA parts become parts with their own plugin). No schema bump.
- Freeze and bounce (D81, D82) and stem render read ARA parts through the plugin, as offline render does.

## Edge cases

- Track preset or template (D110) saves the slot's plugin choice, not edits; applying it to a track with parts
  puts them in ARA as Set does.
- Duplicate track: the copy has the same slot and copies of each part's edits.
- Converting an audio track to another type, or deleting its last audio part: the slot stays until removed.
- Recording on an ARA track: a take enters ARA when the recording stops, never during capture.
- Rescanning plugins while slots are loaded does not drop their state.

## Acceptance

Automatic (app tests; each skipped, never passed, when its plugin is not installed):

- The ARA plugin list contains every installed VST3 ARA factory found by the scan (checked against Melodyne,
  VocALign and RePitch when installed) and no non-ARA plugin.
- Setting the track slot puts every plain audio part of the track in ARA with that plugin, leaves parts with their
  own plugin unchanged, and is one undo step; undo and redo restore both states.
- A part added to the track afterwards (import, paste, split, move in) enters ARA with the track plugin; a part
  moved to a track without the slot keeps its plugin as its own.
- Edit with another plugin on one part of an ARA track gives it its own plugin; changing the track's plugin leaves
  it alone; Follow track ARA returns it.
- Remove ARA on a part of an ARA track excludes it; it stays plain after moving within the track.
- Remove track ARA: Render all yields rendered parts, Remove all yields original files, parts with their own
  plugin keep ARA; undo restores everything.
- Save and reopen restores the slot, own/follow/excluded states and edits; a D87 project opens with its parts as
  own-plugin parts.
- With the slot's plugin unavailable the project opens, parts play the original files, the slot is flagged and a
  save keeps the state.
- The four new commands are in the registry with correct availability.

GUI and listening (the user, with Melodyne and VocALign or RePitch):

- The ARA slot appears in channel strip and mixer above the inserts; picker lists only ARA plugins.
- Loaded slot opens the plugin's editor showing every part of the track.
- VocALign on guide and double tracks: aligning the double to the guide is audible on playback.
- A part with its own plugin (e.g. RePitch) on a Melodyne track: both are heard with their edits.
- Look matches the approved mockup (real-component snapshot compared before visual acceptance).

Not verifiable here, declared as such: SpectraLayers, Synthesizer V, DynAssist, Eclectic Tempo Sync; AU ARA.

## Out of scope

AU ARA; ARA on MIDI, bus or FX tracks; more than one ARA plugin chained on the same part; ARA as an insert among
the inserts; the slow open of ARA projects (still in `TECH_DEBT.md`).

## Resolved points (approved 2026-12-12)

1. Remove ARA on one part of an ARA track excludes it (it does not re-enter by itself) until Follow track ARA.
2. A part moved to another track keeps its plugin and edits (no data lost); it follows the destination only if
   that track uses the same plugin.
3. Parts following the track show no badge; only parts with their own plugin do.
4. The slot has no bypass button.
5. No default keystroke for the new commands.

## ARA editor window (feedback 2026-12-12)

The ARA plugin's editor never replaces the arrangement or the sequencer, and is never docked: it is always the
plugin's own window. Edit with, Set Track ARA Plugin, the slot's click, Open ARA Editor (`audio.ara.editor.open`, also
the part menu) open it; closing the window closes the editor; selecting another ARA part moves the window to it.
The window is resizable when the plugin's editor accepts a resize (Melodyne does; a fixed-size editor stays fixed).
A part whose plugin is missing or quarantined has no window: its notice takes the lower panel. Supersedes D87's
"editor in the editor panel".

## Evidence

History and evidence: [Evidence/D123-ARA-Any-Plugin-Track-Slot.md](../Evidence/D123-ARA-Any-Plugin-Track-Slot.md).
