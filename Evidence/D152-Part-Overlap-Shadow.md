# Evidence — D152 Part Overlap Shadow

## 2026-12-28 — Approval, implementation, automated checks and snapshot

- **Composer approval:** spec and interactive mockup (`UI/Mockups/D152/OverlapShadow.html`) approved 2026-12-28 ("Perfetto, procedi").
- **Kit build and tests:**
  - `rtk proxy cmake --build build-style-kit -j 8 && rtk proxy ctest --test-dir build-style-kit --output-on-failure` — **PASS (1/1)** (`ComposerStyle`, including dark & light theme checks for `paintOverlapEdgeShadow` on left/right cast edges, fade-out beyond 10 px, opposite-side preservation, and strict lower-part clip).
- **App build and tests:**
  - `rtk proxy cmake --build build-tracktion-matched --target ClefApp ProjectSessionTests -j 8` — **PASS**.
  - `rtk proxy ctest --test-dir build-tracktion-matched -R "^(AudioEditingUI|AudioFadesUI|GlueUI|SelectedTracksUI|StretchUI|SlipUI|AppSymbolVisibility)$" --output-on-failure -j 4` — **PASS (7/7)**.
  - `AudioEditingUI` verifies MIDI left overlap, nested MIDI left+right overlap, touching MIDI parts (no shadow), active D70 audio crossfade (omits overlap shadow), and non-crossfaded summing audio overlap (casts overlap shadow).
- **Real-component snapshot comparison:**
  - Rendered via `rtk proxy build-tracktion-matched/ProjectSessionTests_artefacts/Debug/ProjectSessionTests --audio-editing-ui /tmp/d152-renders` and saved to `UI/Library/snapshots/part-overlap-shadow.png`.
  - Visually inspected against `UI/Mockups/D152/OverlapShadow.html`: matches the approved 10 px directional gradient + 1 px edge hairline on Violins I (left cut), Cellos (nested left+right cuts), Horns (zero shadow on touching seam), and Solo Cello (clean D70 crossfade vs summing overlap shadow), with zero canvas bleed.
- **Native GUI / listening:** composer verified in the running app (`Clef.app`) on 2026-12-28 ("tutto perfetto"); no audio/DSP changes.
