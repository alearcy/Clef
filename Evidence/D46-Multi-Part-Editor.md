# D46 — Several MIDI parts in one editor, with per-part visibility · evidence

[Specification](../Specs/D46-Multi-Part-Editor.md)

## Evidence (2026-10-30)

- Build: all `build-tracktion-matched` targets built.
- Automatic: `ctest --test-dir build-tracktion-matched` **5/5 passed**; `ctest --test-dir build-style-kit`
  **1/1 passed**. `Tests/MultiPartChecks.h` (**D46 multi-part editor PASS**): selection order and
  active part, editor frame and span, new notes into the active part, cross-part edit with per-part
  growth and one undo, left growth of a non-active part, cross-part delete, ghost/hidden rules and
  active hand-off, visibility outside history, group move with refusals, save/reopen of selection,
  active part and visibility, active-part deletion hand-off; arrangement Cmd-click, Shift range,
  group drag and undo, click-collapse, marquee, Select all parts of track, group delete; editor
  column show/hide, the six editor commands, note click activating its part. Existing checks updated
  for the registry count and the Edit > Parts submenu.
- GUI: the Debug app launched (process up, macOS microphone prompt); window and gestures not
  inspected. Composer GUI acceptance, listening and hardware: not tested.
- GUI (composer, 2026-10-30): "perfetto funziona" — accepted.

## Track highlight and going to a part — 2027-01-01

- Composer: with two tracks selected only the clicked part's track was highlighted at the left; wanted all of them
  highlighted always, and the view to move onto a part clicked in the list.
- `Tests/MultiPartChecks.h` `trackSelection` (CTest `ProjectSession`): highlight kept while choosing parts, a part 400 beats
  away, with a low note out of view, comes into view at the same zoom, one clicked track opens its parts alone. The same
  function covers the D11 range (FX track among the music in the model) and Shift+arrows. No check by hand yet.
- Composer, same day, in the app: "funziona" for the four changes of the branch (playback D26/D67, track range and
  Shift+arrows D11, editor highlight). Asked that the clicked part also fills the width; the test now checks that
  instead of an unchanged zoom.
- 2027-01-02, composer in the app, on the part filling the width: "Va bene".
