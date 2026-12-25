# D150 — Instrument output channels: evidence

[Specification](../Specs/D150-Instrument-Output-Channels.md).

## Interview (2026-12-25)

- Creating channels: chosen from a list of the plugin's outputs.
- Place: mixer beside the instrument, arrangement as collapsible rows under its track.
- Use: both one MIDI track with separate microphones or sections, and several MIDI tracks on one Kontakt.
- Mute and solo on the instrument act on every output; each output also has its own.
- Several MIDI tracks: the instrument's output returns on the MIDI track itself. Two specifications, outputs first (D151 next).
- Outputs without a channel stay silent (chosen over summing them into the main channel).
- Freeze: the whole instrument and its channels together (chosen over keeping the refusal).
- Replacing the instrument keeps the channels, matched by output number.
- Stems: one per channel. Mono outputs: as the plugin declares them. Rack: created automatically and visible.

Not asked, proposed in the specification: Bounce in Place refused (item 14), disable as a group (item 15), outputs
already cabled in the rack (item 3).

## Code reading (2026-12-25)

Read only; nothing was built or run, and Kontakt was not tried. Rack Out has one stereo input (`rackEnd`), an added
instrument gets only its main output cabled (`addToInstrumentRack`), and each rack is created with one instance.
Tracktion calls `enableAllBuses` on load and maps outputs per `RackInstance`.

## Approvals

- Specification: 2026-12-25 ("Approvo la spec"), including items 3, 14 and 15.
- Mockup, five boards: 2026-12-25 ("Approvo il mockup"). Checked with a local render; the page online was not seen here.
