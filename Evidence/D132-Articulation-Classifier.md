# D132 — evidence

## 2026-12-15 — interview

- Open-source audio articulation models reviewed: VioTech (pizzicato, spiccato, legato), VioPTT (sustain, spiccato, pizzicato); solo violin, research grade, Python; not used.
- The composer: legato when notes overlap; no marcato for now; transcription writes velocity and notation dynamics, no CC1; velocity/CC are written once and edited by hand.
- Hairpin shape (mockup comment): a player's crescendo is roughly even in perceived loudness, with soft start and end; crescendos open late, diminuendos drop early. The composer approved the weighted S curves.

## 2026-12-15 — implementation

- Spec and mockup approved ("Approvo tutto"); hairpin shape approved in a mockup comment.
- Refined during implementation: both ends of an overlap are legato (the library plays the transition on the held-over note); a hairpin needs a following mark or moves one level.
- Fixed on the way: loading a library into an Articulation Split made two undo steps (the row count opened its own); it is one now.
- `ctest -LE needs-`: 79/79 passed (new test Classify).
