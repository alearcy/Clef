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
