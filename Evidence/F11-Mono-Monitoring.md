# F11 — Master fold reproduction

[Specification](../Specs/F11-Mono-Monitoring.md)

On 6b307a8 (2026-12-17), a hard-left 440 Hz signal rendered to stereo float WAV at 48 kHz with peak amplitudes 0.400/0.000 when MONO was off and 0.200/0.200 when it was on. Independent channel reads confirmed the fold.

## Local implementation, 2026-12-18

- MasterMonoPlugin::applyToBuffer returns at once in a render context, so the fold and its ramp stay with live playback. The document, switch, history and Monitor FX are untouched. Ownership of the ramp target between threads stays with F13.
- checkMonoStaysOutOfDeliveries in Tests/RenderPlaybackChecks.h renders a hard-left, a decorrelated and an opposite-polarity second, offline and real time, with MONO off and on. It failed before the fix and passes after it (null below -90 dB, same channel count and length, MONO unchanged).
- `rtk proxy ctest --test-dir build-release -R '^(RenderPlayback|Transport|FreezePlayback|BouncePlayback|GluePlayback|RenderUI|ProjectSession)$' -j1` passed 7/7 with macOS services. ProjectSession keeps the live fold, meter order and reopen checks.
- Cancellation and errors need no new path: a render never changes MONO.
- Listening on the device with Monitor FX on and off was not done. CI and merge remain open.

Listening (2026-12-20, composer, release build of main e12d57a on the Mac): MONO folds live and the exported file stays stereo. Pass. CI green and merged with PR #51's base work.
