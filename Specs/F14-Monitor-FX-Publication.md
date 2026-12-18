# F14 — Remove callback waits from Monitor FX

Extends [D60](D60-Monitor-FX.md) and [F11](F11-Mono-Monitoring.md). [Evidence](../Evidence/F14-Monitor-FX-Publication.md).

## Scope and behaviour

Trace MonitorFx::Processor::processBlock, publish, refreshDevice and shutdown. Replace the shared spinlock dependency with prebuilt routes and a bounded handoff. The callback must keep a coherent route if the UI stalls. Retain each snapshot and plugin until its last reader is known to have exited. Release resources, destroy plugins and allocate buffers off the callback.

Keep routing, dry paths, master selection, audition fold, latency and independent pairs intact. Reprepare only when no callback can access the affected instance. Include load errors, disabled routes, disappearing devices and teardown.

## Acceptance

Stress bypass, reorder, removal, pair changes, buffer/rate changes and shutdown. Delay the publisher deliberately while processing. Prove bounded handoff, no callback disposal or wait, no stale references and correct channel identity with impulses. Run Transport and RenderPlayback, review race diagnostics and record separate device listening results.

## Ownership

In the pinned Tracktion, `DeviceManager` calls the global output processor's `processBlock` from the device callback, under JUCE's audio callback lock, after every context and the click. `setGlobalOutputAudioProcessor` swaps the processor under that same lock, and `prepareToPlay`/`releaseResources` run only around device start and stop.

Implementation (`Source/MonitorFx.cpp`):

- `Processor` holds an atomic pointer to the published snapshot and an atomic block count, odd while `processBlock` runs. The callback increments the count, loads the pointer once, processes that snapshot and increments again: no lock, no allocation, no disposal.
- Once published, only the callback touches a snapshot (its buffers, scratch and MIDI). The message thread builds a complete snapshot (routes, stages, buffers sized for the prepared block, a shared reference to each plugin), stores the pointer and retires the snapshot it replaced with the block count read after the store.
- `collect` frees a retired snapshot when that count was even or has moved on: no block that could have read it is still running. The snapshot's plugin references go with it, so a removed or unloaded plugin is destroyed on the message thread after its last reader. `publish` collects; while anything stays retired, the timer collects every 10 ms (otherwise it runs at 2 Hz to follow the master's pair).
- A format change publishes no routes (the master plays on its own route) and re-prepares loaded plugins only once nothing is retired, so no block can reach them; until then the timer retries. New plugins are prepared before they are published.
- Teardown removes the processor through `setGlobalOutputAudioProcessor(nullptr)`, then frees every snapshot and plugin.
- A stalled message thread leaves the last published route playing; a stalled callback delays only freeing and re-preparing.

`MonitorFxPublicationTests` (ctest `MonitorFxPublication`) plays per-channel impulses through the hosted device and checks channel identity and gains per pair, bypass, reorder, removal, Monitor off and on, master selection; a callback stalled inside a plugin while the message thread removes it (the publisher does not wait; the plugin lives until the block ends, then is destroyed on the message thread); about 450,000 blocks against 16,000 random edits on two threads; rate and buffer changes, a missing and returning pair, a format change during a stalled block, and teardown while the callback runs. It links only JUCE, Tracktion and `MonitorFx`, so it can be built with ThreadSanitizer on its own (command in the evidence).

Listening: checked on the device by the composer; bypass and reorder switch routes without a crossfade, so small clicks remain, as in D60.
