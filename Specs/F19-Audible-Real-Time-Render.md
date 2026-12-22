# F19 — Audible real-time render

Extends [D80](D80-Render-Mixdown-Stems.md), [D60](D60-Monitor-FX.md), [D106](D106-Audio-Recording-Pipeline.md), [F09](F09-Safe-Render-Replacement.md) and [F12](F12-Isolated-Render-Tails.md).

## Behaviour

1. **Real-time mode is live and audible.** Selecting **Real time** in the Render dialog plays the edit through the live transport and audio device from range start through range end plus tail, capturing the chosen outputs while the composer hears the mix live. The dialog caption for Real time reflects live audible playback instead of silent paced rendering. No third mode is added.
2. **Single live pass per range.** All chosen sources of a range that participate in the normal mix (master mix, unmuted tracks, buses, FX returns and visual folders) are captured in parallel during a single live playback pass while the composer hears the normal mix. Solo is off, metronome, count-in and live input monitoring are disabled during the pass, and restored afterwards without dirtying a clean document or touching undo history.
3. **Explicitly chosen muted stems.** If a muted track is explicitly ticked as a stem, it remains silent in the mix and in any bus or folder it feeds during the main pass, and is captured in a dedicated solo/isolated live pass (or unmuted after the main pass) so it never leaks into the mix or bus stems.
4. **Pre-master stems and visual folders.** Each track, bus or FX stem is tapped at its channel output (post-fader, post-pan, pre-master). A visual folder stem sums the captured outputs of its unmuted member tracks. The master mix is tapped at the master channel output before the device output stage.
5. **Monitor FX.** Exported files never include Monitor FX (D60/D80). Live hardware monitoring keeps Monitor FX active during real-time render so the composer hears their normal calibrated output while exporting.
6. **Range boundary and tail (F12).** Source audio and note attacks stop at the range end while the graph continues processing for the requested tail duration. Every file in the range has the exact expected sample length for `[start, end + tail]`, aligned across mix and stems with PDC preserved.
7. **Sample rate conversion.** Capture runs at the live device sample rate into 32-bit float temporary files. When the requested output sample rate differs from the device rate, the finishing stage resamples the captured float audio before measurement, normalisation, dither and encoding.
8. **Real-time safety and error handling.** Capture taps run on the audio thread with no allocations, blocking I/O or blocking locks, pushing sample blocks into a pre-allocated lock-free capture queue (`composer::recording::Queue` or equivalent dedicated lock-free pool) drained by a background writer thread. If the queue overflows, disk writing fails, the disk fills or the audio device changes/disconnects during capture, the render aborts immediately, stops transport, deletes partial temporary files, reports the specific failure and leaves any pre-existing target files intact (F09). The MIDI device scan is suspended during the render, as in a take, because applying a device change stops the playhead; it runs in full when the render ends.
9. **Cancel.** `Cancel Render` stops the live transport immediately, deletes partial files for the active range, preserves any ranges/cues already completed, and restores transport position and edit state.

## Out of scope

Hardware insert/external-instrument routing beyond existing tracks, a separate "mute during real-time render" switch, and changes to offline render behaviour.

## Acceptance

1. **Automated (`RenderTests`):**
   - Real-time live capture of a deterministic project (mix + track stems + bus/folder stems) matches the offline render within −90 dBFS, with aligned frame counts and null rule preserved.
   - Monitor FX is active on the live output path during real-time render yet absent from all exported files.
   - F12 range-end tail isolation holds in real-time mode (subsequent clips/notes excluded, reverb/release tail preserved, exact length).
   - Explicitly chosen muted stem is captured without leaking into the mix or its parent bus.
   - Output sample rate different from the device rate produces valid headers and expected duration.
   - Simulated capture-queue overflow and device change abort the render with an explicit error and leave existing target files untouched.
   - A MIDI device change found during the live pass does not stop it and is applied after the render.
   - Cancel stops playback, cleans up partial files and restores edit state and clean flag.
2. **Manual on Mac:**
   - Composer runs a Real time render of a real project (mix + stems), confirms audible live monitoring through Monitor FX during export, and checks the exported files (alignment, content, Monitor FX excluded, Cancel behaviour).

## Evidence

[History and evidence](../Evidence/F19-Audible-Real-Time-Render.md).
