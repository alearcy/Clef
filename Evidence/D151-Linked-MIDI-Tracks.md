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
