# F15 — Evidence

[Specification](../Specs/F15-Gain-Curve-Lifetime.md)

## 2026-12-18 — trace on de4a6ca

`PartGainPlugin::setCurve` swapped the atomic curve pointer and kept the replaced curve in a list it pruned by wall time: anything older than 2,000 ms was freed at the next `setCurve`. Nothing tied that to the reader. A block that lasted longer (a stalled plugin elsewhere in the graph, a preempted render thread, a debugger pause) and that loaded the curve before the swap would read freed memory once two more seconds of edits had passed. During continuous edits the list held every curve of the last two seconds.

Readers: `applyToBuffer` from the live graph or from a render graph; `Renderer`/`EditRenderer` hold `Edit::ScopedRenderStatus`, which frees the playback context before building the render graph, so one reader at a time. ARA renders a scratch Edit. No reproduction run on the old code: it has no hook to hold a block open, and a block longer than 2 s cannot be produced without one.

## 2026-12-18 — implementation

Block count plus a record of the curve the running block loaded (F14's handoff, extended to bound memory under a stalled reader). Retired curves freed by `collect` on the message thread.

First run of `PartGainLifetimeTests` failed the bound (625 retired): a stalled block that loaded no curve recorded null, read by `collect` as "not recorded yet". Fixed with a sentinel for "loaded nothing".

- `PartGainLifetimeTests` (build-ci-debug, Debug), three runs: pass, no JUCE assertion; 4,600 reader blocks and 90 stalls against 40,000 updates per run, at most 2 curves retired.
- ThreadSanitizer (build-tsan, F13 configuration): pass, 0 warnings, 8,482 blocks, 160 stalls.

  ```
  cmake --build build-tsan --target PartGainLifetimeTests --parallel 4
  TSAN_OPTIONS=halt_on_error=0 build-tsan/PartGainLifetimeTests_artefacts/Debug/PartGainLifetimeTests
  ```

- AddressSanitizer (new build-asan, the F13 configure line with `-fsanitize=address` in place of `thread`): pass, 0 errors, no JUCE leak report, 7,623 blocks, 146 stalls. LeakSanitizer is not available on this macOS toolchain; leaks are covered by JUCE's leak detector only.

  ```
  cmake --build build-asan --target PartGainLifetimeTests --parallel 4
  build-asan/PartGainLifetimeTests_artefacts/Debug/PartGainLifetimeTests
  ```

- `ctest --test-dir build-ci-debug --output-on-failure -LE "needs-"`: 86/86 passed, including `PartGainLifetime`, `GainCurvePlayback` and `RenderPlayback`.

Pending: CI.
