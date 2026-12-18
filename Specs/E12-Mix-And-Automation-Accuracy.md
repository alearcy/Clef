# E12 — Measure summing, automation timing and stereo coherence

Extends [D61](D61-Automation-Lanes.md), [D77](D77-Gain-Trim-Automation.md) and [D80](D80-Render-Mixdown-Stems.md). [Evidence](../Evidence/E12-Mix-And-Automation-Accuracy.md).

## Scope and behaviour

Build deterministic sessions at small, 100 and near-limit track counts. Compare float mixdown against a double-precision reference and top-level stem sums through a neutral master. Include coherent and cancelling tones, varied gains, silence, bus returns, sidechains and latency changes. Exclude duplicate nested stems and separate nonlinear effects from null tests.

Render identical gain, pan, width, mute and plugin automation with multiple block sizes at 44.1/48/96 kHz. Include breakpoints within blocks, seeks, loops and tempo changes. Distinguish intended smoothing and plugin limits from block-dependent timing errors.

## Acceptance

Record worst absolute and relative residuals, RMS, onset error in samples, stereo imbalance and any clicks. For silent references use absolute residuals. Retain the D80 −90 dB relative residual on its deterministic fixture. Compare offline, paced and captured hosted output after latency alignment. Add repeatable regression cases for divergences before considering any change of mix precision.

## Paths

- Each channel's fader and pan are Tracktion's `VolumeAndPanPlugin`: the gains follow the default pan law and move toward each new value over a 15 ms linear ramp (intended smoothing, also for automation). Automation is read at the start of each sub-block, counted from the start of the processing block: 32 samples (64 at 88.2/96 kHz) for an internal stage (fader, pan, Clef's channel stages), 128 (256) for a hosted plugin, where each sub-block is one `processBlock` call. The internal size is patched into the generated `PluginNode` TU (`cmake/TracktionMidiSafety.cmake`). The master is a channel like the others.
- A part entered by a jump (a seek, a loop) fades in over 40 samples from its last output (Tracktion's de-click), and every part edge without a fade gets the anti-click fade of Settings › Editing (D70).
- A mix is the float sum of the channels' outputs into the master; a render runs the same graph offline (D80).

## Limits (set before measuring)

- Summing, 2, 16 and 128 channels of distinct tones at varied gains and pans: the float mix within −110 dB RMS of a double-precision reference computed from the files and the pan law; the sum of the channel stems within −90 dB of the mix (D80); a tone and its inverse at the same gain cancel to below −140 dBFS peak; a centred mono-content channel leaves left and right identical.
- Automation, at 44.1, 48 and 96 kHz and blocks of 64, 256, 512, 997 and 1024 samples: a fader or pan step lands within 1 ms of its breakpoint once the documented 15 ms ramp is accounted for (its midpoint 7.5 ms after the breakpoint); 20 ms after the step the level is within 0.01 dB of the new value; a render that starts after the step (a seek) is at the new value as soon as the part's 40-sample de-click after a jump is over.
- A step written through the session on a beat stays on that beat when the tempo map changes (steps and ramps) and the render puts it within 1 ms of the beat's new time; inside a loop, every pass steps within 1 ms of the same place.
- A hosted plugin's parameter step is applied from the first automation sub-block starting at or after its breakpoint: never early, at most one sub-block (128 samples, 256 at 88.2/96 kHz) late — the hosted-plugin limit.
- The live graph (the transport's player) plays the samples the offline render writes, once the transport's start ramp (about 20 ms) is over.

## Results and remaining scope

Measured by `Tests/MixAccuracyChecks.h` (`TransportTests --mix-accuracy`, ctest `MixAccuracy`); numbers in the evidence. Summing met every limit with Tracktion's float mix unchanged. Automation missed the 1 ms limit with Tracktion's 128-sample sub-block (a breakpoint could land up to one sub-block late, 2.9 ms at 44.1 kHz, and the error changed with the block size); the 32-sample internal sub-block meets it at every block size.

Already covered elsewhere: bus returns and stem sums (D80 `RenderPlayback`), sidechain and latency changes (D59, F14, `LatencyPlayback`), width, trim and mute ramps and their automation block by block (F13 `DspControl`), offline against real-time render (D80). Captured output through a physical interface (loopback) belongs to [E14](E14-EVO16-Recording.md).
