---
name: Built-in effects
kind: view
status: app-local
source: [Source/BuiltinEqEditor.cpp, Source/BuiltinCompressorEditor.cpp, Source/BuiltinIrLoaderEditor.cpp, Source/BuiltinFxUi.h, Source/EqCurveView.h]
components: [knob, knob-cell, segmented-control, text-button, level-meter]
snapshot: pending
---

# Built-in effects (D139–D141)

Approved mockup: `UI/Mockups/D139/D139-D141-builtin-plugins-mockup.html` (Arcy, 2026-12-20).

## Plugin windows
Clef's own effects open in the ordinary plugin window (with its sidechain header). The body is `surface`,
10 px insets. A top row of controls (lit [text toggles](../components/text-button.md), [segmented
controls](../components/segmented-control.md)), the display on `canvas` (2 px corners), then one node box
as on the [FX rack](fx-rack.md): a `field` box with a `divider` edge and 2 px corners, bold title and a
`secondary` caption, a mode row of segments, and one row of [knob cells](../components/knob-cell.md)
(kit knob 34 px, 11 px caption in `text`, 11 px value in `secondary`, 56 px pitch). Knobs that do not
apply dim to 45 % instead of disappearing. A knob drag is one undo step; double-click resets.
Every top row starts with the kit power button (24 px), lit while the effect runs: it bypasses the effect
like the insert slot's power button, one undo step. Values read in whole numbers (dB, Hz, ms, %); only a
Q or a ratio below 10 and a time below 1 ms keep one decimal; Length reads in ms below 10 s.

## Clef EQ (D139)
760 × 470. Top row: *Auto gain* toggle, analyzer *Off | Pre | Post*, *External key* toggle. Display 250 high:
`grid` lines at 20, 50, 100 … 20k Hz and every 6 dB (0 dB in `barLine`), ±24 dB, labels 11 px `secondary`;
the analyzer as an `accent` fill at 12 %; every band's own curve 1 px (`secondary` 25 %, the selected one
`accent` 55 %), a dynamic band's live curve in `solo` at 70 %; the total curve 2 px `text`; numbered
handles 14 px (`peacock`, selected `accent`, 1 px `text` rim). Click on empty space adds a band; drag
moves it (Shift: fine); wheel changes Q; double-click removes; right-click offers the types. Node box:
band title and type, type segments (Bell, Low shelf, High shelf, Low cut, High cut, Notch), slope segments
(12, 24, 48) for cuts, then Freq, Gain, Q, the *Dynamic* toggle, Thresh, Range, Attack, Release and, at the
right end, Output.

## Clef Compressor (D140)
760 × 300. Top row: *Auto makeup* toggle, "Oversampling" caption and *Off | 2x | 4x* segments, and right-aligned
the key in use ("Key: track" or "Key: sidechain", chosen in the window's sidechain header). Display 150 high,
a ten-second history scrolling right to left at 2 px per 10 ms: `grid` lines every 12 dB (−60…0, labelled
left), the key level as a 1 px `secondary` line, the gain reduction as a `solo` fill at 75 % hanging from the
top (0…−24 dB over the height), the threshold as a dashed `accent` line, "GR −x.x dB" top right. Node box:
Thresh, Ratio, Knee, Attack, Release, Makeup, Mix, SC HPF.

## Clef IR Loader (D141)
760 × 280. Top row: power button, ‹ response menu ›, *Load file…* and *Import folder…* right-aligned.
Waveform display 120 high (length marker in `solo`). Node box: Mix, Pre-delay, the *Sync* toggle, Low cut,
High cut, Gain, Length. With *Sync* on, the Pre-delay cell shows the note value (1/64 … 1/2, triplets and
dotted) instead of milliseconds.

## EQ curve in the strips
A 30 px `canvas` band at the top of the Inserts section of every mixer strip and of the channel strip,
across the strip's (column's) full width, no gutters. A `grid` 0 dB line; the channel's first Clef EQ as a
1.5 px `accent` curve over ±18 dB, 20 Hz–20 kHz on a log axis. A flat response (no band
on, or every gain at 0) or no Clef EQ: nothing is drawn, the strip's surface stays plain (a flat line reads as a divider); the
space is kept, so rows never move. On a mixer strip it scrolls and clips with the sections. A click opens the EQ's window.
