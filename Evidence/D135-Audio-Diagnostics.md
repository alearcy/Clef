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

## Audio workgroup (2026-12-23)

- Composer: "Sì, parti con il gruppo audio di macOS" (an important finding of the 2026-12-23 audit).
- Before: Tracktion can join the workgroup (`EditPlaybackContext::enableAudioWorkgroup`) but the option was off, and it read
  the workgroup and the number of threads once, when the playback context was created: after a device change the workers
  would have joined the old device's.
- Clef's worker pool alone, driven by the built-in speakers (silence, 44.1 kHz, 12-core Mac, 8 + 4, otherwise idle),
  synthetic work, random order; percent of the block's time, 3 runs each at 128 samples. "Load" is the work divided by
  what 8 fast cores can do:

| Load | Workers | Workgroup | Median | p99 | Worst | Late blocks |
| --- | --- | --- | --- | --- | --- | --- |
| 15 % | 11 | no | 48 | 65 | 75 | 0 |
| 15 % | 7 | yes | 23 | 24 | 24 | 0 |
| 35 % | 11 | no | 60 | 90 | 114 | 30 of 1464 |
| 35 % | 7 | yes | 42 | 44 | 46 | 0 |
| 60 % | 11 | no | 75 | 84 | 118 | 4 of 1458 |
| 60 % | 7 | yes | 71 | 73 | 80 | 0 |
| 95 % | 11 | no | 118 | 124 | 126 | all |
| 95 % | 7 | yes | 111 | 113 | 115 | all |

- The gain is on a Mac that is not busy: macOS keeps the cores slow between blocks unless it knows of the deadline. With 12
  busy threads beside it the two versions measured the same (one run).
- Clef's engine on the same device, 24 tracks with the silent load instrument, 4 s per row, before and after (range of the
  two passes at 128 samples, one at 512):

| Instrument cost (us per 256) | Buffer | Median before | Worst before | Median after | Worst after |
| --- | --- | --- | --- | --- | --- |
| 60 | 128 | 13-18 % | 23-41 % | 8 % | 10-11 % |
| 200 | 128 | 28-30 % | 49-54 % | 15-18 % | 21 % |
| 400 | 128 | 47 % | 79-82 % | 30 % | 34 % |
| 60 | 512 | 16 % | 25 % | 18 % | 23 % |
| 200 | 512 | 15 % | 37 % | 21 % | 27 % |
| 400 | 512 | 31 % | 51 % | 35 % | 38 % |

