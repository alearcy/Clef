# D135 — Expose audio deadline and dropout diagnostics

Extends [E08](E08-Load-Test.md), [D07](D07-Audio-Output.md) and [D96](D96-Settings-Window.md).

Status: interview done 2026-12-18; spec and [mockup](https://claude.ai/artifact/SGhxzWUpNeTt6FbXwpcRNe) (sources in `UI/Mockups/D135/`) awaiting Arcy's approval.

## Purpose

When playback crackles, the composer should know at a glance whether it happened, whether the interface or Clef is at fault, and which track or plugin was heaviest at that moment, so they can freeze it, raise the buffer or move on.

## User decisions (interview 2026-12-18)

- An indicator is always visible; its details open on click.
- The details name the track or plugin that weighed most when a dropout happened.
- Counters reset by themselves when the device, rate or buffer changes, and with a Reset button.
- A short summary per session is kept on disk, written outside the audio thread, to compare templates.

## Indicator

- The transport bar's existing [Performance readout](../UI/Library/components/performance-readout.md) (CPU / Disk) is the indicator: CPU becomes the engine load (percentage of the block budget used, smoothed); once anything has gone wrong since the last reset, a warning glyph and the count of driver dropouts plus engine overruns follow it in the `danger` colour. - Its tooltip gives rate, buffer and budget ("48 kHz · 256 · 5.33 ms") and the live binding of Show Audio Diagnostics.
- Clicking it opens the details in a [call-out](../UI/Library/components/callout.md) under the readout.

## Details popover

- **Device**: interface name, rate, buffer, budget per block in ms.
- **Dropouts reported by the driver**: the interface's xrun count since the reset, or "Not reported by this driver" when CoreAudio gives none (never a zero that means unknown).
- **Engine overruns**: blocks in which Clef's processing took longer than the budget, measured by Clef, counted since the reset, with the median, 99th percentile and worst processing time of recent blocks in ms.
- **Heaviest when it happened**: for the latest overruns or dropouts (up to five, newest first), the time, the kind (driver, engine) and the three plugins with the highest measured processing time at that moment, as "Plugin on Track — x.x ms". Plugins hosted out of process or without measurement are not named.
- **Reset** button; the date and time of the last reset.

## Reset and lifecycle

- A new device, rate or buffer starts a new diagnostic session: counters and the list return to zero and the previous session's summary is written.
- Reset Audio Diagnostics does the same by hand.
- Closing the project or quitting writes the current session's summary.

## Summary on disk

- One line per session appended to `~/Library/Application Support/ComposerDAW/AudioDiagnostics.log` (plain text, newest last): start and end time, project name, device, rate, buffer, blocks processed, driver dropouts (or "not reported"), engine overruns, median/p99/worst block time, and the most frequent heaviest plugin. Kept to the last 500 sessions.
- Written on a background thread; nothing is written when there was no playback in the session.

## Commands

Through the shared registry, in Actions/keyboard shortcuts and Commands search, each user-assignable (D17): **Show Audio Diagnostics** (opens the popover) and **Reset Audio Diagnostics**. Menus and tooltips show the live bindings.

## Engine and safety

- The audio callback does only bounded, lock-free, allocation-free work: it timestamps the block, compares its duration with the budget, and pushes `{ start time, duration }` into a fixed-size lock-free ring; counters are atomics. No logging, strings, locks or plugin lists in the callback.
- A message-thread timer (about 10 Hz) drains the ring, updates the statistics, polls the driver's xrun count, and, when a new overrun or dropout appears, snapshots the plugins' processing times (Tracktion's per-plugin measurement, `Plugin::getCpuUsage`) to name the heaviest. The attribution is the plugin load around that moment, not an exact per-block trace; the popover says so in one line.
- Per-plugin measurement is on while diagnostics are collected; its overhead with diagnostics off and on is measured and recorded.
- A device change is observed on the message thread; the ring is reset there, never while the callback writes.

## Acceptance

- Injected timing samples (known durations around the budget), an unknown driver count, counter resets and device changes produce the right counts, units, statistics, reset times and summaries.
- Instrumentation overhead with diagnostics off and on is measured and recorded in evidence.
- On the physical device (EVO 16), forcing overruns (a very small buffer under load) shows engine overruns and, where the driver reports them, dropouts, naming the loaded plugin.
- The indicator and popover match the approved mockup in a real-component snapshot.

## Open

- Approval of this spec and of the mockup before implementation.
