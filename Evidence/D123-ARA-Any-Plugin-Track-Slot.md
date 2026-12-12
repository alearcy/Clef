# D123 evidence: ARA with any plugin, on a part or on a whole track

Spec: [Specs/D123-ARA-Any-Plugin-Track-Slot.md](../Specs/D123-ARA-Any-Plugin-Track-Slot.md).

## History

- 2026-12-12: request ("Abbiamo ristretto ARA a solo melodyne, ma in realtà dovremmo essere più generici…").
  Interview: VocAlign and RePitch installed besides Melodyne; a dedicated ARA slot on the track, separate from the
  inserts; parts may have their own instance or plugin; track and part ARA together if feasible; VST3 only for now;
  tests with Synchro Arts and Melodyne. Defaults for the open points approved ("approvo"); mockup comments (centred
  "+", no plugin name in "Follow track ARA") answered and resolved; track-header ARA chip kept ("si va bene
  intestazione header traccia"); spec and mockup approved ("approvo spec e mockup").
- Finding: D87's per-part code was already plugin-generic (VST3 ARA factories); the limitation was verification and
  the missing track-level slot.

## Automated checks (2026-12-12, macOS, Debug, build-tracktion-matched)

- `TransportTests --track-ara` (ctest `TrackAra`, label `needs-melodyne`): PASS, exit 0, no assertion. The ARA plugin
  list read RePitch, VocAlign, Melodyne. Covers set / undo / redo in one step, import and split entering the slot,
  undo of the import, a part keeping its plugin when moved off and following again when moved back, Remove ARA
  excluding a part, Follow track ARA, changing the slot with an own-plugin part (VocAlign) left alone, save and
  reopen, Remove all and Render all with undo.
- `TransportTests --ara` (D87, Melodyne): PASS, exit 0.
- `ProjectSessionTests --track-ara-ui` (ctest `TrackAraUI`, runs in CI): PASS. Commands registered, unbound,
  unavailable without a plugin; empty and missing-plugin slot in channel strip and mixer; header chip; snapshots.
- `ProjectSessionTests --track-ara-ui-melodyne` (`needs-melodyne`): PASS. Set Track ARA Plugin offer in Commands
  search, loaded slot and chip, follower without badge, Follow Track ARA in the part menu and through the registry.
- Full suite without `needs-*` labels: PASS after updating the command count (581 → 585) and the Edit menu list.
  `AraUI` (D87) updated: Commands search now also lists "Set Track ARA Plugin: <name>" offers.
- Snapshot mode (`<renders>` argument) reports a leaked `PathStrokeType` at exit; the D87 `--ara-ui` run does too
  (pre-existing, not from D123).
- Snapshots compared with the approved mockup: tag, name and "+" placement match; the header chip is truncated to
  the route column width on a 1400-pixel window (as the other chips).

## Known plugin behaviour

- RePitch (2.x): after a part is edited in RePitch, one host audio reader it asked for through ARA is never
  destroyed by the plugin (Tracktion's `destroyAudioReader` is not called), so the engine reports leaked `NodeReader`
  / `Reader` objects and an `AudioFileCache` assertion at shutdown (Debug only). Reproduced with only one RePitch part
  and with ARA removed from it before closing; not with Melodyne or VocAlign. Not fixable without a Tracktion patch;
  the automated check uses VocAlign as the second plugin and checks that RePitch is offered. RePitch still works.

## Feedback round 1 (2026-12-12, composer, release build)

1. ARA editor must not replace the sequencer: own window, dockable in the lower panel like the Mixer. Docking
   was built, then dropped on the composer's word ("se non si può mettere un'icona separata... ARA si apre
   direttamente come finestra a parte e stop"): the editor is always the plugin's window. Spec "ARA editor window".
2. Adding an ARA plugin from the channel strip did nothing: the empty slot's click opened the editor of no part
   instead of the picker. Fixed; `TrackAraUI` now clicks the slot.
3. RePitch "keeps analysing" and shows no pitch. Reproduced headless with the real bass file of Audio.clefproject:
   RePitch holds 70 % of a core steadily for 5 minutes with one part, both through the track slot and through D87's
   Edit with (so not a D123 regression); Melodyne settles. A `sample` of the process shows the loop: the plugin
   notifies content changed, Tracktion's `ModelUpdateFunctions::notifyARAContentChanged` calls
   `ARAClipPlayer::contentHasChanged` on every clip, `internalUpdateContent` calls `PlaybackRegionWrapper::updateRange`
   (always, even when nothing changed), the plugin runs `UpdateAraDatabase` / `ExportVst3Region` again and notifies
   again. Fixed in `cmake/TracktionMidiSafety.cmake` (generated TU, the checkout stays untouched): `updateRange` runs
   only when the clip's position, offset, speed, loop, name or colour changed. Three bass parts with RePitch: CPU
   109 / 132 / 83 % in the first 15 s, then 10 % and under 30 % (before: 140 % for 5+ minutes).

## Feedback round 2 (2026-12-12, composer, release build with the RePitch patch)

RePitch works. 1. A part with its own RePitch under a track slot of RePitch showed the badge and the slot together:
setting the slot left parts already in that plugin "own". They now follow it (edits kept), as the spec says. 2. The ARA
window was fixed-size: the plugin window never set itself resizable; now it does when the editor says it can resize.

## Pending

- GUI and listening checks by the composer with Melodyne, VocAlign and RePitch (spec acceptance).
