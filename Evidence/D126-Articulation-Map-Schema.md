# D126 evidence

- 2026-12-14: interview with Arcy; decisions are in the spec. Spec approved the same day.
- 2026-12-14: `ArticulationMapTests` built and run on Linux x86_64 with clang/g++ against JUCE 7ff644f (juce_core only), outside the project CMake because the full project needs macOS: output "Articulation map tests passed". The same target is registered in `CMakeLists.txt` as CTest `ArticulationMap` and has not yet been configured through the project's own CMake or run in CI.
- Open: CI run on the branch (`gh workflow run CI --ref <branch>`).
