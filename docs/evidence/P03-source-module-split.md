# P03 — Source Module Split Evidence

## Baseline and approval

- User approved the proposed map, additional UI splits and manual scope on 2026-11-29.
- Baseline revision: `f2546964383d34af67dfcdfcfc2fdfaec52c97c7`.
- [Physical source line counts](reports/P03/baseline.json); first-party `src/` and `crates/`, excluding vendor.
- Original crate roots are retained as raw text for move/API comparison.
- Graphify refreshed before analysis; 29 existing C++/vendor extraction warnings remain.
- This is a move-only reorganization; no DSP, UI behavior or public API changes are authorized.

## 01-session-actions

Formatting, Clippy (`-D warnings`) and default workspace tests passed.
[Command results](reports/P03/01-session-actions-checks.json). CI status is tracked separately by revision.

## 02-session-snapshot

Formatting, Clippy (`-D warnings`) and default workspace tests passed.
[Command results](reports/P03/02-session-snapshot-checks.json). CI status is tracked separately by revision.

## 03-session-backend

Formatting, Clippy (`-D warnings`) and default workspace tests passed.
[Command results](reports/P03/03-session-backend-checks.json). CI status is tracked separately by revision.

All 1,593 session/UI definition token fingerprints remain unchanged after the backend extraction. The comparison excludes comments, whitespace and visibility modifiers; public API visibility is reviewed separately.

## 04-session-project

Formatting, Clippy (`-D warnings`) and default workspace tests passed.
[Command results](reports/P03/04-session-project-checks.json). CI status is tracked separately by revision.

## 05-session-history

Formatting, Clippy (`-D warnings`) and default workspace tests passed.
[Command results](reports/P03/05-session-history-checks.json). CI status is tracked separately by revision.

The audio-track move made rustfmt wrap `set_audio_track` after adding crate-internal visibility, adding an optional trailing parameter comma. Token normalization now excludes only such trailing commas in function parameter/argument lists, in addition to comments, whitespace and visibility. No executable token changed.

## 06-session-audio_tracks

Formatting, Clippy (`-D warnings`) and default workspace tests passed.
[Command results](reports/P03/06-session-audio_tracks-checks.json). CI status is tracked separately by revision.

## 07-session-plugins

Formatting, Clippy (`-D warnings`) and default workspace tests passed.
[Command results](reports/P03/07-session-plugins-checks.json). CI status is tracked separately by revision.

## 08-session-recording

Formatting, Clippy (`-D warnings`) and default workspace tests passed.
[Command results](reports/P03/08-session-recording-checks.json). CI status is tracked separately by revision.

## 09-session-transport

Formatting, Clippy (`-D warnings`) and default workspace tests passed.
[Command results](reports/P03/09-session-transport-checks.json). CI status is tracked separately by revision.

## Approved engine test extraction correction

The global baseline includes `crates/engine/src/multitrack.rs` at 3,228 lines. The initial detailed session/UI scan omitted it when describing the proposed map. The user approved extracting the existing `tests` and `callback_proof` blocks on 2026-11-29, preserving test paths and production code. The callback implementation is not reorganized.

## 10-session-tracks

Formatting, Clippy (`-D warnings`) and default workspace tests passed.
[Command results](reports/P03/10-session-tracks-checks.json). CI status is tracked separately by revision.

## 11-session-cache

Formatting, Clippy (`-D warnings`) and default workspace tests passed.
[Command results](reports/P03/11-session-cache-checks.json). CI status is tracked separately by revision.

## Test namespace plan

Session tests retain their existing function names and attributes while gaining one responsibility namespace. [Explicit old/new test paths](reports/P03/test-path-map.json) account for the 64 moved tests; the CI exact-name selections change in the same commit as each selected test. UI root/surface and engine test modules retain their existing qualified test paths.

## 12-session-core

Formatting, Clippy (`-D warnings`) and default workspace tests passed.
[Command results](reports/P03/12-session-core-checks.json). CI status is tracked separately by revision.

## 13-tests-history

Formatting, Clippy (`-D warnings`) and default workspace tests passed.
[Command results](reports/P03/13-tests-history-checks.json). CI status is tracked separately by revision.

The `tests/project.rs` group is declared as `projects` to avoid shadowing the pre-existing `clef_model::project` alias used by other tests. The explicit test-path map records this private namespace choice.

## 14-tests-project

Formatting, Clippy (`-D warnings`) and default workspace tests passed.
[Command results](reports/P03/14-tests-project-checks.json). CI status is tracked separately by revision.

## 15-tests-audio

Formatting, Clippy (`-D warnings`) and default workspace tests passed.
[Command results](reports/P03/15-tests-audio-checks.json). CI status is tracked separately by revision.

Moving the drift-correction test to an unindented file made rustfmt remove the braces around a single boolean-expression filter closure. The token comparison now normalizes only a closure-body block containing exactly one binary expression; statements, declarations, unsafe blocks and other scopes remain checked. The before/after expression tokens are identical.

