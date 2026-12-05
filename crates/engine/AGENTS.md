# Realtime Engine

- Follow the root callback contract for the mixer and its callees. Prepare buffers and
  reclaim retired state off the callback.
- Keep plugin RPC, lifecycle and teardown on worker or broker paths.
- Preserve event order, generation checks and latency alignment when changing scheduling.

## Multitrack module map (P03)

- `src/multitrack.rs`: production clock, routing/mix callback, brokers and engine. Since T20,
  `Core` builds what the device callback and the manual driver share.
  `Mix::fill` sums track slots in track-ID order, so a render does not depend on which slot
  each broker claimed.
- `src/multitrack/clock.rs` (T53 reorganization): `Clock`, the shared sample clock and engine
  state the callback, brokers, MIDI input and session read, and `TrackStats`.
- `src/multitrack/routing.rs` (T53 reorganization): the routing worker (`RoutingBroker`) that
  runs bus and master insert chains off the callback, and the callback side (`RoutingInput`).
- `src/multitrack/sum_order.rs` (T20 M4): `SumOrder`, that slot order, re-sorted on the
  callback in place only when a slot's track changes.
- `src/multitrack/tests.rs`: existing multitrack regression tests.
- `src/multitrack/callback_proof.rs`: existing callback invariant proofs and test allocator.
- `src/multitrack/driver.rs` (T20): the manual driver. It fills the same `Mix` without a
  device, for explicitly launched test instances, after a bounded wait outside any callback
  until the track queues are full and the routing worker has caught up. Its worker budget
  (`set_worker_budget`, 2 s by default) applies only under the manual driver.
- `src/multitrack/midi_input.rs` (T20 M4, T53): `MidiRouter`, the live MIDI routing to the
  listening tracks by input and channel (per-input controller state, note ownership by input,
  channel and key, per-track capture, broker queues). Every open input shares the one router
  behind a lock only MIDI input threads take. The CoreMIDI
  callback supplies a wall-clock position; only the timestamp source may differ per caller.
  The manual driver delivers scheduled MIDI through the same router at explicit frames.
- `src/input/synthetic.rs` (T20 M4): a synthetic same-device input for test instances. The
  manual driver writes the input heard up to each callback's first frame into the `History`
  and live ring before the fill; the take writer and monitoring read it as from a device.
- `src/take.rs`: the take writer reads the rendered position before the stop and writes only
  input heard before it, so input heard after Stop never enters a take (T20 M4 fix).

Both test modules keep their original names and qualified test paths. P03 did not split or
change production engine, callback, scheduling or routing code.
