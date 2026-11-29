# T38 — History and Verification

Historical record from [T38-first-play-readiness.md](../specs/T38-first-play-readiness.md), archived by P02 on 2026-11-29.
Read the specification for current requirements, decisions and status; earlier checkpoints may be superseded.

## Implementation (2026-11-20)

- R1 — `Session::preload_instruments` runs after Enable attaches loaded runtimes; it requests a
  load for every instrument track that is online, unquarantined, has an existing plugin path, and
  is neither loaded nor loading. Refused requests join the Enable message.
- R2 — `Session::play_waiting` (formerly `loading_playback_tracks`) holds deferred Play while any
  online track is loading or `Engine::aligned()` is false. The engine clock keeps an
  `alignment_change` counter, bumped by `Engine::attach`; the device callback publishes the epoch
  and counter it saw when every active reader and the routing delivered packets of that epoch for
  the whole callback (atomics only). `Engine::attach` now publishes the track's insert-chain
  latency with the instrument latency, so the broker's first chain check no longer realigns later.
- R3 — an insert stage whose restart keeps its latency resumes in place (`Processor::process`);
  an instrument restart that keeps its latency skips the latency refresh and epoch bump.

## Verification Evidence

- Automated (2026-11-20): `cargo fmt --all --check`, `cargo clippy --all-targets --locked -- -D
  warnings`, `cargo test --locked` — 217 passed, 25 ignored. New tests:
  `alignment_waits_for_every_active_track_to_deliver_the_current_epoch` (engine) and
  `engine_start_preloads_every_playable_instrument_and_play_waits_for_loads` (session).
- Native (2026-11-20, ignored `native_t12_first_play_starts_on_an_aligned_graph`, Audient EVO16,
  48 kHz / 128 frames): Open, Enable and Play at once. 0 transition frames in the first 2.5 s of
  the first and of the second Play; latency stable at 289 samples. Before the change the same
  scenario produced about 4350 transition frames on the first Play. The run does not show
  whether the CLAP fixture's one-time restart fell inside the playback window or before it,
  while Play was waiting; R3 has no separate automated test because the restart paths need
  native workers.
- Listening (user, 2026-11-20): first Play right after opening T12-listening-v2.clef and a
  second Play are clean; confirmed by the user.
