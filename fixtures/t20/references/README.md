# T20 Reference Renders

Approved reference audio for the T20 regression harness (`crates/regress`). Each file is
stereo 32-bit float WAV holding the engine's output samples bit for bit. Comparisons are
exact: no tolerance is applied. A reference changes only in a reviewed change that explains
why the audio changed. The harness never writes here. When it finds a missing reference or a
mismatch, it writes the actual audio to its run report instead.

Variants that differ only in callback partition share one reference. A scenario fails if
the rendered audio depends on how the device splits its callbacks.

## multitrack-render

Files: `44100hz-512.wav`, `48000hz-512.wav` (36 000 frames each, buffer 512).

| File | SHA-256 |
| --- | --- |
| `44100hz-512.wav` | `b69e9b917ae19704fb195c44971eac94fd3393ab7abac6b7a9bf804f1e3a8961` |
| `48000hz-512.wav` | `c3253c5c9173b8cf36756d6edcc5681bb81389a4b31c0001e34c82becde3c6c1` |

Recorded on 2026-12-02 from the M1 working tree based on `4803186`, macOS 26.2 arm64, rustc 1.97.0.
Both partitions, two sequential runs and three concurrent runs were bit-identical before the
files were accepted.

Content, built only through session actions:

- **Impulse** (CLAP impulse instrument, channel 0): notes at ticks 0, 240, 600, 1000.
  Track insert: CLAP insert fixture (×0.5). Post-fader send at −6 dB to the bus.
- **TestSynth** (VST3 TestSynth, channel 0): A3+E4 from tick 120 to 900, A4 from tick 480
  to 1300. Its output is assigned to the bus and panned −40.
- **Media** (stereo audio track): 1/4 s of seeded noise (seed `0x74200001`, 20 ms linear
  fades, right channel −½ × left), imported at tick 960. Fader −3.5 dB.
- **Bus 1**: VST3 insert fixture (×0.5), fader −2 dB.
- **Master**: CLAP insert fixture (×0.5).

The first nonzero frame is 4384 at both rates. This is the delay from the callback that
starts playback to audible output: the track lead plus the routing lead (2 × 2048 frames at
buffer 512), plus 288 frames. With buffer 256 the onset is 2336 (2 × 1024 + 288). The
first impulse is 0.074 940 85 on both channels. The direct path is 0.25 × 0.5 × 0.5 = 0.0625.
The send path adds the remainder through the bus and arrives on the same frame.

The fixture plugins switch to 257 samples of latency after 48 000 processed frames. The
render, plus the engine lead, stays below that. Latency changes are covered by M2.
