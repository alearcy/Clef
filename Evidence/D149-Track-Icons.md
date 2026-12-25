# D149 — Evidence

- 2026-12-25: interview, then two rounds on the mockup. First set redrawn after the composer's comments: violin family without sound holes and with
  guitar-like bodies, the string section read as two swords, flutes too thick, the French horn's bell not conical, electric and bass guitar too
  alike. Second round approved except the flute's wavy line: "rimuovila e lascia solo il tubo" (removed).
- 2026-12-25, automatic: `ComposerStyleTests` PASS (225 icons, unique, inside their square, search and name table in both languages);
  `ctest --test-dir build-tracktion-matched -LE needs- -j 6`: 114 of 114 passed in 115 s, `TrackIcons` (new) among them. The nine `needs-*`
  tests were not run: plugins, model weights, Melodyne and real-time timing are not touched.
- The first full run failed in `ProjectSession`. Two older tests double-clicked the kind glyph and expected a rename: they now aim at
  the name. The picker they left open also stayed modal after its arrangement was destroyed, and Tracktion opens no plugin editor
  while a dialog is modal: the arrangement now closes it, with a check in `Tests/TrackIconChecks.h`. The registered-action count is 645.
- Snapshots: `ProjectSessionTests --track-icons <folder>` renders the real headers, mixer, channel strip, picker and settings in the
  three themes; compared by eye with the approved boards.
- 2026-12-25: composer's check in the optimised app (`build-release`): "Vanno bene".
