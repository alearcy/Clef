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
