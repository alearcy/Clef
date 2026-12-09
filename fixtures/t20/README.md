# T20 exact session audio references

These PCM24 stereo files contain 16,000 frames at 44,100 and 48,000 Hz. They are
analytical expectations, not recordings accepted from the implementation.
The runner never creates or replaces them. Updates require a reviewed explanation.

The session has two hard-panned impulse instruments, a stereo audio track, a unity
bus and a post-fader unity send from the first instrument to that bus. The second
instrument outputs through the bus. The first instrument, bus and Master each have
one deterministic half-gain insert. The media impulse has opposite channel polarity.
All expected gains are binary fractions; the tolerance is exactly zero.

At 120 BPM and 960 ticks per quarter, note ticks 192 and 384 map to `rate/10` and
`rate/5` frames. Transport preparation contributes 768 frames (512 lead plus two
128-frame packets); bus/Master routing contributes another 512. Instrument onsets
therefore occur at `1280 + rate/10` and `1280 + rate/5`. The media impulse occurs at
`1280 + floor(rate/8)`.

| Onset | Left PCM24 | Right PCM24 | Meaning |
| --- | ---: | ---: | --- |
| `1280 + rate/10` | 786432 | 0 | 0.09375: direct 0.0625 plus send return 0.03125 |
| `1280 + rate/5` | 0 | 524288 | 0.0625: instrument through bus and Master |
| `1280 + floor(rate/8)` | 524288 | -524288 | 0.0625/-0.0625: stereo media through Master |

Every other sample, including the final tail, is zero. Both channels, the complete
frame sequence, rate and duration are asserted. The same reference is used with
128-frame and uneven 73-frame driver partitions. Native fixture workers need macOS
WindowServer and local Unix sockets even though no audio/MIDI device is opened.

## Project migration fixtures

`migration/legacy-v1.clef` uses the single-track `CLEFPRJ1` container and carries
the opaque bytes `00 ff 2a` with a synthetic plugin identity. The session checks
that these bytes survive Save As without trying to load that plugin. Versions 2–8
use `CLEFPRJ2` and a stable track ID. Version 2 has the historical MIDI Replace
field. Versions 2–4 carry discarded device settings. Versions 5–8 carry an explicit
audio override and omit later fields so their defaulting is exercised.

`migration/audio-v9.clef` covers the first schema with an audio media table. Its
4,096-frame stereo PCM16 fixture has one impulse at media frame 1,024 with samples
`8192, -8192`. The dry engine adds 768 frames of transport lead, so the first
audible frame is 1,792 at amplitude `[0.25, -0.25]`, with every other frame silent.
The test copies this package to disposable storage, saves an edited copy, verifies
both source files by byte equality, and compares all rendered samples after reopen.

`invalid-v1-bus.clef` adds a bus-shaped `kind` field that v1 deliberately rejects.
`future.clef` uses a version outside the supported range. Both are rejected while
an edited project is open. An occupied Save As destination exercises preservation
of the live project and existing destination bytes. The runner hashes every
fixture and never rewrites these inputs.

## Bus tail fixture

The existing `ClefInsertCLAP` effect accepts an opt-in fixture state of
`4096_u32` in little endian. It keeps its usual half-gain dry path and mixes in
one echo at half that path's gain, exactly 4,096 frames later. The dry path reports
zero plugin latency. The native regression disables an active send between two
source notes, then checks the first echo, the second note's direct path and the
unaffected bus route of the other instrument by exact PCM comparison.
