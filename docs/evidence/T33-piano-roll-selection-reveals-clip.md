# T33 — History and Verification

Historical record from [T33-piano-roll-selection-reveals-clip.md](../specs/T33-piano-roll-selection-reveals-clip.md), archived by P02 on 2026-11-29.
Read the specification for current requirements, decisions and status; earlier checkpoints may be superseded.

## Verification — 2026-11-19

- New regression `switching_the_edited_clip_reveals_its_start` opens a clip at tick 1920,
  then selects a clip at tick 0, and asserts the active clip and offset both move to the
  new clip. With the offset reset removed it fails with offset 1920.
- `cargo fmt --all --check`, `cargo check --locked`, `cargo test --locked` (129 passed,
  12 ignored), and `cargo clippy --all-targets --locked -- -D warnings` passed.
- Not exercised by hand in the running app; the regression covers the state transition, and
  the reported empty grid was reproduced from the screenshot's ruler offset.

## Implementation — 2026-11-19

- When `show` activates the first selected clip because the previous active clip is no
  longer selected, it also sets `self.offset` to that clip's start.
