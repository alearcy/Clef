# D133 evidence

## 2026-12-15 — interview

- Offset stored in the library per articulation (typed by hand, later measured by D134); applied inside Write Dynamics; hard step at the first note of the new articulation.

## 2026-12-15 — implementation

- Spec and mockup approved. The Level column already existed as a read-only summary; it is now a numeric field.
- A reference articulation refuses a non-empty value; clearing it is allowed so a refused edit can be undone.
- A part with CC7 that Write Dynamics did not write counts as hand-edited when the library has offsets (Replace / Cancel).
- `ctest -LE needs-`: 79/79 passed.

- Arcy's check: the CC7 lane drew a ramp from the part start to the first change (points are joined by lines). Fixed: a point with the old value 1/64 beat before each change. Also: the Split keeps an embedded library copy, so offsets reach it only after Library > Update (D128).

## 2026-12-16 — CC7 too low in Kontakt

- Arcy: after a real measure (CSS: staccato −24 dB, spiccato −9.4, marcato −13.3 against legato) CC7 sat near 0. The quietest-at-127 rule let one quiet articulation pull every other down 24 dB, and a 20·log curve under-read Kontakt's CC7. Now: reference at 100 and the MIDI 40·log volume curve.
