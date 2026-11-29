# T05 — History and Verification

Historical record from [T05-transport-timeline.md](../specs/T05-transport-timeline.md), archived by P02 on 2026-11-29.
Read the specification for current requirements, decisions and status; earlier checkpoints may be superseded.

## Verification

- Locked build, format, Clippy and tests passed. There were 59 passing tests and nine ignored native cases. Focused regressions cover tempo and meter offsets at 44.1 and 48 kHz, both Stop modes, latency projection across a loop, count-in cancellation, click output to the selected stereo pair, allocation-free callbacks, and project round-trip with defaults for older v2 files.
- The user accepted all six checks in the macOS app on 2026-11-18. The checks covered timeline layout and navigation, both Stop modes, loop locators and playback, tempo and meter changes, audible count-in and live MIDI with transport stopped, and project save and reopen.
