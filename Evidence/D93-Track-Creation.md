# D93 — Track creation: Tracks menu, Add Multiple Tracks, one-step sends and buses · evidence

[Specification](../Specs/D93-Track-Creation.md)

## Implementation (2026-11-02)

- `ProjectSession::addTracks(NewTracks)` is the one creation path; `addTrack/addFxTrack/addBusTrack` call it. One
  transaction covers channels, the new bus, routes and the folder. `insertRoutingChannel` gives FX **and bus**
  channels an Aux Return; `ensureBusReturns` adds one to older buses at open (import-time, no undo, not dirty).
  Folder-to-bus conversion uses the same path; its conflict check ignores the return and reports incoming sends.
- `routingWouldCycle` walks outputs and aux sends together; `setSend` (on creation) and `setTrackOutput` use it.
  `sendDestinations(source)` filters self and loop-closing targets for the Sends menu and the D25 inspector.
- `sendToNewChannel(sources, fx|bus)` and `routeToNewBus(sources)` are one undo step each. The bus name is the
  sources' common prefix with trailing digits trimmed, plus " Bus".
- `loadInstrument(description, tracks)` queues one instance per track through the existing async loader.
- Native `Tracks` menu (index 2); commands renamed to English labels; three new registry IDs appended, no
  default keys. Mixer `mouseDoubleClick` on empty bank space; the settings glyph and its popup are removed.
- Default names `Track N` (also MIDI import); bus cables in the mixer take the bus colour.

## Validation

- **Automated:** `rtk proxy ctest --test-dir build-tracktion-matched --output-on-failure` — 5/5 passed.
  `Tests/TrackCreationChecks.h` covers names, multi-create with colour/new bus/folder and one undo, count
  validation, FX numbering, one-step send to a new bus/FX (post-fader 0 dB, source stays selected, one undo),
  route-to-new-bus naming and undo, bus aux returns, send/output loop rejection, destination filtering, bus
  deletion listing an incoming send, save/reopen of a bus send, and an older bus gaining its return on open.
  `MixerChecks` covers the empty-bank double-click (and undo) and no creation from strips or the dock;
  `ChromeAndToolsChecks` the five-menu bar, Tracks rows with live keys and no "hybrid", and no settings glyph;
  `CommandChecks` 219 registered actions. Existing checks updated for English names and aux numbering.
- **Native GUI:** the Debug app was launched with `open -n` and its process verified. Menus, dialog, colour
  picker, Sends menu and double-clicks were not driven by hand.
- **Listening / hardware:** not performed; summing of sends into buses is unverified by ear.

## Follow-up 2026-11-02 — track context menu

The track context menu (sequencer headers and mixer strips) adds `Route to New Bus` / `Send to New FX Track`,
pluralised for a multi-selection, invoking the same registry commands with live keys. Automated:
`TrackRoutingChecks` reads both rows from the hybrid track menu; CTest 5/5 passed. Not driven by hand.

## Follow-up 2026-12-30 — plugin format in the instrument list

The composer reported that an instrument installed as both AU and VST3 appeared as two identical rows. Each row now
ends with its format. `CommandChecks` opens the dialog with one instrument in both formats; local CTest 122/122
(`needs-*` labels not run). Not driven by hand.
