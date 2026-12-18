# E09 — Probe video sync, timecode and frame rates

Extends [D04](D04-Transport.md), [D38](D38-Latency-Compensation.md) and [D90](D90-Locators.md).

## Scope and behaviour

Deferred until the composer starts picture work. Confirm required media, frame rates, timecode origins and tolerances first. Keep audio as the clock. Prototype picture presentation relative to the audible timeline with PDC and device latency. Use rational rates, distinguish drop-frame numbering from playback speed and handle offset, seek, loop, stop and tempo changes.

Use generated test media with known flash and click positions. Keep decode and presentation off the audio callback. The probe must leave the shipping app and document schema unchanged.

## Acceptance

Measure start offset, steady drift, late frames and resync after seeks at agreed integer and fractional rates. Verify frame/timecode round trips including drop-frame boundaries. Document measured limits and a go/no-go decision for D118.
