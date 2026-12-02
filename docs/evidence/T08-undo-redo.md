# T08 — History and Verification

Historical record from [T08-undo-redo.md](../specs/T08-undo-redo.md), archived by P02 on 2026-11-29.
Read the specification for current requirements, decisions and status; earlier checkpoints may be superseded.

## Verification — 2026-11-19

- `cargo check --locked`, `cargo build --locked`, `cargo fmt --all --check` and
  `cargo clippy --all-targets --locked -- -D warnings` passed.
  `cargo test --locked` passed with 93 tests and 11 ignored by default.
- Session tests covered multi-step seeks, saved-revision and Save As behavior,
  branch invalidation, stale requests, failed Open, stopped-transport gating,
  MIDI and plugin state restoration on track removal, and both eviction limits.
  The history jump preserved the current revision when a worker-state conflict
  prevented replay.
- The explicitly selected TestSynth and CoreMIDI regression verified undo and
  redo of a single recording entry containing two loop passes. It also checked
  routing to the armed track and autosave recovery. The fixture was rebuilt
  from the vendored source before running the test.
- The explicitly selected T08 native worker test verified instrument
  assignment and replacement, undo and redo of a captured editor state, and
  preservation of the previous instrument and history after a failed load.
  The editor-state change used the deterministic worker fixture. The existing
  commercial VST3/CLAP editor and save/reopen smoke test also passed.
- The egui test exercised preview, release, Escape, keyboard step and
  accessibility bounds. The shortcut test verified that unavailable Redo
  cannot trigger Undo. See [Edit History](../UI/views/edit-history.md) for the
  native gallery renders at 1024 and 760 points.

Individual parameter gestures and live-editor snapshots are outside the
supported editor transaction. The commercial smoke test covered editor
lifecycle and state round-tripping. Direct parameter gestures in commercial
editors were not manually exercised as part of the development verification.

## Completion — 2026-11-19

The user tried the rebuilt macOS app, confirmed the delivered T08 workflow
worked, and requested closure. T08 is closed and has been removed from the
open task index.
