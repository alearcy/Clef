# D134 evidence

## 2026-12-15 — interview

- Started by the composer from the node; level only; shown first, then written to the node and (after asking) the library file.

## 2026-12-16 — implementation

- Spec and mockup approved. The test part is added to the track inside RenderWrites and taken back with the render's own writes, so the project, its undo history and its modified flag are as they were.
- Controllers that do not drive an articulation are held at mf (80) while it is measured.
- Test: two hosted tones (gain 1 and 0.5) behind the Split's first two rows measure 0 and -6 dB; an unconnected row is silent. `ctest -LE needs-`: 80/80.

## 2026-12-16 — short notes

- The 400 ms window averaged a staccato with the silence after it (−24 dB on CSS). The window is now 100 ms; measure again to replace the old values.

- Arcy: Kontakt's volume dropped to 0 as soon as Measure started, and the legato read as silent: the instrument kept the low CC7 written earlier. The test notes now send CC7 127 at each slot. Not covered by an automated test (the hosted test tone does not keep state across playback and render); checked by Arcy in the app.
