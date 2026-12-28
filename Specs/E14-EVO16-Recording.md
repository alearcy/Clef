# E14 — Qualify multichannel recording and physical latency on EVO 16

Extends [D106](D106-Audio-Recording.md), [D38](D38-Latency-Compensation.md), [F10](F10-Recording-Final-Status.md), [D108](D108-Session-Recovery.md) and [D137](D137-Recording-Latency-Calibration.md).

## Scope and behaviour

Use disposable sessions and a physical loopback with feedback monitoring disabled. Record interface, driver, clock, active channels and measured input/output delays. At 48 kHz compare 64, 128 and 256 frames, then repeat representative cases at other supported rates. Send distinct impulses or indexed signals through each input. Measure offset, repeatability, drift, channel identity, polarity, alignment to click and simultaneous MIDI placement with zero and high plugin latency.

No long recording is required: takes of a few minutes at the intended working buffer are enough. Repeat punch, count-in and loop boundaries. Exercise manual Stop, disconnect, restart, recovery and low space on an isolated test volume or with fault injection. Never fill the working disk.

## Setup

Status: to do; postponed by the composer 2026-12-28. Ask before starting: the tests play through the EVO 16.

- Cables: outputs 3, 4, 5, 6 to inputs 1, 2, 3, 4; monitors stay on 1-2. With one cable, output 3 to input 1: everything except the
  simultaneous multichannel checks.
- Inputs 1-4: phantom off, gain at minimum. In the EVO mixer, outputs 3-6 carry only computer channels 3-6, with no direct monitoring of the inputs.
- Test signals at -20 dBFS. Low space is tested on a small disk image. The composer unplugs and reconnects USB for the disconnect test.
- Clef's MCP server does not expose recording or device settings: use it to prepare tracks and parts, and record through the app or the
  `ProjectSessionTests --recording-latency-device` harness. No build or other audio may run during the measurements.

## Acceptance

Require zero unexplained gaps, repeats or device xruns at the declared operating point. Establish repeatable compensation from physical measurements and report residuals in samples. Verify per-input playable lengths, partial notices, reopening and single undo. Record hardware, listening, fault injection and software results separately. Document any missing hardware case as open.

Evidence: [Evidence/E14-EVO16-Recording.md](../Evidence/E14-EVO16-Recording.md).
