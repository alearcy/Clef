# F13 — Give the audio thread exclusive ownership of smoothing

Extends [D25](D25-Track-Inspector.md), [D29](D29-Master-Track.md) and [D61](D61-Automation-Lanes.md). [Evidence](../Evidence/F13-DSP-Control-Ownership.md).

## Scope and behaviour

Review InputTrimPlugin, MasterMonoPlugin after F11, StereoWidthPlugin and ChannelMutePlugin. Trace edits, undo, state restoration, automation and device preparation against processing. Establish which accesses can overlap before changing them.

The processing thread alone advances or mutates a live ramp. Publish scalar targets through a lock-free transfer or the existing safe parameter path. Keep Tracktion state and history on their owning thread. Preserve automation precedence, ramp durations, unity bypass, mono fold and one ramp per stereo pair. No locks, allocations or UI calls in processing.

## Ownership

Which accesses overlap processing, in the pinned Tracktion:

- `initialise()` runs on the message thread from `Plugin::baseClassInitialise`, only while no graph holds the plugin (Tracktion asserts it); `deinitialise()` runs when the last graph holding it is destroyed. Neither overlaps `applyToBuffer`.
- Setters (`setTrimDb`, `setMono`, `setWidth`), undo and redo, `restorePluginStateFromValueTree` and `reset()` (called by `ProjectSession` through `midiPanic` while the graph runs) run on the message thread and can overlap processing.
- A render processes the live Edit only after `AraGraphRelease` has freed the playback graph, so two processing threads never share a stage.

Implementation: `Source/ControlRamp.h` holds the ramp, an atomic published target and an atomic jump request. `initialise()` alone writes the ramp directly. Every other thread publishes or requests a jump; `applyToBuffer` consumes both once per block and is the only caller that advances the ramp.

- Trim and Mono: the message thread owns the property. Their `valueTreePropertyChanged` publishes the new target on every change, so an edit, an undo and a redo are all heard. Restore ramps the trim and jumps the mono fold, as before.
- Width and Mute: each block reads the automatable parameter (base value or automation, Tracktion's own path) as its target, so automation keeps precedence over the stored base value.
- `reset()` asks the next block to start on the target.

## Acceptance

Exercise rapid gestures, automation, restore and undo while processing. Compare steady levels, transition length, L/R coherence and unity bypass at different rates and blocks. Run a targeted ThreadSanitizer check and review any framework diagnostics separately. Document the ownership proof and check for clicks on the Mac.

`DspControlTests` (ctest `DspControl`) measures levels, ramp lengths (20 ms trim, width and mono; 5 ms mute), L/R coherence and bit-identical unity bypass at 44.1/48/96 kHz with blocks of 32 to 1024 samples; undo, redo, restore, reset and width automation; then edits, undo/redo, restore and reset on the message thread while another thread processes all four stages. It links only JUCE and Tracktion, so it can be built with ThreadSanitizer on its own (command in the evidence).

## Open

- Click check by ear on the Mac.
- Undoing a width change while a width automation curve exists makes `ParameterAction` write the plugin state again inside the undo (JUCE asserts "perform() inside undo"). Not caused by smoothing; recorded in the evidence, not changed here.
