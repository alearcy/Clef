# D135 evidence

Spec: [D135](../Specs/D135-Audio-Diagnostics.md).

## 2026-12-18 interview and approval
- Interview answers: indicator always visible; details name the track/plugin that weighed most; reset on device change
  and by hand; a summary per session on disk.
- Arcy approved the spec and the [mockup](https://claude.ai/artifact/SGhxzWUpNeTt6FbXwpcRNe): "Approvo, implementa".

## 2026-12-18 implementation (M4 Pro, Debug, branch `claude/d135-audio-diagnostics`)

Decisions taken while implementing (written into the spec):
- The readout did not exist in the app's transport bar yet (kit only). It is added right-aligned before the view
  buttons and keeps its place over the device format and the time counter: at 1600 px the format now yields to it.
- The pinned JUCE's `getXRunCount()` always answers -1 on macOS (`AudioDeviceProcessor::running` is never set), so the
  driver count comes from a HAL `kAudioDeviceProcessorOverload` listener on JUCE's private aggregate device.
- Tracktion silences a block when its load passes `cpuLimitBeforeMuting` (0.98); such a block is short but heard as a
  gap, so it counts as an engine overrun.
- Tracktion caps each plugin's measurement at the budget; capped times show as "≥".
- The E08 load instrument overflowed `int` above about 8 ms per 256 samples (it then did no work); fixed in
  `Tests/LoadTestInstrument.h`.

`ProjectSessionTests --audio-diagnostics` (injected samples): PASS.
- 1011 blocks, 1 overrun; median 1.025, p99 3.025, worst 7.1 ms (0.05 ms bins); load 0.19.
- Driver count rises, restarts (lower value keeps the count), unknown driver stays "not reported", silenced block
  counts, five events kept, Reset, device and project changes start sessions, empty sessions leave no line, the log
  keeps 500 lines.
- Block timer cost: 19.9–22.0 ns per block (0.0004 % of a 256-sample budget at 48 kHz).

`ProjectSessionTests --audio-diagnostics-ui <folder>`: PASS; commands registered and found by Commands search,
⌥⌘D in the tooltip, the count widens the readout, click opens the call-out, Reset through the registry. Snapshots in
`UI/Library/snapshots/audio-diagnostics-*.png` compared with the mockup boards 1–3 and the not-reported board: same
content, order and colours; the readout sits in the real bar (28 px high) rather than the mockup's 36 px block.

`ProjectSessionTests --audio-diagnostics-device <buffer> <µs per 256 samples>`, Audient EVO16 at 48 kHz, E08 load
instrument on "Violins 1", 4 s of playback:

| Buffer | Instrument | Blocks | Engine overruns | Driver dropouts | Median / p99 / worst ms | Named |
| --- | --- | --- | --- | --- | --- | --- |
| 256 | 500 µs | 773 | 0 | 0 | 0.88 / 1.28 / 2.24 | — |
| 128 | 2000 µs | 1510 | 5 | 7 | 0.93 / 2.02 / 4.06 | E08 load instrument on Violins 1 — 1.1 ms |
| 256 | 12000 µs | 359 | 359 | 240 | 10.93 / 11.33 / 16.78 | E08 load instrument on Violins 1 — ≥ 5.3 ms |
| 64 | 12000 µs | 1418 | 1418 (silenced) | 962 | 2.62 / 2.83 / 5.87 | E08 load instrument on Violins 1 — ≥ 1.3 ms |

Before the HAL listener the same 64-sample run reported "driver dropouts not reported"; before counting silenced
blocks it reported 758–872 overruns of ~1450 blocks.

Hand check in the app (2026-12-20, composer, release build of main e12d57a): readout click and ⌥⌘D open and close the details, Reset clears, counts and named plugin plausible. Pass.

## Audio worker priority (2026-12-22)

- Report: 14 warnings on a light project ("Audio to midi new", four Kontakt 7, EVO 16, 48 kHz, 256 samples). Block median
  0.3 ms, p99 0.6, worst 11.5 of 5.33 ms; the named plugins used 0.1 to 2.2 ms, so the time was spent waiting.
- macOS log ("skipping cycle due to overload", process Clef), 21:02:56 to 21:33:13: 13 overloads. At least six fall inside
  test builds running on the same computer (21:08:15, 21:09:57, 21:09:59, 21:14:38, 21:16:06, 21:33:00); the others do not.
- Cause found: Tracktion's `createThreads` calls `tryToUpgradeCurrentThreadToRealtime` on the creating thread. Measured:
  creator real-time after creating the pool, 11 workers not real-time.
- Benchmark, isolated graph player driven by a real-time thread at 5.33 ms, no audio device, 12-core Mac (8 + 4),
  900 blocks, RelWithDebInfo, milliseconds:

| Graph load | Other busy threads | Version | Median | p99 | Worst | Over budget |
| --- | --- | --- | --- | --- | --- | --- |
| 60 x 0.4 | 12 | before | 3.49 | 9.75 | 12.06 | 125 |
| 60 x 0.4 | 12 | after | 3.78 | 3.81 | 4.21 | 0 |
| 8 x 0.1 | 0 | before | 0.90 | 1.77 | 2.57 | 0 |
| 8 x 0.1 | 0 | after | 0.63 | 1.12 | 1.14 | 0 |
| 60 x 0.5 | 0 | before | 3.48 | 3.90 | 3.99 | 0 |
| 60 x 0.5 | 0 | after | 4.72 | 4.75 | 4.87 | 0 |

- `NodePlayerQueueTests` fails when the workers are not upgraded and when the creator is upgraded; 12 of 12 runs pass
  with the fix, four at a time.
- EVO 16, same project, 48 kHz, 256 samples, from the session summaries on disk. The blocks include stopped time:

| Session (2026-12-22) | Version | Minutes | Driver dropouts | Engine overruns | p99 ms | Worst ms |
| --- | --- | --- | --- | --- | --- | --- |
| 21:02:56 to 21:33:13 | before | 30 | 14 | 21 | 0.6 | 11.5 |
| 22:22:52 to 22:28:51 | after | 6 | 0 | 0 | 0.4 | 4.3 |
| 22:58:51 to 23:03:08 | after | 4 | 0 | 0 | 0.5 | 3.6 |

- Arcy: "nessun dropout adesso, tutto ok". A test build ran on the computer during the last minute of the third session.
  macOS logged one overload at 22:58:43, while the app was starting and before the project was open.
