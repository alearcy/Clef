# D137 — Calibrate recording latency from a physical loopback

Extends [D106](D106-Audio-Recording.md) and [D38](D38-Latency-Compensation.md); found by [E14](E14-EVO16-Recording.md).

Status: done (2026-12-19). Spec and [mockup](https://claude.ai/artifact/95mTrfDJScFZ8DS8UX4BCq) (sources in `UI/Mockups/D137/`) approved by Arcy 2026-12-19; verified on the EVO16 at 48 kHz and 44.1 kHz, automated tests and CI green. [Evidence](../Evidence/D137-Recording-Latency-Calibration.md).

## Purpose

Recorded audio should land exactly where it was played against the project, to the sample, on the composer's real interface. Today Clef trusts the latency the driver reports. On the Audient EVO16 that places recordings 37–56 samples early (0.8–1.2 ms), and the error changes with the buffer size ([E14 evidence](../Evidence/E14-EVO16-Recording.md)).

## Cause

Clef uses Tracktion's standard compensation: it subtracts the device's reported input and output latency (`DeviceManager::getRecordAdjustmentSamples`), plus one or two engine blocks (`WaveInputDevice` take placement). The EVO16 measurements differ by 19 samples between 256 and 128 frames, not by a block, so the excess comes from the driver's reported latencies. Tracktion offers a manual per-input correction (`WaveInputDevice::setRecordAdjustmentMs`), which Clef does not expose today.

## User decisions

- One calibration pass covers several buffer sizes at the current sample rate; other rates are calibrated by repeating the pass at that rate.
- One correction per device applies to all its inputs.
- A buffer size without a correction gets none (today's behaviour) and a warning.
- Existing recordings are never moved.
- Test signal at −20 dBFS, at most about 3 s per buffer size, on the chosen output only.
- Results appear in Audio settings only (not in the D135 diagnostics).
- Every correction can also be typed by hand, per buffer size.

## Behaviour

### Calibration table

- Audio settings shows, for the current device and sample rate, a **Recording latency** table: one row per buffer size, with the correction in samples (and ms), its source (Measured or Manual), the date, and for measured rows the residual spread in samples. Rows without a correction read "Not calibrated".
- The rows are the buffer sizes the device offers among 64, 128, 256, 512 and 1024, plus the current normal and low-latency buffers if they are not among them.
- A correction is stored per device name, sample rate and buffer size in Clef's application settings (not in the project), so it survives restarts and returns when the device comes back.
- A row is editable by hand in whole samples (range ±2,400 samples, i.e. ±50 ms at 48 kHz); a later measurement of that row overwrites it. Clearing the value returns the row to "Not calibrated".
- **Reset** clears every row of the current device and rate after a confirmation.

### Applying the correction

- When the device, sample rate or buffer size changes (including switching between the normal and low-latency buffer), Clef applies the stored correction for the new combination to every input of the device; recordings then land later or earlier by exactly that amount.
- With no correction for the combination, Clef applies none (driver-reported compensation only, as today) and shows a discreet warning in Audio settings under the Recording latency table and in the record-arm tooltip (track header and mixer): "Recording latency not calibrated for this buffer". The warning does not block recording.
- A device that has never been calibrated shows no warning: it behaves exactly as today. The warning appears only for a device that has at least one correction at the current rate.
- The correction applies only to recordings started after it is set. Existing clips are never moved.

### Calibrate Recording Latency action

- A **Calibrate Recording Latency** action, in the shared command registry (Actions, Commands search, user-assignable keystroke, live binding in menus and tooltips), also opens from a button beside the table. It is unavailable while recording or when the device has no output or no input; the tooltip says why.
- It opens a sheet that:
  1. asks for the output channel (default: the first enabled output of the device; the choice is remembered per device) and the input channel (default: input 1, remembered per device);
  2. asks the composer to connect a cable from that output to that input, to turn the interface's direct monitoring off, and to keep the input gain low; and to confirm with **Start**;
  3. stops the transport, then plays a train of single-sample impulses at −20 dBFS on the chosen output only (all other outputs silent, no project audio, no metronome), at most about 3 s per buffer size, switching through the rows' buffer sizes in turn, and records the chosen input;
  4. restores the composer's buffer sizes and settings when it ends, whether it succeeds, fails or is stopped.
- **Stop** is available throughout and silences the output at once.
- For each buffer size it finds the recorded impulses and computes the offset against where they were played, after the compensation already applied by Clef and Tracktion. A result is accepted only when every impulse is found, none is clipped (peak below −1 dBFS), polarity is positive and the spread between impulses is at most one sample. Otherwise that row keeps its previous value and the sheet says why: "No signal — check the cable and the interface routing", "Signal clipped — lower the input gain", "Inverted polarity", or "Not repeatable (spread n samples)".
- At the end the sheet lists each buffer size with the new correction or the reason it was refused; **Apply** stores the accepted rows, **Cancel** discards them.

### Edge cases

- Device disconnected or changed during calibration: the pass stops, nothing is stored, and the sheet says so.
- A buffer size the device refuses during the pass is skipped and reported.
- The sample rate is never changed by the calibration.
- Interfaces without a spare output use the manual values.

## Implementation notes

- Tracktion's own adjustment is one value per input, persisted by input name. Clef keeps its own table (`RecordingLatency.json` in the settings folder) keyed by device, rate and buffer and pushes the value to every hardware `WaveInputDevice` of the device on each change (`recordingLatency::Corrections`, owned by the `EngineHost`), combined with Monitor FX's playback-latency compensation (`monitorMs - correctionMs`), so neither overwrites the other and the per-buffer value and device identity stay Clef's. A positive correction is a negative Tracktion adjustment.
- `EditPlaybackContext::NodePlaybackContext::nextBlockStarted` re-arms the pending playhead position when `postPlay` runs after a stopped callback already consumed `positionUpdatePending`, preventing a one-block early shift on record start.
- The pass (`recordingLatency::Calibration`) detaches Tracktion's device callback, so nothing else plays and no input monitoring can feed back, and adds a `LoopbackProbe` callback per buffer size. The probe writes the impulses and copies the chosen input into a buffer allocated before the device starts it; it allocates nothing and takes no lock. The capture is analysed on the message thread once the probe is detached, never in the callback.
- The correction is the device's reported input plus output latency (what Tracktion already subtracts) minus the measured round trip.
- The setup step shows the buffer list above the Output and Input choices: the kit dialog places its content before its inputs. The kit's dialog also gives the step titles; the mockup's step captions are annotations.
- Real-time and persistence aspects require a high-reasoning review.

## Acceptance

- On the EVO16 at 48 kHz, after calibration, loopback recordings at 64, 128 and 256 frames land within ±1 sample of the played impulses (input 1).
- The same holds at one other rate (44.1 or 96 kHz) after calibrating at that rate.
- The corrections survive a restart. Switching to the Mac's built-in device shows no correction and records as today; switching back to the EVO16 restores the corrections without recalibrating.
- A buffer size without a correction shows the warning and records with today's compensation.
- Automated tests cover the measurement (synthetic impulses with a known delay, missing, clipped, inverted and non-repeatable cases) and storing and restoring corrections per device, rate and buffer; CI is green.
- A real-component snapshot of the Audio settings table and of the calibration sheet is compared with the approved mockup.
- Physical tests play audio through the EVO16 only after Arcy agrees each time.