- All 8 threads (7 workers and the device's) were in a workgroup, also after each change of buffer; before, only the device's.
- `NodePlayerQueue` fails when the workers do not join and when they keep the first device's workgroup; it passes with the fix.
- Not measured: a computer with a different number of cores.
- Release suite: 112 of 112 PASS (`PartGainLifetime` alone); 19 affected Debug tests PASS. Not run: `LoadTemplate`, `TranscriptionWeights`.
- Composer, EVO 16, "Audio prova D142" with its real plugins, 48 kHz: "nessun dropout, neanche a 64 campioni". From the
  session summaries on disk (stopped time included; the 64-sample session was still open when this was written):

| Session (2026-12-23) | Buffer | Driver dropouts | Engine overruns | p99 ms | Worst ms | Block's time ms |
| --- | --- | --- | --- | --- | --- | --- |
| 17:21:57 to 17:22:42 | 512 | 0 | 0 | 3.0 | 7.3 | 10.7 |
| 17:22:42 to 17:22:44 | 256 | 0 | 0 | 0.8 | 0.8 | 5.3 |
| 17:22:44 to 17:22:56 | 128 | 0 | 0 | 0.4 | 0.8 | 2.7 |

## Workers' own deadline (2026-12-25)

- Composer: "ho trovato molti overrun sul progetto in allegato [...] E mi è capitato di avere un engine overrun anche a nuovo
  progetto vuoto." "Audio to midi new" (four Kontakt 7), EVO 16, 48 kHz, 64 samples (1.33 ms): 15 engine overruns and 10
  driver dropouts in 3 minutes, median 0.1, p99 0.2, worst 4.6 ms. The call-out named Kontakt with 0.1 ms: it shows a smoothed
  load, which hides a single costly block.
- Reproduced without sound: a copy of the project in the real window, on the simulated device driven by a real-time thread in
  its own workgroup, every graph node timed (temporary instrumentation, not committed). In nearly every slow block one
  Kontakt starts a note: 0.4 to 1.9 ms of its own computing, up to 3 ms the first time its samples are touched.
- The same blocks take about half the time while other programs keep the processor busy (two to six `yes`): the cost was the
  cores' low speed, not contention. A/B with 1 busy program: slow blocks 4 before, 0 with it.
- Final code, same binary with the workers in the device's workgroup (before) or in their own (after), otherwise idle 12-core
  Mac (8 + 4), 60 s of playback each, in this order. "Slow" is over 60 % of the block's time:

| Run | Median ms | p99.9 ms | Worst ms | Slow | Over budget |
| --- | --- | --- | --- | --- | --- |
| before | 0.146 | 0.580 | 2.580 | 6 | 3 |
| after | 0.155 | 0.397 | 0.689 | 0 | 0 |
| before | 0.144 | 0.577 | 0.902 | 3 | 0 |
| after | 0.149 | 0.392 | 0.579 | 0 | 0 |

- Synthetic silent instruments (prototype of the same workgroup, 8 s per run, two runs each), median / worst ms:

| Tracks x us per 256 | Buffer | Before | After |
| --- | --- | --- | --- |
| 24 x 200 | 64 | 0.28 / 0.39 | 0.35 / 0.43 |
| 24 x 400 | 128 | 0.92-0.96 / 1.07 | 0.80-0.83 / 1.04 |
| 40 x 700 | 128 | 2.04 / 2.59 | 2.05-2.09 / 2.54 |
| 24 x 400 | 512 | 3.9 / 4.33 | 2.5-3.1 / 4.05 |

- A deadline of half the block did not help (3 slow blocks); a quarter did in every run.
- Kontakt's own multiprocessor option (on, 12 processors) made no difference in four 60 s runs with the processor busy.
- The composer's log has overruns with an empty project too (EVO 16, 64 samples): one in each of three sessions of a few
  seconds, just after opening (worst 1.4 to 1.9 ms), and two in a 5-minute session on 2026-12-25 (worst 1.6 ms).
- Empty project: cause not found, not reproduced. Clef on the built-in speakers (silence, 64 samples), with the composer's
  settings and Monitor FX chain (ARC X): worst 0.18 to 0.29 ms before, 0.13 to 0.14 after, 3 starts each, no overrun.
- Checks: release `ctest` 116 of 116 at `-j4`, then `NodePlayerQueue`, `PartGainLifetime` and `PlaylistTiming` alone, all
  passed; `NodePlayerQueueTests` under ThreadSanitizer (`build-tsan`): passed, no report. `LoadTemplate` and
  `TranscriptionWeights` not run. Open: the composer's session on the EVO 16.

## Plugins of the late block (2026-12-25)

- "Heaviest when it happened" named Kontakt with 0.1 ms beside a 4.6 ms block: it showed Tracktion's smoothed plugin load. It
  never listed Monitor FX plugins, and named a plugin inside a rack "on Master". Composer, asked whether to fix it: "Sì, correggilo".
- Now each block records its three slowest plugins. `ProjectSessionTests --audio-diagnostics`, simulated device, 128 samples,
  one 6 ms stall among 100 quick blocks each way: block 6.03 ms, the instrument on Violins 1 6.01 ms; the same for a Monitor FX
  plugin (6.03 / 6.00) and for the instrument wrapped in a rack (6.05 / 6.00), each on its own track.
- Cost on the audio threads: 29 ns per block, 20 ns per plugin and block.
- The approved mockup's note changed with the behaviour ("Plugin times are from that block. [...]"), and a driver dropout now
  gives its slowest block. Real-component snapshot checked.
- Checks: release `ctest` 115 of 116 at `-j4`, then `NodePlayerQueue`, `PartGainLifetime` and `PlaylistTiming` alone, all passed;
  `MonitorFxPublicationTests` under ThreadSanitizer: passed, no report. `LoadTemplate` (real device) and
  `TranscriptionWeights` not run. Open: the composer's session on the EVO 16.
- The one failure, `Stems`, crashes without this change too: `--stems` alone, 8 of 8 runs at commit `de814d5`, 2 of 8 with the
  change. The crash reports show a thread of Tracktion's background pool running a job that is already freed, while reversed
  copies are prepared during undo. By reading: `RenderManager::Job` tests `isRunning()` and then drops a cancelled job that
  is still queued, which a pool thread can pick up in between. Fixed afterwards: see
  [D72](D72-Strip-Silence-Normalise-Reverse.md).
- The playback check itself failed on a busy Mac (9 of 40 runs, eight at a time): one of the 100 blocks after the late one could
  be held longer, and an update keeps its worst block. It now reads the event at once and checks that it stays: 80 of 80.

## 2026-12-25 — acceptance of the overrun fixes

- Arcy, after trying the `build-release` app: "Nessun overrun a 64, tutto ok, fai push".

## 2026-12-27 — an overrun at every opening, and one after a freeze

- Composer: "analizza questi overrun" (EVO 16, 48 kHz, 256 samples, "Cuore di mare e di stelle"): one engine overrun of
  0.0 ms at the opening, one driver dropout and one engine overrun at 23:49:31 on 2026-12-26 (6.8 ms: Pianoverse 6.3, two
  Kontakt 7 5.5 and 5.2). Session median 0.6, p99 0.8 ms.
- macOS log, 2026-12-25 18:44 to 2026-12-26 23:56: an overload at six of the seven openings of that project, about 3 s after
  its workers start, and usually one about 20 ms after Clef starts. The 0.0 ms was the block Tracktion silenced after it. Composer, asked
  whether to leave the opening out of the count: "Sì, toglilo".
- 23:49:31: 13 ms after a key press in Clef, 3 s after a freeze ended. Not reproduced: a copy of the project, simulated device,
  real-time thread in its own workgroup, hidden window, no Monitor FX (temporary code, not committed): 54 Play and 48 Stop,
  worst 3.3 ms. Worst block in the first 100 ms of Play:

| Play | ms |
| --- | --- |
| First after the start, with the notes-off sent to every plugin | 1.8, 2.3, 2.4 |
| First after the start, without it | 2.4, 2.9 |
| Eight places never played | median 1.4, worst 3.1 |
| The same, each after a freeze | median 1.3, worst 2.8 |
| The same places again | median 1.1, worst 1.4 |

- So neither the notes-off nor the freeze explains it; the first notes of a sampler cost 2 to 3 ms once. Cause open.
- Opening left out of the count (`ffeb65c`). Composer, in the `build-release` app: "nessun avviso all'apertura".
