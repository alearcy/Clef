# D130 — history

2026-12-14 (Apple M4 Pro, Command Line Tools, CMake 4.2.3, Ninja 1.13.2, Apple clang 21):

- `sh cmake/fetch-dependencies.sh`: both new checkouts at their pins.
- Standalone build of `.dependencies/muscriptor.cpp/cpp` (Release, `FETCHCONTENT_SOURCE_DIR_GGML`, `FETCHCONTENT_FULLY_DISCONNECTED=ON`, tests off, `MUSCRIPTOR_METAL_PRECOMPILED=OFF`): library and `muscriptor_bench` built; one deprecation-style availability warning in `ggml-metal-device.m`.
- `muscriptor_bench --list-devices`: Metal (Apple M4 Pro) and CPU; enumeration 13.4 s with run-time shader compilation.
- No transcription run: no weights downloaded.
