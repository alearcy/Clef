# D142 — history

## 2026-12-23 — why, and the choice

- `Examples/Audio.clefproject`: 114 MB `Project.xml`, 110 MB of it ARA state. The same Melodyne edits in 13 rendered parts
  (37.8 MB, 2.9 MB once); edits of 8 parts that left ARA (36.5 MB, only useful to undo); the ARA documents of Melodyne,
  RePitch and VocAlign (35.3 MB).
- First proposal: large values in separate files of the package. Composer: "se i 114MB attuali sono dovuti a dati salvati
  per errore e doppioni e quindi possiamo evitare di scrivere file fuori dal progetto, preferirei tenerli nel progetto, se
  invece reputi che questo non giova ai tempi di salvataggio o causerebbe altri problemi, portiamo pure fuori".
- Measured, release build, writing the document alone (median of 9):

| Document | Size | Write | Read |
| --- | --- | --- | --- |
| As it was | 114.1 MB | 347 ms | 165 ms |
| Without leftovers | 77.6 MB | 238 ms | 120 ms |
| Without leftovers and copies | 42.7 MB | 134 ms | 68 ms |
| Separate files | 4.5 MB | 22 ms (+47 ms of hashing when a state changed) | 19 ms |

- Chosen: everything in `Project.xml`. The remaining 0.1 s does not pay for files that can go missing.

## Checks

- `ProjectSessionTests --file-imports` (`Tests/DocumentStateChecks.h`): project, recovery copy and template keep every value,
  written once; schema 3 without repeated state; seven damaged documents refused with the open project untouched: PASS.
- `TransportTests --ara` with Melodyne: Remove ARA, save, undo brings the notes back; a rendered part returns to its
  plugin after reopening: PASS.
- Copy of `Audio.clefproject`, plugins not loaded: 834 parts; whole save 0.27 s instead of 0.51 s; 42.7 MB; compared
  outside the app, the 16 states still in use are identical to the original's and only the 8 leftovers are gone.
- With Melodyne, RePitch and VocAlign loaded: 40.0 MB, whole save about 0.5 s, part of it the plugins producing their state.
  This run found the slow opening and the lost edits recorded in [D87](D87-ARA-Support.md), both older than this change.
- By hand, composer, 2026-12-23, on "Audio prova D142" with the plugins loaded and the EVO 16 at 48 kHz: asked whether the
  Melodyne edits of Voce Giulia are back, "Sì, ci sono". Saved at 13:28:58 (40.0 MB) and closed.
- That saved file, reopened by a harness on a clone with the real plugins at 48 kHz: Melodyne 86/43/43/91/16 notes, no new
  analysis. Compared with the original: 837 parts, the 13 rendered parts' kept edits identical; the 8 leftovers removed
  were RePitch edits of parts already out of ARA.
- No part of the project is in RePitch any more, so RePitch cannot be checked there.
- Found: the project still stores RePitch's whole document (28.8 MB of the 40.0) though no part names RePitch.

## 2026-12-23 — documents of unused ARA plugins

- Composer, asked whether to drop from the save the data of ARA plugins no part uses any more: "Sì, toglili".
- `ProjectSessionTests --file-imports`: live and sleeping parts keep their plugin's document, an unused one goes, an unclear
  part keeps all: PASS. Release suite 112/112 (not run: `LoadTemplate`, `TranscriptionWeights`); the 10 ARA, import and
  recovery tests in Debug: PASS.
- A clone of "Audio prova D142" saved and reopened by a harness, real plugins, 48 kHz: 40.0 MB to 11.2 MB; only RePitch's
  document is gone; 837 parts, the 13 rendered parts' edits identical, Melodyne 86/43/43/91/16 notes, no new analysis.
- Found while comparing, not caused by this change (the same with the previous rule): the project saved by the composer lists
  the part taken into VocAlign ("Voce Giulia Raw"); opened and saved again by the harness, VocAlign's own data lists none.
  The same without a device, with a simulated one, after playing the part, and with VocAlign's editor created off screen.
  Cause: the harness worked on clones in another folder; reopened in its own place the project keeps the part. Fixed in
  [D124](D124-ARA-Source-At-Engine-Rate.md), "VocAlign loses its part when the project moves".
- By hand, composer, 2026-12-23, asked whether the VocAlign alignment and the Melodyne retouch are there after saving and
  reopening: "Ci sono entrambi". Saved at 14:49:42 (11.2 MB), reopened at 14:49:54. Acceptance 5 met.
