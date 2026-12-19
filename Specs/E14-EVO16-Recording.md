# E14 — Qualify multichannel recording and physical latency on EVO 16

Extends [D106](D106-Audio-Recording.md), [D38](D38-Latency-Compensation.md), [F10](F10-Recording-Final-Status.md) and [D108](D108-Session-Recovery.md).

## Scope and behaviour

Use disposable sessions and a physical loopback with feedback monitoring disabled. Record interface, driver, clock, active channels and measured input/output delays. At 48 kHz compare 64, 128 and 256 frames, then repeat representative cases at other supported rates. Send distinct impulses or indexed signals through each input. Measure offset, repeatability, drift, channel identity, polarity, alignment to click and simultaneous MIDI placement with zero and high plugin latency.

Run a two-hour multichannel recording at the intended working buffer. Repeat punch, count-in and loop boundaries. Exercise manual Stop, disconnect, restart, recovery and low space on an isolated test volume or with fault injection. Never fill the working disk.

## Acceptance

Require zero unexplained gaps, repeats or device xruns at the declared operating point. Establish repeatable compensation from physical measurements and report residuals in samples. Verify per-input playable lengths, partial notices, reopening and single undo. Record hardware, listening, fault injection and software results separately. Document any missing hardware case as open.

Evidence: [Evidence/E14-EVO16-Recording.md](../Evidence/E14-EVO16-Recording.md).
