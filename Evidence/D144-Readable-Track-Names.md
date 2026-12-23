# D144 — history and evidence

Specification: [D144](../Specs/D144-Readable-Track-Names.md).

## 2026-12-23 — interview

From the 2026-12-23 audit. The composer chose, among the options shown: abbreviate the words (not an ellipsis in the
middle, not hiding the part shared with other tracks); up to two lines in the mixer; no hand-written short name; track
headers and mixer only.

The example shown in the interview was "Viol. I Leg.". Cutting letters alone makes "Violins" and "Violas" the same word, so the
proposal uses the usual "Vln." and "Vla." for the names that collide. To be approved with the mockup.

Approved by the composer the same day ("Approvo, procedi"), with `Vln.` and `Vla.`.

## 2026-12-23 — implementation

- The mockup drew the freeze and power columns, which the headers no longer have: the real room at 320 px is about 110 px,
  so most of the sample names fit there whole. The rule matters in narrower columns, nested rows and longer names. The spec says so now.
- Two lines first broke "Violins / I Legato"; a number or numeral now stays with the word before it, as in the mockup.
- Kit: `ComposerStyleTests` PASS (ten orchestral names all different at 72 px; numbers kept; odd names never exceed 10 to 120 px).
- `ProjectSessionTests --track-kinds` PASS: tooltips at 600 and 270 px, the 36 px box with two lines, full-name rename, search wash.
  Its real-component snapshots at 270 and 320 px and of the mixer were compared with the mockup: same names and layout.
- Debug suite (`build-tracktion-matched`, `ctest -j4`): 113 of 114 PASS. `PartGainLifetime` failed beside the other tests, as recorded in D141,
  and passed 5 of 5 alone; it links none of the changed files. Not run: `LoadTemplate` (real plugins, up to an hour), `PlaylistTiming`
  (real time; playback is untouched).
- Not checked: the Release build.
- Composer, 2026-12-23, asked whether the tracks of their template are told apart at a glance: "Sì, chiudi D144".
