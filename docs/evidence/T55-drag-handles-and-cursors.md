# T55 — Drag Handles and Pointer Cursors — Evidence

[Specification](../specs/T55-drag-handles-and-cursors.md) and [approved mockup](../UI/proposals/T55-drag-handles-and-cursors.md).

## 2026-12-11 — Approval and implementation

- The user called out the low visibility of the existing MIDI note grips and agreed to improve
  cueing across the piano roll, arrangement MIDI clips and audio parts, and the Loop and Punch
  bands. The user approved the annotated mockup before implementation.
- The implemented Loop and Punch hover grip uses a dark outline so the thicker grip remains
  visible over the existing range fill. The active Loop fill and its grip share the same color.
- Pointer tests compare hover and drag cursors with the note resize, MIDI repeat, audio move and
  trim, and Loop/Punch gesture outcomes. Existing audio fade precedence and MIDI trim/repeat
  distinctions are exercised. Geometry tests cover narrow notes and parts, clipped edges, and
  the nearest-locator rule including ties. Session-backed Loop tests confirm a single undo step.
  The Punch test checks Option for tick precision and Escape cancellation.

## Verification

- `rtk cargo check --locked`, `rtk cargo build --locked`, `rtk cargo fmt --all --check`, and
  `rtk cargo clippy --all-targets --locked -- -D warnings` passed locally.
- `rtk cargo test --locked` passed with 428 tests and 42 ignored tests across 17 suites.
- Gallery — `rtk cargo run --locked -p clef-ui --example t55_gallery -- docs/UI/snapshots/egui 1024`
  and the corresponding `760` and `1024 2` runs capture the production drawing and hit testing.
  All eight cases were captured at each scale and visually compared with the mockup. On this
  display, macOS limited the 2× captures to 2048 × 1316 pixels. The 1× captures have the full
  768-point height at both widths. The renderer's PNGs show grip states and previews. Cursor shapes are verified by input tests and
  depicted in the mockup. Representative frames include [primary note](../UI/snapshots/egui/t55-roll-selected-1024.png),
  [resize preview](../UI/snapshots/egui/t55-roll-resize-1024.png),
  [MIDI repeat](../UI/snapshots/egui/t55-midi-repeat-760.png),
  [audio trim](../UI/snapshots/egui/t55-audio-trim-760.png), and
  [Loop edge](../UI/snapshots/egui/t55-loop-edge-1024.png).
- Graphify was refreshed and consulted for the editing code. The task specification and the mockup
  text contained 947 words measured with `wc -w` at implementation review. This count covers
  those two documents only and excludes code and the wider UI reference.

## Open verification

Manual acceptance in the interactive app and green CI on the task revision remain pending.
