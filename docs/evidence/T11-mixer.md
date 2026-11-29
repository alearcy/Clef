# T11 — History and Verification

Historical record from [T11-mixer.md](../specs/T11-mixer.md), archived by P02 on 2026-11-29.
Read the specification for current requirements, decisions and status; earlier checkpoints may be superseded.

## Implementation and Verification

- The session persists the instrument and Master settings and records each completed drag as one
  edit. Its transient previews apply to the device path and cancel on Escape. The project reader
  supplies neutral values when the mixer fields are absent.
- The engine publishes prepared coefficients through a bounded handoff, applies instrument
  controls after latency alignment, and ramps coefficient changes over approximately 5 ms.
  Master applies to the stereo sum and metronome. The two views use the same session meter reading.
- Automated tests cover exact project round trips, old metadata, preview and undo/redo, Width and
  balance math, mute and solo, metronome through Master, callback allocation and final clamping,
  peak hold and clip latch, pointer release, and fader/meter alignment. Accessibility bounds tests
  cover the docked Master and the right-aligned 9-point meters at both review widths.
- The egui gallery generated seven states at each width. Review the
  [playing mixer](../UI/snapshots/egui/t11-playing-1024.png),
  [long bank at 760 points](../UI/snapshots/egui/t11-long-bank-760.png), and
  [sequencer headers](../UI/snapshots/egui/t11-header-760.png),
  [pinned Master with a long track bank](../UI/snapshots/egui/t11-header-long-760.png), and
  [pinned Master with the Piano Roll dock](../UI/snapshots/egui/t11-header-dock-1024.png).
  The other states cover an empty mixer bank and stopped audio. The `t11_gallery` example
  regenerates the images. The egui test scrolls the track bank at both review widths and compares
  Master bounds before and after. It also checks an empty arranger and the open Piano Roll dock
  at 480 points of window height.
- On 2026-11-19, the locked test suite passed 164 tests with 12 ignored. Build, formatter, Clippy,
  and diff checks passed. Graphify was refreshed after the code changes.
- The isolated mixer commit passed 142 locked tests with 12 ignored. The gallery images were
  regenerated from the isolated mixer change on top of T34.
- At closure, the two-instrument listening pass with a saved and reopened project remained
  unverified.
