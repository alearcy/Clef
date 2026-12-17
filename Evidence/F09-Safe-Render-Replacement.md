# F09 — Safe render replacement and format validation

[Specification](../Specs/F09-Safe-Render-Replacement.md)

## Reproduction on 6b307a8, 2026-12-17

A disposable 48 kHz stereo AIFF at 24 bits contained 1,008,054 bytes. The old model accepted 32-bit AIFF. The pinned JUCE AIFF writer rejected that bit depth after finish had already deleted the original. The file no longer existed. The same delete-first path served every format. JUCE's POSIX moveInternal can fall back to a copy after a failed rename, so it cannot guarantee atomic replacement on error.

## Local implementation, 2026-12-17

- Source/RenderExport.cpp and .h validate the depth, monitor actual WAV sample reads, encode to a JUCE temporary sibling, flush and check the stream, compare the written extent, reopen the result, check the header and read the tail before a single macOS rename. The pinned WAV reader pads short reads with silence. A failed intermediate read must stop both measurement and encoding. MP3 duration allows three 1,152-sample frames for encoder delay, padding and rate conversion. This checks file structure, not the musical content of every sample.
- Source/ProjectSessionRender.cpp propagates measurement errors and forwards cancellation from the message thread to the finishing worker. A completed rename is the per-file commit point. Source/RenderDialog.cpp uses the existing disabled depth control. The previous FLAC fallback now applies to AIFF float presets in memory.
- `rtk proxy cmake --build build-release --target TransportTests ProjectSessionTests ClefApp --parallel 6` succeeded in RelWithDebInfo. Existing deprecation warnings and macOS deployment-target warnings from ggml and pffft remain.
- `rtk proxy build-release/ProjectSessionTests_artefacts/RelWithDebInfo/ProjectSessionTests --render-ui /private/tmp/clef-f09-ui` emitted a CoreMIDI error and terminated with signal 11 inside the sandbox. The same snapshot command with macOS services available passed. Compared the [AIFF component](../UI/Library/snapshots/render-aiff.png) with the [D80 layout](../UI/Library/snapshots/render-dialog.png). The format row keeps its geometry, selects 24-bit and disables float. The current theme and ranges differ from the original capture.
- No production session or real disk was filled, no power-loss test was attempted and no manual listening or physical device timing is claimed.
- Final `rtk proxy ctest --test-dir build-release -R '^(RenderPlayback|RenderUI)$' --output-on-failure -j1` with macOS services available passed 2/2 in 39.82 s. RenderPlayback covered byte preservation on AIFF rejection, missing and one-frame-short inputs, successful replacement, cancellation with and without a destination, blocked rename, encoder failure, temporary cleanup, WAV, AIFF, FLAC, LAME and D80 regressions. RenderUI covered the actual WAV-to-AIFF switch, tooltip, summary, Render Again and Keep both. CI and merge remain open.
