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

## Composer's check, first round (2026-12-25)

- Kontakt 7 set to 16 mono outputs and 4 aux; the list showed one stereo output, four aux and 54 "KT Unassigned". Cause: JUCE reads a
  VST3's outputs once, at creation. Kontakt renames them at once and rearranges them (59 to 60) when it is next activated, without
  asking the host to read them again. The audio was also passed with the old widths.
- Corrected with a build-local copy of one JUCE header (`cmake/JucePluginOutputs.cmake`, JUCE itself untouched), two anchors in
  `tracktion_ExternalPlugin.cpp` and `Source/OutputLayout.h`. New test with a synthetic instrument that changes its outputs in the same way.
- Tried offline with the real Kontakt 7 and the state of the composer's drum track, read from a recovery copy: 16 mono outputs and 4 stereo
  aux listed, channels on "Out 2" and "Aux 1" kept after save and reopen, document not modified by opening. Sound was checked on "Out 1"
  only, because the kit plays everything there.
- Reviewed after that trial and corrected: the outputs are not read again while a render is using the plugin, and a cable brought back by
  undo after the outputs changed moves to the output with its number (each cable of a channel records the outputs it was made for). Both
  the trial with Kontakt and the listening check are still to be repeated by the composer in the app.
- `ctest -LE needs- -j 6`: 115 of 116 in 135 s. `PartGainLifetime` failed: load-sensitive test of the part gain stage, seen before
  (D72, D141), untouched here. Its message in that run was not kept; repeated under load it failed 1 time in 36 with "Retired curves
  stay bounded", and passed 6 of 6 through `ctest`. `-L needs-melodyne`: 5 of 5. `PlaylistTiming`: passed.
  Not run: `LoadTemplate`, `StemsWeights`, `TranscriptionWeights`.

## Composer's check, second round (2026-12-25)

- In the app the 16-output set-up was changed to 8 mono and 4 aux, and the list and channels followed. The rack node still showed a pin for
  each "KT Unassigned" output: "devo poter vedere solo le uscite stabilite". Those pins are now hidden, in the rack's description of its nodes.
- The automatic rack itself is accepted ("mi sta bene che sia un instrument rack").
- `ctest -LE needs- -j 6` without `PartGainLifetime`: 115 of 115; `PartGainLifetime` and `PlaylistTiming` alone: passed; `-L needs-melodyne`: 5 of 5.

## Composer's check, third round (2026-12-26)

- "se provo a rimuovere dallo slot l'instrument rack non succede niente": with channels present the command emptied the rack and kept it, as
  item 10 then said, so the slot looked unchanged. Asked, the composer chose that the rack takes its channels with it, one undo step, no
  confirmation. The rest: "mi sembra ok".
- `ctest -LE needs- -j 6` without `PartGainLifetime`: 115 of 115; `PartGainLifetime` and `PlaylistTiming` alone: passed; `-L needs-melodyne`: 5 of 5.

## Accepted (2026-12-26)

- The composer closed the task after the third round: "Sì, chiudi D150".

## Mono main output in a new rack (2026-12-29)

- Found in the composer's project (0.1.7, Kontakt 7 with 8 mono outputs): `KT Out 1 (Mono)` was cabled to the left of Rack Out only.
  `addToInstrumentRack` cabled plugin channels 1 and 2 to left and right, so the output after a mono main one took the right side, and
  left it silent once it had its own channel. It now cables the main output alone, a mono one to both sides.
- Test added to `checkChangedOutputs`: a rack made while the main output is mono. Before the fix it heard 126/27, now 126/127.
- Racks already saved keep their cables: the missing one is added by hand in the rack.
- The same project has six rack output pairs (Out 2 to 7) cabled with no channel reading them. They are silent. Cause not found: about 2,000
  random operations on the synthetic instrument (outputs, delete, undo, redo, replace, disable, freeze, folder, preset, reopen) left none.
  Import, templates and the real Kontakt were not tried.
- Kontakt numbers its outputs by the order of its mixer: with 8 mono, one stereo and 4 aux, the stereo channel must be on 9|10. On 17|18 it
  plays from the output named `KT Aux 4` (measured offline with the project's state).
- `ctest -LE needs- -j 6` without `PartGainLifetime` and `PlaylistTiming`: one failure, `InterfaceScale` (three texts below 11 in
  `VisibilityPanel.cpp`, from D153, not touched here). `PartGainLifetime` and `PlaylistTiming` alone: passed. `-L needs-melodyne`: not run.
- Composer's check in the app (build of `50fa7ad`), 2026-12-29: a mono main output is centred in a new rack ("Sì, funziona").
