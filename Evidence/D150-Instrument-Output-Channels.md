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

## Probe (2026-12-25)

- Kontakt 7 declares 59 outputs (64 channels), about 20 µs per silent block with all of them; Falcon 17 stereo outputs, about 12 µs.
- The instrument is processed once per block whatever the number of channels.
- Schema stays 3.

## Implementation notes (2026-12-25)

- Stems and freezes of ordinary tracks now build their sidechain and send sources through the same helper as output channels
  (`addInstruments`, `placeSources`), because a channel's stem was silent without its instrument.
- An assertion (`tracktion_Plugin.cpp:527`) in the audio test came from the test: a reopened project has its own live graph at another block
  size. The test frees that graph before rendering.
- The window test prints one assertion (`juce_Component.cpp`, `grabKeyboardFocus`). By reading, it comes from `MainComponent::showView`, older
  than D150, which gives the arrangement the focus while the test's window is not on screen. Not confirmed with a debugger.
- Compared with the mockup by eye in the three themes from `ProjectSessionTests --instrument-outputs-ui <folder>`. Corrected: Rack Out cut
  "Audio (Strings)", the header shortened "Ambient" beside "No output 5", the list cut its eighth row.

## Checks (2026-12-25)

- `ctest --test-dir build-tracktion-matched -LE needs- -j 6`: 116 of 116 passed in 140 s, `InstrumentOutputs` (sound: null, solo, mute, freeze,
  stems, persistence) and `InstrumentOutputsUI` (window) new among them. `-L needs-melodyne`: 5 of 5. `PlaylistTiming` alone: passed.
  Not run: `LoadTemplate`, `StemsWeights` and `TranscriptionWeights`.
- The registered-action count is 648.
- Tested with a synthetic instrument; the real Kontakt was only probed for its outputs. Its use in the app is the composer's check.
