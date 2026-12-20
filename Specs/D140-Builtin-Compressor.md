# D140 — Built-in compressor

Extends [D139](D139-Builtin-Equalizer.md) (same family) and [D17](D17-Commands-And-Shortcuts.md).

Status: spec approved by Arcy 2026-12-20 ("Procedi"). UI mockup approved by Arcy 2026-12-20: `/mnt/project-files/mockups/D139-D141-builtin-plugins-mockup.html` (project files), copied to `UI/Mockups/D139/`.

## Purpose

A classic feed-forward compressor as a normal plugin, with a scrolling display of the compression being applied.

## Decisions (interview 2026-12-20)

- Parameters: threshold, ratio, knee, attack, release, auto make-up (toggle), manual make-up, mix (parallel).
- Sidechain: external sidechain input plus an internal sidechain high-pass filter. Lookahead was explained to Arcy and is **not** in v1 unless Arcy asks for it (it delays the signal by a few ms so the compressor reacts before a peak; needs plugin latency reported to PDC).
- Display: a scrolling history of input level and gain reduction inside the plugin window (decided 2026-12-20; drawing it on the arrangement is not in scope).
- Gain-reduction indicator: the mixer strip and channel strip show a single yellow attenuation column right of the fader's level meter (filling from the top) for every plugin that exposes gain reduction (this plugin and compatible hosted plugins). Needs a small "gain reduction" capability on the plugin interface; see Open points.

- The gain-reduction column is always visible on every strip, idle (empty) when no plugin on the channel reports gain reduction.
## DSP and quality

- Peak/RMS detector in the log domain, smooth knee, attack/release ballistics independent of sample rate.
- Optional 2x/4x oversampling (default off) for the gain stage; latency reported when enabled.
- Sidechain routing uses the shared sidechain support (see D17/PDC); the "sidechain input available in every plugin window" request is handled as its own item, see Open points.
- Audio-thread rules from AGENTS.md; the display reads gain reduction via a lock-free FIFO.

## Open points

- Which hosted third-party plugins can expose gain reduction (most VST3/AU do not report it); v1 covers built-in plugins only unless a standard parameter is found.

- A generic sidechain selector in every plugin window needs its own spec once the existing sidechain/routing implementation is reviewed.

## Acceptance

- Unit tests: static curve (threshold, ratio, knee) against analytic values; attack/release time constants; auto make-up; mix 0% bit-exact dry; sidechain keying; no denormals/NaN.
- GUI: display scrolls during playback and stops with transport (manual Mac check).
