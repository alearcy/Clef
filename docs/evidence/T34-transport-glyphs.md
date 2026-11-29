# T34 — History and Verification

Historical record from [T34-transport-glyphs.md](../specs/T34-transport-glyphs.md), archived by P02 on 2026-11-29.
Read the specification for current requirements, decisions and status; earlier checkpoints may be superseded.

## Verification

- Frame tests verified that Record stays red across pointer press and release and while
  recording is active, including count-in. A real session rejection clears the submitted
  state. The workspace test checked the Record and Stop accessibility actions and the transport
  layout at both widths. A separate regression checked unrelated button paint during
  acknowledgement.
- Loop-band frame tests checked the active and inactive colours across drag, release, pending
  acknowledgement, confirmation and restoration of the committed range.
- Workspace checks passed, including `cargo check --locked`, `cargo build --locked`,
  `cargo test --locked` (166 passed, 12 ignored), `cargo fmt --all --check`, and
  `cargo clippy --all-targets --locked -- -D warnings`.
- The isolated T34 change also passed formatting and workspace tests (131 passed, 12 ignored).
  The gallery images below were generated from that isolated change.
- The native eframe gallery rendered the real workspace components. All eight images were
  inspected for transport alignment and clipping, matching active Loop colours, and the red
  Record glyph during count-in and capture. The gallery uses fixture states. Live MIDI
  recording and listening were outside this UI verification.

| Gallery state | 1024 points | 760 points |
| --- | --- | --- |
| Stopped | [1024](../UI/snapshots/egui/t34-stopped-1024.png) | [760](../UI/snapshots/egui/t34-stopped-760.png) |
| Looping enabled | [1024](../UI/snapshots/egui/t34-looping-1024.png) | [760](../UI/snapshots/egui/t34-looping-760.png) |
| Count-in | [1024](../UI/snapshots/egui/t34-count-in-1024.png) | [760](../UI/snapshots/egui/t34-count-in-760.png) |
| Recording | [1024](../UI/snapshots/egui/t34-recording-1024.png) | [760](../UI/snapshots/egui/t34-recording-760.png) |
