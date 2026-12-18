# F18 — Contain invalid plugin output and measure denormal cost

[Specification](../Specs/F18-Invalid-Audio-Samples.md)

## 2026-12-18 — Reproduction, guard, checks

Fixture: two 0.2 tone tracks (440 and 330 Hz, audio tracks) into a master with a hosted one-pole smoother (y += 0.5 (x − y)); an insert on the first track replaces block 20 (of 512 at 48 kHz) of its left channel.

Before the change (same probe, generated `ComposerPluginNode.cpp` without the guard), offline: NaN was zeroed by Tracktion (mix intact). +inf: an infinite sample reached the output at sample 10240; the smoother's state became NaN, its output was then zeroed for the rest of the render and for the following renders (left channel 0, the healthy 330 Hz track gone with it). −inf, 1e30 and subnormal runs after it inherited the dead master.

After (`ctest -R '^InvalidSamplesPlayback$' -V`), offline and live: every output sample finite; the healthy track plays through the faulty block; residual after the block −200 dB against the reference for NaN, ±inf, 1e30 and subnormal; 1e30 passes untouched (left peak > 1e29); one fault counted for NaN and ±inf with the insert's identity, none for finite values; one notice "F18 injector on Track 2 produced invalid audio (NaN or infinity); it was replaced by silence.", then none within five seconds.

Rendered files: a float file with NaN and −inf in each channel: `measure` counts 4 and gives a finite LUFS; delivered at 16 and 32 bits with those samples at 0 and the others unchanged.

Device output (`MonitorFxPublication`): Monitor FX plugins outputting NaN and +inf on pair 1-2: the device output is finite, 1-2 silent, 3-4 exact, the fault counted for the device output; removing the plugin restores 1-2 exactly.

Denormal cost (Apple M4 Pro, Debug): the smoother on a subnormal tail, 2,000 blocks of 2 × 512: denormals on median 3.29–3.54 µs, p99 3.96–9.5 µs; flushed median 3.08–3.13 µs, p99 3.83–3.88 µs. No material penalty on this CPU.

Callback cost and safety (inspection): one `std::isfinite` per sample per guarded buffer; `toAudioBuffer` wraps the existing channel pointers (JUCE's preallocated space below 32 channels, no heap); no lock or wait; finite samples are never written.
