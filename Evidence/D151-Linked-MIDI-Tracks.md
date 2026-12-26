# D151 — Linked MIDI tracks: evidence

[Specification](../Specs/D151-Linked-MIDI-Tracks.md).

## Interview (2026-12-26)

- Linking: from the MIDI track's slot and from the instrument track. The latter asks how many tracks to create.
- Channel: proposed (first free), changeable. Two tracks may share one.
- Place: anywhere, in any folder.
- Audio: "le tracce midi non dovrebbero preoccuparsi di questo, sono solo midi". This replaces the D150 interview's answer (output
  returning on the MIDI track) and, in this interview, "every track has its own output". Confirmed: "Si solo MIDI quando la traccia non ha un suo
  virtual instrument caricato ma suona quello di un'altra traccia".
- Mixer: linked tracks do not appear (chosen over a MIDI strip with CC7 and CC10).
- Mute on the instrument track silences the linked tracks too. Solo on a linked track plays only its notes.
- Freeze: everything together. Deleting the instrument: linked tracks stay, silent, with a warning.
- Linking a track in use: its instrument is removed; effects, sends and automation wait and return.
- Articulations: `CHn` keeps its channel.

Not asked, proposed in the specification: no audio parts on linked tracks (item 9), no stem of their own (item 16),
Bounce in Place refused (item 17), a pitch shared by two tracks (item 6), recovery with a newly loaded instrument (item 13).

## Code reading (2026-12-26)

Read only; nothing was built or run. Articulation Split and the other MIDI nodes live in the instrument rack, one Split per track. In
`tracktion_EditNodeBuilder.cpp` tracks routed to a track are summed before its plugin chain, where Clef inserts Play via, transposition and chase.

## Approvals

- Specification: 2026-12-26 ("Approvo la spec"), including the points not asked in the interview.
- Mockup, five boards: 2026-12-26 ("Approvo il mockup"), including the instrument track's strip beside the linked one, "Strings muted" with
  the M unlit, and no level meter. Checked with a local render; the page online was not seen here.

## Implementation (2026-12-26)

- The offline probe with a synthetic instrument decided the design now in the specification: a link node and a bus to the instrument, no
  automatic rack, schema 3.
- Found on the way, older than D151: a rack node removed with its cables still in place made undo restore them in another order, and the steps
  before it then undid the wrong items. Nodes now lose their cables first (`deleteNode`).
- Review of the graph nodes, the build-local Tracktion changes and the session changes, by reading. Corrected: the length of a frozen group was
  found by recursion, which a malformed file could make endless; a linked track was offered as a sidechain source although it has no sound.
- Compared with the mockup by eye from `ProjectSessionTests --linked-tracks-ui <folder>`: every board in the dark theme, some of them in light;
  the snapshots of all three themes are made by the test. Corrected: Rack In still had audio and sidechain pins, the number in the dialog was off
  centre, the **Open** button had no background, the bounce call-out was too tall.
- The window test prints assertions (`juce_Component.cpp`, `juce_LookAndFeel.cpp`); they were not investigated here.

## Checks (2026-12-26)

- `ctest --test-dir build-tracktion-matched -LE needs- -j 6` without `PartGainLifetime`: 117 of 117 in 129 s, `LinkedTracks` (model and sound)
  and `LinkedTracksUI` (window) new among them. `PartGainLifetime` and `PlaylistTiming` alone: passed. `-L needs-melodyne`: 5 of 5.
  Not run: `LoadTemplate`, `StemsWeights`, `TranscriptionWeights`.
- The registered-action count is 652. The optimised app (`build-release`) builds; it was not launched.
- Tested only with a synthetic instrument. Not tried: Kontakt, a hardware controller, listening. These are the composer's check.

## Accepted (2026-12-26)

- The remaining boards in the light and grey themes were looked at from the snapshots already made: same layout as in dark, nothing to correct.
- The composer tried the optimised app and closed the task: "Funziona, chiudi D151, tutto le prove fatte".
