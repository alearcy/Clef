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
- Not checked: the project with its plugins loaded, by hand (acceptance 5).
- With Melodyne, RePitch and VocAlign loaded: 40.0 MB, whole save about 0.5 s, part of it the plugins producing their state.
  This run found the slow opening and the lost edits recorded in [D87](D87-ARA-Support.md), both older than this change.
