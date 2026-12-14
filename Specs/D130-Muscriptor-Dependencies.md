# D130 — muscriptor.cpp and ggml dependencies

Status: implemented; the pinned checkouts build on macOS. Awaiting CI. History: [Evidence/D130-Muscriptor-Dependencies.md](../Evidence/D130-Muscriptor-Dependencies.md).

Part of the Suno stems → articulated MIDI feature (D126–D134 in `TASKS.md`). It only makes the transcription engine available; D131 links and uses it. No app behaviour changes, no UI.

## Pins

In `cmake/fetch-dependencies.sh`, fetched into `.dependencies/`:

- [muscriptor.cpp](https://github.com/DamRsn/muscriptor.cpp) (MIT) `6edb16425d1d6b4c2a13f062659777066a2424c9`;
- [ggml](https://github.com/DamRsn/ggml) (MIT, the fork muscriptor.cpp names) `b01bbb837ebb3a211e133566324fa7631ee723de`. It must equal `MUSCRIPTOR_GGML_COMMIT` in `cpp/CMakeLists.txt`: change both together.

Model weights (CC BY-NC 4.0) are not fetched; D131 downloads them on demand.

## What D131 must handle

- Configure with `-DFETCHCONTENT_SOURCE_DIR_GGML=<.dependencies/ggml>`, so configuring fetches nothing.
- muscriptor.cpp needs C++23 on the targets that include it; Clef builds with C++20.
- It sets `CMAKE_OSX_DEPLOYMENT_TARGET` to 11.0 when the parent leaves it unset, and allows one architecture per build tree.
- Precompiled Metal shaders need Xcode's Metal toolchain, which a Command Line Tools install does not have. With `MUSCRIPTOR_METAL_PRECOMPILED=OFF` the shaders compile at the first device enumeration (13 s measured here), which must not run on the message thread and cannot be cancelled.
- Add muscriptor.cpp, ggml and pffft to the Licenses page when they are linked.

## Acceptance

- A clean fetch checks out both pins and fails on any other revision.
- The library builds and links from the two checkouts without network access.
- CI green on the merged commit.
