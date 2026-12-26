# D151 — Linked MIDI tracks

Status: spec approved 2026-12-26. [Mockup](https://claude.ai/artifact/LriNwLTwd4vrSxro5vDbYo) approved 2026-12-26 (source in
`UI/Mockups/D151`). Implemented and verified automatically; the composer's check in the app (acceptance 3) is open.
History: [evidence](../Evidence/D151-Linked-MIDI-Tracks.md).

Builds on [D150](D150-Instrument-Output-Channels.md) (output channels), [D100](D100-MIDI-And-Audio-Tracks.md) (track
kinds), [D59](D59-FX-Composer.md) (instrument racks), [D63](D63-Articulation-Lanes.md) (articulations),
[D21](D21-Track-Mute-And-Solo.md) (mute and solo), [D81](D81-Freeze-Track.md) (freeze) and
[D17](D17-Commands-And-Keybindings.md) (commands); they stay true unless changed here.

## Goal

Let several MIDI tracks play one instrument, such as a Kontakt holding violins, violas and cellos on different MIDI
channels. A linked track only sends MIDI. All the sound comes out of the instrument's own track and its output
channels, as the instrument itself is set up.

Words used here: the **instrument track** is the track that holds the instrument; a **linked track** is a MIDI track
with no instrument of its own that plays the instrument of another track.

## Behaviour

1. **Linking from the MIDI track.** The instrument slot menu offers `Play Another Track's Instrument`, a list of the
   tracks that hold an instrument. In a rack with several instruments the list names each one. Audio, FX, bus and output
   tracks cannot be linked, nor can a linked track be chosen as an instrument track.
2. **Creating from the instrument track.** `Add Linked MIDI Tracks…` asks how many, then creates them below the
   instrument track and its output rows, one free channel each, in order. They take the track's colour and are named
   "<instrument track> Ch <n>". The number cannot exceed the free channels.
3. **MIDI channel.** Clef proposes the first free channel, 1 to 16. A channel is taken when a linked track of the same
   instrument uses it or a part on the instrument track does. The channel can be changed at any time, also to one already taken:
   the notes and controllers then add up.
4. **What is sent.** Notes, controllers, live playing and note previews all leave on the track's channel. The channels
   written in the parts are not changed. The channel is applied before the track's own MIDI nodes, so an articulation
   with `CHn`, or a Channel node, still sends where it says.
5. **MIDI nodes and articulations.** A linked track has its own MIDI nodes and its own Articulation Split. What it sends
   goes straight to the instrument, without passing through the MIDI nodes of the instrument track.
6. **Shared notes.** Stopping, muting, unlinking or deleting one track releases only the notes that track holds. A pitch
   held by two tracks on the same channel sounds until the last one releases it.
7. **The linked track.** It is an ordinary MIDI track in the arrangement: parts, note lanes, record arm, monitoring,
   mute, solo, colour. It can sit anywhere, in any folder. It has no strip in the mixer, and no fader, pan, inserts,
   sends, output route or audio automation anywhere.
8. **Linking a track in use.** Its own instruments are removed, as part of the undo step; the MIDI nodes stay. Its
   inserts, sends, fader, pan and automation are kept but inactive, and return when the track is unlinked.
9. **Audio parts.** A track with audio parts cannot be linked, and audio cannot be recorded, dropped or pasted on a
   linked track. Both are refused with a visible reason, because the audio would have no way out.
10. **Mute.** Muting the instrument track silences the whole instrument, linked tracks included; they show it. Muting a
    linked track stops only its notes.
11. **Solo.** Soloing a linked track plays only its notes, through all the instrument's outputs with their effects and
    sends. The other linked tracks and the instrument track's own parts are silent. Soloing the instrument track, or
    one of its output channels, still sends it the notes of every linked track.
