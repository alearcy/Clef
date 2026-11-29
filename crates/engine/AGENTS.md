# Realtime Engine

- Follow the root callback contract for the mixer and its callees. Prepare buffers and
  reclaim retired state off the callback.
- Keep plugin RPC, lifecycle and teardown on worker or broker paths.
- Preserve event order, generation checks and latency alignment when changing scheduling.

- `multitrack/tests.rs`: existing multitrack regression tests; module and test paths preserved (P03).

- `multitrack/callback_proof.rs`: existing callback invariant proofs; module and test paths preserved (P03).
