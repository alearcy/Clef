# D118 — Add a synchronized video track and timecode workflow

Extends [E09](E09-Picture-Sync.md), [D04](D04-Transport.md) and [D17](D17-Commands-And-Keybindings.md).

## Scope and behaviour

Deferred feature following a successful E09 probe. Interview the composer on import, monitor layout, frame stepping, project offset, media relocation, supported rates and embedded audio. Obtain spec and UI approval before implementation. Confirm which timecode settings are shared with D116.

Reuse the proven clock mapping. Keep playback, seeking and looping synchronized through PDC and tempo changes. Preserve existing audio-only projects. Missing or unsupported video must leave musical work usable. Use the command registry and the UI library.

## Acceptance

Repeat E09 sync checks in the app, measure audio deadline impact, test save/reopen with moved and missing media, and verify shortcuts and the approved real-component layout. Obtain composer acceptance using a representative picture project.
