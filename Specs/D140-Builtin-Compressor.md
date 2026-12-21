# D140 — Built-in compressor

Extends [D139](D139-Builtin-Equalizer.md) (same family) and [D17](D17-Commands-And-Shortcuts.md).

Status: spec approved by Arcy 2026-12-20 ("Procedi"). UI mockup approved by Arcy 2026-12-20: `/mnt/project-files/mockups/D139-D141-builtin-plugins-mockup.html` (project files), copied to `UI/Mockups/D139/`. Implemented; accepted by Arcy in the app 2026-12-21.

## Purpose

A classic feed-forward compressor as a normal plugin, with a scrolling display of the compression being applied.

## Decisions (interview 2026-12-20)

- Parameters: threshold, ratio, knee, attack, release, auto make-up (toggle), manual make-up, mix (parallel).
- Sidechain: external sidechain input plus an internal sidechain high-pass filter. Lookahead was explained to Arcy and is **not** in v1 unless Arcy asks for it (it delays the signal by a few ms so the compressor reacts before a peak; needs plugin latency reported to PDC).
- Display: a scrolling history of input level and gain reduction inside the plugin window (decided 2026-12-20; drawing it on the arrangement is not in scope).
- Gain-reduction indicator: the mixer strip and channel strip show a single yellow attenuation column right of the fader's level meter (filling from the top) for every plugin that exposes gain reduction (this plugin and compatible hosted plugins). Needs a small "gain reduction" capability on the plugin interface; see Open points.

- The gain-reduction column is always visible on every strip, idle (empty) when no plugin on the channel reports gain reduction.
## DSP and quality

- Stereo-linked peak level in dB; static curve with a quadratic soft knee; gain reduction smoothed in the log domain by a smooth decoupled peak detector (attack when the reduction deepens, release otherwise), time constants independent of the sample rate (Giannoulis, Massberg, Reiss 2012).
- Key: the track, or the plugin's "Sidechain L/R" input when a source is chosen in the plugin window's sidechain header ("Key: sidechain" in the editor). Optional key high-pass (SC HPF, off below 20 Hz).
- Auto make-up gives back half of what the curve takes from a 0 dBFS signal; manual make-up adds to it. Mix blends dry and compressed (parallel), dry and wet mixed inside the oversampled block so they stay aligned.
- Oversampling Off / 2x / 4x (default 2x): JUCE half-band equiripple FIR, maximum quality, integer latency reported to PDC; a change restarts playback. Detector and gain stage run at the higher rate, so fast attacks do not alias and inter-sample peaks are seen.
- Lock-free publication: a held live gain reduction (recovers at 40 dB/s) for the strip column, a 10 ms frame history (key level, reduction) for the display.
- Listed as "Clef Compressor" (maker Clef, format Clef).

## Open points

- Which hosted third-party plugins can expose gain reduction (most VST3/AU do not report it); v1 covers Clef Compressor only.

- Every plugin window already carries the sidechain header (D58) for plugins with a sidechain input; Clef Compressor and Clef EQ expose one, so the header appears for them too.

## Acceptance

- Unit tests: static curve (threshold, ratio, knee) against analytic values; attack/release time constants; auto make-up; mix 0% bit-exact dry; sidechain keying; no denormals/NaN.
- GUI: display scrolls during playback and stops with transport (manual Mac check).
