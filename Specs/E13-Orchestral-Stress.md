# E13 — Qualify real orchestral templates and playback deadlines

Extends [E08](E08-Load-Test.md), [F17](F17-Instrument-Recall.md) and [D63](D63-Articulation-Lanes.md). [Evidence](../Evidence/E13-Orchestral-Stress.md).

## Scope and behaviour

Use the existing LoadTest100 and LoadTemplate paths. Start with a copy of a representative 100-track session on the M4 Pro, 24 GB, EVO 16 at 48 kHz/256. Record installed Kontakt, Spitfire, Opus and SINE versions, actual library mix, storage, preload settings and missing instruments. Keep project and licensed content local.

Measure cold and warm opens, maximum polyphony, disk streaming, CC and articulation bursts, MIDI recording, loop and seek, graph edits, undo, save, checkpoint and reopen. Repeat practical cases at 128 and 64 frames. Log per-block median, p99, worst case, budget overruns, hardware xruns, memory pressure and UI stalls separately.

## Acceptance

Require at least ten minutes without device dropouts at the reference load, no lost notes, hangs, stale instruments or changed routing. Verify with a recorded reference when the driver has no xrun counter. Document the usable buffer range and failure boundary. Keep hardware timing out of CI thresholds. A synthetic pass alone cannot close this qualification.