12. **Freeze.** Freezing the instrument track, an output channel or a linked track freezes the whole group in one pass:
    the instrument track and output channels to audio, the linked tracks locked as any frozen track. The instrument is
    unloaded. Unfreezing from any of them frees them all.
13. **Losing the instrument.** When the instrument or its track is deleted, or its plugin is missing, the linked tracks
    stay with everything they hold, are silent and show a warning. They can be linked to another instrument. They recover
    if the instrument returns, and when another one is loaded in the same track. Undo restores the deletion in one step.
14. **Unlinking.** `Unlink Instrument` leaves the slot empty. Loading an instrument in a linked track unlinks it too.
15. **Disable.** Disabling the instrument track silences its linked tracks. A linked track can be disabled alone.
16. **Stems and mixdown.** The linked tracks' notes are in the stems of the instrument track and its output channels.
    Linked tracks have no stem of their own and are not listed.
17. **Bounce in Place** is refused on a linked track, for every signal, with a callout pointing to Render stems. On an instrument
    track with linked tracks it keeps today's rule, and prints only the notes of the parts it bounces.
18. **Persistence.** Links and channels are saved with the project and with templates. Import from Clef Session and
    track presets keep the link when the instrument track comes too; otherwise the track arrives with the warning of
    item 13. DAWproject export writes the notes and lists the lost link in its report.

Linking, creating, changing the channel and unlinking are one undo step each.

## Commands

`Play Another Track's Instrument…`, `Add Linked MIDI Tracks…`, `Set Linked MIDI Channel…`, `Unlink Instrument`:
registry commands (Actions, Commands search, assignable, no default keystroke), in the instrument slot menu and the track
context menu. On a linked track the existing `Open Instrument Editor` opens the window of the instrument it plays.
Unavailable commands say why. None is available while recording.

## Interface

As drawn in the approved mockup, with the components described in `UI/Library` (track-header, channel-strip, fx-rack,
freeze, bounce, callout, dialog, menus). While only other tracks of the same instrument are soloed, the parts of a
linked track are dimmed as they are when its instrument is muted.

## Implementation notes

- The link is a node (`rackNode::LinkNode`) in the track's Plugin slot, alone or at the end of its instrument rack. Its
  state names the instrument track, the instrument and the channel. The project schema stays 3, and the instrument is
  not put in a rack. `Source/LinkedTracks.h` finds the group; `Source/ProjectSessionLinks.cpp` changes it.
- In the playback graph (`Source/LinkedMidiNodes.h`, `cmake/TracktionMidiSafety.cmake`) what reaches the node goes to the
  instrument on a bus, as a sidechain does, past the instrument track's own MIDI nodes. `Source/LinkedNotes.h` counts who
  holds each pitch, so one track releases only its own notes.
- A bus folder is muted and soloed on its bus, where a linked track has no sound: the folder acts on its notes instead.
- A frozen group is one file per sounding track. Soloing a linked track of a frozen group plays the whole group; changing
  what a linked track sends, its mute included, marks the freeze as out of date.
- A linked track offers for automation only what is in its Plugin slot: its MIDI nodes and rack macros. Resample skips it
  and points to the instrument track. It is not offered as a sidechain source.

## Out of scope

Audio returning on the linked track, a MIDI strip in the mixer with volume and pan controllers, more than 16 channels or several MIDI ports,
MPE through a link, one track playing several instruments, freezing a linked track alone.

## Acceptance

1. Automatic: every behaviour above, including undo and redo, save and reopen; a linked track nulls against the same
   notes played on the instrument track on that channel; no stuck or cut notes when tracks sharing a channel are
   muted, soloed, stopped, looped or unlinked; a frozen group equals the live one within −90 dBFS; commands and
   availability; projects without linked tracks are unchanged.
2. Snapshots of the real components match the approved mockup in the three themes.
3. In the app, by the composer: one Kontakt with several instruments on different channels is played live and from
   several linked tracks with articulations, mixed through its outputs, soloed, frozen, saved and reopened.
