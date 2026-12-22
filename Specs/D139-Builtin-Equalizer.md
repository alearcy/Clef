# D139 — Built-in equalizer

Extends [D17](D17-Commands-And-Shortcuts.md). Same plugin family as D140 and D141.

Status: spec approved by Arcy 2026-12-20 ("Procedi"). UI mockup approved by Arcy 2026-12-20: `/mnt/project-files/mockups/D139-D141-builtin-plugins-mockup.html` (project files), copied to `UI/Mockups/D139/`. Implemented; accepted by Arcy in the app 2026-12-21.

## Purpose

A simplified FabFilter Pro-Q style equalizer as a normal Tracktion plugin insertable on any track or the master, with the EQ curve visible on the mixer strip.

## Decisions (interview 2026-12-20)

- Minimum-phase only (no linear-phase mode).
- Up to 8 bands. Types: bell, low shelf, high shelf, low cut and high cut (12/24/48 dB/oct), notch.
- A band is created by a click on empty space in the display; drag moves frequency and gain, wheel changes Q.
- Per-band **Dynamic** toggle: threshold, range, attack, release; compresses (negative range) or expands (positive range) that band only, at 4:1 above the threshold up to the range. The detector hears a band-pass at the band's frequency and Q. A plugin-wide **External key** toggle makes every dynamic band listen to the plugin's sidechain input ("Sidechain L/R", routed with the window's sidechain header) instead of the track.
- **Auto gain** toggle: compensates the average gain of the curve so on/off comparison is level-matched.
- Real-time spectrum analyzer behind the curve, selectable pre or post EQ (or off).
- Mixer: a mini curve on the channel strip, visible whenever the channel has a Clef EQ (its space is always reserved; without an EQ, or while its response is flat, nothing is drawn); click opens the full editor.
- UI uses kit primitives only: knob cells (52/56 pitch), segmented controls, field buttons and node boxes like the FX rack.

- The mini curve spans 100 % of the mixer strip width and of the channel strip width.
## DSP and quality

- Magnitude-matched biquads (Vicanek 2016): impulse-invariant poles, zeros solved so the digital magnitude equals the analog prototype at DC, Nyquist and the band frequency (shelves: least-squares fit near the band). No cramping near Nyquist: a band below fs/8 is within 0.05 dB of the analog curve, any band within 1.2 dB up to 20 kHz. Cuts are Butterworth cascades (1, 2 or 4 sections), the band's Q shaping the last.
- Double precision, transposed direct form II. Frequency, gain and Q glide in the log domain (30 ms) and coefficients are recomputed every 16 samples, so sweeps and dynamic bands never zipper; a band switching on, off or changing type crossfades. Oversampling is not used: a minimum-phase EQ with smoothed coefficients adds no harmonics to alias.
- Auto gain: the negated mean of the static curve over 20 Hz–20 kHz (64 log points), recomputed when the settings change, at most every 1024 samples, behind a 50 ms output glide.
- No allocation, locks or GUI work on the audio thread; the analyzer is a lock-free ring of atomics read by the editor (4096-point FFT, Hann, +4.5 dB/oct tilt).
- Parameters are Tracktion automatable parameters and saved in project/presets.
- Listed in the plugin list and pickers as "Clef EQ" (maker Clef, format Clef); an insert slot or a rack takes it like a VST3.

## Open points

- Commands for EQ actions (add band, auto gain, analyzer mode) in the shared registry: the editor's controls are plugin parameters today; confirm with Arcy whether they need commands.

## Acceptance

- Unit tests: coefficient accuracy against analytic magnitude response; band bypass is bit-exact; auto gain flattens the average; dynamic band reaches range at the threshold; no NaN with extreme settings.
- GUI: band click-create, drag, wheel Q, analyzer pre/post, mixer mini curve (manual Mac check).
