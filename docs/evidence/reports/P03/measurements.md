## Before/After Measurements

Physical lines, first-party `src/` and `crates/` Rust files (vendor excluded).

| File | Before | After |
| --- | ---: | ---: |
| `crates/engine/src/multitrack.rs` | 3228 | 2332 |
| `crates/engine/src/multitrack/callback_proof.rs` | 0 | 697 |
| `crates/engine/src/multitrack/tests.rs` | 0 | 197 |
| `crates/session/src/actions.rs` | 0 | 228 |
| `crates/session/src/backend.rs` | 0 | 90 |
| `crates/session/src/coordinator/audio_tracks.rs` | 0 | 265 |
| `crates/session/src/coordinator/cache.rs` | 0 | 62 |
| `crates/session/src/coordinator/history.rs` | 0 | 183 |
| `crates/session/src/coordinator/mod.rs` | 0 | 920 |
| `crates/session/src/coordinator/plugins.rs` | 0 | 471 |
| `crates/session/src/coordinator/project.rs` | 0 | 265 |
| `crates/session/src/coordinator/recording.rs` | 0 | 342 |
| `crates/session/src/coordinator/tracks.rs` | 0 | 574 |
| `crates/session/src/coordinator/transport.rs` | 0 | 521 |
| `crates/session/src/lib.rs` | 7975 | 72 |
| `crates/session/src/snapshot.rs` | 0 | 269 |
| `crates/session/src/tests/audio.rs` | 0 | 424 |
| `crates/session/src/tests/history.rs` | 0 | 882 |
| `crates/session/src/tests/mod.rs` | 0 | 195 |
| `crates/session/src/tests/plugins.rs` | 0 | 1128 |
| `crates/session/src/tests/project.rs` | 0 | 624 |
| `crates/session/src/tests/recording.rs` | 0 | 446 |
| `crates/ui/src/app/commands.rs` | 0 | 766 |
| `crates/ui/src/app/dialogs.rs` | 0 | 521 |
| `crates/ui/src/app/files.rs` | 0 | 193 |
| `crates/ui/src/app/mod.rs` | 0 | 474 |
| `crates/ui/src/app/project.rs` | 0 | 287 |
| `crates/ui/src/app/tracks.rs` | 0 | 357 |
| `crates/ui/src/app/workspace.rs` | 0 | 538 |
| `crates/ui/src/arrangement.rs` | 3322 | 937 |
| `crates/ui/src/arrangement/takes.rs` | 0 | 1496 |
| `crates/ui/src/arrangement/tests.rs` | 0 | 897 |
| `crates/ui/src/gallery.rs` | 3070 | 468 |
| `crates/ui/src/gallery/fixtures.rs` | 0 | 868 |
| `crates/ui/src/gallery/tests.rs` | 0 | 1716 |
| `crates/ui/src/launch.rs` | 0 | 38 |
| `crates/ui/src/lib.rs` | 4178 | 57 |
| `crates/ui/src/piano_roll.rs` | 2818 | 2032 |
| `crates/ui/src/piano_roll/tests.rs` | 0 | 783 |
| `crates/ui/src/primitives/mod.rs` | 0 | 44 |
| `crates/ui/src/tests.rs` | 0 | 914 |
| `crates/ui/src/transport.rs` | 2662 | 2110 |
| `crates/ui/src/transport/audio_parts.rs` | 0 | 204 |
| `crates/ui/src/transport/tests.rs` | 0 | 350 |

Files above 2,500 lines: **7 → 0**.

Crate-root reading footprint (whitespace-separated source words, not measured model tokens):

| Root | Before words | After words |
| --- | ---: | ---: |
| `session/src/lib.rs` | 21348 | 185 |
| `ui/src/lib.rs` | 12400 | 114 |

This measures opening the two crate roots; it does not claim an equivalent reduction in all task context, total code, or model usage. The implementation now lives in the responsibility modules listed above.
