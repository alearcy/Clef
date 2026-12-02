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

## M2 references

Recorded on 2026-12-02 from the M2 working tree based on `5ba7625`, macOS 26.2 arm64,
rustc 1.97.0. Before acceptance, two sequential and four concurrent runs of the three M2
scenarios were bit-identical: 16 files (renders, and the fault-free twins) times 6 runs.
Fixed and uneven partitions were identical for every reference. Buffer 512 throughout.

| File | Frames | SHA-256 |
| --- | --- | --- |
| `history-reopen/48000hz-512.wav` | 40 960 | `c3ad56fce2d28eb0602a15eac9d634ba669e20b6bf85376ebf70519979952d29` |
| `routing/44100hz-512.wav` | 63 317 | `55b8fdf765e265dec25fea2944f4e166488dbf71033a43f61d5c1a59f1b57f07` |
| `routing/48000hz-512.wav` | 68 192 | `c71cef18381f6c47a79c6e9a537993294b0f45abc33c9872cdaf9118174a065d` |
| `worker-faults/failure-48000hz-512.wav` | 40 000 | `d87fcd8b693a2e1198b51dcedf1c0276c0bdf82f4fec34af76f365829b7410aa` |
| `worker-faults/lateness-48000hz-512.wav` | 40 000 | `0003836a92c72ab0ef92472de9986e76ab59b2309745c636dff17f106790accd` |

The M2 scenarios use the T20 variants of the CLAP fixture, built by
`scripts/t20_build_fixtures.py`. None of them requests a latency restart, so renders are not
limited to 48 000 processed frames. Fixture hashes are in each run's `run.json`.

### history-reopen

Only the edited stage has a reference. Undo must equal the baseline render and redo and
reopen must equal this file, bit for bit, in the same run.

- **Keys** (steady CLAP impulse instrument): notes at ticks 0, 240, 480; edit 1 adds 720.
  Post-fader send at −6 dB to Bus. Edit 2 sets its fader to −6 dB after two previews.
- **Synth** (TestSynth): A3+E4 from tick 120 to 600. Edit 3 assigns its output to Bus.
- **Media** (stereo audio): 1/4 s of seeded noise (seed `0x74200002`) at tick 480. Edit 4
  removes the track, so the edited render has no media.
- **Bus**: fixed-latency (257) CLAP insert, ×0.5. PDC delays the Master sum by 257 frames.

The onset is frame 4641 (4384 + 257). The first impulse is 0.156 695 4: Keys at −6 dB
(0.125 3) plus the post send through the bus (0.25 × 0.501 × 0.501 × 0.5 = 0.031 4). The
last nonzero frame is 32 768; every stage must end with 4 096 silent frames. Every render is
a multiple of 512 frames: TestSynth ends voices at block boundaries, and a render length
that shifts the 128-frame plugin grid would change where its tail stops.

### routing

**Source** and **Other** are steady CLAP impulse instruments (0.25 per note). Source notes
at ticks 0, 240, … 1920; Other's halfway between, panned hard left. Source sends pre-fader
at −3 dB to **Bus Pre** (no inserts, fader −4 dB) and post-fader at −6 dB to **Bus Post**
(fixed-latency insert then the steady ×0.5 insert). Observed Source impulses (both rates):

| Source note | Value | Paths |
| --- | --- | --- |
| 0–2 | 0.392 995 | direct 0.25 + pre 0.111 7 + post 0.031 3 |
| 3–6 | 0.252 667 | fader −6 dB: direct 0.125 3 + pre 0.111 7 (unchanged) + post 0.015 7 |
| 7 | 0.252 667 | post send disabled about 150 (48 kHz) and 106 (44.1 kHz) frames after the impulse entered Bus Post, inside the 257-sample delay: the impulse still comes out |
| 8 | 0.236 968 | no post path |

Other is 0.25 (left only) at notes 0–2, absent at note 3 (muted), present at note 4
(unmuted) and absent from note 5 on (Source soloed; both buses stay audible). All paths
arrive on the same frame: PDC aligns the direct path, Bus Pre and the 257-sample Bus Post.
The first Source impulse is frame 4609 at both rates.

### worker-faults

Both cases run at 48 kHz with a fault-free twin per fault that swaps only the faulty fixture
for its steady counterpart. A twin is written to the run report only when a check against it
fails; twins are not kept here.

`failure`: **Healthy** (steady impulses every 120 ticks), **Faulty** (fault instrument:
notes at 60, 180, the trigger note 0 at 300, then 420, 540, 660) and **Media** (3/4 s of
noise from tick 0, seed `0x74200004`) with a 0 dB post send to a bus holding the fault
effect. The Faulty worker terminates on the trigger note: the render differs from its twin
at frames 11 852 (the trigger), 14 852, 17 852 and 20 852 only. The bus effect terminates
16 384 frames after its first nonzero input block; from frame 20 608 the bus passes the
dry signal, as the engine does for a failed effect. The session reports the Faulty track
as Quarantined and an error on the bus effect.

`lateness`: Healthy, and Media with the late insert as its track insert under a 400 ms
worker budget. The block 16 384 frames after the first nonzero input sleeps 600 ms. Only
frames 18 560–18 687 (one 128-frame block) differ from the twin: the late block is the dry
input, and the next block is on time. The effect reports no error.
