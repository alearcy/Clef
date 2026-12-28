# E14 evidence

## 2026-12-20 — first physical loopback (Clef UI, disposable Untitled project)

Setup: Audient EVO16 (CoreAudio, Clef release build of main e12d57a), 48 kHz, physical cable from a line output to input 1 (gain low, phantom off, interface direct monitoring off). Source: a mono 16-bit file with single-sample impulses at −6 dBFS at exactly 1…10 s, on a track routed to an interface output pair; recording on an audio track with input Mono 1, monitoring off, count-in and metronome off. Clip positions read from the recovery checkpoint (each take start 0, offset 0); peaks found in the recorded WAV (24-bit).

The first attempt recorded only noise (−84 dBFS) because of the interface routing/cabling; after the composer fixed it:

| Buffer (normal and low-latency) | Impulses | Recorded level | Position in the take vs played | Spread | Polarity |
| --- | --- | --- | --- | --- | --- |
| 256 | 10/10 | −33.6 dBFS | −56 samples (1.17 ms early) | 0 | + |
| 128 | 10/10 | −33.6 dBFS | −37 samples (0.77 ms early) | 0 | + |
| 64 | 10/10 | −33.6 dBFS | −38 samples (0.79 ms early) | 0 | + |

Result: channel identity and polarity correct; compensation is perfectly repeatable within a buffer size but over-compensates, leaving a residual of 37–56 samples (recorded audio lands early), and the residual depends on the buffer size. Not yet measured: other sample rates, drift over long takes, MIDI alignment, plugin latency, punch/loop/count-in, the two-hour run, faults and recovery.

Settings restored after the run (buffer and low-latency buffer 256); input 1 stays enabled in Audio settings.

## 2026-12-28 — scope reduced

- Composer: "non posso fare una registrazione di due ore, quindi quel test eliminalo". The two-hour run is removed from the specification.
- The early placement measured above was corrected by [D137](../Specs/D137-Recording-Latency-Calibration.md): takes within one sample at
  48 and 44.1 kHz, buffers 64, 128 and 256, input 1.
