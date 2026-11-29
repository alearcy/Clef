# P03 — Split Large Source Files

**Status:** Planning draft. **Depends on:** P02.

## Goal and Constraints

Reduce the source an agent needs to read by splitting along existing responsibilities. Start with `crates/session/src/lib.rs`, then `crates/ui/src/lib.rs`. Consider `arrangement.rs`, `multitrack.rs`, `gallery.rs`, `piano_roll.rs`, and `transport.rs` above approximately 2,500 lines only where the boundaries are clear. Use Graphify and verify the resulting ownership and callers in source. Obtain approval of the module map before moving code.

Keep the changes to moves and the declarations and re-exports needed to preserve the crate API. Turn the two `lib.rs` files into indexes of modules and re-exports. Preserve application behavior and existing tests. Use one module per commit. Update each affected crate's `AGENTS.md` with its module map. Add the root rule that a source file above approximately 2,500 lines must be split at existing boundaries in a reorganization-only task before more code is added to it.

## Acceptance and Before/After Metrics

For every commit, record green local Cargo formatting, Clippy and tests, and green CI for that revision. Compare discovered test sets and the crates' public exports before and after. Provide a before/after table of physical line counts per affected file and the count of files above 2,500 lines. Measure the baseline before the first move.
