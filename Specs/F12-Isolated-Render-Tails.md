# F12 — Isolate tails from subsequent material

Extends [D80](D80-Render-Mixdown-Stems.md), [D38](D38-Latency-Compensation.md) and [D31](D31-Note-Chase.md). [Evidence](../Evidence/F12-Isolated-Render-Tails.md).

## Contract

For any export range [start, end), stop feeding new source audio and note attacks at end. Process the existing graph for the requested tail. Release held and sustained notes at the boundary, retain instrument releases, reverbs, delays and compensated audio already in flight. Exclude subsequent notes, clips and controller changes. Preserve routing and send returns. Do not mute the master, reset effect state or silence the tail wholesale.

Trace ProjectSession::render and the pinned Tracktion render graph. Keep range selection, chase, project data, undo and playback unchanged. Apply the same boundary to mix and stems, offline and paced renders. Retain the exact selected duration plus tail, including silence. Zero tail ends at the original boundary.

## Acceptance

Use adjacent marker ranges and a loop or selection with the next attack at end and just after it. Compare against a copy with later sources removed. Test a crossing audio clip, held MIDI with sustain, a deterministic delayed impulse on a bus, a tempo change and a boundary inside a processing block. Verify no following signal, preserved decay and aligned frame counts at 44.1/48/96 kHz with and without PDC. Repeat Render Again and cancel. Check a real instrument and reverb by listening.
