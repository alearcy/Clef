# D139 — Built-in equalizer

Extends [D17](D17-Commands-And-Shortcuts.md). Same plugin family as D140 and D141.

Status: spec approved by Arcy 2026-12-20 ("Procedi"). UI mockup approved by Arcy 2026-12-20: `/mnt/project-files/mockups/D139-D141-builtin-plugins-mockup.html` (project files), copied to `UI/Mockups/D139/`.

## Purpose

A simplified FabFilter Pro-Q style equalizer as a normal Tracktion plugin insertable on any track or the master, with the EQ curve visible on the mixer strip.

## Decisions (interview 2026-12-20)

- Minimum-phase only (no linear-phase mode).
- Up to 8 bands. Types: bell, low shelf, high shelf, low cut and high cut (12/24/48 dB/oct), notch.
- A band is created by a click on empty space in the display; drag moves frequency and gain, wheel changes Q.
- Per-band **Dynamic** toggle: threshold, range, attack, release; compresses or expands that band only. Sidechain input is selectable (internal or the plugin sidechain bus, see D140).
- **Auto gain** toggle: compensates the average gain of the curve so on/off comparison is level-matched.
- Real-time spectrum analyzer behind the curve, selectable pre or post EQ (or off).
- Mixer: a mini curve on the channel strip, always visible; click opens the full editor.
- UI uses kit primitives only: knob cells (52/56 pitch), segmented controls, field buttons and node boxes like the FX rack.

- The mini curve spans 100 % of the mixer strip width and of the channel strip width.
## DSP and quality

- Double-precision biquads (TDF-II), bilinear transform with frequency pre-warping near Nyquist so the cusp is not mirrored; coefficients are smoothed per sample to avoid zipper noise.
- Dynamic bands: detector in the band, gain smoothing in the log domain; optional 2x/4x oversampling (default off, user setting) for the dynamic gain stage to limit aliasing from fast modulation.
- No allocation, locks or GUI work on the audio thread; the analyzer uses a lock-free FIFO.
- Parameters are Tracktion automatable parameters and saved in project/presets.

## Acceptance

- Unit tests: coefficient accuracy against analytic magnitude response; band bypass is bit-exact; auto gain flattens the average; dynamic band reaches range at the threshold; no NaN with extreme settings.
- Aliasing test: sine sweep through a fast dynamic band, spurious components below a documented threshold with oversampling on.
- GUI: band click-create, drag, wheel Q, analyzer pre/post, mixer mini curve (manual Mac check).
- Commands registered: add band, toggle auto gain, toggle analyzer mode.
