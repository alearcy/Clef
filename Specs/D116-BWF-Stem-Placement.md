# D116 — Write BWF timestamps for stem placement in other DAWs

Extends [D80](D80-Render-Mixdown-Stems.md), [F09](F09-Safe-Render-Replacement.md) and [F12](F12-Isolated-Render-Tails.md).

## Scope and behaviour

Deferred feature for audio interchange. Confirm with the composer the project origin, offset policy, supported WAV depths, defaults and whether mixes are included before implementation. This workflow can run without a video track. Use the existing Render surface and obtain approval for any new controls.

Write a BWF sample time reference for the first delivered frame at the actual output rate. Account for range start and the agreed origin exactly once. Preserve aligned stems, tails and PDC. Define negative origins, long positions and rounding explicitly. Preserve old presets and all other formats.

## Acceptance

Read the metadata with an independent tool at multiple rates, including nonzero ranges and a 64-bit position. Verify identical audio and unchanged duration. Import into Digital Performer at original timestamps and compare impulses at the expected sample. Confirm the user's interchange workflow before closing.
