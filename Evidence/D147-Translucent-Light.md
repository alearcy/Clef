# D147 — Evidence

Spec: [D147](../Specs/D147-Translucent-Light.md)

## 2026-12-25 — Request, mockup and approval

- The composer asked for translucent animations on the progress bar and the update chip, so that background work and an
  available update are noticed.
- First mockup: the light crossed only the filled part of the bar. The composer's comment asked for the whole strip, and
  then agreed to the same light, without a bar, while the model is prepared. Approved: "Approvo, portalo in Clef".

## 2026-12-25 — Implementation and automated checks

- `build-style-kit`: `ComposerStyle` passed (clock, rest, stop, motion off, painting).
- `build-release`: ProjectSession, ProjectTabs, InterfaceScale, PlayheadMotion, Stems, Transcription, ReleaseUpdate, RenderUI,
  GlueUI, FreezeUI, AudioEditingUI and AudioQuantiseUI passed.
- Snapshots of the real strip and of the status row in Dark, Light and Grey, with the light half way, compared with the
  mockup: they match.
- `--stems` run by hand without `CLEF_DEMUCS_MODELS` fails at "one audio job at a time", because the job ends at once
  without its model; through `ctest`, which sets it, the test passes.
- Temporary on-screen check (not kept): the pill alone in a real window for 4 s. The display's vertical blank moves the light,
  it rests between two crossings, and a frame costs 0.24 ms.

## 2026-12-25 — Acceptance

- The composer, after the request to check the strip and the pill in the app: "Confermo, funziona: chiudi D147".
- Not checked by hand: Reduce Motion switched on in System Settings. The kit's clock shows no light when it is on.
