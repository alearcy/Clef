# D155 — Note preview · evidence

[Specification](../Specs/D155-Note-Preview.md)

## Decisions — 2026-12-30

Interview: the switch sits above the keybed; off silences notes and keybed but not the chord lane; pitch drags and drawn notes
sound; a press on a selected note sounds the whole selection. The composer approved the mockup and the specification.

## Validation — 2026-12-30, Debug build

- `cmake --build build-tracktion-matched --parallel 4`; `ctest -j4 -LE needs-realtime`: 128 of 130 passed, `LoadTemplate` skipped
  (needs plugins), `ProjectSession` failed on the registered-action count (668, now 669). After updating it, `ProjectSession`,
  `Transport`, `MidiFunctionsSession` and `PlaylistTiming` (the `needs-realtime` test) passed.
- `Transport` plays real pointer events on the note area through hosted test instruments on two tracks: press, whole selection,
  pitch drag, Draw, Paint, Erase, cancel, the switch, Stop; document and history untouched.
- `MidiFunctionsSession`: the button, the command, the setting, and the button's place with the articulations hidden.
- Real-component snapshots `note-preview-on.png` and `note-preview-off.png` match the mockup. The hidden-articulations state was
  checked by geometry only, without a snapshot.
- `build-release`: ClefApp built.

Found on the way: a keybed press after changing track played the track of the previous press; it now plays the selected one.

Not verified: listening on a real instrument, and the gestures in the running app.
