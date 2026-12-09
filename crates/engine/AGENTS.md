# Realtime Engine

- Follow the root callback contract for the mixer and its callees. Prepare buffers and
  reclaim retired state off the callback.
- Keep plugin RPC, lifecycle and teardown on worker or broker paths.
- Preserve event order, generation checks and latency alignment when changing scheduling.

## Multitrack module map (P03)

- `src/multitrack.rs`: unchanged production clock, routing/mix callback, brokers and engine.
- `src/multitrack/tests.rs`: existing multitrack regression tests.
- `src/multitrack/callback_proof.rs`: existing callback invariant proofs and test allocator.
- `src/multitrack/manual.rs`: T20 shared engine preparation and opt-in device-free driver;
  readiness waits and output allocation stay outside the callback. Production and manual
  drivers use the same packet retirement, transport, brokers, routing and mixer.

Both test modules keep their original names and qualified test paths. P03 did not split or
change production engine, callback, scheduling or routing code.
