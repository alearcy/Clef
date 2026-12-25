# D150 — Instrument output channels

Status: spec approved 2026-12-25. [Mockup](https://claude.ai/artifact/W8Wq7UtbMvuttZ29yACAdn) approved 2026-12-25 (source in `UI/Mockups/D150`);
implemented and verified automatically; the composer's check in the app (acceptance 3) is open.
History: [evidence](../Evidence/D150-Instrument-Output-Channels.md).

Builds on [D59](D59-FX-Composer.md) (instrument racks), [D26](D26-FX-And-Bus-Tracks.md) (channels, sends),
[D21](D21-Track-Mute-And-Solo.md) (mute and solo), [D80](D80-Render-Mixdown-Stems.md) (stems),
[D81](D81-Freeze-Track.md) (freeze), [D82](D82-Bounce-In-Place.md) (bounce) and
[D17](D17-Commands-And-Keybindings.md) (commands); they stay true unless changed here.

## Goal

Give the extra audio outputs of an instrument such as Kontakt their own channels, so that microphones, sections or
instruments of one plugin are mixed, processed, automated and exported separately.

## Behaviour

1. **Choosing outputs.** `Instrument Outputs…` opens a list of the outputs the instrument declares, by the plugin's
   own names, with a search field. Ticking an output creates its channel, unticking removes it; closing the list
   applies the changes as one undo step. The main output is ticked and locked: it is the instrument track itself.
   In a rack with several instruments the outputs are grouped by instrument, and only the first instrument's main
   output is locked.
2. **Automatic rack.** An instrument that is not in a rack is wrapped in one in the same undo step. Its state, sound
   and window do not change. Rack Out gains one named input per output channel, cabled to that output. The cables can be
   edited as any other, so nodes can sit between the instrument and a channel.
3. **Outputs already used in the rack.** An output cabled straight to the main Rack Out input moves to its new
   channel, so it is never heard twice. An output cabled to other nodes is unavailable in the list, with a tooltip
   saying why.
4. **Outputs without a channel** are silent, as today.
5. **Mono and stereo.** An output keeps the width the plugin declares. A mono output plays centred on its channel.
   An output wider than stereo is offered as stereo pairs, as the rack shows it.
6. **The channel.** It has a name, colour, trim, inserts, sends, fader, pan, mute, solo, meter, output route and
   automation. It holds no parts and has no instrument slot, input, record arm or monitoring. It starts with the
   output's name, the track's colour and the track's output route.
7. **Mixer.** Output channels sit to the right of their instrument, in output order, and can be collapsed into it.
8. **Arrangement.** They are rows under the instrument track, collapsible, for automation. Mixer and arrangement
   collapse separately. The rows follow the track when it moves or enters a folder and cannot leave it.
9. **Mute and solo.** On the instrument track they act on the whole instrument. Each output channel also has its own.
   Soloing one output channel plays only that output, and the instrument still receives its notes.
10. **Replacing the instrument.** Channels stay with all their settings and take the output with the same number. One
    with no such output is silent and shows a warning naming the missing output; it recovers if the output returns.
    The same applies when the plugin is missing or changes its outputs. Deleting the instrument
    inside its rack keeps the channels in that state.
11. **Removing and duplicating.** Removing a channel silences its output again. Removing the instrument rack, from the
    slot or the FX Racks tab, removes its channels with it, without asking. Deleting the instrument track deletes
    its channels. Duplicating it duplicates them, fed by the new copy of the instrument. Each is one undo step.
12. **Stems.** Each output channel is listed as its own stem. The instrument track's stem holds the main output only.
    The null rule of D80 stays true.
13. **Freeze.** Freezing the instrument track freezes it and all its output channels together, one file per channel,
    each at its own freeze point, in one pass so they stay aligned. The instrument is then unloaded. The freeze button
    on any of these channels acts on the group; cancel or a failure leaves the whole group live. This replaces D81's
    refusal of multi-output instruments.
14. **Bounce in Place** is refused on an instrument track with output channels, for every signal, with a callout
    pointing to Render stems: it would print the main output only and lose the others.
15. **Disable.** Disabling the instrument track disables its output channels. They cannot be disabled alone.
16. **Persistence.** Channels are saved with the project and with templates, track presets and Import from Clef
    Session. DAWproject export lists them in its report when they cannot be written.

## Resolved points

- An instrument can change its outputs while it is loaded (Kontakt's output section). Clef reads them again when the
  plugin reports a change, whenever it is activated and whenever the list opens; never while recording or rendering. Channels and
  rack cables keep the output with the same number, and a mono main output plays centred. The change belongs to the
  plugin, so it is not an undo step.
- Kontakt declares all its 64 channels. The ones its own mixer does not use ("Unassigned") are not listed and have no
  pin in the rack, unless a cable already leaves them.
- An instrument has at most 31 output channels.
- Clef has no command that duplicates a track. The copies item 11 speaks of are the ones made by track presets, templates
  and Import from Clef Session.
- Menus have no tooltips, so an unavailable `Instrument Outputs…` gives its reason in brackets in the menu.
- `Show or Hide Output Channels` acts on mixer and arrangement together; the bar and the arrow each act on their own view.
- Since the automatic rack takes the instrument's place in the slot, the slot menu also opens each instrument's window.
- The project schema does not change.

## Commands

`Instrument Outputs…`, `Remove Output Channel`, `Show or Hide Output Channels`: registry commands (Actions, Commands
search, assignable, no default keystroke), in the instrument slot menu and in the track and mixer strip context menus.
`Instrument Outputs…` is unavailable, with the reason, when the instrument has a single output.

## Interface

Approved in the mockup: the output list, the mixer strips next to their instrument (open and
collapsed), the arrangement rows, Rack Out with several inputs, the missing-output warning and the frozen group.
Components come from `UI/Library`.

## Implementation notes

- Tracktion already enables every plugin bus and lets several rack instances share one rack, each with its own
  output mapping. An output channel is a track holding a second instance of the instrument's rack.
- Clef assumes one instance per rack in several places (`findInstance`, `removeRack`, track deletion, duplication,
  import, freeze's `hostedIn`). These are changed first, with tests.
- First step, before any UI: an offline probe with a synthetic multi-output instrument (stereo and mono) and with
  Kontakt. It checks alignment, solo, that the instrument is processed once per block, and save and reopen. It
  also decides whether the project schema must change and what an older Clef does with such a project.
- Playback, persistence and freeze changes need the high-reasoning review `AGENTS.md` asks for.

## Out of scope

MIDI tracks that play another track's instrument (D151), surround channels, sending an output to an existing track,
creating channels automatically when an instrument loads.

## Acceptance

1. Automatic: every behaviour above, including undo and redo, save and reopen; output channels null against the same
   outputs measured directly; no output heard twice; stems sum to the mix; a frozen group equals the live one within
   −90 dBFS and unloads the instrument; commands and availability; projects without output channels are unchanged.
2. Snapshots of the real components match the approved mockup in the three themes.
3. In the app, by the composer: a Kontakt instrument with microphones on separate outputs is mixed, automated, frozen,
   exported as stems, saved and reopened.
