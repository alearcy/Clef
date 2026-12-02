# P01 — macOS CI

**Status:** Completed on 2026-11-29. **Approved:** 2026-11-29.

## Goal

Run Clef's existing automated checks in GitHub Actions on every pull request and push to `main`, with a separate job for tests requiring additional setup.

## Constraints

- Use GitHub-hosted `macos-15` ([runner reference](https://docs.github.com/en/actions/reference/runners/github-hosted-runners)) and verify `arm64` in the run. Use the Rust channel and components from `rust-toolchain.toml`. Check out `vendor/vst3sdk` recursively at its recorded revision.
- Cache Cargo downloads and `target/`, keyed by architecture, resolved Rust version, dependency inputs, and SDK revision. Use direct `cargo fmt --all --check`, `cargo clippy --all-targets --locked -- -D warnings`, and `cargo test --locked` because CI does not provide `rtk`.
- Build and bundle TestSynth using the existing repository procedure. Run eligible ignored tests by exact name in the separate job. Start with the T03 TestSynth scan and the extended gallery sweep. Verify fixture setup, worker launch, local sockets, and WindowServer on the hosted runner before admitting other cases. Require each selected command to run its intended test and fail on a missing fixture, missing test, or failed assertion.
- Preserve app behavior and the default Cargo test selection. Keep a specific `#[ignore = "reason"]` on each ignored case, and record which cases run in the separate job and why each remaining case needs local verification.
- Update root `AGENTS.md` to require green CI on the task revision and completion of the manual checks in its specification. Add closeout reporting for commands and results, CI status, context words read or saved (or tokens when measured), and remaining manual checks. Match existing Conventional Commits with the task ID, for example `ci(P01): add macOS checks`. Create a sibling `CLAUDE.md` containing only `@AGENTS.md` in every repository-owned directory with an `AGENTS.md`, including the root.

## Acceptance

- Link a green PR with both jobs passing and a separate red test PR with an intentional, reversible failure in an existing check. Keep the failing change off `main`. Record the failing step and verify the workflow also runs on a push to `main`.
- Link verified runner and cache results, name every test that ran in the separate job, and account for all 36 Clef cases below. Commercial plugins, physical devices, listening, and any unsupported graphical checks remain manual where specified.

## Evidence Archive

See [P01 history and verification](../evidence/P01-macos-ci.md) for progress,
commands, results, failures and verification limits.
