# D137 — Calibrate recording latency from a physical loopback

Extends [D106](D106-Audio-Recording.md) and [D38](D38-Latency-Compensation.md); found by [E14](E14-EVO16-Recording.md).

Status: draft, not approved. The interview is still to be held; nothing is implemented.

## Purpose

Recorded audio should land exactly where it was played against the project, to the sample, on the composer's real interface. Today Clef trusts the latency the driver reports. On the Audient EVO16 that places recordings 37–56 samples early (0.8–1.2 ms), and the error changes with the buffer size ([E14 evidence](../Evidence/E14-EVO16-Recording.md)).

## Cause

Clef uses Tracktion's standard compensation: it subtracts the device's reported input and output latency (`DeviceManager::getRecordAdjustmentSamples`), plus one or two engine blocks (`WaveInputDevice` take placement). The EVO16 measurements differ by 19 samples between 256 and 128 frames, not by a block. The excess therefore comes from the driver's reported latencies, not from the block terms. Tracktion already offers a per-input manual correction (`WaveInputDevice::setRecordAdjustmentMs`, saved with the device settings), which Clef does not expose.

## Proposed behaviour (to confirm in the interview)

- A **Calibrate recording latency** action in Audio settings, through the shared command registry (Actions, Commands search, user-assignable keystroke).
- It asks the composer to connect a cable from a chosen output to a chosen input and to turn interface direct monitoring off. It plays a short train of impulses at a safe level on that output only, records them, and measures the offset.
- It repeats at each buffer size the composer uses, or at least the current one. It stores the correction per device, sample rate and buffer size, and applies it to every recording on that device.
- It shows the measured residual in samples and refuses a result that is not repeatable (spread above one sample, or impulses missing or clipped).
- A manual offset field is available for interfaces without a spare output.

## Open points for the interview

1. Calibrate every buffer and rate automatically in one pass, or only the current setting?
2. Should one correction apply to all inputs of the device, or one per input? E14 measured input 1 only.
3. What happens when the buffer changes to a size that has not been calibrated: interpolate, use the nearest, or warn?
4. Should existing recordings stay as they are, or be offered a re-alignment?
5. What safety limits apply to the test signal (level, duration), and which output is the default?
6. Where does the result appear: Audio settings only, or also in the D135 diagnostics?

## Acceptance (draft)

On the EVO16 at 48 kHz, after calibration, loopback recordings at 64, 128 and 256 frames land within ±1 sample of the played impulses. The correction survives a restart and a device change. Uncalibrated devices behave as today. A UI mockup is approved before implementation.