## 16-tests-plugins

Formatting, Clippy (`-D warnings`) and default workspace tests passed.
[Command results](reports/P03/16-tests-plugins-checks.json). CI status is tracked separately by revision.

## 17-tests-recording

Formatting, Clippy (`-D warnings`) and default workspace tests passed.
[Command results](reports/P03/17-tests-recording-checks.json). CI status is tracked separately by revision.

## 18-tests-index

Formatting, Clippy (`-D warnings`) and default workspace tests passed.
[Command results](reports/P03/18-tests-index-checks.json). CI status is tracked separately by revision.

## 19-ui-primitives

Formatting, Clippy (`-D warnings`) and default workspace tests passed.
[Command results](reports/P03/19-ui-primitives-checks.json). CI status is tracked separately by revision.

## 20-ui-commands

Formatting, Clippy (`-D warnings`) and default workspace tests passed.
[Command results](reports/P03/20-ui-commands-checks.json). CI status is tracked separately by revision.

## 21-ui-project

Formatting, Clippy (`-D warnings`) and default workspace tests passed.
[Command results](reports/P03/21-ui-project-checks.json). CI status is tracked separately by revision.

## 22-ui-tracks

Formatting, Clippy (`-D warnings`) and default workspace tests passed.
[Command results](reports/P03/22-ui-tracks-checks.json). CI status is tracked separately by revision.

## 23-ui-workspace

Formatting, Clippy (`-D warnings`) and default workspace tests passed.
[Command results](reports/P03/23-ui-workspace-checks.json). CI status is tracked separately by revision.

## 24-ui-dialogs

Formatting, Clippy (`-D warnings`) and default workspace tests passed.
[Command results](reports/P03/24-ui-dialogs-checks.json). CI status is tracked separately by revision.

## 25-ui-files

Formatting, Clippy (`-D warnings`) and default workspace tests passed.
[Command results](reports/P03/25-ui-files-checks.json). CI status is tracked separately by revision.

## 26-ui-launch

Formatting, Clippy (`-D warnings`) and default workspace tests passed.
[Command results](reports/P03/26-ui-launch-checks.json). CI status is tracked separately by revision.

## 27-ui-core

Formatting, Clippy (`-D warnings`) and default workspace tests passed.
[Command results](reports/P03/27-ui-core-checks.json). CI status is tracked separately by revision.

## 28-ui-tests

Formatting, Clippy (`-D warnings`) and default workspace tests passed.
[Command results](reports/P03/28-ui-tests-checks.json). CI status is tracked separately by revision.

## 29-extra-arrangement-tests

Formatting, Clippy (`-D warnings`) and default workspace tests passed.
[Command results](reports/P03/29-extra-arrangement-tests-checks.json). CI status is tracked separately by revision.

## 30-extra-arrangement-takes

Formatting, Clippy (`-D warnings`) and default workspace tests passed.
[Command results](reports/P03/30-extra-arrangement-takes-checks.json). CI status is tracked separately by revision.

## 31-extra-gallery-fixtures

Formatting, Clippy (`-D warnings`) and default workspace tests passed.
[Command results](reports/P03/31-extra-gallery-fixtures-checks.json). CI status is tracked separately by revision.

## 32-extra-gallery-tests

Formatting, Clippy (`-D warnings`) and default workspace tests passed.
[Command results](reports/P03/32-extra-gallery-tests-checks.json). CI status is tracked separately by revision.

## 33-extra-piano_roll-tests

Formatting, Clippy (`-D warnings`) and default workspace tests passed.
[Command results](reports/P03/33-extra-piano_roll-tests-checks.json). CI status is tracked separately by revision.

## 34-extra-transport-audio_parts

Formatting, Clippy (`-D warnings`) and default workspace tests passed.
[Command results](reports/P03/34-extra-transport-audio_parts-checks.json). CI status is tracked separately by revision.

## 35-extra-transport-tests

Formatting, Clippy (`-D warnings`) and default workspace tests passed.
[Command results](reports/P03/35-extra-transport-tests-checks.json). CI status is tracked separately by revision.

## UI source ownership and static guard

The UI index, binding rules, contract, foundations location pointers, window and multitrack view documents now identify the extracted owners. Layout, tokens, keyboard/accessibility paths and case identifiers are unchanged. The out-of-line keyboard-input regression carries an explicit `cfg(test)` declaration so the existing recursive source-style guard retains its original test exemption; the guard itself was not weakened or changed.

## 36-engine-tests

Formatting, Clippy (`-D warnings`) and default workspace tests passed.
[Command results](reports/P03/36-engine-tests-checks.json). CI status is tracked separately by revision.

## 37-engine-callback_proof

Formatting, Clippy (`-D warnings`) and default workspace tests passed.
[Command results](reports/P03/37-engine-callback_proof-checks.json). CI status is tracked separately by revision.
