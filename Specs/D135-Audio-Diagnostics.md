# D135 — Expose audio deadline and dropout diagnostics

Extends [E08](E08-Load-Test.md), [D07](D07-Audio-Output.md) and [D96](D96-Settings-Window.md).

Status: spec and [mockup](https://claude.ai/artifact/SGhxzWUpNeTt6FbXwpcRNe) (sources in `UI/Mockups/D135/`) approved by Arcy 2026-12-18; implemented. [Evidence](../Evidence/D135-Audio-Diagnostics.md).

## Purpose

When playback crackles, the composer should know at a glance whether it happened, whether the interface or Clef is at fault, and which track or plugin was heaviest at that moment, so they can freeze it, raise the buffer or move on.

## User decisions (interview 2026-12-18)

- An indicator is always visible; its details open on click.
- The details name the track or plugin that weighed most when a dropout happened.
- Counters reset by themselves when the device, rate or buffer changes, and with a Reset button.
- A short summary per session is kept on disk, written outside the audio thread, to compare templates.

## Indicator

- The [Performance readout](../UI/Library/components/performance-readout.md) (CPU / Disk) in the transport bar is the indicator: CPU becomes the engine load (percentage of the block budget used, smoothed), Disk is Tracktion's file-reading time per block over the budget; once anything has gone wrong since the last reset, a warning glyph and the count of driver dropouts plus engine overruns follow it in the `danger` colour.
- It is right-aligned before the view buttons and keeps its place: the device format and the time counter yield before it; only the narrowest windows hide it (Show Audio Diagnostics then hangs the details from the transport's right end).
- Its tooltip gives rate, buffer and budget ("48 kHz · 256 samples · budget 5.33 ms") and the live binding of Show Audio Diagnostics.
- Clicking it opens the details in a [call-out](../UI/Library/components/callout.md) under the readout.

## Details popover

- **Device**: interface name, rate, buffer, budget per block in ms.
- **Dropouts reported by the driver**: the interface's xrun count since the reset, or "Not reported by this driver" when CoreAudio gives none (never a zero that means unknown).
- **Engine overruns**: blocks in which Clef's processing took longer than the budget, and blocks Tracktion silenced because its load passed its muting limit (heard as a gap; never during an audio take, D106), measured by Clef, counted since the reset, with the median, 99th percentile and worst processing time of recent blocks in ms.
- **Heaviest when it happened**: for the latest overruns or dropouts (up to five, newest first), the time, the kind (driver, engine), the time of its block and the three plugins that took longest in that block, as "Plugin on Track — x.x ms": a plugin in a rack is on the rack's track, one of Monitor FX is "on Monitor FX". Plugins under 0.05 ms are not named; with none, "No plugin took noticeable time", so the cause is elsewhere.
  - An engine overrun shows the longest block over budget since the previous update. A silenced block runs no plugin, so the slowest block before it is named.
  - A driver dropout has no block of its own: it shows the slowest block of the last two updates (about 0.2 s), as "driver dropout (slowest block x.x ms)". A time well within the budget points away from Clef's processing.
- **Reset** button; the date and time of the last reset.

## Reset and lifecycle

- A new device, rate or buffer starts a new diagnostic session: counters and the list return to zero and the previous session's summary is written.
- Reset Audio Diagnostics does the same by hand.
- Nothing counts while Clef starts or a project opens, and for one second after: the plugins load and the graph starts, so
  a late or silenced block then says nothing about the music. The session's time starts after it.
- Closing the project or quitting writes the current session's summary.

## Summary on disk

- One line per session appended to `~/Library/Application Support/ComposerDAW/AudioDiagnostics.log` (plain text, newest last): start and end time, project name, device, rate, buffer, blocks processed, driver dropouts (or "not reported"), engine overruns, median/p99/worst block time, and the most frequent heaviest plugin. Kept to the last 500 sessions.
- Written on a background thread; nothing is written when there was no playback in the session.

## Commands

Through the shared registry, in Actions/keyboard shortcuts and Commands search, each user-assignable (D17): **Show Audio Diagnostics** (opens the popover, or closes it when open; default ⌥⌘D, as in the mockup) and **Reset Audio Diagnostics** (no default key). Menus and tooltips show the live bindings.

## Engine and safety

- The audio callback does only bounded, lock-free, allocation-free work: it timestamps the block, compares its duration with the budget, and pushes its end time, duration and three slowest plugins into a fixed-size lock-free ring; counters are atomics. No logging, strings, locks or plugin lists in the callback.
- The driver's count: JUCE's `getXRunCount()` when it answers; on macOS the pinned JUCE answers -1 (its Core Audio processor never marks itself running), so Clef listens to the HAL's processor-overload notification (`kAudioDeviceProcessorOverload`) on JUCE's private aggregate device for this process, or on the output device. Listeners and counters live for the process, one per device watched; the notification thread only increments an atomic. A counter that restarts never lowers the count.
- A message-thread timer (about 10 Hz) drains the ring, updates the statistics, polls the driver's count, and, when a new overrun or dropout appears, names the plugins recorded with its block. The popover says in one line that the times are that block's and that plugins of different tracks run at the same time.
- Each live plugin (Tracktion's plugin node, and each Monitor FX stage) is timed in every block: two clock reads and a lock-free update of the block's three slowest, shared by the audio threads. Offline renders are not timed. The callback records only the plugin's address, which the message thread compares with the live plugins and never follows; a plugin removed since is not named. Tracktion's own measurement is a smoothed average, which hides one slow block, so it is not used. The cost of both timers is measured and recorded.
- A device change is observed on the message thread; the ring is reset there, never while the callback writes.

## Acceptance

- Injected timing samples (known durations around the budget), an unknown driver count, counter resets and device changes produce the right counts, units, statistics, reset times and summaries.
- On a simulated device, one block made late by one plugin (on a track, in a rack, in Monitor FX) names that plugin with its time in that block.
- The timers' cost in the callback is measured and recorded in evidence.
- On the physical device (EVO 16), forcing overruns (a very small buffer under load) shows engine overruns and, where the driver reports them, dropouts, naming the loaded plugin.
- The indicator and popover match the approved mockup in a real-component snapshot.

## Paths

- Block and plugin timers: `Source/AudioDiagnosticsProbe.h`, inserted into Tracktion's `DeviceManager::audioDeviceIOCallbackInternal` and `PluginNode::process` by `cmake/TracktionMidiSafety.cmake` (generated `ComposerDeviceManager.cpp`, `ComposerPluginNode.cpp`), and used by `Source/MonitorFx.cpp`.
- Statistics, sessions, summary log, driver count, plugin attribution: `Source/AudioDiagnostics.{h,cpp}`, owned by `EngineHost`.
- Readout: kit `PerformanceReadout`; call-out: `Source/AudioDiagnosticsView.h`; wiring and commands: `MainComponent`, `MainCommands.cpp`.
- Checks: `ProjectSessionTests --audio-diagnostics` (ctest AudioDiagnostics), `--audio-diagnostics-ui [snapshot folder]` (ctest AudioDiagnosticsUI), `--audio-diagnostics-device [buffer] [instrument µs per 256 samples]` on the default device (not registered in ctest, like the other hardware modes; 77 = no device).

## Audio worker priority

- In live playback every Tracktion worker thread that processes plugins runs at macOS real-time priority, with the
  current block length as its deadline, so other busy programs do not hold a block past its budget. The thread that
  creates the workers (the message thread) keeps its ordinary priority.
- Those workers belong to a workgroup of Clef's own, one per open project, whose deadline is the first quarter of each block
  (`Source/WorkerInterval.h`). macOS sets the cores' speed on that deadline: with the device's, which is the whole block, a
  light project leaves the cores slow and a sampler starting a note can miss a small block. Their number is what the
  device's workgroup can run in parallel, less one for the device's own thread; they restart whenever the device does
  (another device, rate or buffer). On a device without a workgroup they join none: real-time, one per core less one.
- Offline renders keep ordinary workers: a render runs without pause and must not hold the cores at real-time priority.
- macOS runs real-time workers on the performance cores only. A project close to the limit of the whole machine has less
  peak room than before on an idle computer, in exchange for steady blocks on a busy one.
- Implemented as a build-time patch of Tracktion's thread pool and playback context (`cmake/TracktionMidiSafety.cmake`),
  checked by the `NodePlayerQueue` test. History and measurements: `Evidence/D135-Audio-Diagnostics.md`.
