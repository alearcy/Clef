# F13 — Evidence

[Specification](../Specs/F13-DSP-Control-Ownership.md)

## 2026-12-18 — reproduction on 138cc85

`Tests/DspControlTests.cpp` run against the original stage headers (build-ci-debug, Debug):

- `FAIL: Trim undo is heard`: after an undo the property returns to 0 dB but the ramp target stays at +6 dB, so the old gain keeps playing until the next initialise or reset. The same happens to Master Mono (its setter set the target; undo bypassed it). Every ramp-length, coherence and unity check passed.
- ThreadSanitizer build (concurrent part only): 10 data-race reports, all on `juce::SmoothedValue` — `setTargetValue` / `setCurrentAndTargetValue` from the message thread against `getNextValue`, `isSmoothing`, `getCurrentValue` on the processing thread.

## 2026-12-18 — implementation

`ControlRamp` owned by the processing thread; Trim and Mono publish their target from the property listener; Width and Mute follow their parameter per block; `reset()` requests a jump.

- `ctest --test-dir build-ci-debug -R '^DspControl$'`: pass. Three direct runs: pass, about one million concurrent blocks and 654 message-thread edits each, no JUCE assertion, no leak.
- ThreadSanitizer, two runs: pass, 0 reports (about 27,000 blocks and 618 edits each under TSan):

  ```
  cmake -S . -B build-tsan -DCMAKE_BUILD_TYPE=Debug \
    -DJUCE_SOURCE_DIR=$PWD/.dependencies/tracktion_engine/modules/juce \
    -DTRACKTION_ENGINE_SOURCE_DIR=$PWD/.dependencies/tracktion_engine -DARA_SDK_DIR=$PWD/.dependencies/ARA_SDK \
    "-DCMAKE_CXX_FLAGS=-fsanitize=thread -fno-omit-frame-pointer" "-DCMAKE_C_FLAGS=-fsanitize=thread" \
    "-DCMAKE_OBJCXX_FLAGS=-fsanitize=thread" "-DCMAKE_EXE_LINKER_FLAGS=-fsanitize=thread"
  cmake --build build-tsan --target DspControlTests --parallel 4
  TSAN_OPTIONS=halt_on_error=0 build-tsan/DspControlTests_artefacts/Debug/DspControlTests
  ```

- `ctest --test-dir build-ci-debug --output-on-failure -LE "needs-"`: 84/84 passed.

Framework diagnostics, reviewed separately: with a width automation curve present, undoing a width change made through `ParameterAction` triggers JUCE's "Don't call perform() recursively" assertion — `ParameterAction::undo` calls `setParameter`, and Tracktion writes the attached value through the undo manager. Pre-existing and independent of smoothing; the stress test changes an automated width through `setWidth` instead.

Pending: click check on the Mac, CI.
