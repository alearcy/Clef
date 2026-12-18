# F14 — Evidence

[Specification](../Specs/F14-Monitor-FX-Publication.md)

## 2026-12-18 — reproduction on a1f1863

Trace: `MonitorFx::Processor::processBlock` held a `juce::SpinLock` for the whole block; `publish` and `refreshDevice` took it on the message thread for the pointer swap and, on a format change, while re-preparing. JUCE's `SpinLock::enter` spins, then calls `Thread::yield` in a loop, so whenever the message thread held it (or was preempted holding it) the device callback waited. Snapshots were freed on the message thread, after the swap, so no disposal ran on the callback.

`Tests/MonitorFxPublicationTests.cpp` against the original `MonitorFx.cpp` (build-ci-debug, Debug): routing and channel identity checks passed; then, with the callback stalled inside a Monitor FX plugin, `removePlugin` did not return until the watchdog released the callback: `FAIL: the publisher never waits for a callback block (took 1.002 s)`. The two threads were mutually exclusive for the whole block, so the callback equally waited on the publisher.

## 2026-12-18 — implementation

Atomic snapshot pointer and block count; replaced snapshots retired and freed by `collect` once no block can read them; format change re-prepares only when nothing is retired.

- `MonitorFxPublicationTests`, three direct runs: pass, each about 450,000 callback blocks against about 16,000 random message-thread edits, no JUCE assertion, no leak.
- ThreadSanitizer, two runs: pass, 0 reports (about 3,000 blocks and 1,500 edits each under TSan), with the F13 configuration:

  ```
  cmake --build build-tsan --target MonitorFxPublicationTests --parallel 4
  TSAN_OPTIONS=halt_on_error=0 build-tsan/MonitorFxPublicationTests_artefacts/Debug/MonitorFxPublicationTests
  ```

- `ctest --test-dir build-ci-debug --output-on-failure -LE "needs-"`: 85/85 passed, including `MonitorFxPublication`, `Transport` (D60 checks) and `RenderPlayback`.

Pending: CI.

## 2026-12-18 — listening check

Composer, build-ci-debug Debug app on the Mac: real plugins in Monitor FX, bypass and reorder while playing. Opening Audio settings stops the transport (`ProjectSession::createAudioSettings` calls `stop()`), so the buffer change was made with playback stopped; a change while the device callback runs is covered only by `MonitorFxPublicationTests`. Result: "qualche piccolo click tra un bypass e l'altro e allo spostamento ma nulla di eclatante". The clicks are the instantaneous switch between routes (no crossfade on bypass or reorder, as in D60 since its start); no dropout, swapped channels or crash reported.

## 2026-12-18 — intermittent failures of MonitorFxPublicationTests

- Crash in `Node::release()` (JUCE assertions at `tracktion_LockFreeMultiThreadedNodePlayer.cpp:381`, `:474`, then `retainCount > 0`), about 1 run in 12 (build-ci-debug): a race in Tracktion's lock-free graph player, not in Monitor FX. A pool thread that checked `numNodesQueued` during the previous block dequeued a leaf while `resetProcessQueue` was still queuing; a downstream node was queued twice. Fixed through the generated graph TU (`cmake/TracktionMidiSafety.cmake`, commit 70c8de2); `NodePlayerQueueTests` fails 5 of 5 runs without it. Afterwards: 0 crashes in 170 runs (3 in 122 runs without the fix).
- Whole blocks silent on every channel while the transport played, about 5 runs in 40 under CPU load, with or without the fix. Two test assumptions, not routing errors:
  - Blocks run back to back, faster than real time, so a slow block read as CPU overload and `DeviceManager` muted the following ones (`cpuLimitBeforeMuting`, default 0.98). The rig now raises the limit.
  - Reopening the device frees the edit's graph and rebuilds it from an Edit timer (`DeviceManager::audioDeviceAboutToStart` → `Edit::restartPlayback`); the 5 ms pump did not always fire it. `Rig::format` now calls `Edit::dispatchPendingUpdatesSynchronously`.
- After both: 50 runs under load (`NodePlayerQueueTests` looping alongside), 0 failures.
