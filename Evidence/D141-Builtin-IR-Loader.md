# D141 — history

## 2026-12-23 — tail lost in offline renders (audit of the engine)

- **Found**: `initialise()` reloaded the response through JUCE's background loader every time. The engine it built was
  swapped in some milliseconds after the render had started, with no history. Plugin driven alone: a warm plugin lost up
  to 4.7 dB between about 1 and 3 s of rendered audio (2 s response) and up to 6.8 dB between 0.15 and 4.1 s (5 s
  response); a new plugin was first heard after 9.25 to 11.74 s of rendered audio.
- **Also found by reading**: the message thread loaded responses into JUCE's convolution while the audio thread
  processed it. JUCE accepts one thread at a time there (`BackgroundMessageQueue::push`), so a Length move or a new
  response during playback was a data race.
- **Fix**: the message thread leaves the prepared response in `pending`; the audio thread takes it with a try-lock, or
  `initialise()` takes it before `prepare()`, which builds the engines on the spot.
- **Checks**: `TransportTests --offline-effects` renders an impulse through the app's own render, stereo and both inputs
  of a true stereo response, three passes each: PASS.
- Not checked: listening, and swapping responses during playback on the Mac.

## 2026-12-23 — peaks at small buffers

- Composer, asked whether to replace the IR Loader's convolution with the prototype: "Sì, sostituiscilo".
- **Cause**: JUCE's zero-latency convolution was prepared for 512 samples; it multiplied all 937 partitions of a 10 s response in
  one block out of eight at a 64-sample buffer. Its non-uniform mode lowers the average, not the peaks.
- 10 s true stereo response, 48 kHz, Apple M4 Pro, share of the block's time that 99.9 % of the blocks stay under. The first two
  columns are two bare JUCE convolutions, the prototype the bare engine, the last the whole plugin in the app's build:

| Buffer | JUCE as it was | JUCE, best tail size | Prototype | IR Loader now |
| --- | --- | --- | --- | --- |
| 64 | 88.0 % | 68.4 % | 2.0 % | 3.7 % |
| 128 | 45.5 % | 35.7 % | 1.7 % | 3.1 % |
| 256 | 23.6 % | 18.3 % | 1.4 % | 3.4 % |
| 512 | 11.6 % | 9.1 % | 1.3 % | 2.9 % |

- The longest single block of the plugin at 64 samples: 11.6 %. Average work about 1 % instead of 11 %.
- `TransportTests --offline-effects`: exact against the direct sum; against JUCE's convolution, a 44.1 kHz response at 48 kHz,
  level -0.0001 dB and difference -128.7 dB; eight responses changed while playing; the offline renders: PASS.
- Allocations and frees on the audio thread through a change of response, counted in a harness: 0.
- Release suite: 111 PASS, and `PartGainLifetime` (part gain, untouched here) failed while Debug tests ran beside it and passed
  three times alone. Not run: `LoadTemplate`, `TranscriptionWeights`. Debug: offline effects, imports, renders, recovery: PASS.
- Listening (composer, EVO 16, 512 samples, a 2.4 s stereo response): "si sente bene". The one dropout of that session
  (15:31:32, block of 14.6 ms) does not come from the IR Loader, which used 0.1 ms.
- Not checked: the EVO 16 at 64 samples.
