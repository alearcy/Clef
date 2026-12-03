# Realtime Engine

- Follow the root callback contract for the mixer and its callees. Prepare buffers and
  reclaim retired state off the callback.
- Keep plugin RPC, lifecycle and teardown on worker or broker paths.
- Preserve event order, generation checks and latency alignment when changing scheduling.

## Multitrack module map (P03)

- `src/multitrack.rs`: production clock, routing/mix callback, brokers and engine. Since T20,
  `Core` builds what the device callback and the manual driver share.
- `src/multitrack/tests.rs`: existing multitrack regression tests.
- `src/multitrack/callback_proof.rs`: existing callback invariant proofs and test allocator.
- `src/multitrack/driver.rs` (T20): the manual driver. It fills the same `Mix` without a
  device, for explicitly launched test instances, after a bounded wait outside any callback
  until the track queues are full and the routing worker has caught up. Its worker budget
  (`set_worker_budget`, 2 s by default) applies only under the manual driver.
- `src/multitrack/midi_input.rs` (T20 M4): `MidiRouter`, the live MIDI routing to the
  selected track (controller state, note ownership, capture ring, broker queue). The CoreMIDI
  callback supplies a wall-clock position; only the timestamp source may differ per caller.

Both test modules keep their original names and qualified test paths. P03 did not split or
change production engine, callback, scheduling or routing code.
